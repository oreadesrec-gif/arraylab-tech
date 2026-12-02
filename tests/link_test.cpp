// Headless host: a main pair and several spots on a shared timeline, as a DAW would run them.
// Checks the whole chain: analysis on demand, frozen results, reliability, placement, pan,
// the audio correction, phase by frequency, latency mode, refinement on the sum, and reload.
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

static double match (const std::vector<float>& a, const std::vector<float>& b)
{
    double xy = 0, xx = 0, yy = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) { xy += (double) a[i] * b[i]; xx += (double) a[i] * a[i]; yy += (double) b[i] * b[i]; }
    return xy / std::sqrt (xx * yy + 1e-30);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = 48000.0, c = speedOfSound (20.0);
    const int block = 256, total = (int) (sr * 130.0), numSources = 3;

    // Three instruments, each with its own spot 0.5 m away, heard by an AB pair at the origin.
    const Vec2 sources[numSources] = { { -2.0, 5.0 }, { 1.5, 4.0 }, { 3.0, 6.5 } };
    ArraySettings arr;
    applyPreset (arr, ArrayType::ab);
    arr.height = 1.5;
    const auto geo = arrayGeometry (arr);

    std::mt19937 rng (11);
    std::normal_distribution<float> g (0.0f, 0.2f);
    std::vector<float> src[numSources + 1]; // the last one is heard by nobody but a stray mic
    int toL[numSources], toR[numSources];
    const int toSpot = (int) std::lround (0.5 / c * sr);
    for (int s = 0; s <= numSources; ++s)
    {
        src[s].resize ((size_t) total);
        float lp = 0.0f;
        for (auto& v : src[s]) { lp += 0.25f * (g (rng) - lp); v = lp; }
        if (s == numSources) break;
        toL[s] = (int) std::lround (distance (sources[s], geo.pos[0]) / c * sr);
        toR[s] = (int) std::lround (distance (sources[s], geo.pos[2]) / c * sr);
    }
    const auto at = [&] (int s, int i) { return i >= 0 ? src[s][(size_t) (i % total)] : 0.0f; };

    FakePlayHead head;
    ArrayLabProcessor mainPair, spot[numSources], pairSpot, stray; // pairSpot: a stereo pair on instrument 1
    auto& hub = mainPair.hub();
    const auto setUp = [&] (ArrayLabProcessor& p, int in, int out, const juce::String& name)
    {
        p.setPlayHead (&head);
        p.setPlayConfigDetails (in, out, sr, block);
        p.prepareToPlay (sr, block);
        auto m = hub.getMic (p.slot());
        m.name = name;
        hub.setMic (p.slot(), m);
    };
    const auto edit = [&] (ArrayLabProcessor& p, const std::function<void (MicState&)>& change)
    {
        auto m = hub.getMic (p.slot());
        change (m);
        hub.setMic (p.slot(), m);
    };
    const auto info = [&] (ArrayLabProcessor& p)
    {
        for (auto& m : hub.snapshot()) if (m.index == p.slot()) return m;
        return MicInfo {};
    };

    setUp (mainPair, 2, 2, "Main");
    edit (mainPair, [] (MicState& m) { m.role = Role::mainPair; });
    // Delays, polarity and phase are checked for what they are: the cuts that keep the balance of
    // the sum, which reshape every microphone they touch, are checked on their own further down.
    { auto sc = hub.getScene(); sc.arrays[0] = arr; sc.balance = 0.0; hub.setScene (sc); }
    for (int s = 0; s < numSources; ++s)
        setUp (spot[s], 1, 2, "Spot " + juce::String (s + 1));
    edit (spot[2], [] (MicState& m) { m.phaseOn = true; m.phaseHighHz = 20000.0; });
    setUp (pairSpot, 2, 2, "Pair");
    setUp (stray, 1, 2, "Stray");
    const int pairGap = 8; // samples between the pair's two capsules for this source

    // Spot 2 is wired out of phase; spot 3 goes through a phase-shifting stage.
    float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    std::vector<float> outL[numSources], outR[numSources], wantL[numSources], wantR[numSources], pairOutL, pairOutR;
    int cursor = 0, sleepEvery = 2; // blocks per millisecond of real time
    bool record = false;

    const auto run = [&] (double seconds)
    {
        for (int s = 0; s < numSources; ++s) { outL[s].clear(); outR[s].clear(); wantL[s].clear(); wantR[s].clear(); }
        pairOutL.clear(); pairOutR.clear();
        const int end = cursor + (int) (seconds * sr);
        for (; cursor + block <= end; cursor += block, head.pos += block)
        {
            for (int i = 0; i < block; ++i)
            {
                float l = 0, r = 0;
                for (int s = 0; s < numSources; ++s) { l += at (s, cursor + i - toL[s]); r += at (s, cursor + i - toR[s]); }
                buf.setSample (0, i, l);
                buf.setSample (1, i, r);
            }
            mainPair.processBlock (buf, midi);

            for (int s = 0; s < numSources; ++s)
            {
                for (int i = 0; i < block; ++i)
                {
                    float v = at (s, cursor + i - toSpot);
                    if (s == 1) v = -v;
                    if (s == 2)
                    {
                        const float a = -0.6f * v + x1 + 0.6f * y1;   x1 = v; y1 = a;
                        const float b = -0.6f * a + x2 + 0.6f * y2;   x2 = a; y2 = b;
                        v = b;
                    }
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, 0.0f);
                }
                spot[s].processBlock (buf, midi);
                if (record)
                    for (int i = 0; i < block; ++i)
                    {
                        outL[s].push_back (buf.getSample (0, i));           outR[s].push_back (buf.getSample (1, i));
                        wantL[s].push_back (at (s, cursor + i - toL[s]));   wantR[s].push_back (at (s, cursor + i - toR[s]));
                    }
            }

            for (int i = 0; i < block; ++i)
            {
                buf.setSample (0, i, at (0, cursor + i - toSpot));
                buf.setSample (1, i, at (0, cursor + i - toSpot - pairGap));
            }
            pairSpot.processBlock (buf, midi);
            if (record)
                for (int i = 0; i < block; ++i) { pairOutL.push_back (buf.getSample (0, i)); pairOutR.push_back (buf.getSample (1, i)); }

            for (int i = 0; i < block; ++i) { buf.setSample (0, i, at (numSources, cursor + i)); buf.setSample (1, i, 0.0f); }
            stray.processBlock (buf, midi);

            if ((cursor / block) % sleepEvery == 0) juce::Thread::sleep (1);
        }
    };
    // A new phase filter is prepared on a background thread; give it real time to arrive, as it has in a session.
    const auto listen = [&] (double seconds) { juce::Thread::sleep (300); run (1.0); record = true; run (seconds); record = false; };
    const auto tail = [] (const std::vector<float>& v, int skipEnd = 0) { return std::vector<float> (v.end() - 48000 - skipEnd, v.end() - skipEnd); };

    bool ok = true;
    const auto check = [&] (bool cond, const juce::String& what) { ok &= cond; std::printf ("%-64s %s\n", what.toRawUTF8(), cond ? "ok" : "FAIL"); };
    const auto proc0Latency = [&] { spot[0].updateLatency(); return spot[0].getLatencySamples(); };

    //==========================================================================
    run (3.0);
    bool untouched = true;
    for (auto& m : hub.snapshot()) untouched &= ! m.results.any();
    check (untouched, "playing without Analyze measures nothing");

    hub.startAnalysis();
    run (24.0);
    hub.stopAnalysis();
    const auto frozen = hub.snapshot();
    run (4.0);
    bool kept = true;
    {
        const auto now = hub.snapshot();
        for (int i = 0; i < now.size(); ++i)
            for (int r = 0; r < kNumRefs; ++r)
                kept &= now[i].results.vs[r].frames == frozen[i].results.vs[r].frames
                        && juce::exactlyEqual (now[i].results.vs[r].delaySamples, frozen[i].results.vs[r].delaySamples);
    }
    check (kept, "playing again after Stop does not re-analyse");

    for (int s = 0; s < numSources; ++s)
    {
        const auto m = info (spot[s]);
        const auto& vs = m.results.vs;
        std::printf ("  %s (%d frames): vs L %.3f (want %d)  vs R %.3f (want %d)  vs sum %.2f  snr %.0f/%.0f  on ref %d  placed (%.2f, %.2f)  delay %.3f ms  pan %+.2f\n",
                     m.state.name.toRawUTF8(), vs[0].frames, vs[0].delaySamples, toSpot - toL[s], vs[2].delaySamples, toSpot - toR[s], vs[3].delaySamples,
                     vs[0].snr, vs[2].snr, m.applied.ref, m.state.x, m.state.y, m.applied.delayLms, m.applied.pan);
        const double tol = s == 2 ? 4.0 : 0.05; // the phase-shifted spot has no single "true" delay
        check (vs[0].reliable && vs[2].reliable && std::abs (vs[0].delaySamples - (toSpot - toL[s])) < tol
                   && std::abs (vs[2].delaySamples - (toSpot - toR[s])) < tol, m.state.name + ": delays to L and R");
        check (vs[3].valid && vs[3].reliable, m.state.name + ": also measured against the sum of the main pair");
        if (s != 2) // a phase-shifted signal has no single polarity; its phase filter is checked below
            check ((vs[0].polarity < 0) == (s == 1), m.state.name + ": polarity");
        check (std::hypot (m.state.x - sources[s].x, m.state.y - sources[s].y) < (s == 2 ? 0.8 : 0.3), m.state.name + ": placed on the plan");
        // By default the delay is the candidate that makes the sum fullest: here, one of the two main mics.
        const auto& best = m.results.best;
        std::printf ("    sum with the main pair: as recorded %+.2f dB, lined up %+.2f dB, with a %.0f deg rotation %+.2f dB, at most %+.2f dB\n",
                     best.asRecordedDb, best.gainDb, best.rotationDeg, best.withRotationDb, best.limitDb);
        std::printf ("    weighed:");
        for (int i = 0; i < m.results.numOptions; ++i)
            std::printf (" %.1f%s %+.2f+%.2f%s%s", m.results.options[i].lag, m.results.options[i].polarity < 0 ? " inv" : "", m.results.options[i].gainDb, m.results.options[i].bonusDb,
                         m.results.options[i].pinned ? " on attacks" : "", m.results.options[i].coarse ? " exactly" : "");
        std::printf ("   | attacks L %.1f (%.1f, %.0f) R %.1f (%.1f, %.0f)\n", m.results.attacks[0].found[0].lag, m.results.attacks[0].found[0].score, m.results.attacks[0].found[0].height,
                     m.results.attacks[2].found[0].lag, m.results.attacks[2].found[0].score, m.results.attacks[2].found[0].height);
        // The delay lies where the sound reaches the main pair: at one of its microphones or between
        // the two (the stereo pair on the same instrument has its say too, and both must agree).
        if (s != 2)
            check (best.worthwhile() && best.gainDb > best.asRecordedDb + 0.5 && best.onAttacks
                       && best.lag > juce::jmin (vs[0].delaySamples, vs[2].delaySamples) - 0.6 && best.lag < juce::jmax (vs[0].delaySamples, vs[2].delaySamples) + 0.6
                       && std::abs (m.applied.delayLms + 1000.0 * best.lag / sr) < 1e-6, m.state.name + ": delayed to where it reaches the main pair, and it is worth it");
        else
            check (best.valid && best.withRotationDb >= best.gainDb - 0.01 && best.limitDb > best.gainDb + 0.3, m.state.name + ": a phase-shifted spot has more to gain from phase than from delay");
    }
    {
        const auto m = info (pairSpot);
        const auto l = effectiveResult (m.results, m.state, 0, true);
        check (m.isStereoPair() && std::abs (m.results.vs[0].delaySamples - (toSpot - toL[0])) < 0.05
                   && std::abs (m.results.vsRight[0].delaySamples - (toSpot + pairGap - toL[0])) < 0.05, "stereo spot: each capsule measured");
        check (std::abs (l.delaySamples - (toSpot + pairGap * 0.5 - toL[0])) < 0.05
                   && juce::exactlyEqual (m.applied.delayLms, m.applied.delayRms) && m.applied.delayLms > 1.0, "stereo spot: one common delay for the pair");
    }
    {
        const auto m = info (stray);
        std::printf ("  Stray: snr %.1f, note: %s\n", m.results.vs[0].snr, m.applied.note.toRawUTF8());
        check (m.results.vs[0].valid && ! m.results.vs[0].reliable && ! m.results.best.worthwhile() && m.applied.delayLms < 1e-9, "unrelated microphone: nothing to gain, left alone");
    }

    // Does the delay hold through the passage, and what does the mic's level in the mix change?
    {
        const auto before = info (spot[0]).results;
        std::printf ("  spot 1 re-measured on %d stretches of music: the delay moved by +/- %.3f samples\n", before.stabilityWindows, before.stabilitySpread);
        check (before.stabilityWindows >= 2 && before.stabilitySpread < 0.1, "the delay is re-measured through the passage and found steady");
        edit (spot[0], [] (MicState& m) { m.mixLevelDb = -12.0; });
        juce::Thread::sleep (600);
        const auto quiet = info (spot[0]).results.best;
        edit (spot[0], [] (MicState& m) { m.mixLevelDb = 0.0; });
        juce::Thread::sleep (600);
        const auto back = info (spot[0]).results.best;
        std::printf ("  spot 1 lined up gains %+.2f dB at equal level, %+.2f dB when mixed 12 dB down\n", before.best.gainDb, quiet.gainDb);
        check (quiet.gainDb < before.best.gainDb - 0.1 && quiet.gainDb > 0.0 && std::abs (back.gainDb - before.best.gainDb) < 0.01,
               "level in the mix: 12 dB down there is less to gain; back up, the figure returns");
    }

    // The rest checks each manual choice in turn, starting from "nearest main microphone".
    for (auto& p : spot) edit (p, [] (MicState& m) { m.alignTo = AlignTo::nearest; });
    edit (pairSpot, [] (MicState& m) { m.alignTo = AlignTo::nearest; });
    for (int s = 0; s < numSources; ++s)
        check (info (spot[s]).applied.ref == (toL[s] <= toR[s] ? 0 : 2), "Spot " + juce::String (s + 1) + ": by hand, lined up with the nearest main microphone");

    //==========================================================================
    // Listen to the result, with the sum check running as the Check view would.
    hub.setCheck (true, -1);
    listen (4.0);
    const auto all = hub.getCheck();
    const auto& nearest0 = toL[0] <= toR[0] ? wantL[0] : wantR[0];
    const auto& nearest1 = toL[1] <= toR[1] ? wantL[1] : wantR[1];
    check (match (tail (outL[0]), tail (nearest0)) > 0.999 && match (tail (outR[0]), tail (nearest0)) > 0.999, "spot 1: both sides line up with its nearest main mic");
    check (match (tail (outL[1]), tail (nearest1)) > 0.999, "spot 2: polarity corrected and aligned");
    {
        const auto a0 = info (spot[0]).applied, a1 = info (spot[1]).applied;
        check (a0.pan < -0.05 && a0.gainL > a0.gainR, "spot 1 (left of centre) is panned left");
        check (a1.pan > 0.05 && a1.gainR > a1.gainL, "spot 2 (right of centre) is panned right");
    }
    {
        // The pair's own image must survive: right still trails left by the same gap.
        const auto l = tail (pairOutL), r = tail (pairOutR);
        check (match (std::vector<float> (l.begin(), l.end() - pairGap), std::vector<float> (r.begin() + pairGap, r.end())) > 0.999,
               "stereo spot: its internal image is kept");
    }
    const auto& nearest2 = toL[2] <= toR[2] ? wantL[2] : wantR[2];
    const double withPhase = match (tail (outL[2]), tail (nearest2));

    hub.setCheck (true, spot[0].slot());
    run (3.0);
    const auto one = hub.getCheck();
    hub.setCheck (false, -1);
    std::printf ("  sum of all mics: %+.1f dB with corrections (lows %+.1f, mids %+.1f, highs %+.1f)\n", all.gainAll, all.gainLow, all.gainMid, all.gainHigh);
    std::printf ("  main + spot 1: %+.1f dB, correlation %.2f -> %.2f\n", one.gainAll, one.correlationBefore, one.correlationAfter);
    check (all.valid && all.gainLow > 1.0 && all.gainAll > 0.3, "check: aligned microphones add up fuller");
    check (one.valid && one.hasCorrelation && one.correlationAfter > one.correlationBefore + 0.3, "check: spot 1 correlates with the main array once aligned");

    // How the microphones add up, and who is behind a bump or a dip.
    {
        std::printf ("  all mics: bumps and dips %.2f dB as recorded, %.2f dB with the corrections\n", all.evenBefore, all.evenAfter);
        check (all.hasAdd && all.evenAfter < all.evenBefore, "check: lined up, the microphones add up more evenly than as recorded");
        // Spot 1 pushed a millisecond out of line: a comb between it and the main pair.
        const double lined = info (spot[0]).applied.delayLms;
        edit (spot[0], [&] (MicState& m) { m.manualDelay = true; m.manualDelayMs = lined + 1.0; });
        hub.setCheck (true, -1);
        run (8.0); // long enough for the comb to stand clear of what chance puts in a few seconds of noise
        const auto combed = hub.getCheck();
        hub.setCheck (false, -1);
        edit (spot[0], [] (MicState& m) { m.manualDelay = false; });
        bool named = false;
        for (int i = 0; i < combed.numIssues; ++i)
        {
            const auto& issue = combed.issues[i];
            std::printf ("    %+.1f dB at %.0f Hz, between slots %d and %d\n", issue.db, issue.hz, issue.slotA, issue.slotB);
            named |= issue.slotA == spot[0].slot() || issue.slotB == spot[0].slot(); // with the main pair, or with the pair on the same instrument
        }
        std::printf ("  spot 1 a millisecond out of line: bumps and dips %.2f dB (main pair is slot %d, spot 1 slot %d)\n", combed.evenAfter, mainPair.slot(), spot[0].slot());
        // (The other microphones' phase by frequency is worked out afresh for the sum as it now is, and takes a little of the comb back.)
        check (combed.evenAfter > all.evenAfter + 0.1 && named, "check: a mic a millisecond out of line shows, and the two behind it are named");
    }

    // Clarity: a microphone lightened where it repeats the main array, and only there, by what was measured.
    {
        const auto level = [&] { listen (2.0); double p = 0.0; for (float v : tail (outL[0])) p += (double) v * v; return 10.0 * std::log10 (p + 1.0e-20); };
        const double plain = level();
        { auto sc = hub.getScene(); sc.clarity = 1.0; hub.setScene (sc); }
        const auto clear = info (spot[0]);
        const double lighter = level();
        { auto sc = hub.getScene(); sc.clarity = 0.0; hub.setScene (sc); }
        const auto back = info (spot[0]);
        std::printf ("  clarity: spot 1 repeats the main pair by %.2f / %.2f / %.2f / %.2f / %.2f (125 Hz to 2 kHz); cut %.1f dB at 250 Hz; its level %+.1f dB\n",
                     clear.results.best.repeats[1], clear.results.best.repeats[2], clear.results.best.repeats[3], clear.results.best.repeats[4], clear.results.best.repeats[5],
                     clear.applied.clarityDb[2], lighter - plain);
        check (clear.results.best.repeats[2] > 0.1f && clear.applied.clarityDb[2] < -1.0f && clear.applied.clarityDb[2] > -12.01f && lighter < plain - 0.5
                   && std::abs (back.applied.clarityDb[2]) < 1.0e-6f && std::abs (info (mainPair).applied.clarityDb[2]) < 1.0e-6f,
               "clarity: the spot is lightened where it repeats the main pair; at 0 % nothing is done");
    }

    // Balance: lined up, the spots pile up on the main pair in the lows and mids more than at the
    // top (a spot panned between two main microphones cannot be in time with both up there).
    // That excess is taken back off the spots, by as much as is asked, and never off the main pair.
    {
        { auto sc = hub.getScene(); sc.balance = 1.0; hub.setScene (sc); }
        const auto found = hub.getBalance();
        const auto kept = info (spot[0]);
        double most = 0.0, left = 0.0;
        float cut = 0.0f, mainCut = 0.0f;
        int where = 0;
        for (int c = 0; c < Clarity::numBands; ++c)
        {
            if (found.before[c] > most) { most = found.before[c]; where = c; }
            left = std::max (left, found.after[c]);
            mainCut = std::min (mainCut, info (mainPair).applied.clarityDb[c]);
        }
        cut = kept.applied.clarityDb[where];
        { auto sc = hub.getScene(); sc.balance = 0.5; hub.setScene (sc); }
        const float halfCut = info (spot[0]).applied.clarityDb[where];
        const double halfLeft = hub.getBalance().after[where];
        { auto sc = hub.getScene(); sc.balance = 0.0; hub.setScene (sc); }
        float none = 0.0f;
        for (float v : info (spot[0]).applied.clarityDb) none = std::min (none, v);
        std::printf ("  balance: lined up, the sum gains %.1f dB around %.0f Hz; at 100 %%, %.1f dB off spot 1 there and %.2f dB left; at 50 %%, %.1f dB off and %.1f dB left\n",
                     most, Clarity::centre[where], cut, left, halfCut, halfLeft);
        check (found.valid && most > 0.5 && left < std::max (0.3, 0.5 * most) && cut < -1.0f && std::abs (mainCut) < 1.0e-6f
                   && std::abs (halfCut - 0.5f * cut) < 0.05f && halfLeft > 0.2 && halfLeft < most && std::abs (none) < 1.0e-6f,
               "balance: what piles up is taken back off the spots, as far as asked; at 0 % nothing is");
    }

    // Pan by hand, and its bypass.
    edit (spot[0], [] (MicState& m) { m.panFollowsPlan = false; m.pan = 1.0; });
    check (info (spot[0]).applied.gainL < 0.01f && info (spot[0]).applied.gainR > 0.99f, "pan by hand: hard right sends nothing left");
    edit (spot[0], [] (MicState& m) { m.panOn = false; });
    check (std::abs (info (spot[0]).applied.gainL - info (spot[0]).applied.gainR) < 1e-6f, "pan bypass: back to centre");
    edit (spot[0], [] (MicState& m) { m.panOn = true; m.panFollowsPlan = true; m.timeDifference = true; });
    listen (3.0);
    check (match (tail (outL[0]), tail (wantL[0])) > 0.999 && match (tail (outR[0]), tail (wantR[0])) > 0.999, "time difference on: left on main L, right on main R");
    edit (spot[0], [] (MicState& m) { m.timeDifference = false; });

    // Phase by frequency, its range and its bypass.
    edit (spot[2], [] (MicState& m) { m.phaseOn = false; });
    listen (3.0);
    const double withoutPhase = match (tail (outL[2]), tail (nearest2));
    edit (spot[2], [] (MicState& m) { m.phaseOn = true; m.phaseHighHz = 500.0; });
    listen (3.0);
    const double lowsOnly = match (tail (outL[2]), tail (nearest2));
    edit (spot[2], [] (MicState& m) { m.phaseHighHz = 20000.0; });
    std::printf ("  spot 3 match with its main mic: delay only %.3f, phase up to 500 Hz %.3f, full phase %.3f (%d taps)\n",
                 withoutPhase, lowsOnly, withPhase, info (spot[2]).applied.phaseTaps);
    // The phase is worked out for the sum on both buses: a spot panned between the two main
    // microphones is turned towards both, not towards the nearest alone, and read a third of an
    // octave at a time. Against the nearest one the match is close, no longer all but exact.
    check (withPhase > 0.75 && withPhase > withoutPhase + 0.5, "phase by frequency brings the phase-shifted spot in line");
    check (lowsOnly > withoutPhase + 0.02 && lowsOnly < withPhase - 0.05, "phase range: limited to the lows, it corrects only part");

    // The phase turn, to the degree: an all-pass stage in the signal path. What comes out must be
    // the reference passed through that very stage: so many degrees at the pivot, the level untouched.
    {
        double seen[3];
        const double angles[3] = { 37.0, -90.0, 180.0 }, pivots[3] = { 250.0, 1000.0, 250.0 };
        for (int i = 0; i < 3; ++i)
        {
            edit (spot[0], [&] (MicState& m) { m.phaseRotationDeg = angles[i]; m.phasePivotHz = pivots[i]; });
            listen (2.0);
            const auto stage = makePhaseTurn (angles[i], pivots[i], sr);
            PhaseTurnState state;
            std::vector<float> turned;
            for (float v : nearest0) turned.push_back (state.process (stage, v));
            seen[i] = match (tail (outL[0]), tail (turned));
        }
        const auto atPivot = phaseTurnAt (makePhaseTurn (37.0, 250.0, sr), 250.0, sr) * 180.0 / kPi;
        const int tapsWithTurn = info (spot[0]).applied.phaseTaps;
        edit (spot[0], [] (MicState& m) { m.phaseRotationDeg = 0.0; m.phasePivotHz = 250.0; });
        std::printf ("  phase turn: 37 deg at 250 Hz -> match with the reference through that stage %.4f; -90 at 1 kHz -> %.4f; 180 -> %.4f. The stage gives %.2f deg at its pivot.\n",
                     seen[0], seen[1], seen[2], atPivot);
        check (seen[0] > 0.999 && seen[1] > 0.999 && seen[2] > 0.999 && std::abs (atPivot - 37.0) < 0.01, "the phase turn is an all-pass stage, exact to the degree at its pivot");
        check (tapsWithTurn == 0 && proc0Latency() == 0, "it needs no filter by frequency and adds no latency");
        const auto b3 = info (spot[2]).results.best;
        std::printf ("  spot 3 (phase-shifted): the analysis proposes %+.0f deg at %.0f Hz: sum %+.2f dB -> %+.2f dB\n", b3.turnDeg, b3.turnPivotHz, b3.gainDb, b3.withTurnDb);
        check (info (spot[2]).applied.hasSuggestedRotation && b3.withTurnDb >= b3.gainDb - 1.0e-9, "the analysis says what a phase turn would add, and offers none it cannot justify");
    }

    // One bypass per function: the delay can stay while the phase turn goes, and the reverse.
    {
        const double lined = info (spot[0]).applied.delayLms;
        edit (spot[0], [] (MicState& m) { m.phaseRotationDeg = 40.0; });
        const bool turnIn = info (spot[0]).applied.turnActive;
        edit (spot[0], [] (MicState& m) { m.rotationOn = false; });
        const auto phaseOut = info (spot[0]);
        edit (spot[0], [] (MicState& m) { m.rotationOn = true; m.delayOn = false; });
        const auto delayOut = info (spot[0]);
        edit (spot[0], [] (MicState& m) { m.delayOn = true; m.phaseRotationDeg = 0.0; });
        check (turnIn && ! phaseOut.applied.turnActive && std::abs (phaseOut.applied.delayLms - lined) < 1e-9
                   && std::abs (phaseOut.state.phaseRotationDeg - 40.0) < 1e-9, "bypass per function: phase turn out, the delay stays and the 40 degrees are remembered");
        check (delayOut.applied.delayLms < 1e-9, "bypass per function: delay out, nothing is delayed");
        edit (spot[1], [] (MicState& m) { m.polarityOn = false; m.flip = true; });
        const int polarityOut = info (spot[1]).applied.polarity;
        edit (spot[1], [] (MicState& m) { m.polarityOn = true; m.flip = false; });
        check (polarityOut == 1 && info (spot[1]).applied.polarity == -1, "bypass per function: polarity out, as recorded even with a flip by hand; back in, corrected again");
    }

    // A stereo pair is untouched until asked; then it pans like two pan pots.
    {
        const auto still = info (pairSpot).applied;
        edit (pairSpot, [] (MicState& m) { m.pairPanOn = true; m.panFollowsPlan = false; m.pan = 0.0; m.pairWidth = 1.0; });
        const auto centred = info (pairSpot).applied;
        edit (pairSpot, [] (MicState& m) { m.pan = -1.0; });
        const auto left = info (pairSpot).applied;
        edit (pairSpot, [] (MicState& m) { m.pan = 0.0; m.pairWidth = 0.0; });
        const auto narrow = info (pairSpot).applied;
        edit (pairSpot, [] (MicState& m) { m.pairPanOn = false; m.pairWidth = 1.0; m.panFollowsPlan = true; });
        check (juce::exactlyEqual (still.gainL, 1.0f) && juce::exactlyEqual (still.gainR, 1.0f) && juce::exactlyEqual (still.crossLR, 0.0f) && juce::exactlyEqual (still.crossRL, 0.0f),
               "stereo pair pan: off, the pair is as recorded");
        check (std::abs (centred.gainL - 1.0f) < 1e-6f && std::abs (centred.crossLR) < 1e-6f && std::abs (centred.crossRL) < 1e-6f, "stereo pair pan: centre at full width changes nothing");
        check (left.gainL > 0.999f && std::abs (left.crossRL - 0.7071f) < 1e-3f && std::abs (left.gainR - 0.7071f) < 1e-3f, "stereo pair pan: moved left, the right capsule comes to the centre");
        check (std::abs (narrow.gainL - 0.7071f) < 1e-3f && std::abs (narrow.crossLR - 0.7071f) < 1e-3f, "stereo pair pan: width at zero folds the pair to the centre");
    }

    // A delay between two samples.
    edit (spot[0], [&] (MicState& m) { m.offsetMs = 0.5 / sr * 1000.0; });
    listen (3.0);
    {
        // The same signal half a sample later, built with a long sinc.
        const auto& full = nearest0;
        const int first = (int) full.size() - 48000;
        std::vector<float> half (48000);
        for (int i = 0; i < 48000; ++i)
        {
            double acc = 0.0;
            for (int k = -40; k <= 40; ++k)
            {
                const int index = first + i + k;
                if (index < 0 || index >= (int) full.size()) continue;
                const double t = -0.5 - k; // value at position (first + i - 0.5)
                acc += full[(size_t) index] * std::sin (kPi * t) / (kPi * t) * (0.5 + 0.5 * std::cos (kPi * t / 41.0));
            }
            half[(size_t) i] = (float) acc;
        }
        const double between = match (tail (outL[0]), half), whole = match (tail (outL[0]), tail (nearest0));
        std::printf ("  half-sample offset: match with the half-sample-late signal %.4f, with the on-sample one %.4f\n", between, whole);
        check (between > 0.999 && between > whole + 0.003, "delays between two samples are applied as such");
    }
    edit (spot[0], [] (MicState& m) { m.offsetMs = 0.0; });

    // Picking another peak by hand, and going back.
    {
        const double automatic = info (spot[0]).applied.delayLms;
        edit (spot[0], [&] (MicState& m) { m.peakLocked[0] = true; m.peakLag[0] = toSpot - toL[0] - 100.0; }); // further than main R: still used, because picked
        const double picked = info (spot[0]).applied.delayLms;
        edit (spot[0], [] (MicState& m) { m.peakLocked[0] = false; });
        check (std::abs (picked - automatic - 100.0 / sr * 1000.0) < 1e-3 && std::abs (info (spot[0]).applied.delayLms - automatic) < 1e-9,
               "a delay picked by hand is used, and can be undone");
    }

    // Reference choice.
    edit (spot[1], [] (MicState& m) { m.alignTo = AlignTo::left; });
    check (info (spot[1]).applied.ref == 0 && std::abs (info (spot[1]).applied.delayLms - (toL[1] - toSpot) / sr * 1000.0) < 0.002, "reference by hand: lined up with main L");
    edit (spot[1], [] (MicState& m) { m.alignTo = AlignTo::nearest; });

    // Bypass switches.
    edit (spot[0], [] (MicState& m) { m.delayOn = false; });
    check (info (spot[0]).applied.delayLms < 1e-9 && info (spot[0]).applied.delayRms < 1e-9, "delay bypass removes the delay");
    edit (spot[0], [] (MicState& m) { m.delayOn = true; });
    edit (spot[1], [] (MicState& m) { m.polarityOn = false; });
    check (info (spot[1]).applied.polarity > 0, "polarity bypass leaves polarity alone");
    edit (spot[1], [] (MicState& m) { m.polarityOn = true; });

    //==========================================================================
    // Full-resolution mode: every instance takes on the same latency, alignment is unchanged.
    { auto sc = hub.getScene(); sc.precision = 1; hub.setScene (sc); }
    for (auto* p : { &mainPair, &spot[0], &spot[1], &spot[2], &pairSpot, &stray }) p->updateLatency();
    const int latency = Hub::latencyFor (1, sr);
    listen (4.0);
    {
        const auto late = [&] (const std::vector<float>& v) { return tail (v, latency); };
        check (mainPair.getLatencySamples() == latency && spot[0].getLatencySamples() == latency, "full resolution: every instance reports the same latency");
        check (match (tail (outL[0]), late (nearest0)) > 0.999, "full resolution: spot 1 is still aligned, one latency later");
        const double full = match (tail (outL[2]), late (nearest2));
        std::printf ("  full resolution: spot 3 match %.3f with %d taps (live mode: %.3f)\n", full, info (spot[2]).applied.phaseTaps, withPhase);
        check (info (spot[2]).applied.phaseTaps == 2 * latency && full > withPhase - 0.03, "full resolution: longer phase filter, about as precise");
    }
    hub.setBypassed (true);
    listen (2.0);
    check (match (tail (outL[0]), tail (std::vector<float> (wantL[0].begin(), wantL[0].end()), 0)) < 0.9, "bypass all: the spot is no longer aligned");
    hub.setBypassed (false);
    { auto sc = hub.getScene(); sc.precision = 0; hub.setScene (sc); }

    //==========================================================================
    // Refine the phase on the whole sum: must finish, and must not make the sum thinner.
    hub.setCheck (true, -1);
    sleepEvery = 1; // nearer real time: the check looks at one frame per tenth of a second
    run (4.0);
    const double lowsBefore = hub.getCheck().gainAll;
    hub.startRefine (2);
    for (int i = 0; i < 12 && hub.isRefining(); ++i) run (2.0);
    const bool finished = ! hub.isRefining();
    listen (4.0);
    const double lowsAfter = hub.getCheck().gainAll, refinedLive = match (tail (outL[2]), tail (nearest2));
    sleepEvery = 2;
    hub.setCheck (false, -1);
    float trimmed = 0.0f;
    for (float t : info (spot[2]).results.phaseTrim) trimmed = juce::jmax (trimmed, std::abs (t));
    std::printf ("  refine on the sum: gain of the sum %+.2f dB -> %+.2f dB, largest trim %.2f rad\n", lowsBefore, lowsAfter, trimmed);
    check (finished && lowsAfter > lowsBefore - 0.05 && refinedLive > withPhase - 0.05, "refine on the sum completes and does not thin the sum");

    //==========================================================================
    // Two mono tracks linked as one pair: same delay, same polarity, same phase correction.
    {
        edit (spot[0], [] (MicState& m) { m.phaseOn = true; m.phaseHighHz = 20000.0; });
        hub.linkMics (spot[0].slot(), spot[2].slot());
        const auto a = info (spot[0]), b = info (spot[2]);
        bool sameCurve = true;
        for (int i = 0; i < kFineBands; ++i) sameCurve &= juce::exactlyEqual (a.applied.correction[i], b.applied.correction[i]);
        std::printf ("  linked pair: delays %.3f / %.3f ms, polarity %+d / %+d, %d / %d taps\n",
                     a.applied.delayLms, b.applied.delayLms, a.applied.polarity, b.applied.polarity, a.applied.phaseTaps, b.applied.phaseTaps);
        check (a.partnerIndex == spot[2].slot() && b.partnerIndex == spot[0].slot()
                   && juce::exactlyEqual (a.applied.delayLms, b.applied.delayLms) && a.applied.polarity == b.applied.polarity
                   && a.applied.phaseTaps == b.applied.phaseTaps && a.applied.phaseTaps > 0 && sameCurve,
               "linked pair: one delay, one polarity, one phase correction for both microphones");
        edit (spot[0], [] (MicState& m) { m.phaseRotationDeg = 12.0; });
        check (std::abs (info (spot[2]).state.phaseRotationDeg - 12.0) < 1e-9, "linked pair: a setting changed on one is changed on the other");
        hub.linkMics (spot[0].slot(), -1);
        edit (spot[0], [] (MicState& m) { m.phaseOn = false; m.phaseRotationDeg = 0.0; });
        edit (spot[2], [] (MicState& m) { m.phaseRotationDeg = 0.0; });
        check (info (spot[0]).partnerIndex < 0 && info (spot[2]).partnerIndex < 0
                   && std::abs (info (spot[0]).applied.delayLms - info (spot[2]).applied.delayLms) > 1.0, "linked pair: unlinking gives each its own delay back");
    }

    // The strip: on/off, polarity by hand, "the main array leads by", solo in context.
    {
        const auto base = info (spot[0]).applied;
        edit (spot[0], [] (MicState& m) { m.flip = true; });
        check (info (spot[0]).applied.polarity == -base.polarity, "strip: polarity can be turned over by hand");
        edit (spot[0], [] (MicState& m) { m.flip = false; m.enabled = false; });
        check (info (spot[0]).applied.delayLms < 1e-9 && info (spot[0]).applied.polarity == 1, "strip: switched off, the mic is as recorded");
        edit (spot[0], [] (MicState& m) { m.enabled = true; });

        { auto sc = hub.getScene(); sc.leadMs = 5.0; hub.setScene (sc); }
        check (std::abs (info (spot[0]).applied.delayLms - base.delayLms - 5.0) < 1e-6 && info (stray).applied.delayLms < 1e-9,
               "main leads by 5 ms: every lined-up mic arrives 5 ms later, an untouched one stays put");
        { auto sc = hub.getScene(); sc.leadMs = 0.0; hub.setScene (sc); }

        hub.setSolo (spot[0].slot());
        listen (2.0);
        double others = 0.0, mine = 0.0;
        for (float v : tail (outL[1])) others += (double) v * v;
        for (float v : tail (outL[0])) mine += (double) v * v;
        hub.setSolo (-1);
        check (others < 1e-9 && mine > 1e-3, "solo in context: the other spots fall silent, the soloed one plays");
    }

    // A microphone arriving after the main array is lined up by delaying every other track.
    {
        const double natural = info (spot[1]).applied.delayLms;
        edit (spot[1], [&] (MicState& m) { m.offsetMs = -(natural + 1.0); }); // as if it sat 1 ms behind the main pair
        const auto late = info (spot[1]);
        const int shift = (int) std::ceil (1.0 * sr / 1000.0 - 1.0e-6);
        std::printf ("  late mic: wants %.3f ms, all tracks delayed by %.3f ms: main at %.0f samples, the late mic at %.2f, spot 1 at %.2f\n",
                     late.applied.delayLms, hub.sessionShiftMs(), (double) hub.live (mainPair.slot()).delayL.load(),
                     (double) hub.live (spot[1].slot()).delayL.load(), (double) hub.live (spot[0].slot()).delayL.load());
        check (std::abs (hub.sessionShiftMs() - 1.0) < 1e-6 && std::abs (late.applied.delayLms + 1.0) < 1e-6
                   && std::abs (hub.live (mainPair.slot()).delayL.load() - shift) < 1e-6 && std::abs (hub.live (spot[1].slot()).delayL.load()) < 0.01
                   && std::abs (hub.live (spot[0].slot()).delayL.load() - (shift + info (spot[0]).applied.delayLms * sr / 1000.0)) < 0.01,
               "a mic arriving after the main array: every other track moves later by what it needs");
        listen (2.0);
        // With every other track 1 ms later and this one not delayed at all, it plays exactly as recorded:
        // the source as its nearest main mic hears it, earlier by the alignment delay it no longer gets.
        check (match (tail (outL[1], (int) std::lround (natural * sr / 1000.0)), tail (nearest1)) > 0.99, "the late mic itself is left undelayed");
        edit (spot[1], [] (MicState& m) { m.offsetMs = 0.0; });
        check (hub.sessionShiftMs() < 1e-9 && hub.live (mainPair.slot()).delayL.load() < 1e-6, "back to normal, the common delay is gone");
    }

    // Snapshots: A and B each keep their own settings.
    {
        edit (spot[0], [] (MicState& m) { m.offsetMs = 2.0; });
        const double inA = info (spot[0]).applied.delayLms;
        hub.recallSnapshot (1); // B starts as a copy of A
        edit (spot[0], [] (MicState& m) { m.offsetMs = 0.0; m.phaseRotationDeg = 20.0; });
        hub.recallSnapshot (0);
        const auto a = info (spot[0]);
        hub.recallSnapshot (1);
        const auto b = info (spot[0]);
        hub.recallSnapshot (0);
        edit (spot[0], [] (MicState& m) { m.offsetMs = 0.0; });
        check (std::abs (a.state.offsetMs - 2.0) < 1e-9 && std::abs (a.state.phaseRotationDeg) < 1e-9 && std::abs (a.applied.delayLms - inA) < 1e-9
                   && std::abs (b.state.offsetMs) < 1e-9 && std::abs (b.state.phaseRotationDeg - 20.0) < 1e-9 && hub.activeShot() == 0,
               "snapshots: A and B each come back with their own settings");
    }

    // A locked measurement survives a reset and a new analysis.
    {
        edit (spot[1], [] (MicState& m) { m.measureLocked = true; });
        const auto before = info (spot[1]).results.vs[0];
        hub.startAnalysis();
        run (5.0);
        hub.stopAnalysis();
        const auto afterAnalysis = info (spot[1]).results.vs[0];
        const int otherFrames = info (spot[0]).results.vs[0].frames;
        check (afterAnalysis.frames == before.frames && juce::exactlyEqual (afterAnalysis.delaySamples, before.delaySamples) && otherFrames > before.frames,
               "lock: a new analysis updates the others and leaves the locked mic alone");
        hub.resetAnalysis();
        check (info (spot[1]).results.vs[0].reliable && ! info (spot[0]).results.any(), "lock: Reset analysis keeps the locked measurement");
        hub.startAnalysis();
        run (12.0);
        hub.stopAnalysis();
        edit (spot[1], [] (MicState& m) { m.measureLocked = false; });
    }

    // Save and restore keeps the analysis.
    edit (spot[0], [] (MicState& m) { m.alignTo = AlignTo::right; m.phaseAmount = 0.5; });
    juce::MemoryBlock saved;
    spot[0].getStateInformation (saved);
    const auto beforeReset = info (spot[0]);
    hub.resetAnalysis();
    bool cleared = true;
    for (auto& mi : hub.snapshot()) cleared &= ! mi.results.any();
    check (cleared, "Reset analysis clears every result");
    spot[0].setStateInformation (saved.getData(), (int) saved.getSize());
    {
        const auto m = info (spot[0]);
        check (m.results.vs[0].reliable && std::abs (m.results.vs[0].delaySamples - beforeReset.results.vs[0].delaySamples) < 0.01
                   && m.results.curve[0].valid && m.results.vs[0].numPeaks == beforeReset.results.vs[0].numPeaks
                   && m.state.alignTo == AlignTo::right && std::abs (m.state.phaseAmount - 0.5) < 1e-9,
               "session reload restores the analysis, its candidates and the settings");
    }
    return ok ? 0 : 1;
}
