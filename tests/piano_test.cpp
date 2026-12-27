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

    // A third room, as real halls often are: at the main pair the lows are what the two
    // microphones share best, and they do not arrive when the attacks do (the soundboard and the
    // room carry them; the hammers carry the attacks). Here the lows of the main pair come 1.2 ms
    // early. Lining up on the fullest sum would follow the lows; the notes themselves say otherwise.
    auto tilted = quiet;
    {
        const auto highsFrom = pianoscene::make (sr, seconds + 1.0, mics, 6.0); // the same notes in a louder hall
        const int early = (int) std::lround (0.0012 * sr);
        const float k = (float) (1.0 - std::exp (-2.0 * kPi * 350.0 / sr));
        const auto lows = [&] (const std::vector<float>& x)
        {
            auto y = x;
            for (int pass = 0; pass < 4; ++pass)
            {
                float lp = 0.0f;
                for (auto& v : y) { lp += k * (v - lp); v = lp; }
            }
            return y;
        };
        for (int far = 3; far <= 4; ++far)
        {
            const auto low = lows (quiet.signal[(size_t) far]), lowOfHighs = lows (highsFrom.signal[(size_t) far]);
            auto& out = tilted.signal[(size_t) far];
            for (size_t i = 0; i < out.size(); ++i)
                out[i] = highsFrom.signal[(size_t) far][i] - lowOfHighs[i] + (i + (size_t) early < low.size() ? 2.0f * low[i + (size_t) early] : 0.0f);
        }
    }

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
            juce::Thread::sleep (2); // five times faster than a session plays: fast, yet slow enough for the analysis to hear all of it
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
        // Half a millisecond either side of what the geometry gives: the early reflections move
        // every arrival a little. In the loud hall the first reflections at the main pair, as
        // loud there as the direct sound, can hold the attacks back by up to a millisecond: that
        // is the safe side, the close microphone never leads.
        const double late = room == 0 ? 0.5 : 1.0;
        check (rc.applied.linedUp && rc.applied.delayLms > closeLeast - 0.5 && rc.applied.delayLms < closeMost + late, where + "the close pair is delayed to the main pair");
        check (rt.applied.linedUp && rt.applied.delayLms > tailLeast - 0.5 && rt.applied.delayLms < tailMost + late, where + "so is the tail microphone");
        check (rc.results.best.attacksHeard && rt.results.best.attacksHeard, where + "the note attacks are heard at the main pair");
        check (! rs.results.best.measured && ! rs.applied.linedUp && rs.applied.delayLms < 1.0e-9 && rs.applied.note.isNotEmpty(),
               where + "a microphone on another piano is left alone, and says why");
    }

    // Where the lows and the attacks disagree, the delay is the attacks': that is when the note arrives.
    {
        hub.resetAnalysis();
        hub.startAnalysis();
        play (tilted);
        hub.stopAnalysis();
        std::printf ("lows of the main pair 1.2 ms early: %.1f s analysed\n", hub.analysedSeconds());
        show (closePair); show (tail);
        // Where the attacks are sure of the arrival the delay stays by it; where they are only
        // likely, a waveform peak close by may still have the last word.
        // (At either microphone of the main pair: the one nearest the delay in use. An arrival that
        // is only likely counts too when it is at one with a sure arrival at the other microphone.)
        const auto sureArrival = [&] (const MicInfo& m, double& ms)
        {
            bool any = false;
            for (auto& a : m.results.attacks)
            {
                bool anchored = a.sure();
                for (auto& other : m.results.attacks)
                    anchored |= a.likely() && other.sure() && std::abs (other.found[0].lag - a.found[0].lag) <= 0.0015 * sr;
                if (const double here = -1000.0 * a.found[0].lag / sr; anchored && (! any || std::abs (here - m.applied.delayLms) < std::abs (ms - m.applied.delayLms)))
                {
                    ms = here;
                    any = true;
                }
            }
            return any;
        };
        {
            const auto m = info (closePair);
            double attacks = 0.0;
            const bool sure = sureArrival (m, attacks);
            check (sure && m.results.best.onAttacks && m.applied.linedUp && std::abs (m.applied.delayLms - attacks) < 0.45,
                   "close pair: delayed to where its attacks arrive (" + juce::String (attacks, 2) + " ms), not to where the lows sum best");
        }
        {
            const auto m = info (tail);
            double attacks = 0.0;
            const bool sure = sureArrival (m, attacks);
            check (m.applied.linedUp && m.applied.delayLms > tailLeast - 0.5 && m.applied.delayLms < tailMost + 0.5 && (! sure || std::abs (m.applied.delayLms - attacks) < 0.45),
                   juce::String ("tail microphone: delayed to the main pair") + (sure ? ", by its attacks (" + juce::String (attacks, 2) + " ms)" : ", by the waveform where its attacks are only likely"));
        }
        hub.resetAnalysis();
        hub.startAnalysis();
        play (loud);
        hub.stopAnalysis();
    }

    // Lined up, the close microphones pile up on the main pair where they are like it: the cuts
    // that keep the balance of the sum fall on them and not on the stranger, bring every register
    // back to what the top of the spectrum adds up to, and go when the balance is set to nothing.
    {
        const auto found = hub.getBalance();
        const auto close = info (closePair), strange = info (stranger);
        double most = 0.0, left = 0.0;
        float closeCut = 0.0f, strangerCut = 0.0f;
        for (int c = 0; c < Clarity::numBands; ++c)
        {
            most = std::max (most, found.before[c]);
            left = std::max (left, found.after[c]);
            closeCut = std::min (closeCut, close.applied.clarityDb[c]);
            strangerCut = std::min (strangerCut, strange.applied.clarityDb[c]);
        }
        std::printf ("  balance: lined up, the sum piles up by as much as %.1f dB in a register; with the cuts %.2f dB. Close pair down to %.1f dB, stranger %.1f dB\n",
                     most, left, closeCut, strangerCut);
        // (Here the microphones are as alike at the top as at the bottom: little piles up. What must hold is that nothing is left over, and nothing taken off the stranger.)
        // (Of all the cuts that would do, the gentlest are taken: half a decibel or so may be left, rather than hollow a microphone out for it.)
        check (found.valid && left < std::max (0.6, 0.65 * most) && strangerCut > -0.3f, "balance: what piles up is taken back off, gently, and the stranger is not touched");
        { auto sc = hub.getScene(); sc.balance = 0.0; hub.setScene (sc); }
        float any = 0.0f;
        for (float v : info (closePair).applied.clarityDb) any = std::min (any, v);
        const auto off = hub.getBalance();
        check (std::abs (any) < 1.0e-6f && std::abs (off.after[1] - off.before[1]) < 1.0e-9, "balance at 0 %: nothing is taken off, the sum is as full as lining up makes it");
        { auto sc = hub.getScene(); sc.balance = 1.0; hub.setScene (sc); }
    }

    // Claps, analysed apart from the music. Someone claps every second and a half where the
    // piano stands: the close pair hears each clap 6 and 5.5 ms before main L, the tail microphone
    // 3.25 ms before, main R a quarter of a millisecond after main L. Each is found to a few
    // hundredths of a millisecond, the stranger hears none, and nothing that was applied moves.
    {
        const int total = (int) quiet.signal[0].size();
        const auto samples = [&] (double ms) { return (int) std::lround (ms * 0.001 * sr); };
        std::vector<float> train ((size_t) total, 0.0f);
        std::mt19937 rng (9);
        std::normal_distribution<float> g (0.0f, 1.0f);
        for (double at = 1.5; at < seconds - 1.0; at += 1.5)
            for (int i = 0, start = (int) (at * sr); i < (int) (0.25 * sr); ++i)
                train[(size_t) (start + i)] += g (rng) * (0.5f * std::exp (-(float) i / (float) (0.001 * sr)) + (i > 30 ? 0.03f * std::exp (-(float) i / (float) (0.08 * sr)) : 0.0f));
        auto clapped = quiet;
        const int ahead[5] = { samples (6.0), samples (5.5), samples (3.25), 0, -samples (0.25) }; // close L, close R, tail, main L, main R
        for (int mic = 0; mic < 5; ++mic)
            for (int i = 0; i < total; ++i)
            {
                const int from = i + ahead[mic];
                clapped.signal[(size_t) mic][(size_t) i] = (from >= 0 && from < total ? train[(size_t) from] : 0.0f) + 0.0002f * g (rng);
            }
        const double before = info (closePair).applied.delayLms;
        hub.startClaps();
        play (clapped);
        hub.stopClaps();
        const auto c = info (closePair), t = info (tail), s = info (stranger);
        const auto ms = [&] (const ClapMeasure& m) { return -1000.0 * m.lag / sr; };
        const double closeWant = 1000.0 * 0.5 * (ahead[0] + ahead[1]) / sr, tailWant = 1000.0 * ahead[2] / sr, rightMore = 1000.0 * -ahead[4] / sr;
        std::printf ("  claps: %d heard. Close pair %.3f ms before main L (want %.3f) over %d claps, within %.3f ms; %.3f before main R. Tail %.3f (want %.3f). Stranger: %d\n",
                     hub.clapsHeard(), ms (c.results.clap[0]), closeWant, c.results.clap[0].count, 1000.0 * c.results.clap[0].spread / sr, ms (c.results.clap[2]), ms (t.results.clap[0]), tailWant, s.results.clap[0].count);
        check (hub.clapsHeard() >= 15 && c.results.clap[0].count >= 15 && std::abs (ms (c.results.clap[0]) - closeWant) < 0.03 && 1000.0 * c.results.clap[0].spread / sr < 0.05
                   && std::abs (ms (c.results.clap[2]) - (closeWant + rightMore)) < 0.03 && std::abs (ms (t.results.clap[0]) - tailWant) < 0.03
                   && ! s.results.clap[0].valid() && ! s.results.clap[2].valid(),
               "claps: each microphone's distance from the clap is read to a few hundredths of a millisecond");
        check (clapBeside (c) != nullptr && std::abs (info (closePair).applied.delayLms - before) < 1.0e-9 && c.results.best.valid,
               "claps: kept beside the analysis of the music, which they leave as it was");
        hub.resetAnalysis();
        check (info (closePair).results.clap[0].valid() && ! info (closePair).results.best.valid, "claps: resetting the analysis of the music leaves them in place");
        // The music's analysis back, for what follows.
        hub.startAnalysis();
        play (loud);
        hub.stopAnalysis();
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
