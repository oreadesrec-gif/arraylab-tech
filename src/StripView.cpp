#include "StripView.h"

using namespace arraylab;

namespace
{
juce::String signedDb (double v)
{
    if (std::abs (v) < 0.05) v = 0.0;
    return juce::String (v >= 0.0 ? "+" : "") + juce::String (v, 1) + " dB";
}
}

//==============================================================================
class StripView::Row : public juce::Component
{
public:
    Row (Hub& h, std::function<void (int)> select) : hub (h), onSelect (std::move (select))
    {
        for (auto* l : { &name, &gain, &steady })
        {
            l->setInterceptsMouseClicks (false, false);
            l->setFont (juce::FontOptions (14.0f));
            addAndMakeVisible (*l);
        }
        steady.setFont (juce::FontOptions (12.5f));

        const auto bar = [this] (juce::Slider& s, double lo, double hi, double step, const juce::String& suffix)
        {
            s.setSliderStyle (juce::Slider::LinearBar);
            s.setRange (lo, hi, step);
            s.setTextValueSuffix (suffix);
            s.setColour (juce::Slider::trackColourId, ui::accent.withAlpha (0.35f));
            s.setColour (juce::Slider::backgroundColourId, ui::panel2);
            addAndMakeVisible (s);
        };
        bar (delay, -20.0, 200.0, 0.001, " ms"); // below zero: a mic advanced, by delaying every other track
        bar (rotation, -180.0, 180.0, 1.0, juce::String::fromUTF8 (" \xc2\xb0"));
        delay.setNumDecimalPlacesToDisplay (3);
        // A delay is also a distance: the way sound goes in that time, at the session's temperature.
        // Either can be typed: "3.5 m" sets the delay sound takes over three and a half metres.
        delay.setTextValueSuffix ({}); // both units are written out below
        delay.textFromValueFunction = [this] (double ms) { return juce::String (ms, 3) + " ms  " + juce::String (std::abs (ms) * metresPerMs, 2) + " m"; };
        delay.valueFromTextFunction = [this] (const juce::String& typed)
        {
            const auto text = typed.trim().toLowerCase();
            const double number = text.getDoubleValue();
            return text.endsWith ("m") && ! text.contains ("ms") ? number / metresPerMs : number;
        };

        // The delay shown is the one applied. Move it, or type a value, and it is yours: the
        // analysis no longer decides it until Auto is pressed again.
        const auto byHand = [this] (double ms) { edit ([ms] (MicState& m) { m.manualDelay = true; m.manualDelayMs = ms; m.delayOn = true; }); };
        delay.onValueChange = [this, byHand] { byHand (delay.getValue()); };
        rotation.onValueChange = [this] { edit ([this] (MicState& m) { m.phaseRotationDeg = rotation.getValue(); m.phaseTrimMs = 0.0; }); };
        // How the microphone is treated: the analysis's choice, one of the three ways, or by hand.
        automatic.onClick = [this, byHand]
        {
            juce::PopupMenu menu;
            const bool free = ! manual;
            menu.addItem (1, "Automatic:  line it up, unless the sum is the poorer for it", true, free && strategy == Strategy::automatic);
            menu.addSeparator();
            menu.addItem (2, "Align:  delay it to where its sound reaches the main array", true, free && strategy == Strategy::align);
            menu.addItem (3, "Behind:  a few milliseconds later, the main array leads and the two no longer comb", true, free && strategy == Strategy::behind);
            menu.addItem (4, "Phase only:  no delay; its polarity, and the phase turn if you use it", true, free && strategy == Strategy::phaseOnly);
            menu.addSeparator();
            menu.addItem (5, "By hand:  hold the delay at " + juce::String (shown, 3) + " ms (drag or type to change it)", true, manual);
            if (hasClap)
                menu.addItem (6, "Claps:  hold it where the claps put it, " + juce::String (clapMs, 3) + " ms (" + juce::String (std::abs (clapMs) * metresPerMs, 2) + " m)",
                              true, manual && std::abs (shown - clapMs) < 0.0005);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&automatic),
                                [safe = juce::Component::SafePointer<Row> (this), byHand] (int choice)
                                {
                                    if (safe == nullptr || choice == 0) return;
                                    if (choice == 5) { byHand (safe->shown); return; }
                                    if (choice == 6) { byHand (safe->clapMs); return; }
                                    const auto wanted = choice == 2 ? Strategy::align : choice == 3 ? Strategy::behind : choice == 4 ? Strategy::phaseOnly : Strategy::automatic;
                                    safe->edit ([wanted] (MicState& m) { m.manualDelay = false; m.offsetMs = 0.0; m.strategy = wanted; });
                                });
        };
        addAndMakeVisible (automatic);

        for (auto* b : { &on, &flip, &solo, &lock, &byFreq, &delayIn, &polarityIn, &rotationIn })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (*b);
        }

        // One bypass per function: each keeps its value while it is out.
        for (auto* b : { &delayIn, &polarityIn, &rotationIn })
            b->setColour (juce::TextButton::buttonOnColourId, ui::good.darker (0.5f));
        delayIn.onClick = [this] { edit ([this] (MicState& m) { m.delayOn = delayIn.getToggleState(); }); };
        polarityIn.onClick = [this] { edit ([this] (MicState& m) { m.polarityOn = polarityIn.getToggleState(); }); };
        rotationIn.onClick = [this] { edit ([this] (MicState& m) { m.rotationOn = rotationIn.getToggleState(); }); };

        // What the analysis measured: the phase turn that makes the sum fullest. A click uses it.
        measured.onClick = [this]
        {
            edit ([this] (MicState& m)
            {
                m.phaseRotationDeg = suggested;
                m.phasePivotHz = suggestedPivot;
                m.rotationOn = true;
                // The touch of delay it was found with: part of the turn, or folded into a delay set by hand.
                if (m.manualDelay) { m.manualDelayMs += suggestedTrim - m.phaseTrimMs; m.phaseTrimMs = 0.0; }
                else               m.phaseTrimMs = suggestedTrim;
            });
        };
        addAndMakeVisible (measured);
        // Phase corrected band by band from the analysis, on top of the rotation.
        byFreq.setColour (juce::TextButton::buttonOnColourId, ui::accent.darker (0.2f));
        byFreq.onClick = [this] { edit ([this] (MicState& m) { m.phaseOn = byFreq.getToggleState(); }); };
        on.setColour (juce::TextButton::buttonOnColourId, ui::good.darker (0.5f));
        flip.setColour (juce::TextButton::buttonOnColourId, ui::warn.darker (0.3f));
        solo.setColour (juce::TextButton::buttonOnColourId, ui::accent.darker (0.2f));
        lock.setColour (juce::TextButton::buttonOnColourId, ui::warn.darker (0.5f));
        on.onClick = [this] { edit ([this] (MicState& m) { m.enabled = on.getToggleState(); }); };
        flip.onClick = [this] { edit ([] (MicState& m) { m.flip = ! m.flip; }); };
        lock.onClick = [this] { edit ([this] (MicState& m) { m.measureLocked = lock.getToggleState(); }); };
        solo.onClick = [this] { hub.setSolo (hub.solo() == slot ? -1 : slot); };

        // One sample at a time, for setting a delay by ear while the music plays.
        minus.onClick = [this, byHand] { byHand (shown - 1000.0 / juce::jmax (1.0, rate)); };
        plus.onClick = [this, byHand] { byHand (shown + 1000.0 / juce::jmax (1.0, rate)); };
        addAndMakeVisible (minus);
        addAndMakeVisible (plus);
    }

    void update (const MicInfo& info, bool isSelected, int soloSlot, double speedOfSoundHere)
    {
        const juce::ScopedValueSetter<bool> guard (refreshing, true);
        slot = info.index;
        rate = info.sampleRate;
        selected = isSelected;
        colour = ui::micColour (info.state.colour, info.state.group);
        const auto& m = info.state;
        const auto& a = info.applied;
        const bool main = isMain (m.role);

        name.setText (m.name, juce::dontSendNotification);
        name.setColour (juce::Label::textColourId, isSelected ? ui::text : colour);
        for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &delay, (juce::Component*) &minus, (juce::Component*) &plus,
                                    (juce::Component*) &flip, (juce::Component*) &rotation, (juce::Component*) &measured, (juce::Component*) &byFreq,
                                    (juce::Component*) &delayIn, (juce::Component*) &polarityIn, (juce::Component*) &rotationIn,
                                    (juce::Component*) &automatic, (juce::Component*) &steady,
                                    (juce::Component*) &solo, (juce::Component*) &lock })
            c->setVisible (! main);

        if (main)
        {
            gain.setText ("reference", juce::dontSendNotification);
            gain.setColour (juce::Label::textColourId, ui::dim);
            repaint();
            return;
        }

        const auto& best = info.results.best;
        const bool lined = a.linedUp && ! a.manual;
        strategy = m.strategy;
        // What the sum gains by the way the microphone is treated, against the way it was recorded.
        const bool aligned = a.inUse == Strategy::align;
        const double gained = aligned ? best.improvementDb() : a.useDb - best.asRecordedDb;
        gain.setText (best.valid && (best.measured || ! aligned) && ! a.manual ? signedDb (gained) : juce::String ("-"), juce::dontSendNotification);
        gain.setColour (juce::Label::textColourId, lined && gained >= Benefit::worthwhileDb ? ui::good : ui::dim);

        on.setToggleState (m.enabled, juce::dontSendNotification);
        shown = std::abs (a.delayLms) >= std::abs (a.delayRms) ? a.delayLms : a.delayRms;
        manual = m.manualDelay;
        offset = ! manual && std::abs (m.offsetMs) > 1.0e-6; // nudged in an earlier version, which kept it as an offset
        metresPerMs = 0.001 * speedOfSoundHere;
        if (! delay.isMouseButtonDown (true) && ! delay.hasKeyboardFocus (true))
        {
            delay.setValue (shown, juce::dontSendNotification);
            delay.updateText(); // the same delay is another distance when the temperature changes
        }
        // Always the user's to move, measured or not.
        const bool usable = m.enabled && m.delayOn;
        delay.setEnabled (usable);
        minus.setEnabled (usable);
        plus.setEnabled (usable);
        delay.setColour (juce::Slider::trackColourId, (manual ? ui::warn : ui::accent).withAlpha (0.35f));
        delay.setTooltip (manual ? (a.hasAuto ? "Set by hand. The analysis reads " + juce::String (a.autoDelayMs, 3) + " ms: Auto returns to it."
                                              : juce::String ("Set by hand."))
                                 : "Drag, or double-click to type a value, to set this delay by hand.");
        automatic.setButtonText (manual ? "Hand" : m.strategy == Strategy::align ? "Align" : m.strategy == Strategy::behind ? "Behind" : m.strategy == Strategy::phaseOnly ? "Phase"
                                                 : offset ? "Auto+" : "Auto");
        automatic.setColour (juce::TextButton::buttonColourId, manual || offset ? ui::warn.darker (0.4f) : m.strategy == Strategy::automatic ? ui::good.darker (0.5f) : ui::accent.darker (0.4f));
        automatic.setTooltip (manual ? juce::String ("The delay is set by hand. Click to choose how this microphone is treated.")
                              : offset ? "Automatic, plus " + juce::String (m.offsetMs, 3) + " ms nudged in an earlier version: choosing any line of the menu drops that offset."
                              : m.strategy == Strategy::automatic ? juce::String ("Automatic: lined up, unless the sum is clearly the poorer for it. Click for the other ways: Align, Behind, Phase only, By hand.")
                              : m.strategy == Strategy::align ? juce::String ("Align: delayed to where its sound reaches the main array. Click to change.")
                              : m.strategy == Strategy::behind ? juce::String ("Behind: a few milliseconds after its arrival; the main array leads. Click to change.")
                                                               : juce::String ("Phase only: not delayed; its polarity and phase are set. Click to change."));
        automatic.setEnabled (m.enabled);
        flip.setToggleState (a.polarity < 0, juce::dontSendNotification);
        flip.setEnabled (m.enabled && m.polarityOn);
        delayIn.setToggleState (m.delayOn, juce::dontSendNotification);
        polarityIn.setToggleState (m.polarityOn, juce::dontSendNotification);
        rotationIn.setToggleState (m.rotationOn, juce::dontSendNotification);
        rotation.setEnabled (m.enabled && m.rotationOn);
        for (auto* b : { &delayIn, &polarityIn, &rotationIn, &byFreq }) b->setEnabled (m.enabled);
        if (! rotation.isMouseButtonDown (true) && ! rotation.hasKeyboardFocus (true))
            rotation.setValue (m.phaseRotationDeg, juce::dontSendNotification);
        rotation.setTooltip ("Phase turn, read at " + juce::String (juce::roundToInt (m.phasePivotHz)) + " Hz. Above zero the lows are turned and the highs left alone; below zero, the reverse. "
                             "An all-pass stage: no latency, nothing rings before a note.");
        // The turn the analysis found, and what it would add to the sum.
        suggested = a.suggestedRotationDeg;
        suggestedPivot = a.suggestedPivotHz;
        suggestedTrim = a.suggestedTrimMs;
        const bool hasPhase = a.hasSuggestedRotation;
        const auto degrees = juce::String (juce::roundToInt (suggested)) + juce::String::fromUTF8 ("\xc2\xb0");
        measured.setEnabled (hasPhase && m.enabled);
        measured.setButtonText (hasPhase ? degrees : juce::String ("-"));
        measured.setTooltip (! hasPhase ? juce::String()
                             : std::abs (suggested) < 0.5 ? juce::String ("The analysis finds no phase turn worth using here.")
                             : "A turn of " + degrees + " at " + juce::String (juce::roundToInt (suggestedPivot)) + " Hz, with the delay moved by " + juce::String (suggestedTrim, 3)
                                   + " ms, takes this mic's sum with the main array from " + signedDb (best.gainDb) + " to " + signedDb (best.withTurnDb) + ". Click to use it.");
        byFreq.setToggleState (m.phaseOn, juce::dontSendNotification);
        byFreq.setButtonText (m.phaseOn && a.phaseTaps == 0 ? "wait" : "Freq");

        // How the delay was found: on the note attacks (as a clap would show it), on the waveform
        // alone, or not at all.
        const auto& r = info.results;
        const double driftMs = r.stabilityWindows >= 2 && rate > 0.0 ? 1000.0 * r.stabilitySpread / rate : 0.0;
        if (! best.valid)
            steady.setText ({}, juce::dontSendNotification);
        else if (! a.manual && a.inUse == Strategy::phaseOnly)
        {
            steady.setText (a.advised ? "left as is" : "phase only", juce::dontSendNotification);
            steady.setColour (juce::Label::textColourId, a.advised ? ui::warn : ui::text);
        }
        else if (! a.manual && a.inUse == Strategy::behind)
        {
            steady.setText ("behind", juce::dontSendNotification);
            steady.setColour (juce::Label::textColourId, ui::text);
        }
        else if (! best.measured)
        {
            steady.setText ("no arrival", juce::dontSendNotification);
            steady.setColour (juce::Label::textColourId, ui::warn);
        }
        else if (best.onAttacks)
        {
            steady.setText ("attacks", juce::dontSendNotification);
            steady.setColour (juce::Label::textColourId, ui::good);
        }
        else
        {
            steady.setText ("waveform", juce::dontSendNotification);
            steady.setColour (juce::Label::textColourId, best.attacksHeard || driftMs <= Benefit::steadyMs ? ui::text : ui::warn);
        }
        steady.setTooltip ((best.valid && best.measured ? juce::String (best.onAttacks ? "Lined up where its note attacks reach the main array. " : "Lined up where its waveform and the main array's agree best. ")
                                                              + (r.stabilityWindows >= 2 ? juce::String::fromUTF8 ("Through the passage the waveform's own answer moves by \xc2\xb1 ") + juce::String (driftMs, 2) + " ms. " : juce::String())
                                                        : juce::String())
                           + a.note);

        // Claps, where some were analysed: what they say beside what the music gave.
        const auto* claps = clapBeside (info);
        hasClap = claps != nullptr && rate > 0.0;
        if (hasClap)
        {
            clapMs = -1000.0 * claps->lag / rate;
            const bool music = best.valid && best.measured;
            const double musicMs = -1000.0 * best.lag / rate, apart = musicMs - clapMs;
            steady.setText (music ? "clap " + juce::String (apart >= 0.0 ? "+" : "") + juce::String (apart, 2) : "clap " + juce::String (clapMs, 2), juce::dontSendNotification);
            steady.setColour (juce::Label::textColourId, ! music ? ui::text : std::abs (apart) <= 0.15 ? ui::good : std::abs (apart) <= 0.5 ? ui::text : ui::warn);
            steady.setTooltip ("Claps: " + juce::String (clapMs, 3) + " ms (" + juce::String (std::abs (clapMs) * metresPerMs, 2) + " m), " + juce::String (claps->count)
                               + (claps->count == 1 ? " clap" : " claps") + juce::String::fromUTF8 (" within Â± ") + juce::String (1000.0 * claps->spread / rate, 3) + " ms"
                               + (claps->polarity < 0 ? ", upside down against the main array" : "") + ". "
                               + (music ? "The music reads " + juce::String (musicMs, 3) + " ms: " + juce::String (std::abs (apart), 2) + (apart >= 0.0 ? " ms more. " : " ms less. ") : juce::String ("The music gave no arrival. "))
                               + "A clap tells the path from where the hands were; an instrument is wider than that. Treat > Claps holds the delay where the claps put it.");
        }

        solo.setToggleState (soloSlot == slot, juce::dontSendNotification);
        lock.setToggleState (m.measureLocked, juce::dontSendNotification);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        if (selected) g.fillAll (ui::accent.withAlpha (0.16f));
        g.setColour (colour);
        g.fillRect (0, 3, 4, getHeight() - 6);
        g.setColour (ui::line.withAlpha (0.5f));
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
    }

    void resized() override
    {
        const int h = getHeight() - 6, y = 3;
        using C = StripView::Columns;
        name.setBounds (C::name, y, C::on - C::name - 6, h);
        on.setBounds (C::on, y, 38, h);
        gain.setBounds (C::gain, y, C::delayIn - C::gain - 4, h);
        delayIn.setBounds (C::delayIn, y, 26, h);
        polarityIn.setBounds (C::polarityIn, y, 26, h);
        rotationIn.setBounds (C::rotationIn, y, 26, h);
        delay.setBounds (C::delay, y, C::minus - C::delay - 4, h);
        minus.setBounds (C::minus, y, 22, h);
        plus.setBounds (C::plus, y, 22, h);
        automatic.setBounds (C::automatic, y, 56, h);
        flip.setBounds (C::flip, y, 30, h);
        rotation.setBounds (C::rotation, y, C::measured - C::rotation - 6, h);
        measured.setBounds (C::measured, y, 46, h);
        byFreq.setBounds (C::byFreq, y, 46, h);
        steady.setBounds (C::steady, y, C::solo - C::steady - 4, h);
        solo.setBounds (C::solo, y, 42, h);
        lock.setBounds (C::lock, y, 42, h);
    }

    void mouseDown (const juce::MouseEvent&) override { if (onSelect) onSelect (slot); }

private:
    void edit (const std::function<void (MicState&)>& change)
    {
        if (refreshing || slot < 0) return;
        auto m = hub.getMic (slot);
        change (m);
        hub.setMic (slot, m);
        if (onSelect) onSelect (slot);
    }

    Hub& hub;
    std::function<void (int)> onSelect;
    int slot = -1;
    double rate = 48000.0, shown = 0.0, suggested = 0.0, suggestedPivot = 250.0, suggestedTrim = 0.0;
    double metresPerMs = 0.3434, clapMs = 0.0;
    bool hasClap = false;
    bool selected = false, refreshing = false, manual = false, offset = false;
    Strategy strategy = Strategy::automatic;
    juce::Colour colour;
    juce::Label name, gain, steady;
    juce::Slider delay, rotation;
    juce::TextButton measured, byFreq { "Freq" }, delayIn { "in" }, polarityIn { "in" }, rotationIn { "in" }, automatic { "Auto" };
    juce::TextButton on { "On" }, minus { "-" }, plus { "+" }, flip { juce::String::fromUTF8 ("\xc3\x98") }, solo { "Solo" }, lock { "Lock" };
};

//==============================================================================
StripView::StripView (Hub& h) : hub (h)
{
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);

    leadLabel.setColour (juce::Label::textColourId, ui::text);
    leadLabel.setFont (juce::FontOptions (13.5f));
    addAndMakeVisible (leadLabel);
    lead.setRange (0.0, 40.0, 0.1);
    lead.setTextValueSuffix (" ms");
    lead.setColour (juce::Slider::trackColourId, ui::accent.withAlpha (0.35f));
    lead.setColour (juce::Slider::backgroundColourId, ui::panel2);
    lead.onValueChange = [this]
    {
        if (refreshing) return;
        auto sc = hub.getScene();
        sc.leadMs = lead.getValue();
        hub.setScene (sc);
    };
    addAndMakeVisible (lead);

    // Clarity: each microphone lightened where it only repeats what the main array already gives.
    clarityLabel.setColour (juce::Label::textColourId, ui::text);
    clarityLabel.setFont (juce::FontOptions (13.5f));
    addAndMakeVisible (clarityLabel);
    clarity.setRange (0.0, 100.0, 1.0);
    clarity.setTextValueSuffix (" %");
    clarity.setColour (juce::Slider::trackColourId, ui::good.withAlpha (0.35f));
    clarity.setColour (juce::Slider::backgroundColourId, ui::panel2);
    clarity.setTooltip ("When the microphones together make the instrument too thick: each one is lightened only where it repeats what the main array already gives "
                        "(mostly the lows and low mids), by what the analysis measured. What it adds of its own is left alone. 0 %: nothing is done.");
    clarity.onValueChange = [this]
    {
        if (refreshing) return;
        auto sc = hub.getScene();
        sc.clarity = clarity.getValue() * 0.01;
        hub.setScene (sc);
    };
    addAndMakeVisible (clarity);

    // Balance: lined up and in phase, microphones add up more where they are alike. How much of
    // that is taken back off is the user's to dose: coherence first, compensation as wanted.
    balanceLabel.setColour (juce::Label::textColourId, ui::text);
    balanceLabel.setFont (juce::FontOptions (13.5f));
    addAndMakeVisible (balanceLabel);
    balanceSays.setColour (juce::Label::textColourId, ui::dim);
    balanceSays.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (balanceSays);
    balance.setRange (0.0, 100.0, 1.0);
    balance.setTextValueSuffix (" %");
    balance.setColour (juce::Slider::trackColourId, ui::good.withAlpha (0.35f));
    balance.setColour (juce::Slider::backgroundColourId, ui::panel2);
    balance.setTooltip ("Lined up and in phase, the microphones add up more where they are alike, mostly in the lows: the sum gains weight there. "
                        "This takes that excess back off the microphones that bring it, register by register. "
                        "0 %: nothing is taken off, the sum is as full as lining up makes it. 100 %: no register adds up more than the top of the spectrum does.");
    balance.onValueChange = [this]
    {
        if (refreshing) return;
        auto sc = hub.getScene();
        sc.balance = balance.getValue() * 0.01;
        hub.setScene (sc);
    };
    addAndMakeVisible (balance);
}

StripView::~StripView() = default;

void StripView::update (const juce::Array<MicInfo>& mics, const Scene& scene, int selectedSlot, int groupFilter)
{
    {
        const juce::ScopedValueSetter<bool> guard (refreshing, true);
        if (! lead.isMouseButtonDown (true) && ! lead.hasKeyboardFocus (true))
            lead.setValue (scene.leadMs, juce::dontSendNotification);
        if (! clarity.isMouseButtonDown (true) && ! clarity.hasKeyboardFocus (true))
            clarity.setValue (scene.clarity * 100.0, juce::dontSendNotification);
        if (! balance.isMouseButtonDown (true) && ! balance.hasKeyboardFocus (true))
            balance.setValue (scene.balance * 100.0, juce::dontSendNotification);
    }
    // What the analysis found piling up, and what is left of it: the register where it is most.
    juce::String says;
    if (const auto found = hub.getBalance(); found.valid)
    {
        int most = 0;
        for (int c = 1; c < Clarity::numBands; ++c)
            if (found.before[c] > found.before[most]) most = c;
        if (found.before[most] >= 0.3)
            says = juce::String ("lined up, the sum gains ") + juce::String (found.before[most], 1) + " dB around " + juce::String ((int) Clarity::centre[most])
                   + " Hz; " + juce::String (juce::jmax (0.0, found.after[most]), 1) + " dB left";
        else
            says = "nothing piles up";
    }
    balanceSays.setText (says, juce::dontSendNotification);

    juce::Array<MicInfo> shown;
    for (auto& m : mics)
        if (groupFilter < 0 || m.state.group == groupFilter)
            shown.add (m);

    while (rows.size() < shown.size())
        content.addAndMakeVisible (rows.add (new Row (hub, [this] (int slot) { if (onSelect) onSelect (slot); })));
    while (rows.size() > shown.size())
        rows.removeLast();

    const int solo = hub.solo();
    for (int i = 0; i < shown.size(); ++i)
        rows[i]->update (shown.getReference (i), shown.getReference (i).index == selectedSlot, solo, speedOfSound (scene.tempC));
    resized();
}

void StripView::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    auto top = area.removeFromTop (26);
    leadLabel.setBounds (top.removeFromLeft (290));
    lead.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (24);
    clarityLabel.setBounds (top.removeFromLeft (56));
    clarity.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (24);
    balanceLabel.setBounds (top.removeFromLeft (58));
    balance.setBounds (top.removeFromLeft (100));
    top.removeFromLeft (8);
    balanceSays.setBounds (top);
    area.removeFromTop (8 + 22); // column titles are painted here
    viewport.setBounds (area);
    const int w = juce::jmax (Columns::end, area.getWidth() - viewport.getScrollBarThickness());
    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, i * 32, w, 32);
    content.setSize (w, rows.size() * 32);
}

void StripView::paint (juce::Graphics& g)
{
    g.fillAll (ui::bg);
    const int y = 6 + 26 + 8, x0 = 8;
    g.setColour (ui::panel);
    g.fillRect (x0, y, getWidth() - 16, 22);
    g.setColour (ui::dim);
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    const auto title = [&] (int x, int w, const char* text) { g.drawText (text, x0 + x, y, w, 22, juce::Justification::centredLeft, false); };
    title (Columns::name, 150, "Microphone");
    title (Columns::on, 40, "Mic");
    title (Columns::gain, 64, "To gain");
    title (Columns::delayIn, 210, "Delay, ms and m  (drag or type)");
    title (Columns::automatic, 60, "Treat");
    title (Columns::polarityIn, 64, "Polarity");
    title (Columns::rotationIn, 110, "Phase turn");
    title (Columns::measured, 50, "Meas.");
    title (Columns::byFreq, 50, "By frq");
    title (Columns::steady, 80, "Measure");
    title (Columns::solo, 100, "Hear with main");
}
