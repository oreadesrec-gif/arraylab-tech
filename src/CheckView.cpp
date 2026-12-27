#include "CheckView.h"

using namespace arraylab;

CheckView::CheckView()
{
    for (auto* b : { &allButton, &focusButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (7);
        b->setColour (juce::TextButton::buttonOnColourId, ui::accent.withAlpha (0.55f));
        addAndMakeVisible (*b);
    }
    allButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    focusButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    allButton.setToggleState (true, juce::dontSendNotification);
    for (auto* b : { &toneButton, &imageButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (8);
        b->setColour (juce::TextButton::buttonOnColourId, ui::accent.withAlpha (0.55f));
        b->onClick = [this] { repaint(); };
        addAndMakeVisible (*b);
    }
    toneButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    imageButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    toneButton.setToggleState (true, juce::dontSendNotification);
    refineButton.onClick = [this] { if (onRefine) onRefine(); };
    clearButton.onClick = [this] { if (onClearRefine) onClearRefine(); };
    addChildComponent (clearButton);
    matchButton.onClick = [this] { if (onMatch) onMatch (matchButton.getToggleState()); };
    addChildComponent (refineButton); // kept for sessions that used it; its gain proved marginal
    addAndMakeVisible (matchButton);
}

void CheckView::update (const CheckData& d, const juce::String& name, bool isPlaying, bool isBypassed, bool matching, const juce::StringArray& issues)
{
    data = d; focusName = name; playing = isPlaying; bypassed = isBypassed; issueNames = issues;
    matchButton.setToggleState (matching, juce::dontSendNotification);
    refineButton.setEnabled (d.refinePass == 0);
    clearButton.setVisible (d.refined);
    clearButton.setEnabled (d.refinePass == 0);
    refineButton.setButtonText (d.refinePass > 0 ? "Refining: pass " + juce::String (d.refinePass) + " of " + juce::String (d.refinePasses) : juce::String ("Refine phase on the sum"));
    repaint();
}

void CheckView::resized()
{
    auto top = getLocalBounds().reduced (12).removeFromTop (28);
    toneButton.setBounds (top.removeFromLeft (70));
    imageButton.setBounds (top.removeFromLeft (110));
    top.removeFromLeft (14);
    allButton.setBounds (top.removeFromLeft (130));
    focusButton.setBounds (top.removeFromLeft (240));
    matchButton.setBounds (top.removeFromRight (170));
    top.removeFromRight (8);
    clearButton.setBounds (top.removeFromRight (100));
    top.removeFromRight (6);
    refineButton.setBounds (top.removeFromRight (190));
}

using ui::signedDb;

void CheckView::paint (juce::Graphics& g)
{
    g.setColour (ui::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
    auto area = getLocalBounds().reduced (12);
    area.removeFromTop (36);
    if (imageButton.getToggleState()) { paintImage (g, area); return; }

    // Verdict.
    auto verdict = area.removeFromTop (108);
    g.setFont (juce::FontOptions (13.0f));
    g.setColour (ui::dim);
    g.drawText (focusOnSelected() ? "The main array and " + focusName + ", added up on the stereo bus (left and right together)."
                                  : "Every microphone, added up on the stereo bus (left and right together).",
                verdict.removeFromTop (18), juce::Justification::left);

    if (! data.valid)
    {
        g.setColour (ui::warn);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (playing ? "Listening..." : "Press play: the sum is measured on the music as it runs.", verdict.removeFromTop (26), juce::Justification::left);
    }
    else
    {
        // Two things are judged: how full the sum is, and how even. A sum that piles up in one
        // band and cancels in the next is coloured, whatever it gains in level.
        const double v = data.gainAll, uneven = data.hasAdd ? data.evenAfter - data.evenBefore : 0.0;
        const bool worse = v < -0.3 || uneven > 0.3, better = ! worse && (v > 0.3 || uneven < -0.15);
        const auto colour = bypassed ? ui::dim : worse ? ui::bad : better ? ui::good : ui::text;
        const auto amount = [] (double x) { return juce::String (std::abs (x), 1) + " dB"; };
        juce::String headline = bypassed ? "Bypass all is on: nothing is being corrected."
                                : std::abs (v) <= 0.3 && std::abs (uneven) <= 0.15 ? "The corrections change little: " + signedDb (v) + "."
                                : "With the corrections the sum is " + (std::abs (v) <= 0.3 ? juce::String ("as full") : amount (v) + (v > 0.0 ? " fuller" : " thinner"));
        if (! bypassed && data.hasAdd && ! (std::abs (v) <= 0.3 && std::abs (uneven) <= 0.15))
            headline << (uneven > 0.15 ? (v >= -0.3 ? ", but less even." : ", and less even.") : uneven < -0.15 ? (v < -0.3 ? ", but more even." : ", and more even.") : ", and as even.");
        g.setColour (colour);
        g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
        g.drawText (headline, verdict.removeFromTop (28), juce::Justification::left);
        g.setFont (juce::FontOptions (14.0f));
        g.setColour (ui::text);
        juce::String detail = "Lows (below 250 Hz) " + signedDb (data.gainLow) + "      Mids " + signedDb (data.gainMid)
                              + "      Highs (above 2 kHz) " + signedDb (data.gainHigh);
        if (data.hasAdd)
            detail << "      Bumps and dips: " << juce::String (data.evenAfter, 1) << " dB (" << juce::String (data.evenBefore, 1) << " dB as recorded)";
        if (focusOnSelected() && data.hasCorrelation)
            detail << "      Correlation with the main array: " << juce::String (data.correlationBefore, 2) << " -> " << juce::String (data.correlationAfter, 2);
        g.drawText (detail, verdict.removeFromTop (22), juce::Justification::left);
    }
    g.setColour (ui::dim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Top: the sum itself. Grey: as recorded. Blue: with the corrections. Green: where they add, red: where they cancel.",
                verdict.removeFromTop (16), juce::Justification::left);
    g.drawText ("Bottom: how the microphones add up. On the line they add like strangers; above they pile up, below they cancel. An even curve is an uncoloured sum.",
                verdict.removeFromTop (16), juce::Justification::left);

    // The lower third: how the microphones add up, with the two behind each of the worst bumps and dips.
    auto addArea = area.removeFromBottom (juce::jmax (120, area.getHeight() * 2 / 5)).toFloat();
    {
        auto plot = addArea.reduced (0.0f, 6.0f);
        plot.removeFromLeft (38.0f);
        plot.removeFromBottom (20.0f);
        g.setColour (ui::bg);
        g.fillRect (plot);
        const float range = 6.0f; // dB either side of the line
        const auto xOf = [&] (double f) { return plot.getX() + plot.getWidth() * (float) (std::log (f / CheckData::low) / std::log (CheckData::high / CheckData::low)); };
        const auto yOf = [&] (float db) { return plot.getCentreY() - plot.getHeight() * 0.5f * juce::jlimit (-1.0f, 1.0f, db / range); };
        g.setFont (juce::FontOptions (11.0f));
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            g.setColour (ui::line.withAlpha (0.7f));
            g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom());
            g.setColour (ui::dim);
            g.drawText (f >= 1000.0 ? juce::String (f / 1000.0, 0) + " k" : juce::String (f, 0), (int) xOf (f) - 20, (int) plot.getBottom() + 3, 40, 14, juce::Justification::centred);
        }
        for (float db = -range; db <= range; db += 3.0f)
        {
            g.setColour (ui::line.withAlpha (std::abs (db) < 0.01f ? 1.0f : 0.6f));
            g.drawHorizontalLine ((int) yOf (db), plot.getX(), plot.getRight());
            g.setColour (ui::dim);
            g.drawText ((db > 0.0f ? "+" : "") + juce::String ((int) db), (int) plot.getX() - 38, (int) yOf (db) - 7, 32, 14, juce::Justification::right);
        }
        if (data.valid && data.hasAdd)
        {
            const double span = std::log (CheckData::high / CheckData::low);
            const auto fOf = [&] (int b) { return CheckData::low * std::exp (span * (b + 0.5) / CheckData::numBands); };
            juce::Path before, after;
            bool started = false;
            for (int b = 0; b < CheckData::numBands && fOf (b) <= CheckData::addTop; ++b)
            {
                const float x = xOf (fOf (b));
                if (! started) { before.startNewSubPath (x, yOf (data.addBefore[b])); after.startNewSubPath (x, yOf (data.addAfter[b])); started = true; }
                else           { before.lineTo (x, yOf (data.addBefore[b])); after.lineTo (x, yOf (data.addAfter[b])); }
            }
            g.setColour (ui::dim);
            g.strokePath (before, juce::PathStrokeType (1.5f));
            g.setColour (bypassed ? ui::accent.withAlpha (0.4f) : ui::accent);
            g.strokePath (after, juce::PathStrokeType (2.0f));

            // The worst bumps and dips, numbered on the curve and named in the corner.
            g.setFont (juce::FontOptions (12.0f));
            juce::StringArray lines;
            for (int i = 0; i < data.numIssues; ++i)
            {
                const auto& issue = data.issues[i];
                int band = 0;
                for (int b = 0; b < CheckData::numBands; ++b) if (std::abs (fOf (b) - issue.hz) < std::abs (fOf (band) - issue.hz)) band = b;
                const float x = xOf (issue.hz), y = yOf (bypassed ? data.addBefore[band] : data.addAfter[band]);
                g.setColour (ui::warn);
                g.fillEllipse (x - 8.0f, y - 8.0f, 16.0f, 16.0f);
                g.setColour (ui::bg);
                g.drawText (juce::String (i + 1), juce::Rectangle<float> (x - 8.0f, y - 8.0f, 16.0f, 16.0f), juce::Justification::centred, false);
                lines.add (juce::String (i + 1) + "   " + (issue.db >= 0.0 ? "a bump of " : "a dip of ") + juce::String (std::abs (issue.db), 1) + " dB at "
                           + (issue.hz >= 1000.0 ? juce::String (issue.hz / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (issue.hz)) + " Hz")
                           + (i < issueNames.size() && issueNames[i].isNotEmpty() ? ":   " + issueNames[i] : juce::String()));
            }
            if (! lines.isEmpty())
            {
                const float w = 400.0f, h = 16.0f * (float) lines.size() + 8.0f;
                const auto box = juce::Rectangle<float> (plot.getRight() - w - 6.0f, plot.getY() + 6.0f, w, h);
                g.setColour (ui::bg.withAlpha (0.88f));
                g.fillRoundedRectangle (box, 4.0f);
                g.setColour (ui::warn);
                for (int i = 0; i < lines.size(); ++i)
                    g.drawText (lines[i], box.reduced (8.0f, 4.0f).withHeight (16.0f).translated (0.0f, 16.0f * (float) i), juce::Justification::left, false);
            }
        }
        else
        {
            g.setColour (ui::dim);
            g.setFont (juce::FontOptions (12.5f));
            g.drawText (data.valid ? "Listening..." : "", plot.reduced (10.0f), juce::Justification::centredTop, false);
        }
    }

    // Curves.
    auto plot = area.reduced (0, 6).toFloat();
    plot.removeFromLeft (38.0f);
    plot.removeFromBottom (20.0f);
    g.setColour (ui::bg);
    g.fillRect (plot);

    float top = -200.0f;
    if (data.valid)
        for (int b = 0; b < CheckData::numBands; ++b) top = juce::jmax (top, data.before[b], data.after[b]);
    top = data.valid ? std::ceil (top / 6.0f) * 6.0f + 6.0f : 0.0f;
    const float range = 48.0f;
    const auto xOf = [&] (double f) { return plot.getX() + plot.getWidth() * (float) (std::log (f / CheckData::low) / std::log (CheckData::high / CheckData::low)); };
    const auto yOf = [&] (float db) { return plot.getY() + plot.getHeight() * juce::jlimit (0.0f, 1.0f, (top - db) / range); };

    g.setFont (juce::FontOptions (11.0f));
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        g.setColour (ui::line.withAlpha (0.7f));
        g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom());
        g.setColour (ui::dim);
        g.drawText (f >= 1000.0 ? juce::String (f / 1000.0, 0) + " k" : juce::String (f, 0), (int) xOf (f) - 20, (int) plot.getBottom() + 3, 40, 14, juce::Justification::centred);
    }
    for (float db = 0.0f; db <= range; db += 12.0f)
    {
        const float y = plot.getY() + plot.getHeight() * db / range;
        g.setColour (ui::line.withAlpha (0.7f));
        g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        g.setColour (ui::dim);
        g.drawText (juce::String ((int) -db), (int) plot.getX() - 38, (int) y - 7, 32, 14, juce::Justification::right);
    }
    if (! data.valid)
        return;

    const double span = std::log (CheckData::high / CheckData::low);
    const auto fOf = [&] (int b) { return CheckData::low * std::exp (span * (b + 0.5) / CheckData::numBands); };
    juce::Path before, after;
    for (int b = 0; b < CheckData::numBands; ++b)
    {
        const float x = xOf (fOf (b)), yb = yOf (data.before[b]), ya = yOf (data.after[b]);
        if (b == 0) { before.startNewSubPath (x, yb); after.startNewSubPath (x, ya); }
        else        { before.lineTo (x, yb); after.lineTo (x, ya); }
        if (b + 1 < CheckData::numBands) // shade the difference
        {
            const float x2 = xOf (fOf (b + 1));
            juce::Path quad;
            quad.startNewSubPath (x, yb); quad.lineTo (x2, yOf (data.before[b + 1]));
            quad.lineTo (x2, yOf (data.after[b + 1])); quad.lineTo (x, ya); quad.closeSubPath();
            g.setColour ((data.after[b] + data.after[b + 1] >= data.before[b] + data.before[b + 1] ? ui::good : ui::bad).withAlpha (0.28f));
            g.fillPath (quad);
        }
    }
    g.setColour (ui::dim);
    g.strokePath (before, juce::PathStrokeType (1.5f));
    g.setColour (ui::accent);
    g.strokePath (after, juce::PathStrokeType (2.0f));
}

/** Left against right: a microphone moved in time or turned in phase can fill the image or narrow
    it, and pull it to one side, without a trace in the tone. */
void CheckView::paintImage (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto verdict = area.removeFromTop (92);
    if (! data.valid || ! data.hasImage)
    {
        g.setColour (ui::warn);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (playing ? "Listening..." : "Press play: the image is measured on the music as it runs.", verdict.removeFromTop (44), juce::Justification::left);
        return;
    }
    const double wider = data.widthAfter - data.widthBefore, moved = data.sideAfter - data.sideBefore;
    const bool narrower = wider < -1.0, leaning = std::abs (moved) > 0.7;
    juce::String headline = bypassed ? juce::String ("Bypass all is on: nothing is being corrected.")
                          : (std::abs (wider) <= 0.5 ? juce::String ("The image is as wide as recorded") : "The image is " + juce::String (std::abs (wider), 1) + " dB " + (wider > 0.0 ? "wider" : "narrower") + " than recorded")
                                + (std::abs (moved) <= 0.3 ? juce::String (", and has not moved.") : ", and leans " + juce::String (std::abs (moved), 1) + " dB more to the " + (moved > 0.0 ? "right." : "left."));
    g.setColour (bypassed ? ui::dim : narrower || leaning ? ui::warn : ui::good);
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText (headline, verdict.removeFromTop (28), juce::Justification::left);
    g.setColour (ui::text);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText ("Sides against middle " + signedDb (data.widthBefore) + " as recorded, " + signedDb (data.widthAfter) + " now      Right against left " + signedDb (data.sideBefore) + " as recorded, " + signedDb (data.sideAfter) + " now      (200 Hz to 8 kHz)",
                verdict.removeFromTop (22), juce::Justification::left);
    g.setColour (ui::dim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("Top: how alike left and right are. 1: the same, a point in the middle; 0: nothing in common, wide open; below 0: against each other, hollow in mono.", verdict.removeFromTop (16), juce::Justification::left);
    g.drawText ("Bottom: which side is louder. Grey: as recorded. Blue: with the corrections.", verdict.removeFromTop (16), juce::Justification::left);

    const double span = std::log (CheckData::high / CheckData::low);
    const auto draw = [&] (juce::Rectangle<int> r, const float* before, const float* after, float lo, float hi, float step, bool sides)
    {
        auto plot = r.toFloat().reduced (0.0f, 6.0f);
        plot.removeFromLeft (38.0f);
        plot.removeFromBottom (20.0f);
        g.setColour (ui::bg);
        g.fillRect (plot);
        const auto xOf = [&] (double f) { return plot.getX() + plot.getWidth() * (float) (std::log (f / CheckData::low) / span); };
        const auto yOf = [&] (float v) { return plot.getBottom() - plot.getHeight() * juce::jlimit (0.0f, 1.0f, (v - lo) / (hi - lo)); };
        g.setFont (juce::FontOptions (11.0f));
        for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
        {
            g.setColour (ui::line.withAlpha (0.7f));
            g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom());
            g.setColour (ui::dim);
            g.drawText (f >= 1000.0 ? juce::String (f / 1000.0, 0) + " k" : juce::String (f, 0), (int) xOf (f) - 20, (int) plot.getBottom() + 3, 40, 14, juce::Justification::centred);
        }
        for (float v = lo; v <= hi + 0.001f; v += step)
        {
            g.setColour (ui::line.withAlpha (std::abs (v) < 0.001f ? 1.0f : 0.55f));
            g.drawHorizontalLine ((int) yOf (v), plot.getX(), plot.getRight());
            g.setColour (ui::dim);
            const auto text = sides ? (std::abs (v) < 0.001f ? juce::String ("0") : (v > 0.0f ? "R " : "L ") + juce::String (std::abs (v), 0)) : juce::String (v, 1);
            g.drawText (text, (int) plot.getX() - 38, (int) yOf (v) - 7, 32, 14, juce::Justification::right);
        }
        for (int state = 0; state < 2; ++state)
        {
            const float* v = state == 0 ? before : after;
            juce::Path path;
            for (int b = 0; b < CheckData::numBands; ++b)
            {
                // Read over three bands: the image is not heard band by band.
                float sum = 0.0f; int used = 0;
                for (int i = juce::jmax (0, b - 1); i <= juce::jmin (CheckData::numBands - 1, b + 1); ++i) { sum += v[i]; ++used; }
                const juce::Point<float> p { xOf (CheckData::low * std::exp (span * (b + 0.5) / CheckData::numBands)), yOf (sum / (float) used) };
                if (b == 0) path.startNewSubPath (p); else path.lineTo (p);
            }
            g.setColour (state == 0 ? ui::dim : bypassed ? ui::accent.withAlpha (0.4f) : ui::accent);
            g.strokePath (path, juce::PathStrokeType (state == 0 ? 1.5f : 2.0f));
        }
    };
    draw (area.removeFromTop (area.getHeight() * 55 / 100), data.likeBefore, data.likeAfter, -1.0f, 1.0f, 0.5f, false);
    draw (area, data.leanBefore, data.leanAfter, -9.0f, 9.0f, 3.0f, true);
}
