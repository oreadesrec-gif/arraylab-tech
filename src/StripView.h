#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "Hub.h"
#include "Theme.h"

/** The working view: one line per microphone, like the strips of a console. What matters
    for a session is on that line: what there is to gain, the delay, polarity, phase, the
    microphone's level in the mix, and switches to hear the difference. */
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
        static constexpr int name = 8, on = 142, gain = 184, delayIn = 250, delay = 280, minus = 382, plus = 406, polarityIn = 436, flip = 466,
                             rotationIn = 504, rotation = 534, measured = 614, byFreq = 664, level = 716, steady = 802, solo = 876, lock = 922, end = 968;
    };

private:
    class Row;
    arraylab::Hub& hub;
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<Row> rows;
    juce::Slider lead { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label leadLabel { {}, "The main array leads every lined-up mic by" };
    bool refreshing = false;
};
