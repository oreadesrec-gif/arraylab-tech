#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "Hub.h"
#include "Theme.h"

/** The working view: one line per microphone, like the strips of a console. What matters
    for a session is on that line: what there is to gain, the delay (the analysis's, or the
    user's own), polarity, phase, and switches to hear the difference. */
class StripView : public juce::Component
{
public:
    explicit StripView (arraylab::Hub&);
    ~StripView() override;
    void update (const juce::Array<arraylab::MicInfo>&, const arraylab::Scene&, int selectedSlot, int groupFilter);
    std::function<void (int slot)> onSelect;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Column positions, shared by the header and every row.
    struct Columns
    {
        static constexpr int name = 8, on = 142, gain = 184, delayIn = 250, delay = 280, minus = 412, plus = 436, automatic = 462,
                             polarityIn = 526, flip = 556, rotationIn = 594, rotation = 624, measured = 704, byFreq = 754,
                             steady = 808, solo = 886, lock = 932, end = 978;
    };

private:
    class Row;
    arraylab::Hub& hub;
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<Row> rows;
    juce::Slider lead { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label leadLabel { {}, "The main array leads every lined-up mic by" };
    juce::Slider clarity { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label clarityLabel { {}, "Clarity" };
    juce::Slider balance { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label balanceLabel { {}, "Balance" }, balanceSays;
    bool refreshing = false;
};
