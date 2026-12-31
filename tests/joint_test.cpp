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
    std::vector<float> instrument ((size_t) total), other ((size_t) total), third ((size_t) total), fourth ((size_t) total);
    for (auto* v : { &instrument, &other, &third, &fourth })
    {
        float lp = 0.0f;
        for (auto& x : *v) { lp += 0.25f * (g (rng) - lp); x = lp; }
    }
    // A fourth instrument, D, reaches the main microphone through a stage that turns its phase:
    // 70 degrees behind at 400 Hz, more above, as another preamplifier or filter would.
    std::vector<float> fourthAtMain;
    {
        const auto stage = makePhaseTurn (-70.0, 400.0, sr);
        PhaseTurnState state;
        for (float v : fourth) fourthAtMain.push_back (state.process (stage, v));
    }
    // A fifth instrument, E. Its lows reach the main microphone when they reach its own (a room
    // carries them, or a soundboard); its highs, which carry the attacks, reach it 5 ms later.
    // Lined up on the attacks, the lows, which are what the two share most, are pulled apart.
    std::vector<float> fifthLow ((size_t) total), fifthHigh ((size_t) total);
    {
        float lo[3] {}, hi[3] {};
        const float kl = (float) (1.0 - std::exp (-2.0 * kPi * 350.0 / sr)), kh = (float) (1.0 - std::exp (-2.0 * kPi * 1500.0 / sr));
        for (int i = 0; i < total; ++i)
        {
            const float w = g (rng), w2 = g (rng);
            float v = w;
            for (auto& st : lo) { st += kl * (v - st); v = st; }
            fifthLow[(size_t) i] = 6.0f * v;
            v = w2;
            for (auto& st : hi) { st += kh * (v - st); v = st; }
            fifthHigh[(size_t) i] = w2 - v;
        }
    }
    // A sixth instrument with two microphones of its own, F and G. G's preamplifier turns the
    // phase (60 degrees behind at 300 Hz, more above). Each could be put in phase with the main
    // microphone on its own; what matters most is that the two, which share everything, end up
    // in phase with each other.
    std::vector<float> sixth ((size_t) total), sixthTurned;
    {
        float lp = 0.0f;
        for (auto& x : sixth) { lp += 0.25f * (g (rng) - lp); x = lp; }
        const auto stage = makePhaseTurn (-60.0, 300.0, sr);
        PhaseTurnState state;
        for (float v : sixth) sixthTurned.push_back (state.process (stage, v));
    }
    const auto at = [&] (const std::vector<float>& v, int i) { return i >= 0 ? v[(size_t) (i % total)] : 0.0f; };

    FakePlayHead head;
    ArrayLabProcessor mainMic, a, b, c, d, e, f, gm;
    std::vector<float> heardF, heardG;
    bool listening = false;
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
    setUp (d, "D", Role::spot);
    setUp (e, "E", Role::spot);
    { auto m = hub.getMic (d.slot()); m.group = 1; hub.setMic (d.slot(), m); } // each on its own: not weighed against the others
    setUp (f, "F", Role::spot);
    setUp (gm, "G", Role::spot);
    for (auto* p : { &f, &gm }) { auto m = hub.getMic (p->slot()); m.group = 3; m.strategy = Strategy::align; hub.setMic (p->slot(), m); }
    { auto m = hub.getMic (e.slot()); m.group = 2; hub.setMic (e.slot(), m); auto sc = hub.getScene(); sc.numGroups = 4; hub.setScene (sc); }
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
            feed (mainMic, [&] (int n) { return 0.2f * at (instrument, n - 500) + at (other, n) + 0.3f * at (third, n - 400) + 0.5f * at (third, n - 1100) + 0.8f * at (fourthAtMain, n - 300)
                                               + 0.8f * (at (fifthLow, n) + at (fifthHigh, n - 240)) + 0.4f * at (sixth, n - 700); });
            feed (a, [&] (int n) { return at (instrument, n); });
            feed (b, [&] (int n) { return at (instrument, n - 10) + 0.5f * at (other, n - 50); });
            feed (c, [&] (int n) { return at (third, n); });
            feed (d, [&] (int n) { return at (fourth, n); });
            feed (e, [&] (int n) { return at (fifthLow, n) + at (fifthHigh, n); });
            feed (f, [&] (int n) { return at (sixth, n); });
            if (listening) for (int i = 0; i < block; ++i) heardF.push_back (buf.getSample (0, i));
            feed (gm, [&] (int n) { return at (sixthTurned, n - 10); });
            if (listening) for (int i = 0; i < block; ++i) heardG.push_back (buf.getSample (0, i));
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
    // D: the delay lines it up as well as a delay can; the phase stage does the rest.
    {
        const auto rd = info (d);
        const auto& best = rd.results.best;
        std::printf ("  D: delay %.2f samples, sum %+.2f dB; the analysis proposes a turn of %+.0f deg at %.0f Hz with the delay moved by %+.1f samples: sum %+.2f dB (a perfect phase would give %+.2f dB)\n",
                     best.lag, best.gainDb, best.turnDeg, best.turnPivotHz, -best.turnShift, best.withTurnDb, best.limitDb);
        // The same stage can be named in more than one way (so many degrees at such a frequency):
        // what tells one all-pass from another is where it has turned by a quarter of a circle.
        const auto corner = [&] (double degrees, double pivot) { return pivot / std::tan (0.5 * std::abs (degrees) * kPi / 180.0); };
        const double found = corner (best.turnDeg, best.turnPivotHz), there = corner (-70.0, 400.0);
        std::printf ("     that stage turns by 90 degrees at %.0f Hz; the one in the main microphone's path, at %.0f Hz\n", found, there);
        check (rd.applied.hasSuggestedRotation && best.turnDeg < -5.0 && found > 0.7 * there && found < 1.4 * there
                   && best.withTurnDb > best.gainDb + 0.2 && best.withTurnDb > best.limitDb - 0.15,
               "D: a phase stage in the main microphone's path is found, and a matching turn proposed");
        // Using it: the turn, with its touch of delay, and both out again with the turn's own bypass.
        const double before = rd.applied.delayLms;
        auto m = hub.getMic (d.slot());
        m.phaseRotationDeg = rd.applied.suggestedRotationDeg; m.phasePivotHz = rd.applied.suggestedPivotHz; m.phaseTrimMs = rd.applied.suggestedTrimMs;
        hub.setMic (d.slot(), m);
        const auto with = info (d).applied;
        m.rotationOn = false;
        hub.setMic (d.slot(), m);
        check (with.turnActive && std::abs (with.delayLms - (before + rd.applied.suggestedTrimMs)) < 1.0e-9 && ! info (d).applied.turnActive
                   && std::abs (info (d).applied.delayLms - before) < 1.0e-9, "D: the turn brings its touch of delay with it, and takes it away when bypassed");
    }
    // E: full is not all, and a delay is not always the answer. Left to itself the analysis does
    // not line it up, and says why; the user can still ask for any of the three ways.
    {
        const auto treat = [&] (Strategy how)
        {
            auto m = hub.getMic (e.slot());
            m.strategy = how;
            hub.setMic (e.slot(), m);
            juce::Thread::sleep (700); // the group weighs it again
            return info (e);
        };
        const auto alone = info (e);
        const auto& best = alone.results.best;
        std::printf ("  E: its attacks arrive %.2f ms before the main microphone. Lined up there: sum %+.2f dB, bumps and dips %.2f dB. Where it was recorded: %+.2f dB, %.2f dB.\n",
                     -1000.0 * best.lag / sr, best.gainDb, best.rippleDb, best.stay.fullDb, best.stay.rippleDb);
        std::printf ("     note: %s\n", alone.applied.note.toRawUTF8());
        check (best.measured && std::abs (best.lag + 240.0) < 20.0 && best.adviseStay && alone.applied.inUse == Strategy::phaseOnly && alone.applied.advised
                   && std::abs (alone.applied.delayLms) < 1.0e-9 && alone.applied.note.contains ("Left where it was recorded"),
               "E: lined up, the sum would be the poorer; it is left where it was recorded, and says so");
        const auto lined = treat (Strategy::align);
        check (lined.applied.inUse == Strategy::align && ! lined.applied.advised && std::abs (lined.applied.delayLms - 5.0) < 0.45, "E: asked to line it up, it is delayed to its arrival");
        const auto behind = treat (Strategy::behind);
        std::printf ("     behind: %.2f ms (its arrival is 5 ms before the main microphone), sum %+.2f dB, bumps and dips %.2f dB\n", behind.applied.delayLms, behind.applied.useDb, behind.applied.useRippleDb);
        check (behind.applied.inUse == Strategy::behind && behind.applied.delayLms > 5.0 + 3.5 && behind.applied.delayLms < 5.0 + 12.5, "E: placed behind, it comes 4 to 12 ms after its arrival");
        const auto phase = treat (Strategy::phaseOnly);
        check (phase.applied.inUse == Strategy::phaseOnly && std::abs (phase.applied.delayLms) < 1.0e-9 && phase.applied.polarity == 1, "E: phase only, it is not delayed");
        const auto again = treat (Strategy::automatic);
        check (again.applied.advised && std::abs (again.applied.delayLms) < 1.0e-9, "E: back to automatic, it is left as before");
    }
    // F and G: phase by frequency, worked out for the two together. How alike they come out of
    // the plugins (1: identical) says whether they will add or comb.
    {
        const auto alike = [&]
        {
            juce::Thread::sleep (500); // a new filter is prepared in the background
            run (1.0);
            heardF.clear(); heardG.clear();
            listening = true; run (2.0); listening = false;
            double xy = 0.0, xx = 0.0, yy = 0.0;
            for (size_t i = 0; i < heardF.size(); ++i) { xy += (double) heardF[i] * heardG[i]; xx += (double) heardF[i] * heardF[i]; yy += (double) heardG[i] * heardG[i]; }
            return xy / std::sqrt (xx * yy + 1.0e-30);
        };
        const double delayOnly = alike();
        for (auto* p : { &f, &gm }) { auto m = hub.getMic (p->slot()); m.phaseOn = true; m.phaseHighHz = 8000.0; hub.setMic (p->slot(), m); }
        const double inPhase = alike();
        const auto rf = info (f), rg = info (gm);
        const int at300 = (int) std::lround (bandPosition (300.0));
        std::printf ("  F and G out of the plugins: alike by %.3f with their delays alone, %.3f with the phase by frequency (%d and %d taps). At 300 Hz F is turned by %+.0f deg, G by %+.0f deg.\n",
                     delayOnly, inPhase, rf.applied.phaseTaps, rg.applied.phaseTaps, -rf.applied.correction[at300] * 180.0 / kPi, -rg.applied.correction[at300] * 180.0 / kPi);
        // Out of the plugins, band by band: where G stands against F, and how alike the two are.
        double furthest = 0.0, least = 1.0;
        for (double hz : { 60.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 2800.0, 4000.0, 5000.0, 6300.0 }) // asked for up to 8 kHz, it fades out over the last sixth of an octave
        {
            std::complex<double> cross {}; double pf = 0.0, pg = 0.0;
            for (int k = -8; k <= 8; ++k)
            {
                const double w = 2.0 * kPi * hz * (1.0 + 0.004 * k) / sr;
                std::complex<double> x {}, y {};
                for (size_t i = 0; i < heardF.size(); ++i) { const auto ph = std::polar (1.0, -w * (double) i); x += (double) heardF[i] * ph; y += (double) heardG[i] * ph; }
                cross += y * std::conj (x); pf += std::norm (x); pg += std::norm (y);
            }
            const int band = (int) std::lround (bandPosition (hz));
            const double apart = std::arg (cross) * 180.0 / kPi, same = std::abs (cross) / std::sqrt (pf * pg);
            std::printf ("     %5.0f Hz: F turned %+4.0f deg, G %+4.0f deg; out of the plugins G stands %+3.0f deg against F, alike %.2f\n", hz,
                         -rf.applied.correction[band] * 180.0 / kPi, -rg.applied.correction[band] * 180.0 / kPi, apart, same);
            furthest = std::max (furthest, std::abs (apart));
            least = std::min (least, same);
        }
        // (The test sound has an eighth of its power above 8 kHz, where nothing is corrected: the
        // plain likeness cannot reach 1.)
        // (Each leans on the main microphone first, which counts double, and on the other next: 18 degrees apart they still add to within a tenth of a decibel of all they can.)
        check (rf.results.jointValid && rg.results.jointValid && rg.applied.phaseTaps > 0 && inPhase > delayOnly + 0.3 && furthest < 18.0 && least > 0.98,
               "F and G: put in phase together, they come out within a few degrees of each other from 60 Hz to 6.3 kHz");
    }

    // The others are still lined up: the choice is made microphone by microphone.
    check (info (a).applied.inUse == Strategy::align && info (a).applied.linedUp && info (c).applied.linedUp, "the microphones a delay suits are lined up as before");
    return ok ? 0 : 1;
}
