// Headless host with a mixer: a main pair, a stereo spot, a mono spot on a stereo track, a pair on
// two linked mono tracks, faders, and an instance on the mix bus. The levels are read back from the
// mix, left and right each get their own delay, a microphone can be spared, and the blind test deals
// its cards fairly, at equal loudness, and puts everything back.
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
    const int block = 512, total = (int) (sr * 14.0);

    // Two instruments. The first reaches main L before main R, the second the other way round;
    // both share their lows widely, as in a room.
    std::mt19937 rng (12);
    std::normal_distribution<float> g (0.0f, 0.2f);
    const auto noise = [&] (float k) { std::vector<float> v ((size_t) total); float lp = 0.0f; for (auto& x : v) { lp += k * (g (rng) - lp); x = lp; } return v; };
    std::vector<float> piano = noise (0.25f), voice = noise (0.3f), airL = noise (0.2f), airR = noise (0.2f);
    for (int i = 0; i < total; ++i) piano[(size_t) i] *= 0.3f + 1.4f * std::exp (-(float) (i % 9000) / 2200.0f); // notes, with attacks
    const auto at = [&] (const std::vector<float>& v, int i) { return i >= 0 ? v[(size_t) (i % total)] : 0.0f; };

    FakePlayHead head;
    ArrayLabProcessor mainPair, stereo, mono, pairL, pairR, bus;
    auto& hub = mainPair.hub();
    const auto setUp = [&] (ArrayLabProcessor& p, int in, int out, const char* name, Role role)
    {
        p.setPlayHead (&head);
        p.setPlayConfigDetails (in, out, sr, block);
        auto m = hub.getMic (p.slot());
        m.name = name; m.role = role; m.panFollowsPlan = false; m.pan = 0.0;
        hub.setMic (p.slot(), m);
        p.prepareToPlay (sr, block);
    };
    setUp (mainPair, 2, 2, "Main", Role::mainPair);
    setUp (stereo, 2, 2, "Stereo spot", Role::spot);
    setUp (mono, 1, 2, "Mono spot", Role::spot);
    setUp (pairL, 1, 1, "Pair left", Role::spot);
    setUp (pairR, 1, 1, "Pair right", Role::spot);
    setUp (bus, 2, 2, "Mix bus", Role::mixBus);
    hub.linkMics (pairL.slot(), pairR.slot());
    const auto info = [&] (ArrayLabProcessor& p) { for (auto& m : hub.snapshot()) if (m.index == p.slot()) return m; return MicInfo {}; };
    const auto edit = [&] (ArrayLabProcessor& p, const std::function<void (MicState&)>& change) { auto m = hub.getMic (p.slot()); change (m); hub.setMic (p.slot(), m); };

    // Arrivals, in samples: piano at main L 300, at main R 324; at the spot's capsules 60 and 66.
    // Voice at main L 420, at main R 396; at the mono mic 40, at the two linked tracks 100 and 106.
    double faders[5] = { -2.0, -9.0, -5.0, -12.0, -12.0 }; // main, stereo, mono, pair
    juce::AudioBuffer<float> buf (2, block), mix (2, block);
    juce::MidiBuffer midi;
    std::vector<float> out[6][2];
    bool recording = false, busUntouched = true;
    const auto play = [&] (double seconds)
    {
        for (int n = 0; n + block <= (int) (seconds * sr); n += block, head.pos += block)
        {
            mix.clear();
            const auto track = [&] (int index, ArrayLabProcessor& p, int ins, int outs, const std::function<float (int, int)>& signal, double panL, double panR)
            {
                buf.clear();
                for (int ch = 0; ch < ins; ++ch) for (int i = 0; i < block; ++i) buf.setSample (ch, i, signal (ch, (int) head.pos + i));
                juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), outs, block);
                p.processBlock (view, midi);
                const float gain = juce::Decibels::decibelsToGain ((float) faders[index]);
                for (int ch = 0; ch < 2; ++ch)
                {
                    mix.addFrom (ch, 0, buf, outs == 1 ? 0 : ch, 0, block, gain * (float) (outs == 1 ? (ch == 0 ? panL : panR) : 1.0));
                    if (recording) for (int i = 0; i < block; ++i) out[index][ch].push_back (buf.getSample (outs == 1 ? 0 : ch, i));
                }
            };
            track (0, mainPair, 2, 2, [&] (int ch, int n2) { return ch == 0 ? at (piano, n2 - 300) + at (voice, n2 - 420) + 0.4f * at (airL, n2) : at (piano, n2 - 324) + at (voice, n2 - 396) + 0.4f * at (airR, n2); }, 1, 1);
            track (1, stereo, 2, 2, [&] (int ch, int n2) { return at (piano, n2 - (ch == 0 ? 60 : 66)); }, 1, 1);
            track (2, mono, 1, 2, [&] (int, int n2) { return at (voice, n2 - 40); }, 1, 1);
            track (3, pairL, 1, 1, [&] (int, int n2) { return at (voice, n2 - 100); }, 1.0, 0.0);
            track (4, pairR, 1, 1, [&] (int, int n2) { return at (voice, n2 - 106); }, 0.0, 1.0);
            if (recording) for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < block; ++i) out[5][ch].push_back (mix.getSample (ch, i));
            juce::AudioBuffer<float> before (mix);
            bus.processBlock (mix, midi);
            for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < block; ++i) busUntouched &= juce::exactlyEqual (before.getSample (ch, i), mix.getSample (ch, i));
            juce::Thread::sleep (2);
        }
    };
    const auto record = [&] (double seconds) { for (auto& o : out) for (auto& c : o) c.clear(); play (0.4); recording = true; play (seconds); recording = false; };

    bool ok = true;
    const auto check = [&] (bool cond, const juce::String& what) { ok &= cond; std::printf ("%-104s %s\n", what.toRawUTF8(), cond ? "ok" : "FAIL"); };

    hub.startAnalysis();
    play (26.0);
    hub.stopAnalysis();
    juce::Thread::sleep (400);

    // 1. The levels, against the main array.
    {
        const auto state = hub.getMix();
        const auto s = info (stereo), m = info (mono), l = info (pairL), r = info (pairR);
        std::printf ("  mix bus: %.0f %% accounted for, %.2f ms late. Stereo %.2f dB (want -7), mono %.2f (want -3), pair %.2f and %.2f (want -10; pans %.2f and %.2f)\n",
                     100.0 * state.explained, state.offsetMs, s.levelDb, m.levelDb, l.levelDb, r.levelDb, l.panInMix, r.panInMix);
        check (state.present && state.heard && state.explained > 0.95 && s.levelFromBus && m.levelFromBus && l.levelFromBus
                   && std::abs (s.levelDb + 7.0) < 0.3 && std::abs (m.levelDb + 3.0) < 0.3 && std::abs (l.levelDb + 10.0) < 0.3 && std::abs (r.levelDb + 10.0) < 0.3
                   && l.panInMix < -0.95 && r.panInMix > 0.95, "the faders and pans are read from the mix, and reckoned with after Stop");
        check (busUntouched && bus.getLatencySamples() == 0, "what goes through the instance on the mix bus is not changed");
        faders[1] = -3.0;
        play (40.0);
        const auto moved = hub.getMix();
        std::printf ("  a fader raised by 6 dB: the bus now says %.2f dB, %.1f dB from what is reckoned with\n", info (stereo).levelNowDb, moved.movedDb);
        check (std::abs (info (stereo).levelNowDb + 1.0) < 0.6 && std::abs (info (stereo).levelDb + 7.0) < 0.3 && moved.movedDb > 5.0, "a fader that moves is seen, and changes nothing until asked");
        hub.useMixLevels();
        check (std::abs (info (stereo).levelDb + 1.0) < 0.6, "...and is reckoned with once asked");
        juce::Thread::sleep (500);
    }

    // 2. Left and right each with its own delay.
    const auto ms = [&] (double samples) { return 1000.0 * samples / sr; };
    {
        for (auto* p : { &stereo, &mono, &pairL }) edit (*p, [] (MicState& m) { m.timeDifference = true; });
        const auto s = info (stereo), m = info (mono), l = info (pairL), r = info (pairR);
        std::printf ("  stereo: left %.3f right %.3f ms (want %.3f and %.3f); mono: %.3f and %.3f (want %.3f and %.3f); linked: %.3f and %.3f (want %.3f and %.3f)\n",
                     s.applied.delayLms, s.applied.delayRms, ms (240), ms (258), m.applied.delayLms, m.applied.delayRms, ms (380), ms (356), l.applied.delayLms, r.applied.delayLms, ms (320), ms (290));
        const auto near = [&] (double is, double want) { return std::abs (is - want) < ms (1.0); };
        check (near (s.applied.delayLms, ms (240)) && near (s.applied.delayRms, ms (258)), "stereo spot: the left capsule arrives with main L, the right one with main R");
        check (near (m.applied.delayLms, ms (380)) && near (m.applied.delayRms, ms (356)), "mono spot on a stereo track: one delay to the left, another to the right");
        check (near (l.applied.delayLms, ms (320)) && near (r.applied.delayLms, ms (290)), "a pair on two linked mono tracks: each track on its own side");
        record (2.0);
        const auto match = [] (const std::vector<float>& a, const std::vector<float>& b, int shift)
        {
            double xy = 0.0, xx = 0.0, yy = 0.0;
            for (size_t i = 400; i + 400 < a.size(); ++i) { const double x = a[i], y = b[(size_t) ((int) i + shift)]; xy += x * y; xx += x * x; yy += y * y; }
            return xy / std::sqrt (xx * yy + 1.0e-30);
        };
        int best[2] {};
        for (int side = 0; side < 2; ++side)
        {
            double most = -1.0;
            for (int shift = -60; shift <= 60; ++shift)
                if (const double v = match (out[1][side], out[0][side], shift); v > most) { most = v; best[side] = shift; }
        }
        check (std::abs (best[0]) <= 1 && std::abs (best[1]) <= 1, "...and it is heard: out of the plugins each side stands with its own main microphone (" + juce::String (best[0]) + ", " + juce::String (best[1]) + " samples)");
        edit (stereo, [] (MicState& st) { st.manualDelay = true; st.manualDelayMs = 4.0; st.manualDelayRMs = 6.5; });
        const auto hand = info (stereo).applied;
        check (std::abs (hand.delayLms - 4.0) < 1.0e-9 && std::abs (hand.delayRms - 6.5) < 1.0e-9, "by hand, each side holds exactly what was asked");
        for (auto* p : { &stereo, &mono, &pairL }) edit (*p, [] (MicState& st) { st.manualDelay = false; st.timeDifference = false; });
        const auto back = info (stereo).applied;
        check (std::abs (back.delayLms - back.delayRms) < 1.0e-9, "switched back, one delay serves both sides");
    }

    // 3. A microphone spared.
    {
        const auto cuts = [&] (ArrayLabProcessor& p) { float sum = 0.0f; for (float v : info (p).applied.clarityDb) sum += v; return sum; };
        const float stereoBefore = cuts (stereo), monoBefore = cuts (mono);
        edit (stereo, [] (MicState& m) { m.balanceShare = 0.0; });
        const float spared = cuts (stereo), monoAfter = cuts (mono);
        std::printf ("  taken off, all registers together: stereo %.1f dB, mono %.1f; with the stereo spot spared %.1f and %.1f\n", stereoBefore, monoBefore, spared, monoAfter);
        check (stereoBefore < -1.0f && std::abs (spared) < 1.0e-6f && std::abs (monoAfter - monoBefore) < 1.0e-3f, "a microphone spared keeps all it has, and the others are not made to pay for it");
        edit (stereo, [] (MicState& m) { m.balanceShare = 1.0; });
    }

    // 4. The blind test: A against the recording.
    {
        const auto before = info (stereo).applied;
        const auto loudness = [&]
        {
            // As the ear weighs it: the lows count for little.
            double p = 0.0;
            for (auto& c : out[5]) { float lp = 0.0f; for (float v : c) { lp += 0.02f * (v - lp); p += (double) (v - lp) * (v - lp); } }
            return 10.0 * std::log10 (p + 1.0e-20);
        };
        hub.startBlind ({ -1, 0 });
        double level[2] {};
        bool seen[2] {}, right = true;
        for (int button = 0; button < 2; ++button)
        {
            hub.playBlind (button);
            for (int i = 0; i < 12; ++i) { hub.blindTick(); juce::Thread::sleep (50); }
            const auto b = hub.getBlind();
            const int choice = b.choices[b.order[button]];
            right &= hub.bypassed() == (choice < 0) && b.playing == button && juce::exactlyEqual (hub.blindGain(), 1.0f);
            record (2.0);
            level[choice < 0 ? 0 : 1] = loudness();
            seen[choice < 0 ? 0 : 1] = true;
        }
        std::printf ("  blind: as recorded %.2f dB, settings A %.2f dB\n", level[0], level[1]);
        check (right && seen[0] && seen[1] && std::abs (level[0] - level[1]) < 0.7, "blind test: each button plays what it was dealt, at equal loudness");
        int first = 0;
        for (int i = 0; i < 200; ++i) { const auto b = hub.getBlind(); first += b.order[0] == 0 ? 1 : 0; hub.voteBlind (b.order[0] == 1 ? 0 : 1); }
        const auto b = hub.getBlind();
        check (b.rounds == 200 && b.wins[1] == 200 && b.wins[0] == 0 && first > 60 && first < 140, "votes go to what was heard, not to the button, and the cards are dealt again each time");
        hub.endBlind();
        const auto after = info (stereo).applied;
        check (! hub.bypassed() && hub.activeShot() == 0 && juce::exactlyEqual (hub.blindGain(), 1.0f) && std::abs (after.delayLms - before.delayLms) < 1.0e-9, "ended, everything is as it was");
    }

    // 5. A session saved and opened again.
    {
        edit (stereo, [] (MicState& m) { m.timeDifference = true; m.balanceShare = 0.4; });
        const auto was = info (stereo);
        { auto sc = hub.getScene(); sc.balance = 0.7; hub.setScene (sc); }
        hub.recallSnapshot (1);
        { auto sc = hub.getScene(); sc.balance = 0.2; hub.setScene (sc); }
        hub.recallSnapshot (0);
        check (std::abs (hub.getScene().balance - 0.7) < 1.0e-9, "A, B, C hold the session's doses too");
        juce::MemoryBlock saved, savedBus;
        stereo.getStateInformation (saved);
        bus.getStateInformation (savedBus);
        edit (stereo, [] (MicState& m) { m.timeDifference = false; m.balanceShare = 1.0; m.mixFollowsBus = false; });
        stereo.setStateInformation (saved.getData(), (int) saved.getSize());
        bus.setStateInformation (savedBus.getData(), (int) savedBus.getSize());
        const auto now = info (stereo);
        check (now.state.timeDifference && std::abs (now.state.balanceShare - 0.4) < 1.0e-6 && now.levelFromBus && std::abs (now.levelDb - was.levelDb) < 0.01
                   && std::abs (now.applied.delayLms - was.applied.delayLms) < 0.001 && std::abs (now.applied.delayRms - was.applied.delayRms) < 0.001 && hub.getMic (bus.slot()).role == Role::mixBus,
               "saved and opened again: levels, sides, doses and the bus come back");
    }
    { auto sc = hub.getScene(); sc.precision = 1; hub.setScene (sc); }
    bus.updateLatency();
    stereo.updateLatency();
    check (stereo.getLatencySamples() > 0 && bus.getLatencySamples() == 0, "full resolution: the tracks report their latency, the bus has none");
    return ok ? 0 : 1;
}
