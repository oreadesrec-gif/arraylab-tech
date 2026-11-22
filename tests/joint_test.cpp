// Headless host for the group decision: microphones that hear the same instrument must end up
// with delays that agree, even when one of them, on its own, would follow something else.
#include "../src/PluginProcessor.h"
#include <random>

using namespace arraylab;

struct FakePlayHead : juce::AudioPlayHead
{
    juce::int64 pos = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setTimeInSamples (pos);
        i.setIsPlaying (true);
        return i;
    }
};

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = 48000.0;
    const int block = 256, total = (int) (sr * 40.0);

    // An instrument with two spots, A and B, 10 samples apart. Another player spills into B and is
    // what the main microphone hears best. A third instrument, C, reaches the main microphone
    // twice: directly, and louder off a wall 700 samples later.
    std::mt19937 rng (5);
    std::normal_distribution<float> g (0.0f, 0.2f);
    std::vector<float> instrument ((size_t) total), other ((size_t) total), third ((size_t) total);
    for (auto* v : { &instrument, &other, &third })
    {
        float lp = 0.0f;
        for (auto& x : *v) { lp += 0.25f * (g (rng) - lp); x = lp; }
    }
    const auto at = [&] (const std::vector<float>& v, int i) { return i >= 0 ? v[(size_t) (i % total)] : 0.0f; };

    FakePlayHead head;
    ArrayLabProcessor mainMic, a, b, c;
    auto& hub = mainMic.hub();
    const auto setUp = [&] (ArrayLabProcessor& p, const juce::String& name, Role role)
    {
        p.setPlayHead (&head);
        p.setPlayConfigDetails (1, 1, sr, block);
        p.prepareToPlay (sr, block);
        auto m = hub.getMic (p.slot());
        m.name = name;
        m.role = role;
        hub.setMic (p.slot(), m);
    };
    setUp (mainMic, "Main", Role::mainL);
    setUp (a, "A", Role::spot);
    setUp (b, "B", Role::spot);
    setUp (c, "C", Role::spot);
    const auto info = [&] (ArrayLabProcessor& p)
    {
        for (auto& m : hub.snapshot()) if (m.index == p.slot()) return m;
        return MicInfo {};
    };

    juce::AudioBuffer<float> buf (1, block);
    juce::MidiBuffer midi;
    int cursor = 0;
    const auto run = [&] (double seconds)
    {
        const int end = cursor + (int) (seconds * sr);
        for (; cursor + block <= end; cursor += block, head.pos += block)
        {
            const auto feed = [&] (ArrayLabProcessor& p, const std::function<float (int)>& signal)
            {
                for (int i = 0; i < block; ++i) buf.setSample (0, i, signal (cursor + i));
                p.processBlock (buf, midi);
            };
            feed (mainMic, [&] (int n) { return 0.2f * at (instrument, n - 500) + at (other, n) + 0.3f * at (third, n - 400) + 0.5f * at (third, n - 1100); });
            feed (a, [&] (int n) { return at (instrument, n); });
            feed (b, [&] (int n) { return at (instrument, n - 10) + 0.5f * at (other, n - 50); });
            feed (c, [&] (int n) { return at (third, n); });
            if ((cursor / block) % 2 == 0) juce::Thread::sleep (1);
        }
    };

    bool ok = true;
    const auto check = [&] (bool cond, const juce::String& what) { ok &= cond; std::printf ("%-72s %s\n", what.toRawUTF8(), cond ? "ok" : "FAIL"); };

    hub.startAnalysis();
    run (26.0);
    hub.stopAnalysis();

    const auto ra = info (a), rb = info (b), rc = info (c);
    const auto ms = [&] (double samples) { return 1000.0 * samples / sr; };

    // What B would do alone: the spill, which the main microphone hears best, is its strongest match.
    double spillGain = -100.0;
    for (int p = 0; p < rb.results.vs[0].numPeaks; ++p)
        if (std::abs (rb.results.vs[0].peaks[p].lag - 50.0) < 2.0) spillGain = rb.results.vs[0].peaks[p].gainDb;
    std::printf ("  A: %.2f samples (want -500), sum with main %+.2f dB\n", ra.results.best.lag, ra.results.best.gainDb);
    std::printf ("  B: %.2f samples (want -490), sum with main %+.2f dB; alone it would take the spill at +50, worth %+.2f dB\n",
                 rb.results.best.lag, rb.results.best.gainDb, spillGain);
    std::printf ("  B with A: as recorded %+.2f dB, lined up %+.2f dB.  A - B = %.2f samples (they are 10 apart)\n",
                 rb.results.best.othersAsRecordedDb, rb.results.best.othersDb, rb.results.best.lag - ra.results.best.lag);
    check (std::abs (ra.results.best.lag + 500.0) < 1.0, "A is lined up on its instrument");
    check (spillGain > rb.results.best.gainDb + 0.3, "alone, B has more to gain from the spill than from its instrument");
    check (std::abs (rb.results.best.lag + 490.0) < 1.0, "with A beside it, B is lined up on the instrument all the same");
    check (std::abs ((rb.results.best.lag - ra.results.best.lag) - 10.0) < 1.0 && rb.results.best.others == 2
               && rb.results.best.othersDb > rb.results.best.othersAsRecordedDb + 0.3, "A and B agree: their delays differ by the 10 samples that separate them");
    check (std::abs (ms (rb.applied.delayLms * sr / 1000.0) - ms (490.0)) < 0.03 && rb.applied.linedUp, "B is delayed accordingly");

    // C: the wall is louder than the direct sound.
    std::printf ("  C: strongest at %.1f samples (%+.2f dB), first arrival at %.1f samples (%+.2f dB)\n",
                 rc.results.best.lag, rc.results.best.gainDb, rc.results.best.firstLag, rc.results.best.firstGainDb);
    check (std::abs (rc.results.best.lag + 1100.0) < 1.0 && rc.results.best.firstValid && std::abs (rc.results.best.firstLag + 400.0) < 1.0,
           "C: the louder reflection is found, and the direct sound before it is recognised as the first arrival");
    {
        auto m = hub.getMic (c.slot());
        m.alignTo = AlignTo::first;
        hub.setMic (c.slot(), m);
    }
    check (std::abs (info (c).applied.delayLms - ms (400.0)) < 0.03, "C: asked for the first arrival, it is delayed to the direct sound");
    return ok ? 0 : 1;
}
