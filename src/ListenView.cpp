#include "ListenView.h"

using namespace arraylab;

ListenView::ListenView (Hub& h) : hub (h)
{
    for (int i = 0; i < 4; ++i)
    {
        pick[i].setButtonText (i == 0 ? "Bypass: as recorded" : "Settings " + juce::String::charToString ((juce::juce_wchar) ('A' + i - 1)));
        pick[i].onClick = [this] { update(); };
        addAndMakeVisible (pick[i]);
    }
    pick[0].setToggleState (true, juce::dontSendNotification);
    pick[1 + juce::jlimit (0, 2, hub.activeShot())].setToggleState (true, juce::dontSendNotification);
    for (int i = 0; i < 3; ++i)
    {
        play[i].setButtonText (juce::String (i + 1));
        play[i].setColour (juce::TextButton::buttonOnColourId, ui::accent.darker (0.3f));
        play[i].onClick = [this, i] { hub.playBlind (i); update(); };
        addChildComponent (play[i]);
    }
    start.setColour (juce::TextButton::buttonColourId, ui::accent.darker (0.5f));
    vote.setColour (juce::TextButton::buttonColourId, ui::good.darker (0.6f));
    start.onClick = [this]
    {
        std::vector<int> choices;
        for (int i = 0; i < 4; ++i) if (pick[i].getToggleState() && pick[i].isEnabled()) choices.push_back (i - 1);
        hub.startBlind (choices);
        update();
    };
    vote.onClick = [this] { hub.voteBlind (state.playing); update(); };
    reveal.onClick = [this] { hub.revealBlind(); update(); };
    end.onClick = [this] { hub.endBlind(); update(); };
    addAndMakeVisible (start);
    for (auto* b : { &vote, &reveal, &end }) addChildComponent (*b);
}

juce::String ListenView::nameOf (int choice)
{
    return choice < 0 ? juce::String ("Bypass: as recorded") : "Settings " + juce::String::charToString ((juce::juce_wchar) ('A' + choice));
}

void ListenView::update()
{
    state = hub.getBlind();
    canMatch = hub.canMatchLevels();
    int chosen = 0;
    for (int i = 0; i < 4; ++i)
    {
        const bool there = i == 0 || hub.hasShot (i - 1);
        pick[i].setEnabled (there);
        pick[i].setVisible (! state.on);
        chosen += there && pick[i].getToggleState() ? 1 : 0;
    }
    start.setVisible (! state.on);
    start.setEnabled (canMatch && (chosen == 2 || chosen == 3));
    for (int i = 0; i < 3; ++i)
    {
        play[i].setVisible (state.on && i < state.count);
        play[i].setToggleState (state.playing == i, juce::dontSendNotification);
        if (state.on && state.revealed && i < state.count) play[i].setButtonText (nameOf (state.choices[state.order[i]]));
        else                                               play[i].setButtonText (juce::String (i + 1));
    }
    vote.setVisible (state.on && ! state.revealed);
    reveal.setVisible (state.on && ! state.revealed);
    reveal.setEnabled (state.rounds > 0);
    end.setVisible (state.on);
    resized();
    repaint();
}

void ListenView::resized()
{
    auto area = getLocalBounds().reduced (24, 20);
    area.removeFromTop (92);
    if (! state.on)
    {
        for (auto& p : pick) { p.setBounds (area.removeFromTop (30).withWidth (300)); area.removeFromTop (4); }
        area.removeFromTop (14);
        start.setBounds (area.removeFromTop (38).withWidth (220));
        return;
    }
    const int count = juce::jmax (1, state.count), w = juce::jmin (230, (area.getWidth() - 14 * (count - 1)) / count);
    auto line = area.removeFromTop (92);
    for (int i = 0; i < count; ++i) { play[i].setBounds (line.removeFromLeft (w)); line.removeFromLeft (14); }
    area.removeFromTop (18);
    auto below = area.removeFromTop (38);
    if (! state.revealed)
    {
        vote.setBounds (below.removeFromLeft (190)); below.removeFromLeft (10);
        reveal.setBounds (below.removeFromLeft (190)); below.removeFromLeft (10);
    }
    end.setBounds (below.removeFromLeft (90));
}

void ListenView::paint (juce::Graphics& g)
{
    g.setColour (ui::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 7.0f);
    auto area = getLocalBounds().reduced (24, 20);
    g.setColour (ui::text);
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText (state.revealed ? "Now you know" : state.on ? "Which one do you prefer?" : "Listen without knowing", area.removeFromTop (28), juce::Justification::centredLeft, false);
    g.setColour (ui::dim);
    g.setFont (juce::FontOptions (13.5f));
    const juce::String says = state.revealed ? "The buttons now carry their names. End brings your settings back as they were."
                            : state.on ? "Go from one to the other as long as you like while the music plays, then vote. They are dealt again after each vote; ten votes or so begin to say something."
                                       : "Two or three ways of hearing the session, at equal loudness, behind buttons 1, 2, 3. Settings A, B, C are those of the buttons at the top: "
                                         "for instance, A with Balance at 100 %, B with Balance at 0 %.";
    g.drawFittedText (says, area.removeFromTop (44), juce::Justification::topLeft, 3, 1.0f);

    if (! state.on)
    {
        if (! canMatch)
        {
            g.setColour (ui::warn);
            g.drawFittedText ("Analyse the music first: how loud each way comes out is worked out from the analysis, and it is not kept from one session to the next.",
                              area.withTrimmedTop (230).removeFromTop (40), juce::Justification::topLeft, 2, 1.0f);
        }
        return;
    }
    area.removeFromTop (20 + 92 + 18 + 38 + 26);
    g.setColour (ui::dim);
    g.drawText (juce::String (state.rounds) + (state.rounds == 1 ? " vote so far" : " votes so far"), area.removeFromTop (20), juce::Justification::centredLeft, false);
    if (! state.revealed) return;

    area.removeFromTop (8);
    int top = 0;
    for (int i = 0; i < state.count; ++i)
    {
        top = juce::jmax (top, state.wins[i]);
        auto row = area.removeFromTop (30);
        g.setColour (ui::text);
        g.drawText (nameOf (state.choices[i]), row.removeFromLeft (180), juce::Justification::centredLeft, false);
        const auto count = row.removeFromLeft (40);
        g.drawText (juce::String (state.wins[i]), count, juce::Justification::centredLeft, false);
        const auto track = row.withWidth (juce::jmin (320, row.getWidth())).reduced (0, 9).toFloat();
        g.setColour (ui::panel2);
        g.fillRoundedRectangle (track, 4.0f);
        g.setColour (ui::accent);
        if (state.wins[i] > 0) g.fillRoundedRectangle (track.withWidth (track.getWidth() * (float) state.wins[i] / (float) state.rounds), 4.0f);
    }
    // How often would votes given at random put one of them this far ahead?
    const double p = 1.0 / state.count;
    double chance = 0.0, term = std::pow (1.0 - p, state.rounds);
    for (int k = 0; k <= state.rounds; ++k)
    {
        if (k >= top) chance += term;
        term *= (double) (state.rounds - k) / (k + 1) * p / (1.0 - p);
    }
    chance = juce::jmin (1.0, chance * state.count);
    area.removeFromTop (12);
    g.setColour (chance < 0.1 ? ui::good : ui::warn);
    g.drawFittedText (chance < 0.1 ? "Votes given at random would do as much only " + (chance < 0.01 ? juce::String (juce::jmax (0.1, 100.0 * chance), 1) : juce::String (juce::roundToInt (100.0 * chance))) + " times in a hundred: this is a preference."
                                   : "Votes given at random would do as much " + juce::String (juce::roundToInt (100.0 * chance)) + " times in a hundred: nothing is settled yet.",
                      area.removeFromTop (40), juce::Justification::topLeft, 2, 1.0f);
}
