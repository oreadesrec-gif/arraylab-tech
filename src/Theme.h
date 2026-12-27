#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Scene.h"

namespace ui
{
const juce::Colour bg { 0xff101317 }, panel { 0xff181c22 }, panel2 { 0xff232932 }, line { 0xff303844 },
                   text { 0xffe9ecf1 }, dim { 0xff909bab }, accent { 0xff58b4ff },
                   good { 0xff6fd08c }, warn { 0xffffa94d }, bad { 0xffe8736f };

inline juce::Colour groupColour (int group)
{
    static const juce::uint32 c[arraylab::kMaxGroups] = { 0xff4fb3ff, 0xffffa94d, 0xff6fd08c, 0xffd58cff,
                                                          0xffff7b9c, 0xffe8d35a, 0xff5fd6c8, 0xffb0b8c4 };
    return juce::Colour (c[juce::jlimit (0, arraylab::kMaxGroups - 1, group)]);
}

constexpr int numMicColours = 10;
inline juce::Colour paletteColour (int index)
{
    static const juce::uint32 c[numMicColours] = { 0xffff5d5d, 0xffff9f43, 0xfff4d03f, 0xff6fd08c, 0xff3fc9b8,
                                                   0xff4fb3ff, 0xff7d8cff, 0xffc084fc, 0xffff7eb6, 0xffb8c0cc };
    return juce::Colour (c[juce::jlimit (0, numMicColours - 1, index)]);
}

/** A microphone's colour: its own if the user picked one, else its group's. */
inline juce::Colour micColour (int colourIndex, int group)
{
    return colourIndex >= 0 ? paletteColour (colourIndex) : groupColour (group);
}

inline juce::StringArray roleNames()    { return { "Spot", "Main L", "Main R", "Main C", "Main pair (stereo track)", "Outrigger", "Ambience", "Mix bus (listens only)" }; }
inline juce::StringArray patternNames() { return { "Omni", "Wide cardioid", "Cardioid", "Supercardioid", "Hypercardioid", "Figure-8" }; }
inline juce::StringArray arrayNames()   { return { "AB", "ORTF", "NOS", "XY", "Blumlein", "Decca Tree", "Custom" }; }

inline juce::String plusMinus() { return juce::String::fromUTF8 ("\xc2\xb1"); }
inline juce::String degree()    { return juce::String::fromUTF8 ("\xc2\xb0"); }
inline juce::String dot()       { return juce::String::fromUTF8 ("  \xc2\xb7  "); }
inline juce::String signedDb (double v, int decimals = 1)
{
    if (std::abs (v) < 0.5 * std::pow (10.0, -decimals)) v = 0.0;
    return juce::String (v >= 0.0 ? "+" : "") + juce::String (v, decimals) + " dB";
}

/** Flat and quiet: what is on is lit, the rest recedes. */
class Look : public juce::LookAndFeel_V4
{
public:
    Look() : juce::LookAndFeel_V4 (scheme())
    {
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::TextButton::buttonColourId, panel2);
        setColour (juce::TextButton::buttonOnColourId, accent.darker (0.4f));
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::ComboBox::backgroundColourId, panel2);
        setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::TextEditor::backgroundColourId, panel2);
        setColour (juce::TextEditor::outlineColourId, line);
        setColour (juce::TextEditor::focusedOutlineColourId, accent);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::PopupMenu::backgroundColourId, panel);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.darker (0.7f));
        setColour (juce::TooltipWindow::backgroundColourId, panel2);
        setColour (juce::TooltipWindow::outlineColourId, line);
        setColour (juce::ScrollBar::thumbColourId, line.brighter (0.15f));
    }

    juce::Font getTextButtonFont (juce::TextButton&, int height) override { return juce::Font (juce::FontOptions (juce::jmin (13.5f, (float) height * 0.6f))); }
    juce::Font getComboBoxFont (juce::ComboBox&) override                 { return juce::Font (juce::FontOptions (13.5f)); }
    juce::Font getPopupMenuFont() override                                { return juce::Font (juce::FontOptions (14.0f)); }
    int getDefaultScrollbarWidth() override                               { return 9; }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool over, bool down) override
    {
        const auto area = b.getLocalBounds().toFloat().reduced (0.5f);
        auto fill = colour.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.35f);
        if (down) fill = fill.darker (0.15f); else if (over && b.isEnabled()) fill = fill.brighter (0.12f);
        const bool l = b.isConnectedOnLeft(), r = b.isConnectedOnRight();
        juce::Path shape;
        shape.addRoundedRectangle (area.getX(), area.getY(), area.getWidth(), area.getHeight(), 5.0f, 5.0f, ! l, ! r, ! l, ! r);
        g.setColour (fill);
        g.fillPath (shape);
        g.setColour (line.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
        if (! b.getToggleState()) g.strokePath (shape, juce::PathStrokeType (1.0f));
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float lo, float hi, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearBar) { LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, lo, hi, style, s); return; }
        const auto area = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (0.5f);
        const float alpha = s.isEnabled() ? 1.0f : 0.4f;
        g.setColour (s.findColour (juce::Slider::backgroundColourId).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (area, 5.0f);
        // From nothing: a value below zero is drawn to the left of it.
        const double zero = juce::jlimit (s.getMinimum(), s.getMaximum(), 0.0);
        const float from = area.getX() + area.getWidth() * (float) s.valueToProportionOfLength (zero);
        {
            juce::Graphics::ScopedSaveState clip (g);
            juce::Path shape;
            shape.addRoundedRectangle (area, 5.0f);
            g.reduceClipRegion (shape);
            g.setColour (s.findColour (juce::Slider::trackColourId).withMultipliedAlpha (alpha));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (from, pos), area.getY(), juce::jmax (from, pos), area.getBottom()));
            if (std::abs (pos - from) > 0.5f)
            {
                g.setColour (s.findColour (juce::Slider::trackColourId).withAlpha (alpha));
                g.fillRect (pos - (pos > from ? 2.0f : 0.0f), area.getY(), 2.0f, area.getHeight());
            }
        }
        g.setColour ((s.hasKeyboardFocus (true) ? accent : line).withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (area, 5.0f, 1.0f);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        const float h = 16.0f, w = 28.0f, y = ((float) b.getHeight() - h) * 0.5f, alpha = b.isEnabled() ? 1.0f : 0.4f;
        const bool on = b.getToggleState();
        g.setColour ((on ? accent.darker (0.25f) : over ? line.brighter (0.15f) : line).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (1.0f, y, w, h, h * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (alpha * (on ? 1.0f : 0.7f)));
        g.fillEllipse (on ? 1.0f + w - h + 2.0f : 3.0f, y + 2.0f, h - 4.0f, h - 4.0f);
        g.setColour (text.withAlpha (alpha));
        g.setFont (juce::FontOptions (13.0f));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft ((int) w + 9), juce::Justification::centredLeft, 2, 0.9f);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        const auto area = juce::Rectangle<int> (w, h).toFloat().reduced (0.5f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (area, 5.0f);
        g.setColour (box.findColour (juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle (area, 5.0f, 1.0f);
        juce::Path arrow;
        const float cx = (float) w - 14.0f, cy = (float) h * 0.5f;
        arrow.startNewSubPath (cx - 4.0f, cy - 2.0f); arrow.lineTo (cx, cy + 2.5f); arrow.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 1.0f : 0.3f));
        g.strokePath (arrow, juce::PathStrokeType (1.6f));
    }

private:
    static ColourScheme scheme() { return { bg.getARGB(), panel2.getARGB(), panel.getARGB(), line.getARGB(), text.getARGB(), accent.darker (0.5f).getARGB(), text.getARGB(), accent.darker (0.7f).getARGB(), text.getARGB() }; }
};

/** A small lamp: one function in, or bypassed with its value kept. */
class Lamp : public juce::Button
{
public:
    Lamp() : juce::Button ({}) { setClickingTogglesState (true); }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = juce::Rectangle<float> (11.0f, 11.0f).withCentre (getLocalBounds().toFloat().getCentre());
        const float alpha = isEnabled() ? 1.0f : 0.35f;
        if (getToggleState())
        {
            g.setColour (good.withAlpha (0.22f * alpha));
            g.fillEllipse (r.expanded (3.0f));
            g.setColour (good.withAlpha (alpha));
            g.fillEllipse (r.reduced (1.0f));
        }
        g.setColour ((getToggleState() ? good : over ? ui::text : dim).withAlpha (alpha));
        g.drawEllipse (r.reduced (1.0f), 1.4f);
    }
};
}
