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
    : AudioProcessorEditor (p), proc (p), hub (p.hub()), stage (p.hub()), inspector (p.hub()), detailView (p.hub()), stripView (p.hub())
{
    setLookAndFeel (&look);
    selected = proc.slot();

    title.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, ui::text);
    status.setColour (juce::Label::textColourId, ui::dim);
    status.setFont (juce::FontOptions (13.0f));
    status.setJustificationType (juce::Justification::centredRight);
    hint.setColour (juce::Label::textColourId, ui::warn);
    hint.setFont (juce::FontOptions (13.5f));
    for (auto* c : { (juce::Component*) &title, (juce::Component*) &status, (juce::Component*) &hint, (juce::Component*) &analyseButton,
                     (juce::Component*) &resetButton, (juce::Component*) &stageTab, (juce::Component*) &alignTab, (juce::Component*) &checkTab, (juce::Component*) &checkView, (juce::Component*) &detailTab, (juce::Component*) &detailView, (juce::Component*) &stripView, (juce::Component*) &exportButton, (juce::Component*) &addGroupButton,
                     (juce::Component*) &copyButton, (juce::Component*) &lockButton, (juce::Component*) &bypassButton, (juce::Component*) &groupBox,
                     (juce::Component*) &stage, (juce::Component*) &inspector, (juce::Component*) &table })
        addAndMakeVisible (c);

    analyseButton.onClick = [this] { if (hub.isAnalysing()) hub.stopAnalysis(); else hub.startAnalysis(); timerCallback(); };
    // Claps: an analysis of its own, kept beside the music's and applied to nothing by itself.
    addAndMakeVisible (clapButton);
    clapButton.setTooltip ("Analyse claps, apart from the music: press, then play the part of the take where someone clapped at each instrument's place. "
                           "What the claps say of each microphone is shown beside what the music gave (Measure column, and the panel on the right). "
                           "Nothing is changed: to use a clap's delay, choose Claps in the Treat menu of the strip.");
    clapButton.onClick = [this] { if (hub.isClapping()) hub.stopClaps(); else hub.startClaps(); timerCallback(); };
    resetButton.onClick = [this] { hub.resetAnalysis(); timerCallback(); };
    lockButton.onClick = [this] { hub.setAllLocked (lockButton.getButtonText() == "Lock all"); timerCallback(); };
    bypassButton.onClick = [this] { hub.setBypassed (bypassButton.getToggleState()); };
    copyButton.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (buildReport()); };
    addGroupButton.onClick = [this]
    {
        auto sc = hub.getScene();
        if (sc.numGroups < kMaxGroups) { ++sc.numGroups; hub.setScene (sc); }
    };
    groupBox.onChange = [this] { groupFilter = groupBox.getSelectedId() - 2; timerCallback(); };

    for (auto* t : { &stageTab, &alignTab, &detailTab, &checkTab })
    {
        t->setClickingTogglesState (true);
        t->setRadioGroupId (1);
        t->setColour (juce::TextButton::buttonOnColourId, ui::accent.withAlpha (0.55f));
    }
    stageTab.setConnectedEdges (juce::Button::ConnectedOnRight);
    alignTab.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    detailTab.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    checkTab.setConnectedEdges (juce::Button::ConnectedOnLeft);
    stageTab.onClick = [this] { showView (0); };
    alignTab.onClick = [this] { showView (1); };
    checkTab.onClick = [this] { showView (2); };
    detailTab.onClick = [this] { showView (3); };
    checkView.onRefine = [this] { hub.startRefine(); };
    checkView.onClearRefine = [this] { hub.clearRefine(); };
    checkView.onMatch = [this] (bool on) { hub.setMatchLevel (on); };
    alignTab.setToggleState (true, juce::dontSendNotification);

    stage.onSelect = [this] (int slot) { select (slot); };
    stripView.onSelect = [this] (int slot) { if (slot != selected) select (slot); };

    // A, B, C: three complete sets of settings to compare by ear.
    for (int i = 0; i < 3; ++i)
    {
        auto& b = shotButtons[i];
        b.setClickingTogglesState (true);
        b.setRadioGroupId (21);
        b.setColour (juce::TextButton::buttonOnColourId, ui::warn.darker (0.3f));
        b.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
        b.onClick = [this, i] { hub.recallSnapshot (i); timerCallback(); };
        addAndMakeVisible (b);
    }

    exportButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Save the session sheet", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ArrayLab session.txt"), "*.txt");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
                              {
                                  if (const auto file = fc.getResult(); file != juce::File())
                                      file.replaceWithText (buildReport());
                              });
    };
    setWantsKeyboardFocus (true);

    auto& h = table.getHeader();
    h.addColumn ("Mic", colName, 120);
    h.addColumn ("Group", colGroup, 60);
    h.addColumn ("Role", colRole, 66);
    h.addColumn ("vs L (ms)", colL, 66);
    h.addColumn ("vs C (ms)", colC, 66);
    h.addColumn ("vs R (ms)", colR, 66);
    h.addColumn ("Sure", colConf, 40);
    h.addColumn ("To gain", colGain, 62);
    h.addColumn ("Applied (ms)", colApplied, 110);
    h.addColumn ("Delay", colDelay, 46);
    h.addColumn ("Polarity", colPolarity, 58);
    h.addColumn ("Phase", colPhase, 48);
    h.addColumn ("Pan", colPan, 44);
    h.addColumn ("Lock", colLock, 50);
    table.setColour (juce::ListBox::backgroundColourId, ui::panel);
    table.setRowHeight (24);
    table.setVisible (false);
    checkView.setVisible (false);
    detailView.setVisible (false);
    stage.setVisible (false);
    view = 1; // the strips are the working view

    setResizable (true, true);
    setResizeLimits (1280, 560, 2600, 1800);
    setSize (1400, 800);
    startTimerHz (10);
    timerCallback();
}

ArrayLabEditor::~ArrayLabEditor()
{
    stopTimer();
    hub.setCheck (false, -1);
    hub.setDetailFocus (-1, 0);
    setLookAndFeel (nullptr);
}

void ArrayLabEditor::select (int slot)
{
    selected = slot;
    timerCallback();
}

void ArrayLabEditor::showView (int which)
{
    view = which;
    stage.setVisible (which == 0);
    stripView.setVisible (which == 1);
    checkView.setVisible (which == 2);
    detailView.setVisible (which == 3);
    inspector.setView (which);
    timerCallback();
}

void ArrayLabEditor::timerCallback()
{
    mics = hub.snapshot();
    scene = hub.getScene();

    bool found = false, anyMain = false, anyPlaying = false, anyResult = false, anyTimeline = false, allLocked = true, anyOther = false;
    for (auto& m : mics)
    {
        found |= m.index == selected;
        anyMain |= isMain (m.state.role);
        anyPlaying |= m.playing;
        anyTimeline |= m.hasPlayhead;
        anyResult |= m.results.any();
        if (! isMain (m.state.role)) { anyOther = true; allLocked &= m.state.measureLocked; }
    }
    if (! found) selected = proc.slot();

    rows.clearQuick();
    for (auto& m : mics)
        if (groupFilter < 0 || m.state.group == groupFilter)
            rows.add (m);

    if (groupBox.getNumItems() != scene.numGroups + 1 || ! groupBox.isPopupActive())
    {
        groupBox.clear (juce::dontSendNotification);
        groupBox.addItem ("All groups", 1);
        for (int g = 0; g < scene.numGroups; ++g) groupBox.addItem (scene.groupNames[g], g + 2);
        groupBox.setSelectedId (groupFilter + 2, juce::dontSendNotification);
    }
    addGroupButton.setEnabled (scene.numGroups < kMaxGroups);

    const bool analysing = hub.isAnalysing();
    analyseButton.setButtonText (analysing ? "Stop   " + timeText (hub.analysedSeconds()) : "Analyze");
    analyseButton.setColour (juce::TextButton::buttonColourId, analysing ? ui::bad.darker (0.3f) : ui::accent.darker (0.5f));
    const bool clapping = hub.isClapping();
    clapButton.setButtonText (clapping ? "Stop  " + juce::String (hub.clapsHeard()) : "Claps");
    clapButton.setColour (juce::TextButton::buttonColourId, clapping ? ui::bad.darker (0.3f) : ui::panel2);
    bypassButton.setToggleState (hub.bypassed(), juce::dontSendNotification);
    lockButton.setButtonText (anyOther && allLocked ? "Unlock all" : "Lock all");
    lockButton.setEnabled (anyOther);

    status.setText (juce::String (mics.size()) + (mics.size() == 1 ? " mic linked" : " mics linked")
                        + "   |   " + (anyPlaying ? "playing" : "stopped")
                        + (anyResult && ! analysing ? "   |   analysis kept" : ""),
                    juce::dontSendNotification);

    juce::String h;
    if (! anyMain)                          h = "Start here: select the track of your main pair and set its Role to Main pair (stereo track), or Main L / Main R / Main C on mono tracks.";
    else if (clapping)                      h = anyPlaying ? "Listening for claps: " + juce::String (hub.clapsHeard()) + " heard at the main array so far. Play the claps made at each instrument's place, then press Stop. Nothing is applied."
                                                           : juce::String ("Waiting for playback: play the part of the take where someone clapped at each instrument's place.");
    else if (analysing && ! anyPlaying)     h = anyTimeline ? "Waiting for playback: press play on a passage where everyone is heard." : "Waiting for playback (the host has not sent a timeline position yet).";
    else if (analysing)                     h = "Analysing the music... let it run 20 seconds or more, then press Stop. Nothing is applied until you stop.";
    else if (! anyResult)                   h = "Press Analyze, then play the music. The result stays until you press Reset analysis.";
    else
    {
        // Point out a microphone the analysis could not place.
        for (auto& m : mics)
            if (! isMain (m.state.role) && m.state.enabled && m.results.best.valid && ! m.results.best.measured && ! m.state.manualDelay)
            {
                h = m.state.name + ": no clear arrival against the main array. Analyse a longer passage while it plays, or set its delay by hand on its strip.";
                break;
            }
        if (h.isEmpty() && hub.sessionShiftMs() > 0.0)
            h = "Every track is delayed by " + juce::String (hub.sessionShiftMs(), 2) + " ms, so that a mic arriving after the main array can be lined up.";
    }
    hint.setText (h, juce::dontSendNotification);

    juce::String focusName = "the selected microphone";
    bool focusIsMain = false;
    for (auto& m : mics) if (m.index == selected) { focusName = m.state.name; focusIsMain = isMain (m.state.role); }
    hub.setCheck (view == 2, checkView.focusOnSelected() && ! focusIsMain ? selected : -1);
    if (view == 2)
    {
        // The two microphones behind each of the worst bumps and dips, by name.
        const auto check = hub.getCheck();
        juce::StringArray culprits;
        const auto nameOf = [&] (int slot) { for (auto& m : mics) if (m.index == slot) return m.state.name; return juce::String(); };
        for (int i = 0; i < check.numIssues; ++i)
            culprits.add (check.issues[i].slotA >= 0 && check.issues[i].slotB >= 0 ? nameOf (check.issues[i].slotA) + " + " + nameOf (check.issues[i].slotB) : juce::String());
        checkView.update (check, focusIsMain ? "(select a spot on the Stage or Align view)" : focusName, anyPlaying, hub.bypassed(), hub.matchLevel(), culprits);
    }

    const MicInfo* shown = nullptr;
    for (auto& m : mics) if (m.index == selected) shown = &m;
    hub.setDetailFocus (view == 3 && shown != nullptr && ! focusIsMain ? selected : -1, detailView.shownRef());
    if (view == 3)
        detailView.update (shown, scene, hub.getDetail());

    for (int i = 0; i < 3; ++i) shotButtons[i].setToggleState (hub.activeShot() == i, juce::dontSendNotification);
    if (view == 1)
        stripView.update (mics, scene, selected, groupFilter);

    stage.update (mics, scene, selected, groupFilter);
    inspector.update (mics, scene, selected);
    table.updateContent();
    table.repaint();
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
    s << "ArrayLab 1.6 | host: " << juce::PluginHostType().getHostDescription() << " | " << status.getText() << "\n";
    s << "all tracks delayed by " << juce::String (hub.sessionShiftMs(), 3) << " ms, main leads by " << juce::String (scene.leadMs, 1) << " ms, clarity " << juce::String (scene.clarity * 100.0, 0) << " %, balance " << juce::String (scene.balance * 100.0, 0) << " %";
    if (const auto found = hub.getBalance(); found.valid)
    {
        s << " | sum gains by register (63 Hz to 2 kHz)";
        for (double v : found.before) s << " " << juce::String (v, 1);
        s << " dB, left";
        for (double v : found.after) s << " " << juce::String (v, 1);
    }
    s << "\n";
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
              << " linedUp " << juce::String (b.gainDb, 2) << " holds " << m.results.stabilityWindows << "x +/-" << juce::String (1000.0 * m.results.stabilitySpread / m.sampleRate, 3) << "ms level " << juce::String (m.state.mixLevelDb, 1) << "dB turn " << juce::String (b.turnDeg, 0) << "deg@" << juce::String (b.turnPivotHz, 0) << "Hz " << juce::String (b.withTurnDb, 2) << " limit " << juce::String (b.limitDb, 2)
              << (b.measured ? (b.coarse ? " ON-ATTACKS-EXACTLY" : b.onAttacks ? " ON-ATTACKS" : " ON-WAVEFORM") : " NO-ARRIVAL") << " flipped " << juce::String (b.flippedDb, 2)
              << " ripple asRecorded " << juce::String (b.asRecordedRippleDb, 2) << " linedUp " << juce::String (b.rippleDb, 2)
              << " stay pol " << b.stay.polarity << " " << juce::String (b.stay.fullDb, 2) << "/" << juce::String (b.stay.rippleDb, 2)
              << " behind " << juce::String (1000.0 * b.behind.lag / m.sampleRate, 2) << "ms pol " << b.behind.polarity << " " << juce::String (b.behind.fullDb, 2) << "/" << juce::String (b.behind.rippleDb, 2)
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

void ArrayLabEditor::paintRowBackground (juce::Graphics& g, int row, int, int, bool)
{
    if (juce::isPositiveAndBelow (row, rows.size()) && rows.getReference (row).index == selected)
        g.fillAll (ui::accent.withAlpha (0.22f));
}

void ArrayLabEditor::paintCell (juce::Graphics& g, int row, int column, int w, int h, bool)
{
    if (! juce::isPositiveAndBelow (row, rows.size())) return;
    const auto& m = rows.getReference (row);
    const auto text = cellText (m, column);
    auto colour = ui::text;
    if (column == colName)  colour = ui::micColour (m.state.colour, m.state.group);
    if (column == colConf) colour = text == "yes" ? ui::good : text == "NO" ? ui::bad : ui::dim;
    if (column >= colDelay && column <= colPan) colour = text == "ON" ? ui::good : ui::dim;
    if (column == colLock) colour = text == "LOCK" ? ui::warn : ui::dim;
    if (column == colGain) colour = m.results.best.worthwhile() ? ui::good : ui::dim;
    g.setColour (colour);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (text, 6, 0, w - 8, h, juce::Justification::centredLeft, true);
}

void ArrayLabEditor::cellClicked (int row, int column, const juce::MouseEvent&)
{
    if (! juce::isPositiveAndBelow (row, rows.size())) return;
    const int slot = rows.getReference (row).index;
    if (column >= colDelay && column <= colLock && ! isMain (rows.getReference (row).state.role))
    {
        auto m = hub.getMic (slot);
        if (column == colDelay)    m.delayOn = ! m.delayOn;
        if (column == colPolarity) m.polarityOn = ! m.polarityOn;
        if (column == colPhase)    m.phaseOn = ! m.phaseOn;
        if (column == colPan)      { if (rows.getReference (row).isStereoPair()) m.pairPanOn = ! m.pairPanOn; else m.panOn = ! m.panOn; }
        if (column == colLock)     m.measureLocked = ! m.measureLocked;
        hub.setMic (slot, m);
    }
    select (slot);
}

void ArrayLabEditor::paint (juce::Graphics& g) { g.fillAll (ui::bg); }

/** Left and right arrows nudge the selected microphone's delay by one sample (ten with shift). */
bool ArrayLabEditor::keyPressed (const juce::KeyPress& key)
{
    const int direction = key.isKeyCode (juce::KeyPress::leftKey) ? -1 : key.isKeyCode (juce::KeyPress::rightKey) ? 1 : 0;
    if (direction == 0)
        return false;
    for (auto& m : mics)
        if (m.index == selected && ! isMain (m.state.role) && m.sampleRate > 0.0)
        {
            // The delay becomes the user's own, starting from the one in use.
            auto state = hub.getMic (selected);
            state.manualDelayMs = (std::abs (m.applied.delayLms) >= std::abs (m.applied.delayRms) ? m.applied.delayLms : m.applied.delayRms)
                                  + direction * (key.getModifiers().isShiftDown() ? 10.0 : 1.0) * 1000.0 / m.sampleRate;
            state.manualDelay = true;
            hub.setMic (selected, state);
            timerCallback();
            return true;
        }
    return false;
}

void ArrayLabEditor::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto top = area.removeFromTop (32);
    title.setBounds (top.removeFromLeft (100));
    analyseButton.setBounds (top.removeFromLeft (116));
    top.removeFromLeft (6);
    clapButton.setBounds (top.removeFromLeft (70));
    top.removeFromLeft (6);
    resetButton.setBounds (top.removeFromLeft (110));
    top.removeFromLeft (6);
    lockButton.setBounds (top.removeFromLeft (80));
    top.removeFromLeft (10);
    bypassButton.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (6);
    for (auto& b : shotButtons) b.setBounds (top.removeFromLeft (30));
    exportButton.setBounds (top.removeFromRight (64));
    top.removeFromRight (6);
    copyButton.setBounds (top.removeFromRight (100));
    top.removeFromRight (10);
    addGroupButton.setBounds (top.removeFromRight (70));
    top.removeFromRight (6);
    groupBox.setBounds (top.removeFromRight (130));
    top.removeFromRight (12);
    checkTab.setBounds (top.removeFromRight (60));
    detailTab.setBounds (top.removeFromRight (60));
    stageTab.setBounds (top.removeFromRight (56));
    alignTab.setBounds (top.removeFromRight (56));

    auto second = area.removeFromTop (26);
    status.setBounds (second.removeFromRight (300));
    hint.setBounds (second);
    area.removeFromTop (2);
    inspector.setBounds (area.removeFromRight (350));
    area.removeFromRight (8);
    stage.setBounds (area);
    table.setBounds (area);
    stripView.setBounds (area);
    checkView.setBounds (area);
    detailView.setBounds (area);
}
