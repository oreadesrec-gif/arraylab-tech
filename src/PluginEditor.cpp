#include "PluginEditor.h"

using namespace arraylab;

namespace
{
enum Column { colName = 1, colGroup, colRole, colL, colC, colR, colConf, colGain, colApplied, colDelay, colPolarity, colPhase, colPan, colLock, colIO };

bool main (const arraylab::MicInfo& m) { return arraylab::isMain (m.state.role); }

juce::String timeText (double seconds)
{
    const int s = (int) seconds;
    return juce::String (s / 60).paddedLeft ('0', 2) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}
}

ArrayLabEditor::ArrayLabEditor (ArrayLabProcessor& p)
    : AudioProcessorEditor (p), proc (p), hub (p.hub()), stage (p.hub()), inspector (p.hub()), detailView (p.hub()), stripView (p.hub()), listenView (p.hub())
{
    setLookAndFeel (&look);
    selected = proc.slot();

    title.setFont (juce::FontOptions (21.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, ui::text);
    title.setBorderSize ({});
    status.setColour (juce::Label::textColourId, ui::dim);
    status.setFont (juce::FontOptions (12.5f));
    status.setJustificationType (juce::Justification::centredRight);
    hint.setColour (juce::Label::textColourId, ui::warn);
    hint.setFont (juce::FontOptions (13.5f));
    hint.setMinimumHorizontalScale (0.85f);
    for (auto* c : std::initializer_list<juce::Component*> { &title, &status, &hint, &analyseButton, &clapButton, &resetButton, &moreButton, &bypassButton,
                                                             &mixTab, &stageTab, &detailTab, &checkTab, &listenTab, &groupBox, &stripView, &inspector })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<juce::Component*> { &stage, &checkView, &detailView, &listenView })
        addChildComponent (c);

    analyseButton.setTooltip ("Measure on the music itself: press, play a representative passage (a minute is good), press Stop. The result is kept.");
    analyseButton.onClick = [this] { if (hub.isAnalysing()) hub.stopAnalysis(); else hub.startAnalysis(); timerCallback(); };
    // Claps: an analysis of its own, kept beside the music's and applied to nothing by itself.
    clapButton.setTooltip ("Analyse claps, apart from the music: press, then play the part of the take where someone clapped at each instrument's place. "
                           "What the claps say of each microphone is shown beside what the music gave (on its strip, and in the panel on the right). "
                           "Nothing is changed: to use a clap's delay, choose Claps in the Treat menu of the strip.");
    clapButton.onClick = [this] { if (hub.isClapping()) hub.stopClaps(); else hub.startClaps(); timerCallback(); };
    resetButton.setTooltip ("Forget what the music gave. The claps, the levels of the mix and every setting made by hand stay.");
    resetButton.onClick = [this] { hub.resetAnalysis(); timerCallback(); };
    moreButton.onClick = [this] { moreMenu(); };
    bypassButton.setClickingTogglesState (true);
    bypassButton.setColour (juce::TextButton::buttonOnColourId, ui::bad.darker (0.3f));
    bypassButton.setTooltip ("Hear every track as recorded. The common delay stays, so nothing jumps.");
    bypassButton.onClick = [this] { hub.setBypassed (bypassButton.getToggleState()); };
    groupBox.onChange = [this] { groupFilter = groupBox.getSelectedId() - 2; timerCallback(); };

    juce::TextButton* tabs[] = { &mixTab, &stageTab, &detailTab, &checkTab, &listenTab };
    const int views[] = { viewMix, viewStage, viewDetail, viewCheck, viewListen };
    static const char* const tips[] = { "One strip per microphone", "The plan: where everything is, and the pan", "What was measured, and the finer settings", "How the microphones add up, and the stereo image, while the music plays",
                                        "A blind test, at equal loudness" };
    for (int i = 0; i < 5; ++i)
    {
        auto& t = *tabs[i];
        t.setClickingTogglesState (true);
        t.setRadioGroupId (1);
        t.setColour (juce::TextButton::buttonOnColourId, ui::accent.darker (0.45f));
        t.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 4 ? juce::Button::ConnectedOnRight : 0));
        t.setTooltip (tips[i]);
        t.onClick = [this, which = views[i]] { showView (which); };
    }
    mixTab.setToggleState (true, juce::dontSendNotification);

    checkView.onRefine = [this] { hub.startRefine(); };
    checkView.onClearRefine = [this] { hub.clearRefine(); };
    checkView.onMatch = [this] (bool on) { hub.setMatchLevel (on); };
    stage.onSelect = [this] (int slot) { select (slot); };
    stripView.onSelect = [this] (int slot) { if (slot != selected) select (slot); };

    // A, B, C: three complete sets of settings to compare by ear, the session's doses included.
    for (int i = 0; i < 3; ++i)
    {
        auto& b = shotButtons[i];
        b.setClickingTogglesState (true);
        b.setRadioGroupId (21);
        b.setColour (juce::TextButton::buttonOnColourId, ui::warn.darker (0.35f));
        b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
        b.setTooltip ("Three complete sets of settings (strips, Balance, Clarity, lead). A new one starts as a copy of the one in use.");
        b.onClick = [this, i] { hub.recallSnapshot (i); timerCallback(); };
        addAndMakeVisible (b);
    }

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (1396, 600, 2800, 1900);
    setSize (1440, 860);
    startTimerHz (10);
    timerCallback();
}

ArrayLabEditor::~ArrayLabEditor()
{
    stopTimer();
    hub.endBlind(); // nobody left to carry it on
    hub.setCheck (false, -1);
    hub.setDetailFocus (-1, 0);
    setLookAndFeel (nullptr);
}

void ArrayLabEditor::moreMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, anyOther && allLocked ? "Unlock all measurements" : "Lock all measurements", anyOther);
    menu.addItem (2, "Add a group (another ensemble with its own main array)", scene.numGroups < kMaxGroups);
    menu.addSeparator();
    menu.addItem (3, "Copy report");
    menu.addItem (4, "Save the session sheet...");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moreButton), [safe = juce::Component::SafePointer<ArrayLabEditor> (this)] (int choice)
    {
        if (safe == nullptr) return;
        auto& self = *safe;
        if (choice == 1) self.hub.setAllLocked (! self.allLocked);
        if (choice == 2) { auto sc = self.hub.getScene(); if (sc.numGroups < kMaxGroups) { ++sc.numGroups; self.hub.setScene (sc); } }
        if (choice == 3) juce::SystemClipboard::copyTextToClipboard (self.buildReport());
        if (choice == 4)
        {
            self.chooser = std::make_unique<juce::FileChooser> ("Save the session sheet", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ArrayLab session.txt"), "*.txt");
            self.chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                                       [safe] (const juce::FileChooser& fc)
                                       {
                                           if (const auto file = fc.getResult(); safe != nullptr && file != juce::File())
                                               file.replaceWithText (safe->buildReport());
                                       });
        }
        self.timerCallback();
    });
}

void ArrayLabEditor::select (int slot)
{
    selected = slot;
    timerCallback();
}

void ArrayLabEditor::showView (int which)
{
    view = which;
    stage.setVisible (which == viewStage);
    stripView.setVisible (which == viewMix);
    checkView.setVisible (which == viewCheck);
    detailView.setVisible (which == viewDetail);
    listenView.setVisible (which == viewListen);
    juce::TextButton* tab = which == viewStage ? &stageTab : which == viewCheck ? &checkTab : which == viewDetail ? &detailTab : which == viewListen ? &listenTab : &mixTab;
    tab->setToggleState (true, juce::dontSendNotification);
    if (which != viewListen) inspector.setView (which);
    resized();
    timerCallback();
}

void ArrayLabEditor::timerCallback()
{
    hub.blindTick();
    mics = hub.snapshot();
    scene = hub.getScene();

    // A blind test gives nothing away: no names, no settings, in any window.
    const bool blind = hub.getBlind().on;
    if (blind && view != viewListen) { showView (viewListen); return; }
    for (auto* b : { &mixTab, &stageTab, &detailTab, &checkTab, &analyseButton, &clapButton, &resetButton, &bypassButton, &moreButton, &shotButtons[0], &shotButtons[1], &shotButtons[2] })
        b->setEnabled (! blind);

    bool found = false, anyMain = false, anyPlaying = false, anyResult = false, anyTimeline = false;
    int numMics = 0;
    allLocked = true;
    anyOther = false;
    for (auto& m : mics)
    {
        found |= m.index == selected;
        anyMain |= isMain (m.state.role);
        anyPlaying |= m.playing;
        anyTimeline |= m.hasPlayhead;
        anyResult |= m.results.any();
        numMics += m.state.role != Role::mixBus ? 1 : 0;
        if (isMic (m.state.role)) { anyOther = true; allLocked &= m.state.measureLocked; }
    }
    if (! found) selected = proc.slot();

    groupBox.setVisible (scene.numGroups > 1);
    if (scene.numGroups < 2) groupFilter = -1;
    if (! groupBox.isPopupActive())
    {
        groupBox.clear (juce::dontSendNotification);
        groupBox.addItem ("All groups", 1);
        for (int g = 0; g < scene.numGroups; ++g) groupBox.addItem (scene.groupNames[g], g + 2);
        groupBox.setSelectedId (groupFilter + 2, juce::dontSendNotification);
    }

    const bool analysing = hub.isAnalysing(), clapping = hub.isClapping();
    analyseButton.setButtonText (analysing ? "Stop   " + timeText (hub.analysedSeconds()) : "Analyze");
    analyseButton.setColour (juce::TextButton::buttonColourId, analysing ? ui::bad.darker (0.3f) : ui::accent.darker (0.45f));
    clapButton.setButtonText (clapping ? "Stop  " + juce::String (hub.clapsHeard()) : "Claps");
    clapButton.setColour (juce::TextButton::buttonColourId, clapping ? ui::bad.darker (0.3f) : ui::panel2);
    bypassButton.setToggleState (! blind && hub.bypassed(), juce::dontSendNotification);

    const double shiftMs = hub.sessionShiftMs();
    status.setText (juce::String (numMics) + (numMics == 1 ? " track" : " tracks") + ui::dot() + (anyPlaying ? "playing" : "stopped")
                        + (shiftMs > 0.0 && ! blind ? ui::dot() + "all delayed by " + juce::String (shiftMs, 1) + " ms" : juce::String()),
                    juce::dontSendNotification);

    juce::String h;
    bool calm = false;
    if (blind)                              { h = "Blind test: the settings are out of sight until it ends."; calm = true; }
    else if (! anyMain)                       h = "Start here: select the track of your main pair and set its Role to Main pair (stereo track), or Main L / Main R / Main C on mono tracks.";
    else if (clapping)                        h = anyPlaying ? "Listening for claps: " + juce::String (hub.clapsHeard()) + " heard at the main array so far. Play the claps made at each instrument's place, then press Stop. Nothing is applied."
                                                             : juce::String ("Waiting for playback: play the part of the take where someone clapped at each instrument's place.");
    else if (analysing && ! anyPlaying)       h = anyTimeline ? "Waiting for playback: press play on a passage where everyone is heard." : "Waiting for playback (the host has not sent a timeline position yet).";
    else if (analysing)                       h = "Analysing the music... a minute is good, then press Stop. Nothing is applied until you stop.";
    else if (! anyResult)                     h = "Press Analyze, then play the music. The result stays until you press Reset analysis.";
    else
    {
        // Point out a microphone the analysis could not place.
        for (auto& m : mics)
            if (isMic (m.state.role) && m.state.enabled && m.results.best.valid && ! m.results.best.measured && ! m.state.manualDelay)
            {
                h = m.state.name + ": no clear arrival against the main array. Analyse a longer passage while it plays, or set its delay by hand on its strip.";
                break;
            }
        if (h.isEmpty() && shiftMs > 0.0)
        {
            h = "Every track is delayed by " + juce::String (shiftMs, 2) + " ms, so that a mic arriving after the main array can be lined up.";
            calm = true;
        }
    }
    hint.setColour (juce::Label::textColourId, calm ? ui::dim : ui::warn);
    hint.setText (h, juce::dontSendNotification);

    const MicInfo* shown = nullptr;
    for (auto& m : mics) if (m.index == selected) shown = &m;
    const bool focusIsMic = shown != nullptr && isMic (shown->state.role);
    hub.setCheck (view == viewCheck, checkView.focusOnSelected() && focusIsMic ? selected : -1);
    if (view == viewCheck)
    {
        // The two microphones behind each of the worst bumps and dips, by name.
        const auto check = hub.getCheck();
        juce::StringArray culprits;
        const auto nameOf = [&] (int slot) { for (auto& m : mics) if (m.index == slot) return m.state.name; return juce::String(); };
        for (int i = 0; i < check.numIssues; ++i)
            culprits.add (check.issues[i].slotA >= 0 && check.issues[i].slotB >= 0 ? nameOf (check.issues[i].slotA) + " + " + nameOf (check.issues[i].slotB) : juce::String());
        checkView.update (check, focusIsMic ? shown->state.name : juce::String ("(select a spot on the Mix or Stage view)"), anyPlaying, hub.bypassed(), hub.matchLevel(), culprits);
    }
    hub.setDetailFocus (view == viewDetail && focusIsMic ? selected : -1, detailView.shownRef());
    if (view == viewDetail) detailView.update (shown, scene, hub.getDetail());
    for (int i = 0; i < 3; ++i) shotButtons[i].setToggleState (! blind && hub.activeShot() == i, juce::dontSendNotification);
    if (view == viewMix) stripView.update (mics, scene, selected, groupFilter);
    if (view == viewListen) listenView.update();
    if (view == viewStage) stage.update (mics, scene, selected, groupFilter);
    if (view != viewListen) inspector.update (mics, scene, selected);
}

juce::String ArrayLabEditor::cellText (const MicInfo& m, int column) const
{
    const bool main = isMain (m.state.role);
    const auto delay = [&] (int r) -> juce::String
    {
        const auto v = effectiveResult (m.results, m.state, r, m.isStereoPair());
        return v.valid ? juce::String (v.reliable ? "" : "? ") + juce::String (1000.0 * v.delaySamples / m.sampleRate, 3) + (v.polarity < 0 ? juce::String::fromUTF8 (" \xc3\x98") : juce::String()) : "-";
    };
    switch (column)
    {
        case colName:     return m.state.name + (m.index == proc.slot() ? "  (this track)" : "");
        case colGroup:    return scene.groupNames[m.state.group];
        case colRole:     return ui::roleNames()[(int) m.state.role].upToFirstOccurrenceOf (" (", false, false) + (m.isStereoPair() ? " pair" : "");
        case colL:        return main ? "ref" : delay (0);
        case colC:        return main ? "ref" : delay (1);
        case colR:        return main ? "ref" : delay (2);
        case colConf:     return main ? "-" : m.applied.linedUp ? "yes" : "no";
        case colGain:     return main || ! m.results.best.valid ? "-" : juce::String (m.results.best.improvementDb() >= 0.0 ? "+" : "")
                                                                        + juce::String (m.results.best.improvementDb(), 1) + " dB";
        case colApplied:  return main ? "-" : std::abs (m.applied.delayLms - m.applied.delayRms) > 0.005
                                                 ? "L " + juce::String (m.applied.delayLms, 2) + " / R " + juce::String (m.applied.delayRms, 2)
                                                 : juce::String (m.applied.delayLms, 3);
        case colDelay:    return main ? "" : m.state.delayOn ? "ON" : "off";
        case colPolarity: return main ? "" : m.state.polarityOn ? "ON" : "off";
        case colPhase:    return main ? "" : m.state.phaseOn ? "ON" : "off";
        case colPan:      return main ? "" : ! m.canPan() ? "n/a" : m.panIsOn() ? "ON" : "off";
        case colLock:     return main ? "" : m.state.measureLocked ? "LOCK" : "-";
        case colIO:       return juce::String (m.numIn) + " > " + juce::String (m.numOut);
        default:          return {};
    }
}

juce::String ArrayLabEditor::buildReport() const
{
    juce::String s;
    const auto perBand = [] (const float* v, int decimals)
    {
        juce::String text;
        for (int c = 0; c < Clarity::numBands; ++c) text << (c > 0 ? "/" : "") << juce::String (v[c], decimals);
        return text;
    };
    s << "ArrayLab 1.8 | host: " << juce::PluginHostType().getHostDescription() << " | " << status.getText() << "\n";
    s << "all tracks delayed by " << juce::String (hub.sessionShiftMs(), 3) << " ms, main leads by " << juce::String (scene.leadMs, 1) << " ms, clarity " << juce::String (scene.clarity * 100.0, 0) << " %, balance " << juce::String (scene.balance * 100.0, 0) << " %";
    if (const auto found = hub.getBalance(); found.valid)
    {
        s << " | sum gains by register (63 Hz to 2 kHz)";
        for (double v : found.before) s << " " << juce::String (v, 1);
        s << " dB, left";
        for (double v : found.after) s << " " << juce::String (v, 1);
        s << ", give or take";
        for (double v : found.doubt) s << " " << juce::String (v, 2);
        s << " over " << found.stretches << " stretches";
    }
    s << "\n";
    if (const auto mix = hub.getMix(); mix.present || mix.inUse)
        s << "mix bus: " << (mix.present ? "there" : "gone") << (mix.heard ? ", heard" : ", not heard") << ", accounts for " << juce::String (100.0 * mix.explained, 0) << " %, runs " << juce::String (mix.offsetMs, 2)
          << " ms late, levels " << (mix.inUse ? "in use" : "not in use") << ", moved by " << juce::String (mix.movedDb, 1) << " dB\n";
    if (const auto c = hub.getCheck(); c.valid && c.hasImage)
        s << "image: sides against middle " << juce::String (c.widthBefore, 1) << " > " << juce::String (c.widthAfter, 1) << " dB, right against left " << juce::String (c.sideBefore, 1) << " > " << juce::String (c.sideAfter, 1) << " dB\n";
    s << "Mic\tGroup\tRole\tvs L\tvs C\tvs R\tLined up\tTo gain\tApplied\tDelay\tPolarity\tPhase\tPan\tLock\tIn>Out\tRate\tTimeline\tNote\n";
    for (auto& m : mics)
    {
        for (int c = colName; c <= colIO; ++c)
            s << cellText (m, c) << "\t";
        s << juce::String (m.sampleRate / 1000.0, 1) << "k\t" << (m.hasPlayhead ? (m.playing ? "playing" : "stopped") : "no timeline") << "\t" << m.applied.note;
        if (! main (m) && m.applied.ref >= 0 && m.results.curve[m.applied.ref].valid)
        {
            // How far the phase is trusted in the lows, mids and highs, for the reference in use.
            const auto& curve = m.results.curve[m.applied.ref];
            double sum[3] {}; int count[3] {};
            for (int b = 0; b < kFineBands; ++b) { const double f = bandFrequency (b); const int z = f < 250.0 ? 0 : f < 2000.0 ? 1 : 2; sum[z] += curve.trust[b]; ++count[z]; }
            s << "\ttrust lows " << juce::String (sum[0] / count[0], 2) << " mids " << juce::String (sum[1] / count[1], 2) << " highs " << juce::String (sum[2] / count[2], 2)
              << " ref " << m.applied.ref << " alignTo " << (int) m.state.alignTo << " taps " << m.applied.phaseTaps;
        }
        if (const auto& b = m.results.best; ! main (m) && b.valid)
            s << "\tbest " << juce::String (1000.0 * b.lag / m.sampleRate, 3) << "ms pol " << b.polarity << " sum asRecorded " << juce::String (b.asRecordedDb, 2)
              << " linedUp " << juce::String (b.gainDb, 2) << " holds " << m.results.stabilityWindows << "x +/-" << juce::String (1000.0 * m.results.stabilitySpread / m.sampleRate, 3) << "ms level " << juce::String (m.levelDb, 1) << (m.levelFromBus ? "dB(bus)" : "dB") << " turn " << juce::String (b.turnDeg, 0) << "deg@" << juce::String (b.turnPivotHz, 0) << "Hz " << juce::String (b.withTurnDb, 2) << " limit " << juce::String (b.limitDb, 2)
              << (b.measured ? (b.coarse ? " ON-ATTACKS-EXACTLY" : b.onAttacks ? " ON-ATTACKS" : " ON-WAVEFORM") : " NO-ARRIVAL") << " flipped " << juce::String (b.flippedDb, 2)
              << " ripple asRecorded " << juce::String (b.asRecordedRippleDb, 2) << " linedUp " << juce::String (b.rippleDb, 2)
              << " stay pol " << b.stay.polarity << " " << juce::String (b.stay.fullDb, 2) << "/" << juce::String (b.stay.rippleDb, 2)
              << " behind " << juce::String (1000.0 * b.behind.lag / m.sampleRate, 2) << "ms pol " << b.behind.polarity << " " << juce::String (b.behind.fullDb, 2) << "/" << juce::String (b.behind.rippleDb, 2)
              << (m.state.timeDifference ? " SPLIT" : "") << (m.results.sides.valid ? " sides L " + juce::String (1000.0 * m.results.sides.lag[0] / m.sampleRate, 3) + " R " + juce::String (1000.0 * m.results.sides.lag[1] / m.sampleRate, 3)
                                                                                          + "ms " + juce::String (m.results.sides.gainDb, 2) + "/" + juce::String (m.results.sides.togetherDb, 2) : juce::String())
              << " share " << juce::String (m.state.balanceShare, 2) << "/" << juce::String (m.state.clarityShare, 2)
              << " phase " << (m.state.phaseOn ? "ON " : "off ") << [&]
                 {
                     juce::String t;
                     for (double hz : { 63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0 })
                         t << juce::String (juce::roundToInt (-m.results.phaseTurns[(int) std::lround (bandPosition (hz))] * 180.0 / kPi)) << "/";
                     return m.results.phaseKnown ? t + "deg " + juce::String (m.results.phaseGainDb, 2) + "dB" : juce::String ("unknown");
                 }()
              << " cuts " << perBand (m.applied.clarityDb, 1) << " repeats " << perBand (b.repeats, 2)
              << " = " << juce::String (std::abs (1000.0 * b.lag / m.sampleRate) * 0.001 * speedOfSound (scene.tempC), 2) << "m"
              << " strategy " << (int) m.state.strategy << (b.adviseStay ? " ADVISES-STAY" : "") << " inUse " << (int) m.applied.inUse << (m.state.manualDelay ? " BY-HAND " + juce::String (m.state.manualDelayMs, 3) + "ms" : juce::String())
              << " others " << b.others << " asRecorded " << juce::String (b.othersAsRecordedDb, 2) << " linedUp " << juce::String (b.othersDb, 2)
              << " first " << juce::String (1000.0 * b.firstLag / m.sampleRate, 3) << "ms " << juce::String (b.firstGainDb, 2);
        // Claps, analysed apart: against main L, C and R, as lag in ms : claps : spread in ms.
        if (! main (m) && (m.results.clap[0].valid() || m.results.clap[1].valid() || m.results.clap[2].valid()))
        {
            s << "\tclaps";
            for (int r = 0; r < 3; ++r)
                if (const auto& c = m.results.clap[r]; c.valid())
                    s << " [" << r << "] " << juce::String (1000.0 * c.lag / m.sampleRate, 3) << "ms:" << c.count << ":" << juce::String (1000.0 * c.spread / m.sampleRate, 3)
                      << (c.polarity < 0 ? ":inv" : "") << ":" << juce::String (c.quality, 2);
        }
        if (! main (m) && m.results.numOptions > 0)
        {
            s << "\toptions";
            for (int i = 0; i < m.results.numOptions; ++i)
            {
                const auto& o = m.results.options[i];
                s << " " << juce::String (1000.0 * o.lag / m.sampleRate, 2) << "ms:" << (o.polarity < 0 ? "inv:" : "") << juce::String (o.gainDb, 2) << "+" << juce::String (o.bonusDb, 2)
                  << "-" << juce::String (o.rippleDb, 2) << (o.kind == 1 ? "s" : o.kind == 2 ? "b" : o.kind == 3 ? "h" : o.pinned ? "a" : "w") << (o.coarse ? "!" : "");
            }
        }
        for (int r = 0; r < kNumRefs; ++r)
            if (const auto& v = m.results.vsRight[r]; v.valid && ! main (m))
            {
                s << "\t[R" << r << "] snr " << juce::String (v.snr, 1) << (v.coarse ? " coarse" : "") << " peaks";
                for (int p = 0; p < juce::jmin (3, v.numPeaks); ++p) s << " " << juce::String (1000.0 * v.peaks[p].lag / m.sampleRate, 2) << "ms:" << juce::String (v.peaks[p].value, 2) << ":" << juce::String (v.peaks[p].gainDb, 1) << "dB";
            }
        for (int r = 0; r < kNumRefs; ++r)
            if (const auto& v = m.results.vs[r]; v.valid && ! main (m))
            {
                s << "\t[" << r << "] snr " << juce::String (v.snr, 1) << " cluster " << juce::String (v.clusterRatio, 1) << "@" << juce::String (1000.0 * v.clusterLag / m.sampleRate, 2) << "ms"
                  << (v.focused ? " focused" : "") << (v.coarse ? " coarse" : "") << " frames " << v.frames;
                if (r < 3 && m.results.attacks[r].count > 0)
                {
                    s << " attacks";
                    for (int k = 0; k < m.results.attacks[r].count; ++k)
                        s << " " << juce::String (1000.0 * m.results.attacks[r].found[k].lag / m.sampleRate, 2) << "ms:" << juce::String (m.results.attacks[r].found[k].score, 1) << ":" << juce::String (m.results.attacks[r].found[k].height, 1);
                }
                s << " peaks";
                for (int p = 0; p < v.numPeaks; ++p) s << " " << juce::String (1000.0 * v.peaks[p].lag / m.sampleRate, 2) << "ms:" << juce::String (v.peaks[p].value, 2) << ":" << juce::String (v.peaks[p].gainDb, 1) << "dB";
            }
        s << "\n";
    }
    return s;
}

void ArrayLabEditor::paint (juce::Graphics& g) { g.fillAll (ui::bg); }

/** Left and right arrows nudge the selected microphone's delay by one sample (ten with shift). */
bool ArrayLabEditor::keyPressed (const juce::KeyPress& key)
{
    const int direction = key.isKeyCode (juce::KeyPress::leftKey) ? -1 : key.isKeyCode (juce::KeyPress::rightKey) ? 1 : 0;
    if (direction == 0)
        return false;
    for (auto& m : mics)
        if (m.index == selected && view != viewListen && isMic (m.state.role) && m.sampleRate > 0.0)
        {
            // The delay becomes the user's own, starting from the one in use.
            auto state = hub.getMic (selected);
            const double step = direction * (key.getModifiers().isShiftDown() ? 10.0 : 1.0) * 1000.0 / m.sampleRate;
            const bool linked = m.numOut != 2 && m.applied.split; // this track carries one side, the settings hold both
            state.manualDelayMs = (linked ? (state.manualDelay ? state.manualDelayMs : m.applied.autoSideMs[0]) : m.applied.delayLms) + step;
            state.manualDelayRMs = (linked ? (state.manualDelay ? state.manualDelayRMs : m.applied.autoSideMs[1]) : m.applied.delayRms) + step;
            state.manualDelay = true;
            hub.setMic (selected, state);
            timerCallback();
            return true;
        }
    return false;
}

void ArrayLabEditor::resized()
{
    auto area = getLocalBounds().reduced (12, 10);
    auto top = area.removeFromTop (32);
    title.setBounds (top.removeFromLeft (108));
    for (auto* t : { &mixTab, &stageTab, &detailTab, &checkTab, &listenTab }) t->setBounds (top.removeFromLeft (74));
    moreButton.setBounds (top.removeFromRight (64));
    top.removeFromRight (8);
    bypassButton.setBounds (top.removeFromRight (96));
    top.removeFromRight (12);
    for (int i = 2; i >= 0; --i) shotButtons[i].setBounds (top.removeFromRight (34));
    top.removeFromRight (12);
    status.setBounds (top);

    area.removeFromTop (8);
    auto second = area.removeFromTop (34);
    analyseButton.setBounds (second.removeFromLeft (130));
    second.removeFromLeft (6);
    clapButton.setBounds (second.removeFromLeft (80));
    second.removeFromLeft (6);
    resetButton.setBounds (second.removeFromLeft (112));
    second.removeFromLeft (10);
    if (scene.numGroups > 1) { groupBox.setBounds (second.removeFromRight (150).reduced (0, 3)); second.removeFromRight (8); }
    hint.setBounds (second);

    area.removeFromTop (8);
    inspector.setVisible (view != viewListen);
    if (view != viewListen)
    {
        inspector.setBounds (area.removeFromRight (336));
        area.removeFromRight (8);
    }
    for (auto* v : std::initializer_list<juce::Component*> { &stage, &stripView, &checkView, &detailView, &listenView }) v->setBounds (area);
}
