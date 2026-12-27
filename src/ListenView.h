#pragma once
#include "Hub.h"
#include "Theme.h"

/** A blind test, at equal loudness. The louder of two always sounds better, and knowing which one
    is playing decides the rest: here neither is told. Two or three ways of hearing the session sit
    behind numbered buttons, dealt again after every vote; the names come at the end. */
class ListenView : public juce::Component
{
public:
    explicit ListenView (arraylab::Hub&);
    void update();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    static juce::String nameOf (int choice);

    arraylab::Hub& hub;
    arraylab::Hub::Blind state;
    bool canMatch = false;
    juce::ToggleButton pick[4];
    juce::TextButton start { "Start the blind test" }, play[3], vote { "I prefer this one" }, reveal { "Tell me which is which" }, end { "End" };
};
