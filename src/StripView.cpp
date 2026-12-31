#include "StripView.h"

using namespace arraylab;
using ui::signedDb;

namespace
{
constexpr int rowHeight = 50, shortRow = 42, cardHeight = 78;
}

/** Phase by frequency, with what it does drawn on it: the rotation from 63 Hz to 5 kHz, a half
    turn up or down. Faint while it is only on offer. */
class PhaseButton : public juce::TextButton
{
public:
    void set (bool isKnown, const float* takeOut, bool isWaiting)
    {
        known = isKnown; waiting = isWaiting;
        most = 0.0; mostHz = 0.0;
        for (int b = 0; b < kFineBands; ++b)
        {
            turn[b] = known ? std::remainder (-(double) takeOut[b], 2.0 * kPi) : 0.0;
            if (const double hz = bandFrequency (b); hz >= 100.0 && hz <= 5000.0 && std::abs (turn[b]) > std::abs (most)) { most = turn[b]; mostHz = hz; }
        }
        repaint();
    }
    juce::String says() const { return juce::String (juce::roundToInt (most * 180.0 / kPi)) + ui::degree() + " at " + (mostHz >= 1000.0 ? juce::String (mostHz / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (mostHz)) + " Hz"); }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();
        getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId), over, down);
        const float alpha = isEnabled() ? 1.0f : 0.4f;
        auto area = getLocalBounds().toFloat().reduced (5.0f, 3.0f);
        if (! known || waiting)
        {
            g.setColour (ui::text.withAlpha (alpha));
            g.setFont (juce::FontOptions (13.0f));
            g.drawText (waiting ? "wait" : "Freq", area, juce::Justification::centred, false);
            return;
        }
        g.setColour ((on ? juce::Colours::white : ui::dim).withAlpha (0.35f * alpha));
        g.fillRect (area.getX(), area.getCentreY() - 0.5f, area.getWidth(), 1.0f);
        juce::Path p;
        float last = 0.0f;
        bool any = false;
        for (int b = 0; b < kFineBands; ++b)
        {
            const double hz = bandFrequency (b);
            if (hz < 63.0 || hz > 5000.0) continue;
            const float x = area.getX() + area.getWidth() * (float) (std::log (hz / 63.0) / std::log (5000.0 / 63.0)), y = area.getCentreY() - 0.5f * area.getHeight() * (float) (turn[b] / kPi);
            if (! any || std::abs (y - last) > 0.5f * area.getHeight()) p.startNewSubPath (x, y); else p.lineTo (x, y);
            last = y; any = true;
        }
        g.setColour ((on ? juce::Colours::white : ui::warn.withAlpha (0.75f)).withMultipliedAlpha (alpha));
        g.strokePath (p, juce::PathStrokeType (1.6f));
    }

private:
    bool known = false, waiting = false;
    double turn[kFineBands] {}, most = 0.0, mostHz = 0.0;
};

//==============================================================================
void RegisterMeter::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    auto labels = area.removeFromBottom (13.0f);
    static const char* const names[Clarity::numBands] = { "63", "125", "250", "500", "1k", "2k" };
    const float w = area.getWidth() / Clarity::numBands, range = 6.0f;
    const auto yOf = [&] (double db) { return area.getBottom() - area.getHeight() * (float) juce::jlimit (0.0, 1.0, db / range); };
    g.setColour (ui::line.withAlpha (0.6f));
    for (double db : { 3.0, 6.0 }) g.drawHorizontalLine ((int) yOf (db), area.getX(), area.getRight());
    g.setColour (ui::line);
    g.drawHorizontalLine ((int) area.getBottom() - 1, area.getX(), area.getRight());
    for (int c = 0; c < Clarity::numBands; ++c)
    {
        const auto slot = juce::Rectangle<float> (area.getX() + w * (float) c, area.getY(), w, area.getHeight());
        g.setColour (ui::dim);
        g.setFont (juce::FontOptions (10.5f));
        g.drawText (names[c], slot.withY (labels.getY()).withHeight (labels.getHeight()), juce::Justification::centred, false);
        if (! data.valid) continue;
        const auto bar = slot.withSizeKeepingCentre (juce::jmin (18.0f, w - 6.0f), slot.getHeight());
        g.setColour (ui::warn.withAlpha (0.38f));
        g.fillRect (bar.withTop (yOf (data.before[c])));
        g.setColour (ui::good);
        g.fillRect (bar.withTop (yOf (data.after[c])));
        if (data.stretches >= 3 && data.before[c] > 0.05) // how much it comes and goes through the piece
        {
            const float x = bar.getCentreX();
            g.setColour (ui::text.withAlpha (0.6f));
            g.drawLine (x, yOf (data.before[c] - data.doubt[c]), x, yOf (data.before[c] + data.doubt[c]), 1.2f);
        }
    }
}

//==============================================================================
StripView::Columns::Columns (int width)
{
    int x = 12;
    const int spare = juce::jmax (0, width - least);
    const auto take = [&] (int w, int gap = 6) { const juce::Range<int> r (x, x + w); x += w + gap; return r; };
    name = take (146 + spare * 3 / 10, 8);
    on = take (34, 10);
    delayIn = take (18, 2);
    sides = take (32, 4);
    delay = take (150 + spare * 3 / 10, 4);
    nudge = take (22, 6);
    treat = take (54, 10);
    polarityIn = take (18, 2);
    flip = take (28, 10);
    turnIn = take (18, 2);
    turn = take (62 + spare * 2 / 10, 4);
    measured = take (44, 4);
    byFreq = take (78 + spare / 10, 8);
    cuts = take (52, 8);
    result = take (70 + spare / 10, 6);
    solo = take (36, 3);
    lock = take (36, 0);
}

//==============================================================================
class StripView::Row : public juce::Component
{
public:
    Row (Hub& h, std::function<void (int)> select) : hub (h), onSelect (std::move (select))
    {
        const auto degrees = juce::String (" ") + ui::degree();
        const auto prepare = [this] (juce::Slider& s, double lo, double hi, double step)
        {
            s.setSliderStyle (juce::Slider::LinearBar);
            s.setRange (lo, hi, step);
            s.setColour (juce::Slider::trackColourId, ui::accent.withAlpha (0.35f));
            s.setColour (juce::Slider::backgroundColourId, ui::panel2);
            s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            addAndMakeVisible (s);
        };
        // A delay is also a distance: the way sound goes in that time, at the session's temperature.
        // Either can be typed: "3.5 m" sets the delay sound takes over three and a half metres.
        // Below zero, the mic is advanced, by delaying every other track.
        for (int side = 0; side < 2; ++side)
        {
            auto& d = delay[side];
            prepare (d, -20.0, 200.0, 0.001);
            d.setNumDecimalPlacesToDisplay (3);
            d.textFromValueFunction = [this, side] (double ms)
            {
                return (split ? juce::String (side == 0 ? "L  " : "R  ") : juce::String()) + juce::String (ms, 3) + " ms    " + juce::String (std::abs (ms) * metresPerMs, 2) + " m";
            };
            d.valueFromTextFunction = [this] (const juce::String& typed)
            {
                const auto text = typed.trim().toLowerCase().trimCharactersAtStart ("lr :");
                const double number = text.getDoubleValue();
                return text.endsWith ("m") && ! text.contains ("ms") ? number / metresPerMs : number;
            };
            // The delay shown is the one applied. Move it, or type a value, and it is yours: the
            // analysis no longer decides it until Treat is set back to Automatic.
            d.onValueChange = [this, side] { byHand (split && side == 1 ? shown[0] : delay[0].getValue(), split ? (side == 1 ? delay[1].getValue() : shown[1]) : delay[0].getValue()); };
        }
        prepare (turn, -180.0, 180.0, 1.0);
        turn.setTextValueSuffix (degrees);
        turn.onValueChange = [this] { edit ([this] (MicState& m) { m.phaseRotationDeg = turn.getValue(); m.phaseTrimMs = 0.0; }); };

        treat.onClick = [this] { treatMenu(); };
        for (auto* b : { &treat, &measured, &minus, &plus }) addAndMakeVisible (*b);
        for (juce::TextButton* b : std::initializer_list<juce::TextButton*> { &on, &flip, &solo, &lock, &byFreq, &sides })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (*b);
        }
        // One bypass per function: each keeps its value while it is out.
        for (auto* l : { &delayIn, &polarityIn, &turnIn }) addAndMakeVisible (*l);
        delayIn.setTooltip ("Delay in, or bypassed (its value is kept)");
        polarityIn.setTooltip ("Polarity in, or bypassed");
        turnIn.setTooltip ("Phase turn in, or bypassed (its value is kept)");
        delayIn.onClick = [this] { edit ([this] (MicState& m) { m.delayOn = delayIn.getToggleState(); }); };
        polarityIn.onClick = [this] { edit ([this] (MicState& m) { m.polarityOn = polarityIn.getToggleState(); }); };
        turnIn.onClick = [this] { edit ([this] (MicState& m) { m.rotationOn = turnIn.getToggleState(); }); };

        // One delay for both sides, or one each: the left arriving with main L, the right with main R.
        sides.onClick = [this]
        {
            edit ([this] (MicState& m)
            {
                m.timeDifference = sides.getToggleState();
                if (m.manualDelay && m.timeDifference) { m.manualDelayMs = shown[0]; m.manualDelayRMs = shown[1]; }
            });
        };

        // What the analysis measured: the phase turn that makes the sum fullest. A click uses it.
        measured.onClick = [this]
        {
            edit ([this] (MicState& m)
            {
                m.phaseRotationDeg = suggested;
                m.phasePivotHz = suggestedPivot;
                m.rotationOn = true;
                // The touch of delay it was found with: part of the turn, or folded into a delay set by hand.
                if (m.manualDelay) { m.manualDelayMs += suggestedTrim - m.phaseTrimMs; m.manualDelayRMs += suggestedTrim - m.phaseTrimMs; m.phaseTrimMs = 0.0; }
                else               m.phaseTrimMs = suggestedTrim;
            });
        };
        on.setColour (juce::TextButton::buttonOnColourId, ui::good.darker (0.55f));
        flip.setColour (juce::TextButton::buttonOnColourId, ui::warn.darker (0.35f));
        lock.setColour (juce::TextButton::buttonOnColourId, ui::warn.darker (0.55f));
        on.setTooltip ("The whole strip: off, this microphone is left as recorded.");
        lock.setTooltip ("Keep this measurement: Analyze and Reset leave it alone.");
        solo.setTooltip ("Hear only this microphone and the main array.");
        flip.setTooltip ("Turn the polarity over.");
        on.onClick = [this] { edit ([this] (MicState& m) { m.enabled = on.getToggleState(); }); };
        flip.onClick = [this] { edit ([] (MicState& m) { m.flip = ! m.flip; }); };
        lock.onClick = [this] { edit ([this] (MicState& m) { m.measureLocked = lock.getToggleState(); }); };
        solo.onClick = [this] { hub.setSolo (hub.solo() == slot ? -1 : slot); };
        byFreq.onClick = [this] { edit ([this] (MicState& m) { m.phaseOn = byFreq.getToggleState(); }); };

        // One sample at a time, for setting a delay by ear while the music plays: both sides together.
        minus.onClick = [this] { const double step = 1000.0 / juce::jmax (1.0, rate); byHand (shown[0] - step, shown[1] - step); };
        plus.onClick = [this] { const double step = 1000.0 / juce::jmax (1.0, rate); byHand (shown[0] + step, shown[1] + step); };
        minus.setTooltip ("One sample earlier (left arrow key)");
        plus.setTooltip ("One sample later (right arrow key)");
    }

    int wantedHeight() const { return mic ? rowHeight : shortRow; }

    void update (const MicInfo& info, bool isSelected, int soloSlot, const Scene& scene)
    {
        const juce::ScopedValueSetter<bool> guard (refreshing, true);
        const auto& m = info.state;
        const auto& a = info.applied;
        slot = info.index;
        rate = info.sampleRate;
        selected = isSelected;
        colour = ui::micColour (m.colour, m.group);
        title = m.name;
        mic = isMic (m.role);
        metresPerMs = 0.001 * speedOfSound (scene.tempC);

        subtitle = ui::roleNames()[(int) m.role].upToFirstOccurrenceOf (" (", false, false);
        if (info.isStereoPair()) subtitle << " pair";
        if (scene.numGroups > 1) subtitle << ui::dot() << scene.groupNames[m.group];
        if (mic && (info.levelFromBus || std::abs (info.levelDb) > 0.05))
            subtitle << ui::dot() << (info.levelDb <= -39.5 ? juce::String ("not in the mix") : signedDb (info.levelDb));
        for (juce::Component* c : { (juce::Component*) &on, (juce::Component*) &delay[0], (juce::Component*) &minus, (juce::Component*) &plus, (juce::Component*) &sides,
                                    (juce::Component*) &flip, (juce::Component*) &turn, (juce::Component*) &measured, (juce::Component*) &byFreq,
                                    (juce::Component*) &delayIn, (juce::Component*) &polarityIn, (juce::Component*) &turnIn, (juce::Component*) &treat,
                                    (juce::Component*) &solo, (juce::Component*) &lock })
            c->setVisible (mic);
        if (! mic)
        {
            delay[1].setVisible (false);
            setTooltipText ({});
            repaint();
            return;
        }

        const auto& best = info.results.best;
        strategy = m.strategy;
        manual = m.manualDelay;
        offset = ! manual && std::abs (m.offsetMs) > 1.0e-6; // nudged in an earlier version, which kept it as an offset
        const bool wasSplit = split;
        canSplit = info.canSplit();
        split = canSplit && m.timeDifference;
        if (split != wasSplit) resized();
        shown[0] = a.delayLms;
        shown[1] = a.delayRms;
        if (info.numOut != 2 && split) // two linked tracks: this one carries one side, but the strip shows both
            { shown[0] = manual ? m.manualDelayMs : a.autoSideMs[0]; shown[1] = manual ? m.manualDelayRMs : a.autoSideMs[1]; }
        delay[1].setVisible (split);

        const bool usable = m.enabled && m.delayOn;
        for (int side = 0; side < 2; ++side)
        {
            auto& d = delay[side];
            if (! d.isMouseButtonDown (true) && ! d.hasKeyboardFocus (true))
            {
                d.setValue (shown[side], juce::dontSendNotification);
                d.updateText(); // the same delay is another distance when the temperature changes
            }
            d.setEnabled (usable);
            d.setColour (juce::Slider::trackColourId, (manual ? ui::warn : ui::accent).withAlpha (0.35f));
            d.setTooltip (manual ? (a.hasAuto ? "Set by hand. The analysis reads " + juce::String (split ? a.autoSideMs[side] : a.autoDelayMs, 3) + " ms: Automatic returns to it."
                                              : juce::String ("Set by hand."))
                                 : "Drag, or double-click to type a time (4.2) or a distance (1.4 m), to set this delay by hand.");
        }
        minus.setEnabled (usable);
        plus.setEnabled (usable);
        on.setToggleState (m.enabled, juce::dontSendNotification);
        sides.setToggleState (split, juce::dontSendNotification);
        sides.setEnabled (canSplit && m.enabled);
        const auto& sd = info.results.sides;
        sides.setTooltip (! canSplit ? juce::String ("Left and right can each have a delay when the plugin leaves in stereo: put this mono mic on a stereo track, or link it with the other half of its pair (Stage).")
                          : "Left and right each with its own delay: the left arrives with main L, the right with main R."
                                + (sd.valid ? " The analysis reads left " + juce::String (-1000.0 * sd.lag[0] / juce::jmax (1.0, rate), 2) + " ms, right " + juce::String (-1000.0 * sd.lag[1] / juce::jmax (1.0, rate), 2)
                                                  + " ms; the sum with the main pair is " + signedDb (sd.gainDb - sd.togetherDb) + " the better for it." : juce::String()));

        treat.setButtonText (manual ? "Hand" : m.strategy == Strategy::align ? "Align" : m.strategy == Strategy::behind ? "Behind" : m.strategy == Strategy::phaseOnly ? "Phase"
                                             : offset ? "Auto+" : "Auto");
        treat.setColour (juce::TextButton::buttonColourId, manual || offset ? ui::warn.darker (0.5f) : m.strategy == Strategy::automatic ? ui::panel2 : ui::accent.darker (0.6f));
        treat.setTooltip (manual ? juce::String ("The delay is set by hand. Click to choose how this microphone is treated.")
                          : offset ? "Automatic, plus " + juce::String (m.offsetMs, 3) + " ms nudged in an earlier version: choosing any line of the menu drops that offset."
                          : m.strategy == Strategy::automatic ? juce::String ("Automatic: lined up, unless the sum is clearly the poorer for it. Click for the other ways.")
                          : m.strategy == Strategy::align ? juce::String ("Align: delayed to where its sound reaches the main array. Click to change.")
                          : m.strategy == Strategy::behind ? juce::String ("Behind: a few milliseconds after its arrival; the main array leads. Click to change.")
                                                           : juce::String ("Phase only: not delayed; its polarity and phase are set. Click to change."));
        treat.setEnabled (m.enabled);
        flip.setToggleState (a.polarity < 0, juce::dontSendNotification);
        flip.setEnabled (m.enabled && m.polarityOn);
        delayIn.setToggleState (m.delayOn, juce::dontSendNotification);
        polarityIn.setToggleState (m.polarityOn, juce::dontSendNotification);
        turnIn.setToggleState (m.rotationOn, juce::dontSendNotification);
        turn.setEnabled (m.enabled && m.rotationOn);
        for (auto* l : { &delayIn, &polarityIn, &turnIn }) l->setEnabled (m.enabled);
        byFreq.setEnabled (m.enabled);
        if (! turn.isMouseButtonDown (true) && ! turn.hasKeyboardFocus (true))
            turn.setValue (m.phaseRotationDeg, juce::dontSendNotification);
        turn.setTooltip ("Phase turn, read at " + juce::String (juce::roundToInt (m.phasePivotHz)) + " Hz. Above zero the lows are turned and the highs left alone; below zero, the reverse. "
                         "An all-pass stage: no latency, nothing rings before a note.");
        // The turn the analysis found, and what it would add to the sum.
        suggested = a.suggestedRotationDeg;
        suggestedPivot = a.suggestedPivotHz;
        suggestedTrim = a.suggestedTrimMs;
        const bool hasTurn = a.hasSuggestedRotation, turnWorth = hasTurn && std::abs (suggested) >= 0.5;
        const auto degrees = juce::String (juce::roundToInt (suggested)) + ui::degree();
        measured.setEnabled (hasTurn && m.enabled);
        measured.setButtonText (hasTurn ? degrees : juce::String ("-"));
        measured.setTooltip (! hasTurn ? juce::String ("The phase turn the analysis finds best appears here.")
                             : ! turnWorth ? juce::String ("The analysis finds no phase turn worth using here.")
                             : "Measured: a turn of " + degrees + " at " + juce::String (juce::roundToInt (suggestedPivot)) + " Hz, with the delay moved by " + juce::String (suggestedTrim, 3)
                                   + " ms, takes this mic's sum with the main array from " + signedDb (best.gainDb) + " to " + signedDb (best.withTurnDb) + ". Click to use it.");
        byFreq.setToggleState (m.phaseOn, juce::dontSendNotification);
        const auto& found = info.results;
        byFreq.set (found.phaseKnown || a.phaseTaps > 0, found.phaseKnown ? found.phaseTurns : a.correction, m.phaseOn && a.phaseTaps == 0);
        byFreq.setTooltip ("Phase by frequency: the microphone turned, band by band, towards the main array and everything else in the mix."
                           + (found.phaseKnown ? (m.phaseOn ? juce::String (" In use: as much as ") : juce::String (" On offer: as much as ")) + byFreq.says() + ", and the whole sum "
                                                     + (m.phaseOn ? "gains " : "would gain ") + signedDb (found.phaseGainDb, 2) + " on average from 63 Hz to 4 kHz."
                                               : juce::String (" Analyse the music to see what it would do."))
                           + " The curve shows the rotation, a half turn up or down; Detail writes it out in degrees.");
        solo.setToggleState (soloSlot == slot, juce::dontSendNotification);
        lock.setToggleState (m.measureLocked, juce::dontSendNotification);
        std::copy (std::begin (a.clarityDb), std::end (a.clarityDb), cutsDb);

        tell (info);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (0.0f, 2.0f);
        g.setColour (selected ? ui::accent.withAlpha (0.13f) : ui::panel);
        g.fillRoundedRectangle (area, 6.0f);
        if (selected) { g.setColour (ui::accent.withAlpha (0.55f)); g.drawRoundedRectangle (area.reduced (0.5f), 6.0f, 1.0f); }
        g.setColour (colour);
        g.fillRoundedRectangle (area.withWidth (4.0f).reduced (0.0f, 6.0f).translated (3.0f, 0.0f), 2.0f);

        const Columns c (getWidth());
        const auto cell = [&] (juce::Range<int> r) { return juce::Rectangle<int> (r.getStart(), 2, r.getLength(), getHeight() - 4); };
        auto text = cell (c.name);
        const int mid = getHeight() / 2;
        g.setColour (ui::text);
        g.setFont (juce::FontOptions (14.5f, juce::Font::bold));
        g.drawText (title, text.withTop (mid - 18).withHeight (18), juce::Justification::bottomLeft, true);
        g.setColour (ui::dim);
        g.setFont (juce::FontOptions (11.5f));
        g.drawText (subtitle, text.withTop (mid + 1).withHeight (15), juce::Justification::topLeft, true);
        if (! mic)
        {
            g.setFont (juce::FontOptions (12.5f));
            g.drawText (role, juce::Rectangle<int> (c.on.getStart(), 2, getWidth() - c.on.getStart() - 10, getHeight() - 4), juce::Justification::centredLeft, true);
            return;
        }

        // What is taken off it, register by register: hanging from the line, twelve decibels deep.
        const auto box = cell (c.cuts).toFloat().withSizeKeepingCentre ((float) c.cuts.getLength(), 30.0f);
        const float w = box.getWidth() / Clarity::numBands;
        g.setColour (ui::line);
        g.fillRect (box.getX(), box.getY(), box.getWidth(), 1.0f);
        g.setColour (ui::warn.withAlpha (0.8f));
        for (int b = 0; b < Clarity::numBands; ++b)
            g.fillRect (box.getX() + w * (float) b + 1.5f, box.getY() + 1.0f, w - 3.0f, 28.0f * juce::jlimit (0.0f, 1.0f, -cutsDb[b] / 12.0f));

        auto res = cell (c.result);
        g.setColour (gainColour);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (gainText, res.withTop (mid - 18).withHeight (18), juce::Justification::bottomLeft, false);
        g.setColour (howColour);
        g.setFont (juce::FontOptions (11.5f));
        g.drawText (howText, res.withTop (mid + 1).withHeight (15), juce::Justification::topLeft, false);
    }

    void resized() override
    {
        const Columns c (getWidth());
        const int h = 28, y = (getHeight() - h) / 2;
        const auto at = [&] (juce::Component& comp, juce::Range<int> r) { comp.setBounds (r.getStart(), y, r.getLength(), h); };
        at (on, c.on); at (delayIn, c.delayIn); at (sides, c.sides); at (treat, c.treat); at (polarityIn, c.polarityIn); at (flip, c.flip);
        at (turnIn, c.turnIn); at (turn, c.turn); at (measured, c.measured); at (byFreq, c.byFreq); at (solo, c.solo); at (lock, c.lock);
        if (split)
            for (int side = 0; side < 2; ++side) delay[side].setBounds (c.delay.getStart(), getHeight() / 2 - 21 + side * 22, c.delay.getLength(), 20);
        else
            at (delay[0], c.delay);
        plus.setBounds (c.nudge.getStart(), getHeight() / 2 - 18, c.nudge.getLength(), 17);
        minus.setBounds (c.nudge.getStart(), getHeight() / 2 + 1, c.nudge.getLength(), 17);
        juce::Rectangle<int> told (c.cuts.getStart(), 0, c.result.getEnd() - c.cuts.getStart(), getHeight());
        hover.setBounds (told);
        addAndMakeVisible (hover);
        hover.toBack();
    }

    void mouseDown (const juce::MouseEvent&) override { if (onSelect) onSelect (slot); }

    juce::String role; // a line for what is not a microphone

private:
    /** What the lining up gives, how the delay was found, and the tooltip that goes with both. */
    void tell (const MicInfo& info)
    {
        const auto& m = info.state;
        const auto& a = info.applied;
        const auto& r = info.results;
        const auto& best = r.best;
        const bool aligned = a.inUse == Strategy::align;
        const double gained = aligned ? best.improvementDb() : a.useDb - best.asRecordedDb;
        const double driftMs = r.stabilityWindows >= 2 && rate > 0.0 ? 1000.0 * r.stabilitySpread / rate : 0.0;
        gainText = best.valid && (best.measured || ! aligned) && ! a.manual ? signedDb (gained) : a.manual ? juce::String ("by hand") : juce::String();
        gainColour = a.linedUp && ! a.manual && gained >= Benefit::worthwhileDb ? ui::good : ui::dim;
        howText = {};
        howColour = ui::dim;
        if (! best.valid)                                             howText = "not analysed";
        else if (! a.manual && a.inUse == Strategy::phaseOnly)      { howText = a.advised ? "left as is" : "phase only"; if (a.advised) howColour = ui::warn; }
        else if (! a.manual && a.inUse == Strategy::behind)           howText = "behind";
        else if (! best.measured)                                   { howText = "no arrival"; howColour = ui::warn; }
        else if (best.onAttacks)                                    { howText = "on attacks"; howColour = ui::good; }
        else                                                        { howText = "on waveform"; howColour = best.attacksHeard || driftMs <= Benefit::steadyMs ? ui::text : ui::warn; }

        juce::String tip;
        if (best.valid && best.measured)
            tip << (best.onAttacks ? "Lined up where its note attacks reach the main array. " : "Lined up where its waveform and the main array's agree best. ")
                << (r.stabilityWindows >= 2 ? "Through the passage the waveform's own answer moves by " + ui::plusMinus() + " " + juce::String (driftMs, 2) + " ms. " : juce::String());
        tip << a.note;

        // Claps, where some were analysed: what they say beside what the music gave.
        const auto* claps = clapBeside (info);
        hasClap = claps != nullptr && rate > 0.0;
        if (hasClap)
        {
            clapMs[0] = clapMs[1] = -1000.0 * claps->lag / rate;
            for (int side = 0; side < 2; ++side) if (r.clap[2 * side].valid()) clapMs[side] = -1000.0 * r.clap[2 * side].lag / rate;
            const double clap = -1000.0 * claps->lag / rate, music = -1000.0 * best.lag / rate, apart = music - clap;
            const bool heard = best.valid && best.measured;
            howText = heard ? "clap " + juce::String (apart >= 0.0 ? "+" : "") + juce::String (apart, 2) + " ms" : "clap " + juce::String (clap, 2);
            howColour = ! heard ? ui::text : std::abs (apart) <= 0.15 ? ui::good : std::abs (apart) <= 0.5 ? ui::text : ui::warn;
            tip = "Claps: " + juce::String (clap, 3) + " ms (" + juce::String (std::abs (clap) * metresPerMs, 2) + " m), " + juce::String (claps->count) + (claps->count == 1 ? " clap" : " claps")
                  + " within " + ui::plusMinus() + " " + juce::String (1000.0 * claps->spread / rate, 3) + " ms" + (claps->polarity < 0 ? ", upside down against the main array" : "") + ". "
                  + (heard ? "The music reads " + juce::String (music, 3) + " ms: " + juce::String (std::abs (apart), 2) + (apart >= 0.0 ? " ms more. " : " ms less. ") : juce::String ("The music gave no arrival. "))
                  + "A clap tells the path from where the hands were; an instrument is wider than that. Treat > Claps holds the delay where the claps put it. " + tip;
        }
        juce::String cut;
        static const char* const names[Clarity::numBands] = { "under 90 Hz", "125", "250", "500", "1 k", "2 k" };
        for (int b = 0; b < Clarity::numBands; ++b)
            if (cutsDb[b] < -0.05f) cut << (cut.isEmpty() ? "Taken off it (Balance, Clarity):  " : ",  ") << juce::String (cutsDb[b], 1) << " dB " << (b == 0 ? "" : "at ") << names[b];
        if (cut.isNotEmpty() && (m.balanceShare < 0.995 || m.clarityShare < 0.995)) cut << "  (its own dose is lower)";
        setTooltipText (tip.trimEnd() + (cut.isEmpty() ? juce::String() : (tip.isEmpty() ? "" : "\n") + cut));
    }

    void treatMenu()
    {
        juce::PopupMenu menu;
        const bool free = ! manual;
        const auto delays = [this] (const double* ms) { return split ? "L " + juce::String (ms[0], 3) + " / R " + juce::String (ms[1], 3) + " ms" : juce::String (ms[0], 3) + " ms (" + juce::String (std::abs (ms[0]) * metresPerMs, 2) + " m)"; };
        menu.addItem (1, "Automatic:  line it up, unless the sum is the poorer for it", true, free && strategy == Strategy::automatic);
        menu.addSeparator();
        menu.addItem (2, "Align:  delay it to where its sound reaches the main array", true, free && strategy == Strategy::align);
        menu.addItem (3, "Behind:  a few milliseconds later, the main array leads and the two no longer comb", true, free && strategy == Strategy::behind);
        menu.addItem (4, "Phase only:  no delay; its polarity, and the phase turn if you use it", true, free && strategy == Strategy::phaseOnly);
        menu.addSeparator();
        menu.addItem (5, "By hand:  hold it at " + delays (shown) + " (drag or type to change it)", true, manual);
        if (hasClap) menu.addItem (6, "Claps:  hold it where the claps put it, " + delays (clapMs), true, manual && std::abs (shown[0] - clapMs[0]) < 0.0005);
        if (canSplit)
        {
            menu.addSeparator();
            menu.addItem (7, "Left and right each with its own delay, on its own main microphone", true, split);
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&treat), [safe = juce::Component::SafePointer<Row> (this)] (int choice)
        {
            if (safe == nullptr || choice == 0) return;
            if (choice == 5) { safe->byHand (safe->shown[0], safe->shown[1]); return; }
            if (choice == 6) { safe->byHand (safe->clapMs[0], safe->clapMs[1]); return; }
            if (choice == 7) { safe->sides.triggerClick(); return; }
            const auto wanted = choice == 2 ? Strategy::align : choice == 3 ? Strategy::behind : choice == 4 ? Strategy::phaseOnly : Strategy::automatic;
            safe->edit ([wanted] (MicState& m) { m.manualDelay = false; m.offsetMs = 0.0; m.strategy = wanted; });
        });
    }

    void byHand (double left, double right)
    {
        const bool both = split;
        edit ([left, right, both] (MicState& m) { m.manualDelay = true; m.manualDelayMs = left; m.manualDelayRMs = both ? right : left; m.delayOn = true; });
    }

    void edit (const std::function<void (MicState&)>& change)
    {
        if (refreshing || slot < 0) return;
        auto m = hub.getMic (slot);
        change (m);
        hub.setMic (slot, m);
        if (onSelect) onSelect (slot);
    }

    /** Shows the tooltip over the drawn part of the strip, and lets clicks through to it. */
    struct Hover : juce::Component, juce::SettableTooltipClient
    {
        void mouseDown (const juce::MouseEvent& e) override { if (auto* p = getParentComponent()) p->mouseDown (e.getEventRelativeTo (p)); }
    } hover;
    void setTooltipText (const juce::String& t) { hover.setTooltip (t); }

    Hub& hub;
    std::function<void (int)> onSelect;
    int slot = -1;
    double rate = 48000.0, shown[2] {}, suggested = 0.0, suggestedPivot = 250.0, suggestedTrim = 0.0, metresPerMs = 0.3434, clapMs[2] {};
    float cutsDb[Clarity::numBands] {};
    bool hasClap = false, selected = false, refreshing = false, manual = false, offset = false, mic = true, split = false, canSplit = false;
    Strategy strategy = Strategy::automatic;
    juce::Colour colour, gainColour, howColour;
    juce::String title, subtitle, gainText, howText;
    juce::Slider delay[2], turn;
    ui::Lamp delayIn, polarityIn, turnIn;
    PhaseButton byFreq;
    juce::TextButton measured, treat { "Auto" }, sides { "L R" };
    juce::TextButton on { "On" }, minus { "-" }, plus { "+" }, flip { juce::String::fromUTF8 ("\xc3\x98") }, solo { "Solo" }, lock { "Lock" };
};

//==============================================================================
void StripView::bar (juce::Slider& s, juce::Label& l, double hi, double step, const juce::String& suffix, juce::Colour colour, std::function<void (Scene&, double)> apply)
{
    l.setColour (juce::Label::textColourId, ui::dim);
    l.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    l.setBorderSize ({});
    addAndMakeVisible (l);
    s.setSliderStyle (juce::Slider::LinearBar);
    s.setRange (0.0, hi, step);
    s.setTextValueSuffix (suffix);
    s.setColour (juce::Slider::trackColourId, colour.withAlpha (0.35f));
    s.setColour (juce::Slider::backgroundColourId, ui::panel2);
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    s.onValueChange = [this, &s, apply = std::move (apply)]
    {
        if (refreshing) return;
        auto sc = hub.getScene();
        apply (sc, s.getValue());
        hub.setScene (sc);
    };
    addAndMakeVisible (s);
}

StripView::StripView (Hub& h) : hub (h)
{
    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);

    bar (lead, leadLabel, 40.0, 0.1, " ms", ui::accent, [] (Scene& sc, double v) { sc.leadMs = v; });
    lead.setTooltip ("Every lined-up microphone arrives this long after the main array, which then gives the place and the depth.");
    // Clarity: each microphone lightened where it only repeats what the main array already gives.
    bar (clarity, clarityLabel, 100.0, 1.0, " %", ui::good, [] (Scene& sc, double v) { sc.clarity = v * 0.01; });
    clarity.setTooltip ("When the microphones together make the instrument too thick: each one is lightened only where it repeats what the main array already gives "
                        "(mostly the lows and low mids), by what the analysis measured. What it adds of its own is left alone. 0 %: nothing is done.");
    // Balance: lined up and in phase, microphones add up more where they are alike. How much of
    // that is taken back off is the user's to dose: coherence first, compensation as wanted.
    bar (balance, balanceLabel, 100.0, 1.0, " %", ui::good, [] (Scene& sc, double v) { sc.balance = v * 0.01; });
    balance.setTooltip ("Lined up and in phase, the microphones add up more where they are alike, mostly in the lows: the sum gains weight there. "
                        "This takes that excess back off the microphones that bring it, register by register. 0 %: nothing is taken off, the sum is as full as lining up makes it. "
                        "Each microphone has its own dose of it in the panel on the right.");
    addAndMakeVisible (meter);
    for (auto* l : { &levelsLabel, &levelsText })
    {
        l->setColour (juce::Label::textColourId, ui::dim);
        l->setBorderSize ({});
        addAndMakeVisible (*l);
    }
    levelsLabel.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    levelsText.setFont (juce::FontOptions (12.0f));
    levelsText.setJustificationType (juce::Justification::topLeft);
    levelsText.setMinimumHorizontalScale (1.0f);
    useLevels.setTooltip ("Reckon with the levels the mix bus hears now. It is also done at each Stop of the analysis.");
    useLevels.onClick = [this] { hub.useMixLevels(); };
    addChildComponent (useLevels);
    allPhase.setTooltip ("Phase by frequency on every microphone at once, or on none.");
    allPhase.onClick = [this]
    {
        for (auto& m : hub.snapshot())
            if (isMic (m.state.role))
            {
                auto state = hub.getMic (m.index);
                state.phaseOn = ! allTurned;
                hub.setMic (m.index, state);
            }
    };
    addAndMakeVisible (allPhase);
}

StripView::~StripView() = default;

void StripView::update (const juce::Array<MicInfo>& mics, const Scene& scene, int selectedSlot, int groupFilter)
{
    {
        const juce::ScopedValueSetter<bool> guard (refreshing, true);
        const auto show = [] (juce::Slider& s, double v) { if (! s.isMouseButtonDown (true) && ! s.hasKeyboardFocus (true)) s.setValue (v, juce::dontSendNotification); };
        show (lead, scene.leadMs);
        show (clarity, scene.clarity * 100.0);
        show (balance, scene.balance * 100.0);
    }
    const auto found = hub.getBalance();
    meter.set (found);
    {
        juce::String says = "What piles up in the sum once the microphones are lined up (orange), and what is left of it (green), in dB by register.";
        if (found.valid)
            for (int c = 0; c < Clarity::numBands; ++c)
                says << "\n" << juce::String (juce::roundToInt (Clarity::centre[c])) << " Hz:  " << signedDb (found.before[c])
                     << (found.stretches >= 3 ? "  (" + ui::plusMinus() + juce::String (found.doubt[c], 1) + ")" : juce::String()) << ",  left " << signedDb (found.after[c]);
        if (found.valid && found.stretches < 3) says << "\nAnalyse half a minute or more to know how far it holds through the piece.";
        meter.setTooltip (says);
    }
    const auto mix = hub.getMix();
    const bool moved = mix.heard && (! mix.inUse || mix.movedDb >= 1.0);
    levelsText.setText (! mix.present ? (mix.inUse ? "Kept from the mix bus." : "Put one more instance on the mix bus, with the role Mix bus: the real faders are then reckoned with.")
                        : ! mix.heard ? juce::String ("Listening to the mix bus: play the music.")
                        : moved && mix.inUse ? "The faders have moved, by up to " + juce::String (mix.movedDb, 1) + " dB."
                        : moved ? juce::String ("Read from the mix bus.")
                                : "In use, from the mix bus (" + juce::String (juce::roundToInt (100.0 * mix.explained)) + " % of it accounted for).", juce::dontSendNotification);
    levelsText.setColour (juce::Label::textColourId, moved ? ui::warn : ui::dim);
    useLevels.setVisible (moved);

    juce::Array<MicInfo> list;
    for (auto& m : mics)
        if (groupFilter < 0 || m.state.group == groupFilter || m.state.role == Role::mixBus)
            list.add (m);
    while (rows.size() < list.size())
        content.addAndMakeVisible (rows.add (new Row (hub, [this] (int slot) { if (onSelect) onSelect (slot); })));
    while (rows.size() > list.size())
        rows.removeLast();

    allTurned = false;
    for (auto& m : mics) if (isMic (m.state.role)) allTurned = true;
    for (auto& m : mics) if (isMic (m.state.role)) allTurned &= m.state.phaseOn;
    allPhase.setButtonText (allTurned ? "Freq: none" : "Freq: all");

    const int solo = hub.solo();
    for (int i = 0; i < list.size(); ++i)
    {
        const auto& m = list.getReference (i);
        rows[i]->role = m.state.role == Role::mixBus ? (mix.heard ? "These tracks account for " + juce::String (juce::roundToInt (100.0 * mix.explained)) + " % of the mix. Nothing is changed here." : juce::String ("Listens to the mix. Nothing is changed here."))
                                                     : juce::String ("Reference: never delayed or changed.");
        rows[i]->update (m, m.index == selectedSlot, solo, scene);
    }
    resized();
}

void StripView::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (cardHeight);
    const int levelsWidth = 236, meterWidth = 190;
    cards[2] = top.removeFromRight (levelsWidth);
    top.removeFromRight (8);
    const int first = juce::jmax (150, (top.getWidth() - 8) * 24 / 100);
    cards[0] = top.removeFromLeft (first);
    top.removeFromLeft (8);
    cards[1] = top;

    const auto put = [] (juce::Rectangle<int> r, juce::Label& l, juce::Slider& s) { l.setBounds (r.removeFromTop (18)); r.removeFromTop (4); s.setBounds (r.removeFromTop (28)); };
    put (cards[0].reduced (12, 10), leadLabel, lead);
    auto dose = cards[1].reduced (12, 10);
    auto picture = dose.removeFromRight (meterWidth);
    dose.removeFromRight (14);
    const int half = (dose.getWidth() - 12) / 2;
    put (dose.removeFromLeft (half), clarityLabel, clarity);
    dose.removeFromLeft (12);
    put (dose, balanceLabel, balance);
    meter.setBounds (picture.expanded (0, 4));
    auto levels = cards[2].reduced (12, 10);
    levelsLabel.setBounds (levels.removeFromTop (16));
    useLevels.setBounds (levels.getX(), cards[2].getBottom() - 32, 150, 24);
    levelsText.setBounds (levels.withTrimmedTop (2).withHeight (useLevels.isVisible() ? 18 : 44));

    area.removeFromTop (8 + 20); // column titles are painted here
    viewport.setBounds (area);
    int total = 0;
    for (auto* r : rows) total += r->wantedHeight();
    const int w = juce::jmax (Columns::least, area.getWidth() - (total > area.getHeight() ? viewport.getScrollBarThickness() + 2 : 0));
    int y = 0;
    for (auto* r : rows) { r->setBounds (0, y, w, r->wantedHeight()); y += r->wantedHeight(); }
    content.setSize (w, y);
    const Columns c (w);
    allPhase.setBounds (c.byFreq.getStart(), cardHeight + 8, c.byFreq.getLength(), 18);
}

void StripView::paint (juce::Graphics& g)
{
    g.setColour (ui::panel);
    for (auto& c : cards) g.fillRoundedRectangle (c.toFloat(), 7.0f);
    const Columns c (juce::jmax ((int) Columns::least, content.getWidth()));
    const int y = cardHeight + 8;
    g.setColour (ui::dim);
    g.setFont (juce::FontOptions (11.0f));
    const auto title = [&] (juce::Range<int> r, const char* text, int extra = 0) { g.drawText (text, r.getStart(), y, r.getLength() + extra, 18, juce::Justification::centredLeft, false); };
    title (c.name, "Microphone");
    title (c.delayIn, "Delay", 40);
    title (c.delay, "time and distance");
    title (c.treat, "Treat");
    title (c.polarityIn, "Polarity", 34);
    title (c.turnIn, "Phase turn", 50);
    title (c.measured, "best");
    title (c.cuts, "taken off");
    title (c.result, "Sum gains");
    title (c.solo, "Hear");
}
