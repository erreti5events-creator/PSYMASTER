// MASTERCHAIN - colori, caratteri e controlli di base
#pragma once
#include "PluginProcessor.h"
#include "BinaryData.h"

namespace ui
{
using namespace juce;
namespace pal
{
    const Colour bg (0xff0f1416), panel (0xff161d20), well (0xff0b1012), raised (0xff202a2e), line (0xff2d3a3f), text (0xffe9ece4), dim (0xff93a1a3), faint (0xff5d6b6e), warn (0xffff6b4a);
}
// La tinta di ogni modulo scalda lungo la catena: dal freddo dell'EQ al caldo del limiter
inline Colour hue (int id)
{
    static const Colour c[] = { Colour (0xff4fc9c0), Colour (0xff57b7e6), Colour (0xff8a9ff2), Colour (0xffb48df0), Colour (0xffdc83cf), Colour (0xfff07f9d), Colour (0xfff58b6c), Colour (0xfff3a94f), Colour (0xfff2cf54) };
    return c[jlimit (0, 8, id)];
}
inline const char* modName (int id) { static const char* n[] = { "EQ dinamico", "Risonanze", "Multibanda", "Compressore", "Armoniche", "Inflator", "Stereo", "Clipper", "Limiter" }; return n[jlimit (0, 8, id)]; }
inline const char* modKey (int id) { static const char* n[] = { "eq", "res", "mb", "comp", "exc", "inf", "wide", "clip", "lim" }; return n[jlimit (0, 8, id)]; }
inline String T (const char* s) { return String (CharPointer_UTF8 (s)); }

inline Typeface::Ptr face (int w)
{
    static Typeface::Ptr f[3] = { Typeface::createSystemTypefaceFor (BinaryData::BarlowSemiCondensedRegular_ttf, BinaryData::BarlowSemiCondensedRegular_ttfSize),
                                  Typeface::createSystemTypefaceFor (BinaryData::BarlowSemiCondensedMedium_ttf, BinaryData::BarlowSemiCondensedMedium_ttfSize),
                                  Typeface::createSystemTypefaceFor (BinaryData::BarlowSemiCondensedSemiBold_ttf, BinaryData::BarlowSemiCondensedSemiBold_ttfSize) };
    return f[jlimit (0, 2, w)];
}
inline Font font (float h, int weight = 0) { return Font (FontOptions (face (weight)).withHeight (h)); }

class Look : public LookAndFeel_V4
{
public:
    Look()
    {
        setColour (PopupMenu::backgroundColourId, pal::raised); setColour (PopupMenu::textColourId, pal::text); setColour (PopupMenu::highlightedBackgroundColourId, pal::line); setColour (PopupMenu::highlightedTextColourId, pal::text); setColour (PopupMenu::headerTextColourId, pal::dim);
        setColour (ComboBox::backgroundColourId, pal::well); setColour (ComboBox::textColourId, pal::text); setColour (ComboBox::outlineColourId, pal::line); setColour (ComboBox::arrowColourId, pal::dim);
        setColour (Slider::textBoxTextColourId, pal::text); setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack); setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack); setColour (Slider::textBoxHighlightColourId, pal::line);
        setColour (TextEditor::backgroundColourId, pal::well); setColour (TextEditor::textColourId, pal::text); setColour (TextEditor::highlightColourId, pal::line); setColour (TextEditor::highlightedTextColourId, pal::text); setColour (TextEditor::outlineColourId, Colours::transparentBlack); setColour (TextEditor::focusedOutlineColourId, pal::faint); setColour (CaretComponent::caretColourId, pal::text);
        setColour (TextButton::textColourOffId, pal::text); setColour (TextButton::textColourOnId, pal::bg); setColour (TextButton::buttonColourId, pal::raised); setColour (TextButton::buttonOnColourId, pal::text);
        setColour (TooltipWindow::backgroundColourId, pal::raised); setColour (TooltipWindow::textColourId, pal::text); setColour (TooltipWindow::outlineColourId, pal::line);
        setColour (AlertWindow::backgroundColourId, pal::raised); setColour (AlertWindow::textColourId, pal::text); setColour (AlertWindow::outlineColourId, pal::line); setColour (Label::textColourId, pal::text);
    }
    Typeface::Ptr getTypefaceForFont (const Font& f) override { return face (f.isBold() ? 2 : 0); }
    Font getPopupMenuFont() override { return font (15.f); }
    Font getComboBoxFont (ComboBox&) override { return font (14.f, 1); }
    Font getTextButtonFont (TextButton&, int h) override { return font (jmin (14.5f, (float) h * 0.62f), 1); }
    Font getLabelFont (Label& l) override { return l.getFont(); }
    Slider::SliderLayout getSliderLayout (Slider& s) override
    {
        Slider::SliderLayout l; auto r = s.getLocalBounds(); l.textBoxBounds = r.removeFromBottom (18); l.sliderBounds = r; return l;
    }
    Label* createSliderTextBox (Slider& s) override { auto* l = LookAndFeel_V4::createSliderTextBox (s); l->setFont (font (14.f, 1)); l->setJustificationType (Justification::centred); return l; }
    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s) override
    {
        const auto r = Rectangle<int> (x, y, w, h).toFloat(); const float d = jmin (r.getWidth(), r.getHeight()) - 6.f, rad = d * 0.5f; const auto c = r.getCentre();
        const Colour hc = s.findColour (Slider::rotarySliderFillColourId).withMultipliedAlpha (s.isEnabled() ? 1.f : 0.35f); const float a = a0 + pos * (a1 - a0);
        float z = a0; if (s.getMinimum() < 0 && s.getMaximum() > 0) z = a0 + (float) s.valueToProportionOfLength (0.0) * (a1 - a0);
        if (s.getProperties().contains ("zero")) z = a0 + (float) s.valueToProportionOfLength ((double) s.getProperties()["zero"]) * (a1 - a0);
        Path t; t.addCentredArc (c.x, c.y, rad, rad, 0, a0, a1, true); g.setColour (pal::line); g.strokePath (t, PathStrokeType (3.f, PathStrokeType::curved, PathStrokeType::rounded));
        if (std::abs (a - z) > 0.01f) { Path v; v.addCentredArc (c.x, c.y, rad, rad, 0, jmin (z, a), jmax (z, a), true); g.setColour (hc); g.strokePath (v, PathStrokeType (3.f, PathStrokeType::curved, PathStrokeType::rounded)); }
        const float br = rad - 6.f; const auto body = Rectangle<float> (br * 2, br * 2).withCentre (c);
        g.setGradientFill (ColourGradient (pal::raised.brighter (s.isMouseOverOrDragging() ? 0.16f : 0.07f), c.x, c.y - br, pal::raised.darker (0.35f), c.x, c.y + br, false)); g.fillEllipse (body);
        g.setColour (Colours::black.withAlpha (0.45f)); g.drawEllipse (body, 1.f);
        const Point<float> dir (std::sin (a), -std::cos (a)); g.setColour (s.isEnabled() ? pal::text : pal::faint); g.drawLine (Line<float> (c + dir * (br * 0.42f), c + dir * (br - 2.5f)), 2.2f);
    }
    void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f); const bool on = b.getToggleState();
        const Colour hc = b.isColourSpecified (TextButton::buttonOnColourId) ? b.findColour (TextButton::buttonOnColourId) : pal::text;
        g.setColour (on ? hc : pal::raised.brighter (down ? 0.2f : over ? 0.1f : 0.f)); g.fillRoundedRectangle (r, 4.f);
    }
    void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
    {
        g.setFont (getTextButtonFont (b, b.getHeight())); g.setColour ((b.getToggleState() ? pal::bg : pal::text).withMultipliedAlpha (b.isEnabled() ? 1.f : 0.4f)); g.drawText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), Justification::centred, false);
    }
    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& c) override
    {
        g.setColour (pal::raised.brighter (c.isMouseOver (true) ? 0.1f : 0.f)); g.fillRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 4.f);
        Path p; const float x = (float) w - 15, y = (float) h * 0.5f; p.addTriangle (x - 4, y - 2, x + 4, y - 2, x, y + 3); g.setColour (pal::dim); g.fillPath (p);
    }
    void positionComboBoxText (ComboBox& c, Label& l) override { l.setBounds (8, 0, c.getWidth() - 28, c.getHeight()); l.setFont (getComboBoxFont (c)); }
    void drawPopupMenuBackground (Graphics& g, int w, int h) override { g.fillAll (pal::raised); g.setColour (pal::line); g.drawRect (0, 0, w, h); }
    void drawTooltip (Graphics& g, const String& t, int w, int h) override { g.fillAll (pal::raised); g.setColour (pal::line); g.drawRect (0, 0, w, h); g.setColour (pal::text); g.setFont (font (14.f)); g.drawFittedText (t, 8, 4, w - 16, h - 8, Justification::centredLeft, 6); }
    Rectangle<int> getTooltipBounds (const String& t, Point<int> p, Rectangle<int> area) override
    {
        AttributedString a; a.append (t, font (14.f)); TextLayout tl; tl.createLayout (a, 300.f); const int w = (int) tl.getWidth() + 22, h = (int) tl.getHeight() + 12;
        return Rectangle<int> (p.x > area.getCentreX() ? p.x - w - 12 : p.x + 18, p.y > area.getCentreY() ? p.y - h - 6 : p.y + 12, w, h).constrainedWithin (area);
    }
};

class Knob : public Component
{
public:
    Slider s; String label;
    Knob (MasterchainProcessor& p, const String& id, const String& nm, Colour c, const String& tip = {}) : label (nm)
    {
        s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag); s.setTextBoxStyle (Slider::TextBoxBelow, false, 80, 18); s.setColour (Slider::rotarySliderFillColourId, c); s.setMouseDragSensitivity (220);
        s.setRotaryParameters (MathConstants<float>::pi * 1.24f, MathConstants<float>::pi * 2.76f, true); s.setTooltip (tip); addAndMakeVisible (s);
        att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.apvts, id, s); s.onDragStart = [&p] { p.undo.beginNewTransaction(); };
        if (id.endsWith ("_width") && id.startsWith ("wd")) s.getProperties().set ("zero", 100.0);
    }
    void resized() override { s.setBounds (getLocalBounds().withTrimmedTop (16)); }
    void paint (Graphics& g) override { g.setColour (isEnabled() ? pal::dim : pal::faint); g.setFont (font (13.5f)); g.drawText (label, getLocalBounds().removeFromTop (16), Justification::centred, false); }
    void enablementChanged() override { repaint(); }
private:
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att;
};

class Toggle : public TextButton
{
public:
    Toggle (MasterchainProcessor& p, const String& id, const String& nm, Colour c, const String& tip = {}) : TextButton (nm) { setClickingTogglesState (true); setColour (TextButton::buttonOnColourId, c); setTooltip (tip); att = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, id, *this); }
private:
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> att;
};

// scelta a segmenti, tutta visibile, un clic
class Seg : public Component, public SettableTooltipClient
{
public:
    Seg (MasterchainProcessor& p, const String& id, const String& nm, Colour c, const String& tip = {}, StringArray shortNames = {}) : label (nm), col (c), att (*p.apvts.getParameter (id), [this] (float v) { sel = roundToInt (v); repaint(); if (onChange) onChange (sel); }, &p.undo)
    {
        items = shortNames.isEmpty() ? dynamic_cast<AudioParameterChoice*> (p.apvts.getParameter (id))->choices : shortNames; setTooltip (tip); att.sendInitialUpdate();
    }
    std::function<void (int)> onChange; int sel = 0;
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); if (label.isNotEmpty()) { g.setColour (pal::dim); g.setFont (font (13.5f)); g.drawText (label, r.removeFromTop (17), Justification::centredLeft, false); }
        g.setColour (pal::well); g.fillRoundedRectangle (r, 4.f);
        for (int i = 0; i < items.size(); ++i)
        {
            auto c = cell (i).toFloat().reduced (2.f); const bool on = i == sel;
            if (on) { g.setColour (col.withMultipliedAlpha (isEnabled() ? 1.f : 0.4f)); g.fillRoundedRectangle (c, 3.f); } else if (i == hot) { g.setColour (pal::raised); g.fillRoundedRectangle (c, 3.f); }
            g.setColour (on ? pal::bg : (isEnabled() ? pal::text : pal::faint)); g.setFont (font (jmin (14.f, c.getHeight() * 0.66f), on ? 2 : 0)); g.drawFittedText (items[i], c.toNearestInt().reduced (2, 0), Justification::centred, 1, 0.8f);
        }
    }
    void mouseMove (const MouseEvent& e) override { const int h = at (e.getPosition()); if (h != hot) { hot = h; repaint(); } }
    void mouseExit (const MouseEvent&) override { hot = -1; repaint(); }
    void mouseDown (const MouseEvent& e) override { const int i = at (e.getPosition()); if (i >= 0 && isEnabled()) att.setValueAsCompleteGesture ((float) i); }
private:
    Rectangle<int> cell (int i) const { auto r = getLocalBounds(); if (label.isNotEmpty()) r.removeFromTop (17); const int n = items.size(); return { r.getX() + r.getWidth() * i / n, r.getY(), r.getWidth() * (i + 1) / n - r.getWidth() * i / n, r.getHeight() }; }
    int at (Point<int> p) const { for (int i = 0; i < items.size(); ++i) if (cell (i).contains (p)) return i; return -1; }
    String label; Colour col; StringArray items; int hot = -1; ParameterAttachment att;
};

inline String hz (double f) { return f >= 1000 ? String (f / 1000.0, f >= 9950 ? 1 : 2) + " kHz" : String (roundToInt (f)) + " Hz"; }
inline String dbs (double v, int dec = 1) { if (v <= -99) return T ("−∞"); String s (std::abs (v), dec); return (v < -0.5 * std::pow (10.0, -dec) ? T ("−") : String()) + s; }
} // namespace ui
