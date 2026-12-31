#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "Hub.h"
#include "Theme.h"

/** What piles up in the sum once the microphones are lined up, register by register, and what is
    left of it: the picture beside the Balance slider. */
class RegisterMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void set (const arraylab::Hub::Balance& b) { data = b; repaint(); }
    void paint (juce::Graphics&) override;

private:
    arraylab::Hub::Balance data;
};

/** The working view: one line per microphone, like the strips of a console. What matters
    for a session is on that line: what there is to gain, the delay (the analysis's, or the
    user's own; one for both sides, or one each), polarity, phase, what is taken off it to keep
    the balance, and switches to hear the difference. Above, what goes for all of them. */
class StripView : public juce::Component
{
public:
    explicit StripView (arraylab::Hub&);
    ~StripView() override;
    void update (const juce::Array<arraylab::MicInfo>&, const arraylab::Scene&, int selectedSlot, int groupFilter);
    std::function<void (int slot)> onSelect;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Where everything sits on a strip of a given width; shared by the titles and every row. */
    struct Columns
    {
        explicit Columns (int width);
        juce::Range<int> name, on, delayIn, sides, delay, nudge, treat, polarityIn, flip, turnIn, turn, measured, byFreq, cuts, result, solo, lock;
        static constexpr int least = 1010;
    };

private:
    class Row;
    void bar (juce::Slider&, juce::Label&, double hi, double step, const juce::String& suffix, juce::Colour, std::function<void (arraylab::Scene&, double)>);

    arraylab::Hub& hub;
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<Row> rows;
    juce::Slider lead, clarity, balance;
    juce::Label leadLabel { {}, "MAIN ARRAY LEADS BY" }, clarityLabel { {}, "CLARITY" }, balanceLabel { {}, "BALANCE" }, levelsLabel { {}, "LEVELS IN THE MIX" }, levelsText;
    RegisterMeter meter;
    juce::TextButton useLevels { "Use the levels now" }, allPhase { "Freq: all" };
    bool allTurned = false;
    juce::Rectangle<int> cards[3];
    bool refreshing = false;
};
