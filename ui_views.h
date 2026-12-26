// MASTERCHAIN - schermi: spettro, bande, trasferimento, storia
#pragma once
#include "ui_base.h"

namespace ui
{
class View : public Component
{
public:
    View (MasterchainProcessor& pr, int moduleId) : p (pr), id (moduleId), col (hue (moduleId)) { setOpaque (true); }
    virtual void tick() { repaint(); }
protected:
    static constexpr float lo = -78.f, hi = -6.f; // dB dello spettro inclinato
    Rectangle<float> area() const { return getLocalBounds().toFloat().withTrimmedBottom (18); }
    float xOf (double f) const { auto a = area(); return a.getX() + (float) (std::log (jmax (1.0, f) / 20.0) / std::log (1000.0)) * a.getWidth(); }
    double fOf (float x) const { auto a = area(); return 20.0 * std::pow (1000.0, (double) jlimit (0.f, 1.f, (x - a.getX()) / a.getWidth())); }
    float ySpec (float db) const { auto a = area(); return jmap (jlimit (lo, hi, db), lo, hi, a.getBottom(), a.getY()); }
    void frame (Graphics& g) const { g.fillAll (pal::well); }
    void freqGrid (Graphics& g) const
    {
        auto a = area(); g.setFont (font (12.f));
        for (double f : { 30., 40., 50., 60., 80., 200., 300., 400., 500., 700., 2000., 3000., 4000., 5000., 7000., 15000. }) { g.setColour (pal::line.withAlpha (0.35f)); g.drawVerticalLine (roundToInt (xOf (f)), a.getY(), a.getBottom()); }
        for (double f : { 20., 50., 100., 200., 500., 1000., 2000., 5000., 10000., 20000. })
        {
            const float x = xOf (f); g.setColour (pal::line.withAlpha (0.75f)); g.drawVerticalLine (roundToInt (x), a.getY(), a.getBottom()); g.setColour (pal::faint.brighter (0.25f));
            const String t = f >= 1000 ? String (f / 1000.0, 0) + "k" : String (f, 0); const auto j = f < 25 ? Justification::centredLeft : f > 19000 ? Justification::centredRight : Justification::centred;
            g.drawText (t, Rectangle<float> (f < 25 ? x + 4 : f > 19000 ? x - 34 : x - 20, a.getBottom() + 1, f < 25 || f > 19000 ? 30.f : 40.f, 16), j, false);
        }
    }
    void spectra (Graphics& g, bool postFill = true) const
    {
        auto a = area(); Path q, w; for (int c = 0; c < Analyzer::COL; ++c) { const float x = a.getX() + a.getWidth() * (float) c / (Analyzer::COL - 1), y = ySpec (pre.db[(size_t) c]), y2 = ySpec (post.db[(size_t) c]); if (c == 0) { q.startNewSubPath (x, y); w.startNewSubPath (x, y2); } else { q.lineTo (x, y); w.lineTo (x, y2); } }
        Path f (q); f.lineTo (a.getRight(), a.getBottom()); f.lineTo (a.getX(), a.getBottom()); f.closeSubPath(); g.setColour (pal::faint.withAlpha (0.22f)); g.fillPath (f);
        if (postFill) { Path h (w); h.lineTo (a.getRight(), a.getBottom()); h.lineTo (a.getX(), a.getBottom()); h.closeSubPath(); g.setGradientFill (ColourGradient (col.withAlpha (0.20f), 0, a.getY(), col.withAlpha (0.02f), 0, a.getBottom(), false)); g.fillPath (h); }
        g.setColour (col.withAlpha (0.65f)); g.strokePath (w, PathStrokeType (1.2f));
    }
    void updateSpectra() { const double fs = p.getSampleRate() > 0 ? p.getSampleRate() : 48000.0; pre.update (p.chain.selPre, fs); post.update (p.chain.selPost, fs); }
    MasterchainProcessor& p; int id; Colour col; Analyzer pre, post;
};

// ------------------------------------------------------------------ EQ
class EqView : public View
{
public:
    EqView (MasterchainProcessor& pr) : View (pr, mc::mEQ) { setTooltip2(); }
    std::function<void (int)> onSelect; int sel = 3;
    void tick() override { updateSpectra(); repaint(); }
    static String pid (int b, const char* s) { return "eq" + String (b + 1) + "_" + s; }
    mc::EqBandP band (int b) const
    {
        auto v = [&] (const char* s) { return p.getParam (pid (b, s)); };
        return { v ("on"), v ("type"), v ("f"), v ("g"), v ("q"), v ("slope"), v ("chan"), v ("dyn"), v ("thr"), v ("range"), v ("att"), v ("rel") };
    }
    static Colour bandCol (int b) { static const float h[] = { 0.0f, 0.075f, 0.14f, 0.27f, 0.47f, 0.56f, 0.70f, 0.87f }; return Colour::fromHSL (h[b & 7], 0.72f, 0.68f, 1.f); }
    void paint (Graphics& g) override
    {
        frame (g); auto a = area(); freqGrid (g); spectra (g, false);
        g.setFont (font (12.f)); for (int d = -12; d <= 12; d += 6) { const float y = yG (d); g.setColour (d == 0 ? pal::faint : pal::line.withAlpha (0.6f)); g.drawHorizontalLine (roundToInt (y), a.getX(), a.getRight()); g.setColour (pal::faint.brighter (0.25f)); g.drawText ((d > 0 ? "+" : "") + dbs (d, 0), Rectangle<float> (a.getRight() - 32, y - 15, 28, 14), Justification::centredRight, false); }
        mc::EqBandP b[8]; for (int i = 0; i < 8; ++i) b[i] = band (i);
        const int n = 420; std::vector<float> tot ((size_t) n), live ((size_t) n); bool anyDyn = false;
        const double ma = p.getParam ("eq_match") * 0.01; const auto md = ma > 0 ? p.chain.eq.getMatchCurve() : std::array<float, mc::kMatchPts> {};
        for (int i = 0; i < 8; ++i) if (b[i].on > 0.5 && mc::eqHasDyn (b[i]))
        {   // zona di escursione della banda dinamica
            anyDyn = true; Path z; std::vector<Point<float>> back;
            for (int k = 0; k < n; ++k) { const double f = 20.0 * std::pow (1000.0, (double) k / (n - 1)); const double s = mc::eqMag (b[i], b[i].g, f), e = s * (1 + (mc::db2lin (b[i].range) - 1) * mc::eqDynWeight (b[i], f)); const float x = xOf (f), y1 = yG (mc::lin2db (s)), y2 = yG (mc::lin2db (e)); if (k == 0) z.startNewSubPath (x, y1); else z.lineTo (x, y1); back.push_back ({ x, y2 }); }
            for (auto it = back.rbegin(); it != back.rend(); ++it) z.lineTo (*it);
            z.closeSubPath(); g.setColour (bandCol (i).withAlpha (0.17f)); g.fillPath (z);
        }
        Path t, l; const bool on = p.getParam ("eq_on") > 0.5;
        for (int k = 0; k < n; ++k)
        {
            const double f = 20.0 * std::pow (1000.0, (double) k / (n - 1)); double m = 1, v = 0;
            for (int i = 0; i < 8; ++i) if (b[i].on > 0.5) { m *= mc::eqMag (b[i], b[i].g, f); if (mc::eqHasDyn (b[i])) v += (mc::db2lin (p.chain.eq.bandGr[i].load()) - 1) * mc::eqDynWeight (b[i], f); }
            if (ma > 0) { const double x = (double) k / (n - 1) * (mc::kMatchPts - 1); const int j = jmin (mc::kMatchPts - 2, (int) x); m *= mc::db2lin (ma * (md[(size_t) j] + (md[(size_t) j + 1] - md[(size_t) j]) * (x - j))); }
            const float x = xOf (f), y = yG (mc::lin2db (m)), y2 = yG (mc::lin2db (m * jmax (0.01, 1 + v))); if (k == 0) { t.startNewSubPath (x, y); l.startNewSubPath (x, y2); } else { t.lineTo (x, y); l.lineTo (x, y2); }
        }
        g.saveState(); g.reduceClipRegion (a.toNearestInt());
        if (anyDyn) { g.setColour (pal::text.withAlpha (on ? 0.9f : 0.3f)); g.strokePath (l, PathStrokeType (1.3f)); }
        g.setColour (col.withMultipliedAlpha (on ? 1.f : 0.35f)); g.strokePath (t, PathStrokeType (2.4f, PathStrokeType::curved));
        g.restoreState();
        for (int i = 0; i < 8; ++i)
        {
            if (b[i].on < 0.5) continue; const auto c = node (b[i]); const float r = i == sel ? 11.f : 8.5f; const Colour bc = bandCol (i);
            if (i == sel) { g.setColour (bc.withAlpha (0.25f)); g.fillEllipse (Rectangle<float> (r * 3, r * 3).withCentre (c)); }
            g.setColour (bc); g.fillEllipse (Rectangle<float> (r * 2, r * 2).withCentre (c)); g.setColour (pal::bg); g.setFont (font (i == sel ? 15.f : 12.5f, 2)); g.drawText (String (i + 1), Rectangle<float> (r * 2, r * 2).withCentre (c), Justification::centred, false);
        }
        bool none = true; for (auto& x : b) none = none && x.on < 0.5;
        if (none) { g.setColour (pal::dim); g.setFont (font (16.f)); g.drawText (T ("Doppio clic per aggiungere una banda"), a.withTrimmedTop (a.getHeight() * 0.62f), Justification::centredTop, false); }
        else if (drag >= 0) { g.setColour (pal::text); g.setFont (font (14.f, 1)); g.drawText (hz (b[drag].f) + "   " + dbs (b[drag].g) + " dB   Q " + String (b[drag].q, 2), a.reduced (10, 8).removeFromTop (18), Justification::centredLeft, false); }
    }
    void mouseDown (const MouseEvent& e) override { drag = hit (e.position); if (drag >= 0) { p.undo.beginNewTransaction(); select (drag); for (auto* s : { "f", "g" }) p.apvts.getParameter (pid (drag, s))->beginChangeGesture(); } }
    void mouseDrag (const MouseEvent& e) override
    {
        if (drag < 0) return; auto b = band (drag); set (pid (drag, "f"), fOf (e.position.x)); if (b.type < 2.5 || b.type > 4.5) set (pid (drag, "g"), jlimit (-18.0, 18.0, gOf (e.position.y)));
    }
    void mouseUp (const MouseEvent&) override { if (drag >= 0) for (auto* s : { "f", "g" }) p.apvts.getParameter (pid (drag, s))->endChangeGesture(); drag = -1; }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        const int h = hit (e.position); if (h >= 0) { p.setParam (pid (h, "on"), 0); return; }
        for (int k : { 3, 4, 5, 6, 2, 1, 7, 0 }) if (p.getParam (pid (k, "on")) < 0.5)
        {
            const double f = fOf (e.position.x); p.setParam (pid (k, "type"), f < 35 ? 3 : f > 14000 ? 2 : 0); p.setParam (pid (k, "f"), f); p.setParam (pid (k, "g"), jlimit (-18.0, 18.0, gOf (e.position.y))); p.setParam (pid (k, "q"), 1.0); p.setParam (pid (k, "chan"), 0); p.setParam (pid (k, "dyn"), 0); p.setParam (pid (k, "on"), 1); select (k); break;
        }
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override { const int h = hit (e.position); const int b = h >= 0 ? h : sel; if (band (b).on > 0.5) set (pid (b, "q"), jlimit (0.1, 20.0, p.getParam (pid (b, "q")) * std::pow (2.0, (double) w.deltaY * 1.5))); }
private:
    void setTooltip2() {}
    void set (const String& i, double v) { auto* q = p.apvts.getParameter (i); q->setValueNotifyingHost (q->convertTo0to1 ((float) v)); }
    void select (int b) { sel = b; if (onSelect) onSelect (b); repaint(); }
    float yG (double d) const { auto a = area(); return jmap ((float) jlimit (-20.0, 20.0, d), -18.f, 18.f, a.getBottom() - 6, a.getY() + 6); }
    double gOf (float y) const { auto a = area(); return jmap (y, a.getBottom() - 6, a.getY() + 6, -18.f, 18.f); }
    Point<float> node (const mc::EqBandP& b) const { return { xOf (b.f), yG (b.type > 2.5 && b.type < 4.5 ? 0.0 : b.type > 0.5 && b.type < 2.5 ? b.g * 0.5 : b.type > 4.5 ? 0.0 : b.g) }; }
    int hit (Point<float> q) const { int r = -1; float best = 16.f; for (int i = 0; i < 8; ++i) { auto b = band (i); if (b.on < 0.5) continue; const float d = node (b).getDistanceFrom (q); if (d < best) { best = d; r = i; } } return r; }
    int drag = -1;
};

// ------------------------------------------------------------------ risonanze
class ResView : public View
{
public:
    ResView (MasterchainProcessor& pr) : View (pr, mc::mRES) {}
    void tick() override { updateSpectra(); repaint(); }
    void paint (Graphics& g) override
    {
        frame (g); freqGrid (g); spectra (g); auto a = area(); const float x0 = xOf (p.getParam ("res_lo")), x1 = xOf (p.getParam ("res_hi"));
        g.setColour (pal::well.withAlpha (0.6f)); g.fillRect (a.withRight (x0)); g.fillRect (a.withLeft (x1)); g.setColour (pal::faint); g.drawVerticalLine (roundToInt (x0), a.getY(), a.getBottom()); g.drawVerticalLine (roundToInt (x1), a.getY(), a.getBottom());
        Path r; const float k = a.getHeight() * 0.6f / 18.f; r.startNewSubPath (a.getX(), a.getY()); for (int u = 0; u < 256; ++u) r.lineTo (a.getX() + a.getWidth() * (float) u / 255.f, a.getY() + jmin (18.f, p.chain.res.uiRed[u].load()) * k); r.lineTo (a.getRight(), a.getY()); r.closeSubPath();
        g.setColour (col.withAlpha (0.45f)); g.fillPath (r); g.setColour (col); g.strokePath (r, PathStrokeType (1.5f));
        g.setColour (pal::dim); g.setFont (font (13.f)); g.drawText (T ("Quanto viene tolto, frequenza per frequenza"), a.reduced (10, 8), Justification::topRight, false);
    }
};

// ------------------------------------------------------------------ bande con tagli trascinabili
class BandView : public View
{
public:
    BandView (MasterchainProcessor& pr, int moduleId, StringArray cuts) : View (pr, moduleId), xs (std::move (cuts)) {}
    std::function<void (Graphics&, int, Rectangle<float>)> overlay; std::function<void (Graphics&, Rectangle<float>)> extra;
    void tick() override { updateSpectra(); repaint(); }
    void paint (Graphics& g) override
    {
        frame (g); freqGrid (g); spectra (g); auto a = area(); float x = a.getX();
        for (int b = 0; b <= xs.size(); ++b)
        {
            const float e = b < xs.size() ? xOf (p.getParam (xs[b])) : a.getRight(); auto r = Rectangle<float>::leftTopRightBottom (x, a.getY(), jmax (x, e), a.getBottom());
            if (overlay) overlay (g, b, r);
            if (b < xs.size()) { const bool h = hot == b; g.setColour (h ? pal::text : pal::dim); g.fillRect (e - (h ? 1.f : 0.5f), a.getY(), h ? 2.f : 1.f, a.getHeight()); auto tag = Rectangle<float> (62, 18).withCentre ({ jlimit (a.getX() + 31, a.getRight() - 31, e), a.getBottom() - 14 }); g.setColour (pal::raised); g.fillRoundedRectangle (tag, 3.f); g.setColour (pal::text); g.setFont (font (12.5f, 1)); g.drawText (hz (p.getParam (xs[b])), tag, Justification::centred, false); }
            x = e;
        }
        if (extra) extra (g, a);
    }
    void mouseMove (const MouseEvent& e) override { const int h = hit (e.position.x); if (h != hot) { hot = h; setMouseCursor (h >= 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor); } }
    void mouseDown (const MouseEvent& e) override { d = hit (e.position.x); if (d >= 0) { p.undo.beginNewTransaction(); p.apvts.getParameter (xs[d])->beginChangeGesture(); } }
    void mouseDrag (const MouseEvent& e) override
    {
        if (d < 0) return; double f = fOf (e.position.x); if (d > 0) f = jmax (f, p.getParam (xs[d - 1]) * 1.3); if (d + 1 < xs.size()) f = jmin (f, p.getParam (xs[d + 1]) / 1.3); auto* q = p.apvts.getParameter (xs[d]); q->setValueNotifyingHost (q->convertTo0to1 ((float) f));
    }
    void mouseUp (const MouseEvent&) override { if (d >= 0) p.apvts.getParameter (xs[d])->endChangeGesture(); d = -1; }
private:
    int hit (float x) const { for (int i = 0; i < xs.size(); ++i) if (std::abs (xOf (p.getParam (xs[i])) - x) < 7) return i; return -1; }
    StringArray xs; int hot = -1, d = -1;
};

// ------------------------------------------------------------------ storia: ingresso, uscita, riduzione
class HistView : public View
{
public:
    HistView (MasterchainProcessor& pr, int moduleId, float maxGr = 12.f, bool showGr = true) : View (pr, moduleId), mg (maxGr), grOn (showGr) {}
    void paint (Graphics& g) override
    {
        frame (g); auto a = getLocalBounds().toFloat(); auto& h = p.chain.slot[id].hist; const int W = jmin (mc::HistRing::N - 8, (int) a.getWidth() * 1), w = h.w.load(), n = jmin (W, 600); const float dx = a.getWidth() / (float) n;
        auto y = [&] (float v) { return jmap (jlimit (-30.f, 3.f, (float) mc::lin2db (v)), -30.f, 3.f, a.getBottom(), a.getY() + 2); };
        for (int d : { 0, -6, -12, -18, -24 }) { g.setColour (pal::line.withAlpha (d == 0 ? 1.f : 0.55f)); g.drawHorizontalLine (roundToInt (jmap ((float) d, -30.f, 3.f, a.getBottom(), a.getY() + 2)), a.getX(), a.getRight()); }
        Path in, out, gr; in.startNewSubPath (a.getX(), a.getBottom()); out.startNewSubPath (a.getX(), a.getBottom()); gr.startNewSubPath (a.getX(), a.getY());
        for (int i = 0; i < n; ++i) { const int k = (w - n + i + 2 * mc::HistRing::N) & (mc::HistRing::N - 1); const float x = a.getX() + dx * (float) i; in.lineTo (x, y (h.in[k])); out.lineTo (x, y (h.out[k])); gr.lineTo (x, a.getY() + jlimit (0.f, 1.f, h.gr[k] / mg) * a.getHeight() * 0.6f); }
        in.lineTo (a.getRight(), a.getBottom()); in.closeSubPath(); out.lineTo (a.getRight(), a.getBottom()); out.closeSubPath();
        g.setColour (pal::faint.withAlpha (0.35f)); g.fillPath (in); g.setGradientFill (ColourGradient (col.withAlpha (0.62f), 0, a.getY(), col.withAlpha (0.16f), 0, a.getBottom(), false)); g.fillPath (out);
        g.setFont (font (12.f)); for (int d : { 0, -6, -12, -18, -24 }) { const float yy = jmap ((float) d, -30.f, 3.f, a.getBottom(), a.getY() + 2); auto t = Rectangle<float> (a.getX() + 4, yy - 7, 26, 14); g.setColour (pal::well.withAlpha (0.7f)); g.fillRoundedRectangle (t, 3.f); g.setColour (pal::text.withAlpha (0.75f)); g.drawText (dbs (d, 0), t, Justification::centred, false); }
        if (grOn) { g.setColour (pal::text); g.strokePath (gr, PathStrokeType (1.6f)); const float now = p.chain.slot[id].gr.load(); peak = jmax (now, peak * 0.985f); auto t = Rectangle<float> (a.getRight() - 160, a.getY() + 10, 150, 28); g.setColour (pal::well.withAlpha (0.82f)); g.fillRoundedRectangle (t, 4.f); g.setColour (pal::dim); g.setFont (font (14.f)); g.drawText ("Riduzione", t.reduced (9, 0), Justification::centredLeft, false); g.setColour (pal::text); g.setFont (font (19.f, 1)); g.drawText (dbs (-peak) + " dB", t.reduced (9, 0), Justification::centredRight, false); }
    }
private:
    float mg, peak = 0; bool grOn;
};

// ------------------------------------------------------------------ curva di trasferimento
class TransferView : public View
{
public:
    TransferView (MasterchainProcessor& pr, int moduleId, std::function<double (double)> fn, double maxIn = 1.5) : View (pr, moduleId), f (std::move (fn)), mx (maxIn) {}
    void paint (Graphics& g) override
    {
        frame (g); auto a = getLocalBounds().toFloat().reduced (10); const float m = (float) mx; auto X = [&] (double v) { return jmap ((float) v, -m, m, a.getX(), a.getRight()); }; auto Y = [&] (double v) { return jmap ((float) v, -m, m, a.getBottom(), a.getY()); };
        g.setColour (pal::line.withAlpha (0.6f)); for (double v : { -1., -0.5, 0.5, 1. }) { g.drawVerticalLine (roundToInt (X (v)), a.getY(), a.getBottom()); g.drawHorizontalLine (roundToInt (Y (v)), a.getX(), a.getRight()); }
        g.setColour (pal::faint); g.drawVerticalLine (roundToInt (X (0)), a.getY(), a.getBottom()); g.drawHorizontalLine (roundToInt (Y (0)), a.getX(), a.getRight());
        g.setColour (pal::dim.withAlpha (0.5f)); g.drawLine (X (-m), Y (-m), X (m), Y (m), 1.f);
        auto& h = p.chain.slot[id].hist; const float in = h.in[(h.w.load() - 1 + mc::HistRing::N) & (mc::HistRing::N - 1)]; pk = jmax (in, pk * 0.9f);
        Path c, z; for (int i = 0; i <= 300; ++i) { const double x = -m + 2 * m * i / 300.0; const float y = Y (jlimit (-mx, mx, f (x))); if (i == 0) c.startNewSubPath (X (x), y); else c.lineTo (X (x), y); if (std::abs (x) <= pk) { if (z.isEmpty()) z.startNewSubPath (X (x), y); else z.lineTo (X (x), y); } }
        g.setColour (col.withAlpha (0.55f)); g.strokePath (c, PathStrokeType (2.f)); g.setColour (col.brighter (0.2f)); if (! z.isEmpty()) g.strokePath (z, PathStrokeType (3.6f, PathStrokeType::curved, PathStrokeType::rounded));
    }
private:
    std::function<double (double)> f; double mx; float pk = 0;
};

// ------------------------------------------------------------------ riduzione per banda del limiter (algoritmi IV)
class LimBandsView : public View
{
public:
    LimBandsView (MasterchainProcessor& pr) : View (pr, mc::mLIM) {}
    void paint (Graphics& g) override
    {
        frame (g); auto a = area(); freqGrid (g); const bool iv = p.getParam ("lm_algo") > 2.5;
        if (! iv) { g.setColour (pal::dim); g.setFont (font (15.f)); g.drawText (T ("Gli algoritmi IV distribuiscono la riduzione su 24 bande"), a, Justification::centred, false); return; }
        for (int b = 0; b < mc::LimModule::NB; ++b)
        {
            const float x0 = b == 0 ? a.getX() : xOf (mc::LimModule::edge (b - 1)), x1 = b == mc::LimModule::NB - 1 ? a.getRight() : xOf (mc::LimModule::edge (b)); float& v = s[b]; const float t = p.chain.lim.bandGr[b].load(); v = t > v ? t : v + (t - v) * 0.18f;
            const float hgt = jlimit (0.f, 1.f, v / 12.f) * a.getHeight(); g.setColour (col.withAlpha (0.85f)); g.fillRect (Rectangle<float>::leftTopRightBottom (x0 + 1, a.getY(), x1 - 1, a.getY() + hgt));
        }
        g.setColour (pal::dim); g.setFont (font (13.f)); g.drawText (T ("Riduzione per banda, fondo scala 12 dB"), a.reduced (10, 6), Justification::bottomRight, false);
    }
private:
    float s[24] {};
};
} // namespace ui
