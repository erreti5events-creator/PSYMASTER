// MASTERCHAIN - interfaccia
#pragma once
#include "ui_views.h"

namespace ui
{
class Caption : public Component
{
public:
    Caption (String t, float h, int weight, Colour c, Justification j = Justification::centredLeft) : txt (std::move (t)), ht (h), w (weight), col (c), just (j) { setInterceptsMouseClicks (false, false); }
    void set (const String& t) { if (t != txt) { txt = t; repaint(); } } void colour (Colour c) { if (c != col) { col = c; repaint(); } }
    void paint (Graphics& g) override { g.setColour (col); g.setFont (font (ht, w)); g.drawFittedText (txt, getLocalBounds(), just, jmax (1, (int) ((float) getHeight() / ht)), 0.9f); }
private:
    String txt; float ht; int w; Colour col; Justification just;
};

class Panel : public Component // il pannello di un modulo: titolo, delta, schermi, controlli
{
public:
    Panel (MasterchainProcessor&, int id);
    std::vector<View*> views; std::function<void()> onTick;
    template <typename C> C* add (C* c, int x, int y, int w, int h) { kids.add (c); addAndMakeVisible (c); c->setBounds (x, y, w, h); if (auto* v = dynamic_cast<View*> (c)) views.push_back (v); return c; }
    void paint (Graphics&) override;
    std::vector<Rectangle<int>> boxes; int id;
private:
    void buildEq(); void buildRes(); void buildMb(); void buildComp(); void buildExc(); void buildInf(); void buildWide(); void buildClip(); void buildLim();
    Knob* knob (const String& pid, const String& name, int x, int y, int w = 78, int h = 92, const String& tip = {}) { return add (new Knob (p, pid, name, col, tip), x, y, w, h); }
    Caption* cap (const String& t, int x, int y, int w, int h, float size = 15.f, int weight = 2, Colour c = pal::text) { return add (new Caption (t, size, weight, c), x, y, w, h); }
    TextButton* button (const String& t, int x, int y, int w, int h, std::function<void()> f, const String& tip = {}, bool toggles = false);
    MasterchainProcessor& p; Colour col; OwnedArray<Component> kids; TextButton delta; 
};

class ChainStrip : public Component, public SettableTooltipClient
{
public:
    ChainStrip (MasterchainProcessor& pr) : p (pr) {}
    std::function<void (int)> onSelect; void paint (Graphics&) override; void mouseDown (const MouseEvent&) override; void mouseDrag (const MouseEvent&) override; void mouseUp (const MouseEvent&) override; int selected = 0;
private:
    Rectangle<float> tile (int slot) const { const float w = ((float) getWidth() - gap * 8) / 9.f; return { (float) slot * (w + gap), 0, w, (float) getHeight() }; }
    std::array<int, 9> order() const; void draw (Graphics&, int id, Rectangle<float>, bool ghost); static constexpr float gap = 16.f;
    MasterchainProcessor& p; int drag = -1; float dx = 0; bool moved = false;
};

class Meters : public Component
{
public:
    Meters (MasterchainProcessor&); void paint (Graphics&) override; void tick();
private:
    MasterchainProcessor& p; std::vector<float> gl, gr; TextButton reset { "Azzera" }; Toggle match, bypass; Seg dither; float hold[4] {};
};

class RefWave : public Component { public: RefWave (MasterchainProcessor& pr) : p (pr) {} void paint (Graphics&) override; void mouseDown (const MouseEvent&) override; void mouseDrag (const MouseEvent& e) override { mouseDown (e); } private: MasterchainProcessor& p; };

// ascolta, misura, imposta la catena, poi corregge il volume finche' arriva al bersaglio
class Assistant
{
public:
    explicit Assistant (MasterchainProcessor& pr) : p (pr) {}
    enum State { idle, listening, trimming, done };
    void begin (int curve, double targetLufs, bool onlyMatch); void cancel() { st = idle; msg = {}; } void tick();
    State st = idle; String msg; float progress = 0; bool only = false;
private:
    void apply(); MasterchainProcessor& p; Listener ls; int curve = 0, ticks = 0, passes = 0, quiet = 0; double target = -8, lin = 0; int linN = 0; static constexpr int need = 110;
};
} // namespace ui

class MasterchainEditor : public juce::AudioProcessorEditor, private juce::Timer, public juce::FileDragAndDropTarget
{
public:
    explicit MasterchainEditor (MasterchainProcessor&); ~MasterchainEditor() override;
    void paint (juce::Graphics&) override; void resized() override; void show (int id); void refresh() { timerCallback(); } void openDrawer (int which);
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; } void filesDropped (const juce::StringArray&, int, int) override;
private:
    void timerCallback() override; void presetMenu(); void savePreset(); void updateHeader(); void loadRef (const juce::File&);
    struct Root : juce::Component { MasterchainEditor& e; explicit Root (MasterchainEditor& x) : e (x) {} void paint (juce::Graphics&) override; };
    struct Drawer : juce::Component { void paint (juce::Graphics&) override; juce::OwnedArray<juce::Component> kids; std::function<void()> onTick; };
    void buildAssistant(); void buildReference();
    MasterchainProcessor& p; ui::Look look; Root root; juce::TooltipWindow tips { this, 600 }; ui::ChainStrip strip; ui::Meters meters; std::unique_ptr<ui::Panel> panel; ui::Assistant assistant; Drawer dAssist, dRef; int drawer = -1, frames = 0;
    juce::TextButton preset, prev, next, save { "Salva" }, a { "A" }, b { "B" }, copy { "Copia A/B" }, undoB { "Annulla" }, redoB { "Ripeti" }, asst { "Assistente" }, refB { "Riferimento" }, lat;
    std::unique_ptr<juce::FileChooser> chooser; std::unique_ptr<juce::AlertWindow> ask;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterchainEditor)
};
