// Headless host for a wide instrument in a room: a piano, its notes spread along the soundboard,
// heard by close microphones and by a main pair three metres back in a hall. The close microphones
// hear every note several milliseconds before the pair does: they must be delayed, in a quiet room
// and in a loud one, and the delay must stay the user's to set by hand.
#include "../src/PluginProcessor.h"
#include "PianoScene.h"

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

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = argc > 1 ? std::atof (argv[1]) : 48000.0, seconds = 30.0;
    const int block = 512;

    // The piano lies along x, bass on the left. Two close microphones 45 cm above the strings,
    // a third at the tail, and an AB pair three metres back. Each note has its own distance to
    // every microphone, so there is no single "true" delay: only a range, by register.
    const std::vector<pianoscene::Mic> mics { { -0.35, 0.45 }, { 0.35, 0.45 }, { 0.9, 1.1 }, { -0.25, 3.0 }, { 0.25, 3.0 } };
    const auto range = [&] (int mic, double& least, double& most)
    {
        least = 1.0e9; most = -1.0e9;
        for (double x = -0.6; x <= 0.6; x += 0.05)
            for (int far = 3; far <= 4; ++far)
            {
                const double ms = 1000.0 * (std::hypot (mics[(size_t) far].x - x, mics[(size_t) far].y) - std::hypot (mics[(size_t) mic].x - x, mics[(size_t) mic].y)) / 343.0;
                least = std::min (least, ms);
                most = std::max (most, ms);
            }
    };
    double closeLeast, closeMost, tailLeast, tailMost, dummy;
    range (0, closeLeast, dummy); range (1, dummy, closeMost);
    range (0, dummy, closeMost);  range (1, closeLeast, dummy);
    { double a, b, c2, d; range (0, a, b); range (1, c2, d); closeLeast = std::min (a, c2); closeMost = std::max (b, d); }
    range (2, tailLeast, tailMost);

    // Two rooms: one where the direct sound still leads at the main pair by a little, one where
    // the hall is 9 dB above it. And another piano altogether, for a microphone that has nothing
    // to do with this one.
    const auto quiet = pianoscene::make (sr, seconds + 1.0, mics, 3.0);
    const auto loud = pianoscene::make (sr, seconds + 1.0, mics, 9.0, 1.8, 33);
    const auto elsewhere = pianoscene::make (sr, seconds + 1.0, mics, 3.0, 1.8, 77);

    FakePlayHead head;
    ArrayLabProcessor mainPair, closePair, tail, stranger;
    auto& hub = mainPair.hub();
    const auto setUp = [&] (ArrayLabProcessor& p, int in, const juce::String& name, Role role)
    {
        p.setPlayHead (&head);
        p.setPlayConfigDetails (in, 2, sr, block);
        p.prepareToPlay (sr, block);
        auto m = hub.getMic (p.slot());
        m.name = name;
        m.role = role;
        hub.setMic (p.slot(), m);
    };
    setUp (mainPair, 2, "Main pair", Role::mainPair);
    setUp (closePair, 2, "Piano close", Role::spot);
    setUp (tail, 1, "Piano tail", Role::spot);
    setUp (stranger, 1, "Stranger", Role::spot);
    const auto info = [&] (ArrayLabProcessor& p)
    {
        for (auto& m : hub.snapshot()) if (m.index == p.slot()) return m;
        return MicInfo {};
    };
    const auto edit = [&] (ArrayLabProcessor& p, const std::function<void (MicState&)>& change)
    {
        auto m = hub.getMic (p.slot());
        change (m);
        hub.setMic (p.slot(), m);
    };

    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    const auto play = [&] (const pianoscene::Scene& scene)
    {
        const int total = (int) (seconds * sr);
        for (int cursor = 0; cursor + block <= total; cursor += block, head.pos += block)
        {
            const auto feed = [&] (ArrayLabProcessor& p, const std::vector<float>& left, const std::vector<float>* right)
            {
                for (int i = 0; i < block; ++i)
                {
                    buf.setSample (0, i, left[(size_t) (cursor + i)]);
                    buf.setSample (1, i, right != nullptr ? (*right)[(size_t) (cursor + i)] : 0.0f);
                }
                p.processBlock (buf, midi);
            };
            feed (mainPair, scene.signal[3], &scene.signal[4]);
            feed (closePair, scene.signal[0], &scene.signal[1]);
            feed (tail, scene.signal[2], nullptr);
            feed (stranger, elsewhere.signal[0], nullptr);
            juce::Thread::sleep (1);
        }
    };

    bool ok = true;
    const auto check = [&] (bool cond, const juce::String& what) { ok &= cond; std::printf ("%-78s %s\n", what.toRawUTF8(), cond ? "ok" : "FAIL"); };
    const auto show = [&] (ArrayLabProcessor& p)
    {
        const auto m = info (p);
        const auto& b = m.results.best;
        std::printf ("  %-12s applied %.3f ms%s | sum %+.2f dB (as recorded %+.2f) | attacks %.2f ms, score %.1f | moves +/- %.2f ms | %s\n",
                     m.state.name.toRawUTF8(), m.applied.delayLms, b.coarse ? " (on the attacks)" : "", b.gainDb, b.asRecordedDb,
                     -1000.0 * b.attacksLag / sr, b.attacksScore, 1000.0 * m.results.stabilitySpread / sr, m.applied.note.toRawUTF8());
        for (int r = 0; r < kNumRefs; ++r)
            if (const auto& v = m.results.vs[r]; v.valid)
                std::printf ("      against %d: %.3f ms, peak %.1f times the floor%s%s\n", r, -1000.0 * v.delaySamples / sr, v.snr,
                             v.focused ? ", looked for where the attacks arrive" : "", v.coarse ? ", none found" : "");
    };
    std::printf ("By the geometry, note by note: close pair %.2f to %.2f ms, tail %.2f to %.2f ms before the main pair.\n", closeLeast, closeMost, tailLeast, tailMost);

    for (int room = 0; room < 2; ++room)
    {
        hub.resetAnalysis();
        hub.startAnalysis();
        play (room == 0 ? quiet : loud);
        hub.stopAnalysis();
        const auto rc = info (closePair), rt = info (tail), rs = info (stranger);
        const juce::String where = room == 0 ? "direct sound 3 dB under the hall: " : "direct sound 9 dB under the hall: ";
        std::printf ("%s%.1f s analysed\n", where.toRawUTF8(), hub.analysedSeconds());
        show (closePair); show (tail); show (stranger);
        // Half a millisecond either side of what the geometry gives: the early reflections move every arrival a little.
        check (rc.applied.linedUp && rc.applied.delayLms > closeLeast - 0.5 && rc.applied.delayLms < closeMost + 0.5, where + "the close pair is delayed to the main pair");
        check (rt.applied.linedUp && rt.applied.delayLms > tailLeast - 0.5 && rt.applied.delayLms < tailMost + 0.5, where + "so is the tail microphone");
        check (rc.results.best.attacksHeard && rt.results.best.attacksHeard, where + "the note attacks are heard at the main pair");
        check (! rs.results.best.measured && ! rs.applied.linedUp && rs.applied.delayLms < 1.0e-9 && rs.applied.note.isNotEmpty(),
               where + "a microphone on another piano is left alone, and says why");
    }

    // The delay stays the user's to set.
    const double measured = info (closePair).applied.delayLms;
    edit (closePair, [] (MicState& m) { m.manualDelay = true; m.manualDelayMs = 5.25; });
    const auto byHand = info (closePair);
    check (byHand.applied.manual && std::abs (byHand.applied.delayLms - 5.25) < 1.0e-9 && std::abs (byHand.applied.delayRms - 5.25) < 1.0e-9
               && byHand.applied.hasAuto && std::abs (byHand.applied.autoDelayMs - measured) < 1.0e-6, "set by hand, the delay is exactly what was asked, and the measured one is still shown");
    edit (stranger, [] (MicState& m) { m.manualDelay = true; m.manualDelayMs = 3.0; });
    check (info (stranger).applied.manual && std::abs (info (stranger).applied.delayLms - 3.0) < 1.0e-9, "a microphone the analysis could not place can still be delayed by hand");
    edit (closePair, [] (MicState& m) { m.manualDelay = false; });
    check (! info (closePair).applied.manual && std::abs (info (closePair).applied.delayLms - measured) < 1.0e-9, "back on Auto, the measured delay returns");
    return ok ? 0 : 1;
}
