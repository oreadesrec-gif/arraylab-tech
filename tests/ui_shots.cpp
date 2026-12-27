// Not a test: draws every view of the window on a made-up session, to look at the interface
// without a host. ui_shots outdir [width height]
#include "../src/PluginEditor.h"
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

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "shots"));
    out.createDirectory();
    const double sr = 48000.0;
    const int block = 512, total = (int) (sr * 20.0);

    // A piano-like source: lows that every microphone shares, highs that only the near ones do.
    std::mt19937 rng (4);
    std::normal_distribution<float> g (0.0f, 0.2f);
    std::vector<float> source ((size_t) total), low ((size_t) total);
    float lp = 0.0f, lp2 = 0.0f;
    for (int i = 0; i < total; ++i)
    {
        const float hit = std::exp (-(float) (i % 12000) / 2500.0f);
        source[(size_t) i] = g (rng) * (0.1f + hit);
        lp += 0.05f * (source[(size_t) i] - lp); lp2 += 0.05f * (lp - lp2);
        low[(size_t) i] = 5.0f * lp2;
    }
    struct Track { const char* name; Role role; int in, delay; float air; double fader; int skew; };
    const std::vector<Track> tracks { { "Main - GMS-O", Role::mainPair, 2, 480, 0.25f, 0.0, 6 }, { "Main - GMS-120", Role::spot, 2, 500, 0.3f, -4.0, 9 }, { "Nu100K", Role::spot, 2, 440, 0.25f, -8.0, 20 },
                                      { "Spot gmt120", Role::spot, 2, 240, 0.15f, -6.0, 26 }, { "Page turner", Role::spot, 1, 90, 0.1f, -14.0, 0 }, { "Hall 4041", Role::ambience, 2, 800, 0.8f, -10.0, 60 } };
    FakePlayHead head;
    std::vector<std::unique_ptr<ArrayLabProcessor>> procs;
    for (auto& t : tracks)
    {
        procs.push_back (std::make_unique<ArrayLabProcessor>());
        auto& p = *procs.back();
        p.setPlayHead (&head);
        p.setPlayConfigDetails (t.in, 2, sr, block);
        p.prepareToPlay (sr, block);
        auto m = p.hub().getMic (p.slot());
        m.name = t.name; m.role = t.role;
        if (t.role == Role::ambience) m.delayOn = false;
        p.hub().setMic (p.slot(), m);
    }
    ArrayLabProcessor bus;
    auto& hub = bus.hub();
    bus.setPlayHead (&head);
    bus.setPlayConfigDetails (2, 2, sr, block);
    { auto m = hub.getMic (bus.slot()); m.name = "Mix bus"; m.role = Role::mixBus; hub.setMic (bus.slot(), m); }
    bus.prepareToPlay (sr, block);

    std::vector<std::vector<float>> air (2 * tracks.size(), std::vector<float> ((size_t) total));
    for (auto& a : air) { float s = 0.0f; for (auto& v : a) { s += 0.3f * (g (rng) - s); v = s; } }
    juce::AudioBuffer<float> buf (2, block), mix (2, block);
    juce::MidiBuffer midi;
    const auto at = [&] (const std::vector<float>& v, int i) { return i >= 0 ? v[(size_t) (i % total)] : 0.0f; };
    const auto play = [&] (double seconds)
    {
        for (int n = 0; n + block <= (int) (seconds * sr); n += block, head.pos += block)
        {
            mix.clear();
            for (size_t t = 0; t < tracks.size(); ++t)
            {
                const auto& k = tracks[t];
                buf.clear();
                for (int ch = 0; ch < k.in; ++ch)
                    for (int i = 0; i < block; ++i)
                    {
                        const int now = (int) head.pos + i - k.delay - ch * k.skew;
                        buf.setSample (ch, i, at (low, now) + at (source, now) * (1.0f - k.air) + k.air * at (air[2 * t + (size_t) ch], (int) head.pos + i));
                    }
                procs[t]->processBlock (buf, midi);
                for (int ch = 0; ch < 2; ++ch) mix.addFrom (ch, 0, buf, ch, 0, block, juce::Decibels::decibelsToGain ((float) k.fader));
            }
            bus.processBlock (mix, midi);
            juce::Thread::sleep (2);
        }
    };

    std::unique_ptr<ArrayLabEditor> window (static_cast<ArrayLabEditor*> (procs[3]->createEditor()));
    window->setSize (argc > 3 ? juce::String (argv[2]).getIntValue() : 1440, argc > 3 ? juce::String (argv[3]).getIntValue() : 860);
    const auto shoot = [&] (const char* name, double music = 0.0)
    {
        if (music > 0.0) play (music);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (260);
        const auto file = out.getChildFile (juce::String (name) + ".png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (window->createComponentSnapshot (window->getLocalBounds(), true, 1.5f), stream);
        std::printf ("%s\n", file.getFullPathName().toRawUTF8());
    };

    shoot ("0-start");
    hub.startAnalysis();
    play (18.0);
    hub.stopAnalysis();
    const auto edit = [&] (int t, const std::function<void (MicState&)>& change) { auto m = hub.getMic (procs[(size_t) t]->slot()); change (m); hub.setMic (procs[(size_t) t]->slot(), m); };
    edit (2, [] (MicState& m) { m.timeDifference = true; });
    edit (3, [] (MicState& m) { m.phaseOn = true; });
    edit (1, [] (MicState& m) { m.manualDelay = true; m.manualDelayMs = 0.25; });
    shoot ("1-mix", 1.0);
    window->showView (ArrayLabEditor::viewStage);  shoot ("2-stage");
    window->showView (ArrayLabEditor::viewDetail); shoot ("3-detail", 1.0);
    window->showView (ArrayLabEditor::viewCheck);  shoot ("4-check", 4.0);
    for (auto* c : window->getChildren())
        if (auto* check = dynamic_cast<CheckView*> (c))
            for (auto* b : check->getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (b); button != nullptr && button->getButtonText() == "Stereo image") button->triggerClick();
    shoot ("5-image", 3.0);
    window->showView (ArrayLabEditor::viewListen); shoot ("6-listen");
    hub.recallSnapshot (1);
    hub.recallSnapshot (0);
    hub.startBlind ({ -1, 0, 1 });
    shoot ("7-blind", 0.5);
    for (int i = 0; i < 12; ++i) { const auto b = hub.getBlind(); int best = 0; for (int k = 0; k < 3; ++k) if (b.choices[b.order[k]] == (i % 4 == 0 ? 1 : 0)) best = k; hub.voteBlind (best); }
    hub.revealBlind();
    shoot ("8-revealed");
    hub.endBlind();
    return 0;
}
