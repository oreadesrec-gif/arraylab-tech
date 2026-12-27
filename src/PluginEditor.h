#pragma once
#include "PluginProcessor.h"
#include "StageView.h"
#include "Inspector.h"
#include "CheckView.h"
#include "DetailView.h"
#include "StripView.h"
#include "ListenView.h"

class ArrayLabEditor : public juce::AudioProcessorEditor,
                       private juce::Timer
{
public:
    explicit ArrayLabEditor (ArrayLabProcessor&);
    ~ArrayLabEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    enum View { viewStage = 0, viewMix, viewCheck, viewDetail, viewListen };
    void showView (int);
    void select (int slot);

private:
    void timerCallback() override;
    void moreMenu();
    juce::String cellText (const arraylab::MicInfo&, int column) const;
    juce::String buildReport() const;

    ArrayLabProcessor& proc;
    arraylab::Hub& hub;
    ui::Look look;
    juce::Array<arraylab::MicInfo> mics;
    arraylab::Scene scene;
    int selected = -1, groupFilter = -1;

    juce::Label title { {}, "ArrayLab" }, status, hint;
    juce::TextButton analyseButton { "Analyze" }, clapButton { "Claps" }, resetButton { "Reset analysis" }, moreButton { "More" },
                     mixTab { "Mix" }, stageTab { "Stage" }, detailTab { "Detail" }, checkTab { "Check" }, listenTab { "Listen" },
                     bypassButton { "Bypass all" },
                     shotButtons[3] { juce::TextButton ("A"), juce::TextButton ("B"), juce::TextButton ("C") };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ComboBox groupBox;
    StageView stage;
    Inspector inspector;
    CheckView checkView;
    DetailView detailView;
    StripView stripView;
    ListenView listenView;
    juce::TooltipWindow tooltips { this, 500 };
    int view = viewMix;
    bool anyOther = false, allLocked = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArrayLabEditor)
};
