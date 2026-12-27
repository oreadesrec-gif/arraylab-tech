// Runs a real multitrack take through the plugins, as a session would: one instance per stereo
// pair of the file, an analysis over the music, then the take played again with the corrections
// in, each way of treating the microphones written out so that the sum can be judged outside
// the plugin. Not a test: it needs a recording, and says what the engine does with it.
//
//   take_tool take.wav outdir roles [analyse from s] [for s] [render from s] [for s]
//   roles: one letter per stereo pair of the file: m main pair, s spot, a ambience, o outrigger
#include "../src/PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>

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
    if (argc < 4) { std::printf ("take_tool take.wav outdir roles [analyse from s] [for s] [render from s] [for s]\n"); return 2; }
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File file (juce::String::fromUTF8 (argv[1])), outDir (juce::String::fromUTF8 (argv[2]));
    const juce::String roles (argv[3]);
    const double fromS = argc > 4 ? std::atof (argv[4]) : 0.0, forS = argc > 5 ? std::atof (argv[5]) : 1.0e9;
    const double renderFromS = argc > 6 ? std::atof (argv[6]) : fromS, renderForS = argc > 7 ? std::atof (argv[7]) : 30.0;
    const juce::String only = argc > 8 ? juce::String (argv[8]) : juce::String();
    // Faders of an imaginary mixer, dB per pair ("0,-8,-10,..."): the pairs are then mixed and an
    // instance listens on that mix, as it would on the mix bus of a session.
    juce::Array<double> faders;
    if (argc > 9) for (auto& f : juce::StringArray::fromTokens (juce::String (argv[9]), ",", "")) faders.add (f.getDoubleValue());

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::FileInputStream (file), true));
    if (reader == nullptr) { std::printf ("cannot read %s\n", argv[1]); return 2; }
    const double sr = reader->sampleRate;
    const int channels = (int) reader->numChannels, pairs = channels / 2, block = 512;
    const juce::int64 total = reader->lengthInSamples;
    if (roles.length() != pairs) { std::printf ("%d pairs in the file, %d roles given\n", pairs, roles.length()); return 2; }
    juce::AudioBuffer<float> take (channels, (int) total);
    reader->read (take.getArrayOfWritePointers(), channels, 0, (int) total);
    std::printf ("%s: %d channels, %.0f Hz, %.1f s\n", file.getFileName().toRawUTF8(), channels, sr, total / sr);

    FakePlayHead head;
    std::vector<std::unique_ptr<ArrayLabProcessor>> mics;
    for (int p = 0; p < pairs; ++p) mics.push_back (std::make_unique<ArrayLabProcessor>());
    auto& hub = mics[0]->hub();
    for (int p = 0; p < pairs; ++p)
    {
        auto& proc = *mics[(size_t) p];
        proc.setPlayHead (&head);
        proc.setPlayConfigDetails (2, 2, sr, block);
        proc.prepareToPlay (sr, block);
        auto m = hub.getMic (proc.slot());
        const auto r = roles[p];
        m.name = juce::String (2 * p + 1) + "/" + juce::String (2 * p + 2) + (r == 'm' ? " main" : r == 'a' ? " ambience" : r == 'o' ? " outrigger" : " spot");
        m.role = r == 'm' ? Role::mainPair : r == 'a' ? Role::ambience : r == 'o' ? Role::outrigger : Role::spot;
        if (r == 'a' || r == 'o') m.delayOn = m.phaseOn = false; // as the window does when the role is chosen
        hub.setMic (proc.slot(), m);
    }
    const auto info = [&] (int p)
    {
        for (auto& m : hub.snapshot()) if (m.index == mics[(size_t) p]->slot()) return m;
        return MicInfo {};
    };
    const auto edit = [&] (int p, const std::function<void (MicState&)>& change)
    {
        auto m = hub.getMic (mics[(size_t) p]->slot());
        change (m);
        hub.setMic (mics[(size_t) p]->slot(), m);
    };

    std::unique_ptr<ArrayLabProcessor> busListener;
    if (faders.size() == pairs)
    {
        busListener = std::make_unique<ArrayLabProcessor>();
        busListener->setPlayHead (&head);
        busListener->setPlayConfigDetails (2, 2, sr, block);
        auto m = hub.getMic (busListener->slot());
        m.name = "Mix bus";
        m.role = Role::mixBus;
        hub.setMic (busListener->slot(), m);
        busListener->prepareToPlay (sr, block);
    }

    juce::AudioBuffer<float> buf (2, block), mixed (2, block);
    juce::MidiBuffer midi;
    // Plays the take from one moment for some time; `record` receives what leaves the plugins,
    // pair after pair, left and right interleaved. Paced so that the analysis keeps up.
    const auto play = [&] (double from, double length, std::vector<float>* record, int pauseMs)
    {
        const juce::int64 start = (juce::int64) (from * sr), stop = juce::jmin (total, start + (juce::int64) (length * sr));
        if (record != nullptr) record->assign ((size_t) (juce::jmax ((juce::int64) 0, stop - start) / block * block * 2 * pairs), 0.0f);
        juce::int64 done = 0;
        for (juce::int64 cursor = start; cursor + block <= stop; cursor += block, done += block)
        {
            head.pos = cursor;
            mixed.clear();
            for (int p = 0; p < pairs; ++p)
            {
                buf.copyFrom (0, 0, take, 2 * p, (int) cursor, block);
                buf.copyFrom (1, 0, take, 2 * p + 1, (int) cursor, block);
                mics[(size_t) p]->processBlock (buf, midi);
                if (busListener != nullptr)
                    for (int ch = 0; ch < 2; ++ch) mixed.addFrom (ch, 0, buf, ch, 0, block, juce::Decibels::decibelsToGain ((float) faders[p]));
                if (record != nullptr)
                    for (int i = 0; i < block; ++i)
                    {
                        (*record)[(size_t) ((done + i) * 2 * pairs + 2 * p)] = buf.getSample (0, i);
                        (*record)[(size_t) ((done + i) * 2 * pairs + 2 * p + 1)] = buf.getSample (1, i);
                    }
            }
            if (busListener != nullptr) busListener->processBlock (mixed, midi);
            if (pauseMs > 0) juce::Thread::sleep (pauseMs);
        }
    };

    const auto ms = [&] (double samples) { return 1000.0 * samples / sr; };
    const auto report = [&] (const char* title)
    {
        std::printf ("\n== %s == all tracks delayed by %.3f ms, latency %d samples\n", title, hub.sessionShiftMs(), mics[0]->getLatencySamples());
        const auto perBand = [] (const auto* v, int decimals)
        {
            juce::String text;
            for (int c = 0; c < Clarity::numBands; ++c) text << (c > 0 ? " " : "") << juce::String ((double) v[c], decimals);
            return text;
        };
        if (const auto bal = hub.getBalance(); bal.valid)
            std::printf ("how far the sum piles up beyond the top of the spectrum, by register 63 Hz to 2 kHz (dB): lined up %s; with the cuts %s\n",
                         perBand (bal.before, 2).toRawUTF8(), perBand (bal.after, 2).toRawUTF8()),
            std::printf ("    give or take, over %d stretches: %s\n", bal.stretches, perBand (bal.doubt, 2).toRawUTF8());
        for (int p = 0; p < pairs; ++p)
        {
            const auto m = info (p);
            const auto& a = m.applied; const auto& b = m.results.best;
            static const char* const how[] { "auto", "align", "behind", "phase only" };
            std::printf ("%-16s delay L %.3f R %.3f ms  polarity %+d  treated: %s%s%s  phase taps %d  turn %s  cuts %s dB\n    note: %s\n",
                         m.state.name.toRawUTF8(), a.delayLms, a.delayRms, a.polarity, how[(int) a.inUse], a.advised ? " (the analysis's choice)" : "", a.manual ? " by hand" : "",
                         a.phaseTaps, a.turnActive ? "on" : "off", perBand (a.clarityDb, 1).toRawUTF8(), a.note.toRawUTF8());
            if (isMain (m.state.role)) continue;
            if (const auto& sd = m.results.sides; sd.valid)
                std::printf ("    sides: left %.3f ms on main L, right %.3f ms on main R: sum %+.2f dB against %+.2f with one delay\n", -ms (sd.lag[0]), -ms (sd.lag[1]), sd.gainDb, sd.togetherDb);
            if (b.valid)
                std::printf ("    best %.3f ms pol %+d | sum as recorded %+.2f, lined up %+.2f, flipped %+.2f | ripple as recorded %.2f, lined up %.2f | %s%s\n"
                             "    stay pol %+d %+.2f/%.2f | behind %.2f ms pol %+d %+.2f/%.2f | repeats %s | attacks heard %d at %.2f ms score %.1f | holds %dx +/-%.3f ms\n"
                             "    turn %.0f deg @ %.0f Hz -> %+.2f | others %d as recorded %+.2f lined up %+.2f | suggested turn %.0f deg @ %.0f Hz trim %.3f ms\n",
                             ms (b.lag), b.polarity, b.asRecordedDb, b.gainDb, b.flippedDb, b.asRecordedRippleDb, b.rippleDb,
                             b.measured ? (b.coarse ? "ON-ATTACKS-EXACTLY" : b.onAttacks ? "ON-ATTACKS" : "ON-WAVEFORM") : "NO-ARRIVAL", b.adviseStay ? " ADVISES-STAY" : "",
                             b.stay.polarity, b.stay.fullDb, b.stay.rippleDb, ms (b.behind.lag), b.behind.polarity, b.behind.fullDb, b.behind.rippleDb,
                             perBand (b.repeats, 2).toRawUTF8(), (int) b.attacksHeard, ms (b.attacksLag), b.attacksScore,
                             m.results.stabilityWindows, ms (m.results.stabilitySpread),
                             b.turnDeg, b.turnPivotHz, b.withTurnDb, b.others, b.othersAsRecordedDb, b.othersDb, a.suggestedRotationDeg, a.suggestedPivotHz, a.suggestedTrimMs);
            if (m.results.numOptions > 0)
            {
                std::printf ("    options:");
                for (int i = 0; i < m.results.numOptions; ++i)
                {
                    const auto& o = m.results.options[i];
                    std::printf (" %.2fms:%s%.2f+%.2f-%.2f%s%s", ms (o.lag), o.polarity < 0 ? "inv:" : "", o.gainDb, o.bonusDb, o.rippleDb,
                                 o.kind == 1 ? "s" : o.kind == 2 ? "b" : o.kind == 3 ? "h" : o.pinned ? "a" : "w", o.coarse ? "!" : "");
                }
                std::printf ("\n");
            }
            for (int side = 0; side < 2; ++side)
                for (int r = 0; r < kNumRefs; ++r)
                    if (const auto& v = side == 0 ? m.results.vs[r] : m.results.vsRight[r]; v.valid)
                    {
                        std::printf ("    %s vs %d: %.3f ms pol %+d snr %.1f cluster %.1f@%.2fms%s%s%s frames %d", side == 0 ? "L" : "R", r, ms (v.delaySamples), v.polarity, v.snr,
                                     v.clusterRatio, ms (v.clusterLag), v.focused ? " focused" : "", v.coarse ? " coarse" : "", v.reliable ? " reliable" : "", v.frames);
                        if (side == 0 && r < 3 && m.results.attacks[r].count > 0)
                        {
                            std::printf (" | attacks%s", m.results.attacks[r].anchor ? " (anchor)" : "");
                            for (int k = 0; k < m.results.attacks[r].count; ++k)
                                std::printf (" %.2fms:%.1f:%.1f", ms (m.results.attacks[r].found[k].lag), m.results.attacks[r].found[k].score, m.results.attacks[r].found[k].height);
                        }
                        std::printf (" | peaks");
                        for (int k = 0; k < juce::jmin (4, v.numPeaks); ++k) std::printf (" %.2fms:%.2f:%.1fdB", ms (v.peaks[k].lag), v.peaks[k].value, v.peaks[k].gainDb);
                        std::printf ("\n");
                    }
            // Phase by frequency: what is taken out, and what the group solution holds.
            std::printf ("    phase taken out (deg) at");
            for (double hz : { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0 })
                std::printf (" %.0f:%+.0f", hz, juce::radiansToDegrees ((double) a.correction[juce::jlimit (0, kFineBands - 1, (int) std::lround (bandPosition (hz)))]));
            if (m.results.jointValid)
            {
                std::printf (" | group solution (lag %.3f ms pol %+d) deg/held at", ms (m.results.jointLag), m.results.jointPolarity);
                for (double hz : { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0 })
                {
                    const int band = juce::jlimit (0, kFineBands - 1, (int) std::lround (bandPosition (hz)));
                    std::printf (" %.0f:%+.0f/%.2f", hz, juce::radiansToDegrees ((double) m.results.jointPhase[band]), m.results.jointHeld[band]);
                }
            }
            std::printf ("\n");
            if (a.ref >= 0 && m.results.curve[a.ref].valid)
            {
                const auto& curve = m.results.curve[a.ref];
                std::printf ("    measured against ref %d, deg/trust at", a.ref);
                for (double hz : { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0 })
                {
                    const int band = juce::jlimit (0, kFineBands - 1, (int) std::lround (bandPosition (hz)));
                    std::printf (" %.0f:%+.0f/%.2f", hz, juce::radiansToDegrees ((double) curve.phase[band]), curve.trust[band]);
                }
                std::printf ("\n");
            }
        }
    };

    // The analysis, over the music asked for.
    hub.resetAnalysis();
    hub.startAnalysis();
    play (fromS, forS, nullptr, 3);   // a little faster than a session plays: the analysis must keep up
    hub.stopAnalysis();
    std::printf ("analysed %.1f s of the %.1f s played\n", hub.analysedSeconds(), juce::jmin (forS, total / sr - fromS));
    if (busListener != nullptr)
    {
        const auto mix = hub.getMix();
        std::printf ("mix bus: heard %d, accounts for %.1f %%, %.2f ms late; levels", (int) mix.heard, 100.0 * mix.explained, mix.offsetMs);
        for (int p = 0; p < pairs; ++p) std::printf (" %.2f (fader %.1f)%s", info (p).levelDb, faders[p], info (p).levelFromBus ? "" : "!");
        std::printf ("\n");
    }
    report ("as analysed");

    // The sum check the window shows, on a stretch of the music.
    const auto check = [&] (const char* title)
    {
        hub.setCheck (true, -1);
        play (renderFromS, juce::jmin (20.0, renderForS), nullptr, 2);
        const auto c = hub.getCheck();
        hub.setCheck (false, -1);
        std::printf ("check (%s): valid %d | sum after - before: all %+.2f lows %+.2f mids %+.2f highs %+.2f dB | bumps and dips before %.2f after %.2f dB\n",
                     title, (int) c.valid, c.gainAll, c.gainLow, c.gainMid, c.gainHigh, c.evenBefore, c.evenAfter);
        std::printf ("    image: sides against middle %.1f -> %.1f dB, right against left %+.2f -> %+.2f dB\n", c.widthBefore, c.widthAfter, c.sideBefore, c.sideAfter);
        for (int i = 0; i < c.numIssues; ++i)
            std::printf ("    issue at %.0f Hz: %+.1f dB, between slots %d and %d\n", c.issues[i].hz, c.issues[i].db, c.issues[i].slotA, c.issues[i].slotB);
    };

    outDir.createDirectory();
    juce::String meta;
    meta << "rate " << sr << "\npairs " << pairs << "\nrenderFrom " << renderFromS << "\n";
    std::vector<float> rendered;
    const auto render = [&] (const juce::String& name)
    {
        if (only.isNotEmpty() && ! only.contains (name)) return;
        juce::Thread::sleep (400);                                      // the phase filters are loaded off the audio thread
        play (juce::jmax (0.0, renderFromS - 1.5), 1.5, nullptr, 1);     // a run-in, for the delays and filters to settle
        play (renderFromS, renderForS, &rendered, 0);
        outDir.getChildFile (name + ".f32").replaceWithData (rendered.data(), rendered.size() * sizeof (float));
        meta << name << " frames " << (int) (rendered.size() / (size_t) (2 * pairs)) << " latency " << mics[0]->getLatencySamples() << " shiftMs " << juce::String (hub.sessionShiftMs(), 6) << "\n";
        std::printf ("rendered %s\n", name.toRawUTF8());
    };
    // What the plugins do to a click, pair by pair: every delay, filter and stage in the path.
    const auto impulse = [&] (const juce::String& name)
    {
        if (only.isNotEmpty() && ! only.contains (name)) return;
        juce::Thread::sleep (400);
        play (juce::jmax (0.0, renderFromS - 1.5), 1.5, nullptr, 1);
        // Silence first, long enough for the music to have left every delay and filter.
        const int quiet = (int) sr / block * block, length = (int) sr, at = (int) (0.25 * sr);
        std::vector<float> ir ((size_t) (length / block * block * 2 * pairs), 0.0f);
        for (int done = -quiet; done + block <= length; done += block)
        {
            head.pos = (juce::int64) (renderFromS * sr) + quiet + done;
            for (int p = 0; p < pairs; ++p)
            {
                buf.clear();
                if (at >= done && at < done + block) { buf.setSample (0, at - done, 1.0f); buf.setSample (1, at - done, 1.0f); }
                mics[(size_t) p]->processBlock (buf, midi);
                if (done >= 0)
                    for (int i = 0; i < block; ++i)
                    {
                        ir[(size_t) ((done + i) * 2 * pairs + 2 * p)] = buf.getSample (0, i);
                        ir[(size_t) ((done + i) * 2 * pairs + 2 * p + 1)] = buf.getSample (1, i);
                    }
            }
        }
        outDir.getChildFile (name + "_ir.f32").replaceWithData (ir.data(), ir.size() * sizeof (float));
    };
    const auto others = [&] (const std::function<void (MicState&)>& change)
    {
        for (int p = 0; p < pairs; ++p)
            if (roles[p] != 'm') edit (p, change);
    };

    hub.setBypassed (true);
    render ("bypass");
    hub.setBypassed (false);

    render ("auto");
    check ("as analysed");

    others ([] (MicState& m) { m.timeDifference = true; });
    report ("each side on its own main microphone");
    render ("sides");
    check ("each side on its own");
    others ([] (MicState& m) { m.timeDifference = false; });
    {
        const auto began = juce::Time::getMillisecondCounterHiRes();
        edit (1, [] (MicState& m) { m.manualDelay = true; m.manualDelayMs = 1.0; });
        const auto moved = juce::Time::getMillisecondCounterHiRes();
        { auto sc = hub.getScene(); sc.balance = 0.5; hub.setScene (sc); }
        std::printf ("a delay moved by hand takes %.0f ms to work out, the Balance slider %.0f ms\n", moved - began, juce::Time::getMillisecondCounterHiRes() - moved);
        edit (1, [] (MicState& m) { m.manualDelay = false; });
    }

    { auto sc = hub.getScene(); sc.balance = 0.0; hub.setScene (sc); }
    report ("as analysed, the balance not kept");
    render ("auto_unkept");
    others ([] (MicState& m) { m.phaseOn = true; });
    render ("freq_unkept");
    others ([] (MicState& m) { m.phaseOn = false; });
    { auto sc = hub.getScene(); sc.balance = 1.0; hub.setScene (sc); }

    others ([] (MicState& m) { m.phaseOn = true; });
    report ("phase by frequency on every microphone");
    render ("freq");
    impulse ("freq");
    check ("phase by frequency");

    { auto sc = hub.getScene(); sc.clarity = 0.5; hub.setScene (sc); }
    report ("phase by frequency, clarity 50 %");
    render ("freq_clarity50");
    { auto sc = hub.getScene(); sc.clarity = 0.0; hub.setScene (sc); }

    others ([] (MicState& m) { m.strategy = Strategy::phaseOnly; });
    report ("no delay anywhere: phase only, with phase by frequency");
    render ("phaseonly_freq");

    others ([] (MicState& m) { m.strategy = Strategy::align; m.phaseOn = false; m.delayOn = true; });
    report ("everything lined up on its arrival, ambience included, no phase by frequency");
    render ("align_all");

    others ([] (MicState& m) { m.strategy = Strategy::behind; });
    report ("everything behind the main pair");
    render ("behind_all");

    outDir.getChildFile ("meta.txt").replaceWithText (meta);
    return 0;
}
