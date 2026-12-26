// MASTERCHAIN - interfaccia: testata, catena, misure, assistente, riferimento
#include "PluginEditor.h"
using namespace juce;

namespace ui
{
// ============================================================================ striscia della catena
std::array<int, 9> ChainStrip::order() const { std::array<int, 9> o {}; int t[mc::kNumFree]; if (! mc::unpackOrder (p.chain.order.load(), t)) mc::unpackOrder (mc::defaultOrder(), t); for (int i = 0; i < mc::kNumFree; ++i) o[(size_t) i] = t[i]; o[8] = mc::mLIM; return o; }
void ChainStrip::draw (Graphics& g, int id, Rectangle<float> r, bool ghost)
{
    const bool on = p.getParam (String (modKey (id)) + "_on") > 0.5, sel = id == selected; const Colour c = hue (id); r = r.reduced (0.5f);
    g.setColour (sel ? pal::panel.brighter (0.10f) : pal::panel); g.fillRoundedRectangle (r, 6.f);
    if (on)
    {   // riduzione degli ultimi secondi, scende dall'alto
        auto& h = p.chain.slot[id].hist; const int w = h.w.load(), n = 120; Path q; auto a = r.reduced (2.f).withTrimmedTop (30.f); q.startNewSubPath (a.getX(), a.getBottom()); const bool lvl = id == mc::mEXC || id == mc::mINF || id == mc::mWIDE;
        for (int i = 0; i < n; ++i) { float v = 0; for (int j = 0; j < 4; ++j) { const int k = (w - (n - i) * 4 + j + 2 * mc::HistRing::N) & (mc::HistRing::N - 1); v = jmax (v, lvl ? h.out[k] : h.gr[k]); } q.lineTo (a.getX() + a.getWidth() * (float) i / (n - 1), a.getBottom() - jlimit (0.02f, 1.f, lvl ? (float) (mc::lin2db (v) + 36) / 36.f : v / 9.f) * a.getHeight()); }
        q.lineTo (a.getRight(), a.getBottom()); q.closeSubPath(); g.setColour (c.withAlpha (lvl ? 0.16f : 0.42f)); g.fillPath (q);
    }
    if (sel || ghost) { g.setColour (c); g.drawRoundedRectangle (r, 6.f, 1.8f); }
    auto t = r.withHeight (32).reduced (9, 0); auto led = Rectangle<float> (13, 13).withCentre ({ t.getX() + 7, t.getCentreY() }); g.setColour (on ? c : pal::line); g.fillEllipse (led); if (! on) { g.setColour (pal::faint); g.drawEllipse (led.reduced (1), 1.4f); }
    static const char* sh[] = { "EQ din.", "Risonanze", "Multib.", "Compr.", "Armoniche", "Inflator", "Stereo", "Clipper", "Limiter" };
    g.setColour (on ? pal::text : pal::faint.brighter (0.3f)); g.setFont (font (16.f, sel ? 2 : 1)); g.drawText (sh[id], t.withTrimmedLeft (20), Justification::centredLeft, false);
    if (on && (id == mc::mEQ || id == mc::mRES || id == mc::mMB || id == mc::mCOMP || id == mc::mCLIP || id == mc::mLIM)) { const float v = p.chain.slot[id].gr.load(); if (v > 0.05f) { g.setColour (pal::text); g.setFont (font (14.f, 1)); g.drawText ((id == mc::mEQ ? T ("±") : T ("−")) + String (v, 1), r.reduced (10, 6), Justification::bottomRight, false); } }
}
void ChainStrip::paint (Graphics& g)
{
    const auto o = order();
    for (int i = 0; i < 8; ++i)
    {   // anelli fra un modulo e l'altro
        auto a = tile (i), b = tile (i + 1); const auto c = Point<float> ((a.getRight() + b.getX()) * 0.5f, a.getCentreY()); const Colour k = hue (o[(size_t) i]).interpolatedWith (hue (o[(size_t) i + 1]), 0.5f); g.setColour (k.withAlpha (0.8f));
        g.drawRoundedRectangle (Rectangle<float> (11, 7).withCentre ({ c.x - 3.f, c.y }), 3.5f, 1.6f); g.drawRoundedRectangle (Rectangle<float> (11, 7).withCentre ({ c.x + 3.f, c.y }), 3.5f, 1.6f);
    }
    for (int i = 0; i < 9; ++i) if (! (moved && i == drag)) draw (g, o[(size_t) i], tile (i), false);
    if (moved && drag >= 0) draw (g, o[(size_t) drag], tile (drag).translated (dx, 0), true);
}
void ChainStrip::mouseDown (const MouseEvent& e)
{
    const auto o = order(); drag = -1; moved = false;
    for (int i = 0; i < 9; ++i) if (tile (i).contains (e.position))
    {
        const int id = o[(size_t) i]; auto t = tile (i); if (e.position.x < t.getX() + 27 && e.position.y < 32) { const String k = String (modKey (id)) + "_on"; p.undo.beginNewTransaction(); p.setParam (k, p.getParam (k) > 0.5 ? 0 : 1); repaint(); return; }
        selected = id; if (onSelect) onSelect (id); if (i < 8) drag = i; repaint();
    }
}
void ChainStrip::mouseDrag (const MouseEvent& e) { if (drag < 0) return; dx = (float) e.getDistanceFromDragStartX(); if (std::abs (dx) > 8) moved = true; if (moved) repaint(); }
void ChainStrip::mouseUp (const MouseEvent&)
{
    if (moved && drag >= 0)
    {
        auto o = order(); const float cx = tile (drag).getCentreX() + dx; int to = 0; float best = 1e9f; for (int i = 0; i < 8; ++i) { const float d = std::abs (tile (i).getCentreX() - cx); if (d < best) { best = d; to = i; } }
        if (to != drag) { std::vector<int> v (o.begin(), o.begin() + 8); const int id = v[(size_t) drag]; v.erase (v.begin() + drag); v.insert (v.begin() + to, id); p.setOrder (mc::packOrder (v.data())); }
    }
    drag = -1; moved = false; repaint();
}

// ============================================================================ misure
Meters::Meters (MasterchainProcessor& pr) : p (pr), gl (1400), gr (1400), match (pr, "gain_match", "A pari volume", Colour (0xff9fd08a), T ("Riporta l'uscita al volume dell'ingresso, così giudichi il suono e non il livello. In export si spegne da solo.")), bypass (pr, "bypass", "Bypass", pal::warn, T ("Tutta la catena spenta, allineata al campione")), dither (pr, "dither", "Dither", pal::text, T ("Sceglilo uguale ai bit del file che esporti. Per 32 bit float: spento"), { "No", "24", "16", "16 sag." })
{
    for (auto* c : std::initializer_list<Component*> { &reset, &match, &bypass, &dither }) addAndMakeVisible (c);
    reset.onClick = [this] { p.chain.loud.requestReset(); p.chain.loudIn.requestReset(); p.chain.resetPeaks = true; }; reset.setTooltip (T ("Riparte da zero con le misure integrate e i picchi")); setSize (220, 630);
    reset.setBounds (150, 10, 60, 24); match.setBounds (10, 530, 118, 30); bypass.setBounds (134, 530, 76, 30); dither.setBounds (10, 570, 200, 47);
}
void Meters::tick() { p.chain.tapOut.read (gl.data(), gr.data(), (int) gl.size()); repaint(); }
void Meters::paint (Graphics& g)
{
    g.setColour (pal::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.f); auto& L = p.chain.loud; const float I = L.Integ.load();
    g.setColour (pal::dim); g.setFont (font (14.f)); g.drawText ("LUFS integrati", 12, 10, 120, 22, Justification::centredLeft); g.setColour (pal::text); g.setFont (font (52.f, 1)); g.drawText (I < -70 ? T ("—") : dbs (I), 10, 30, 200, 52, Justification::centredLeft);
    auto row = [&] (const char* n, const String& v, int y, Colour c = pal::text) { g.setColour (pal::dim); g.setFont (font (14.5f)); g.drawText (T (n), 12, y, 120, 20, Justification::centredLeft); g.setColour (c); g.setFont (font (16.f, 1)); g.drawText (v, 90, y, 118, 20, Justification::centredRight); };
    const float M = L.M.load(), S = L.S.load(), tp = (float) mc::lin2db (p.chain.tpMax.load()); auto lf = [] (float v) { return v < -70 ? T ("—") : dbs (v); };
    row ("Momentanei", lf (M), 88); row ("Breve termine", lf (S), 109); row ("Escursione (LRA)", String (L.LRA.load(), 1), 130); row ("True peak max", tp < -90 ? T ("—") : dbs (tp, 2), 151, tp > 0.f ? pal::warn : pal::text); row ("Picco/volume (PLR)", I < -70 || tp < -90 ? T ("—") : String (tp - I, 1), 172);
    // barre ingresso e uscita
    const float v[4] = { p.chain.inPk[0].load(), p.chain.inPk[1].load(), p.chain.outPk[0].load(), p.chain.outPk[1].load() }; const int y0 = 204, h = 18; const char* n[] = { "In", "", "Out", "" };
    auto X = [] (float db) { return jmap (jlimit (-48.f, 3.f, db), -48.f, 3.f, 40.f, 208.f); };
    for (int i = 0; i < 4; ++i)
    {
        const float db = (float) mc::lin2db (v[i]), y = (float) (y0 + (i / 2) * 26 + (i % 2) * 10); hold[i] = jmax (db, hold[i] - 0.25f); g.setColour (pal::well); g.fillRect (40.f, y, 168.f, 8.f); const float x = X (db); if (x > 40) { g.setGradientFill (ColourGradient (i < 2 ? pal::faint : hue (0), 40, 0, i < 2 ? pal::dim : hue (8), 190, 0, false)); g.fillRect (40.f, y, x - 40.f, 8.f); }
        if (hold[i] > -48) { g.setColour (hold[i] > 0 ? pal::warn : pal::text); g.fillRect (X (hold[i]), y, 1.5f, 8.f); } if (n[i][0]) { g.setColour (pal::dim); g.setFont (font (14.f)); g.drawText (n[i], 12, (int) y - 1, 28, h, Justification::centredLeft); }
    }
    g.setFont (font (12.f)); for (int d : { -36, -24, -12, -6, 0 }) { g.setColour (pal::faint.brighter (0.25f)); g.drawText (dbs (d, 0), Rectangle<float> (26, 14).withCentre ({ X ((float) d), (float) y0 + 58 }), Justification::centred, false); }
    // goniometro
    auto sq = Rectangle<float> (10, 274, 200, 164); g.setColour (pal::well); g.fillRoundedRectangle (sq, 4.f); g.saveState(); g.reduceClipRegion (sq.toNearestInt()); const auto c = sq.getCentre(); g.setColour (pal::line); g.drawLine (c.x - 74, c.y - 74, c.x + 74, c.y + 74, 1); g.drawLine (c.x + 74, c.y - 74, c.x - 74, c.y + 74, 1); g.drawVerticalLine ((int) c.x, sq.getY(), sq.getBottom());
    float pk = 0.05f; for (size_t i = 0; i < gl.size(); ++i) pk = jmax (pk, std::abs (gl[i]), std::abs (gr[i])); const float k = 78.f / pk; g.setColour (hue (6).withAlpha (0.55f)); RectangleList<float> dots; for (size_t i = 0; i < gl.size(); ++i) dots.addWithoutMerging ({ c.x + (gr[i] - gl[i]) * k * 0.7071f - 0.8f, c.y - (gl[i] + gr[i]) * k * 0.7071f - 0.8f, 1.6f, 1.6f }); g.fillRectList (dots);
    g.restoreState(); g.setColour (pal::dim); g.setFont (font (13.f, 1)); g.drawText ("S", sq.reduced (8), Justification::topLeft); g.drawText ("D", sq.reduced (8), Justification::topRight);
    // correlazione
    const float co = p.chain.corr.load(); auto cb = Rectangle<float> (10, 470, 200, 8); g.setColour (pal::dim); g.setFont (font (14.5f)); g.drawText ("Correlazione", 12, 444, 110, 22, Justification::centredLeft); g.setColour (co < 0 ? pal::warn : pal::text); g.setFont (font (16.f, 1)); g.drawText (dbs (co, 2), 110, 444, 98, 22, Justification::centredRight);
    g.setColour (pal::well); g.fillRect (cb); g.setColour (co < 0 ? pal::warn : hue (0)); const float x1 = cb.getCentreX(), x2 = cb.getCentreX() + co * 100.f; g.fillRect (Rectangle<float>::leftTopRightBottom (jmin (x1, x2), cb.getY(), jmax (x1, x2) + 1, cb.getBottom())); g.setColour (pal::faint.brighter (0.25f)); g.setFont (font (12.f)); g.drawText (T ("−1"), 10, 480, 30, 14, Justification::centredLeft); g.drawText ("0", 95, 480, 30, 14, Justification::centred); g.drawText ("+1", 180, 480, 30, 14, Justification::centredRight);
    const bool gm = p.getParam ("gain_match") > 0.5; g.setColour (gm ? Colour (0xff9fd08a) : pal::dim); g.setFont (font (14.f)); g.drawText (T ("La catena aggiunge ") + String (-p.chain.matchDb.load(), 1) + " dB", 12, 502, 200, 22, Justification::centredLeft);
}

// ============================================================================ riferimento
void RefWave::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat(); g.setColour (pal::well); g.fillRoundedRectangle (r, 4.f); auto d = p.ref.get(); if (d == nullptr) { g.setColour (pal::dim); g.setFont (font (15.f)); g.drawText (T ("Trascina qui un brano finito che ti piace (WAV, AIFF, FLAC, MP3)"), r, Justification::centred, false); return; }
    const float w = r.getWidth() / (float) d->wave.size(); const double pos = p.ref.pos.load(); for (size_t i = 0; i < d->wave.size(); ++i) { g.setColour ((double) i / (double) d->wave.size() < pos ? hue (6) : pal::faint); const float h = jmax (1.f, d->wave[i] * r.getHeight() * 0.92f); g.fillRect (r.getX() + (float) i * w, r.getCentreY() - h / 2, w * 0.8f, h); }
}
void RefWave::mouseDown (const MouseEvent& e) { if (p.ref.get()) { p.ref.pos = jlimit (0.0, 0.999, (double) e.position.x / getWidth()); repaint(); } }

// ============================================================================ assistente
void Assistant::begin (int c, double t, bool m) { curve = c; target = t; only = m; ls.start(); ticks = quiet = passes = 0; lin = 0; linN = 0; progress = 0; st = listening; msg = T ("In ascolto: fai suonare il punto più pieno del brano"); }
void Assistant::tick()
{
    ++ticks;
    if (st == listening)
    {
        if (ticks % 3) return; const double fs = p.getSampleRate(); if (fs <= 0) return; const double xo[] = { p.getParam ("mb_x1"), p.getParam ("mb_x2"), p.getParam ("mb_x3") };
        if (ls.add (p.chain.tapIn, fs, xo)) { quiet = 0; const float s = p.chain.loudIn.S.load(); if (s > -60) { lin += s; ++linN; } msg = T ("In ascolto: fai suonare il punto più pieno del brano"); } else if (++quiet > 8) msg = T ("Non arriva audio: avvia la riproduzione in Cubase");
        progress = (float) ls.frames / (float) need; if (ls.frames >= need) apply();
    }
    else if (st == trimming)
    {
        const int per = 150; progress = (float) (ticks % per) / (float) per; if (ticks % per) return;
        const float s = p.chain.loud.S.load(); if (s < -50) { msg = T ("Riproduzione ferma: riavvia per finire la regolazione"); return; }
        const double err = target - s; if (std::abs (err) > 0.3 && passes < 6) { p.setParam ("lm_gain", jlimit (0.0, 24.0, p.getParam ("lm_gain") + err)); ++passes; msg = T ("Avvicino il volume al bersaglio: ora ") + dbs (s) + " LUFS"; return; }
        st = done; msg = T ("Fatto: ") + dbs (s) + T (" LUFS a breve termine. Ora ritocca a orecchio.");
        if (std::abs (err) > 0.8) msg = T ("Fermo a ") + dbs (s) + T (" LUFS: il limiter lavora già molto. Se vuoi di più, alza la spinta a mano e ascolta.");
    }
}
void Assistant::apply()
{
    const double fs = p.getSampleRate(); auto cur = powerToThirds (ls.pw, fs, Listener::N); std::array<float, mc::kMatchPts> tgt {}, d {}; auto ref = p.ref.get(); const bool useRef = curve >= (int) genreCurves().size() && ref != nullptr;
    if (useRef) tgt = ref->spec;
    else { const auto& pts = genreCurves()[(size_t) jlimit (0, (int) genreCurves().size() - 1, curve)].pts; for (int i = 0; i < mc::kMatchPts; ++i) { const double f = mc::matchFreq (i); size_t k = 0; while (k + 2 < pts.size() && pts[k + 1].first < f) ++k; const double x = jlimit (0.0, 1.0, std::log (f / pts[k].first) / std::log (pts[k + 1].first / pts[k].first)); tgt[(size_t) i] = (float) (pts[k].second + x * (pts[k + 1].second - pts[k].second)); } }
    double m = 0; int n = 0; for (int i = 0; i < mc::kMatchPts; ++i) { d[(size_t) i] = tgt[(size_t) i] - cur[(size_t) i]; const double f = mc::matchFreq (i); if (f > 60 && f < 10000) { m += d[(size_t) i]; ++n; } }
    for (auto& x : d) x -= (float) (m / n);
    for (int pass = 0; pass < 6; ++pass) { auto e = d; for (int i = 1; i + 1 < mc::kMatchPts; ++i) d[(size_t) i] = 0.25f * e[(size_t) i - 1] + 0.5f * e[(size_t) i] + 0.25f * e[(size_t) i + 1]; }
    for (int i = 0; i < mc::kMatchPts; ++i) { const double f = mc::matchFreq (i); float& x = d[(size_t) i]; x = jlimit (-8.f, 8.f, x); if (f < 32) x = jmin (x, 0.f); if (f > 16000) x *= (float) jlimit (0.0, 1.0, (20000 - f) / 4000); }
    p.undo.beginNewTransaction(); p.chain.eq.setMatchCurve (d); p.setParam ("eq_on", 1); p.setParam ("eq_match", 50); if (only) { st = done; msg = T ("Curva calcolata. Dosala con Match EQ nel pannello EQ dinamico."); return; }
    auto set = [this] (const String& i, double v) { p.setParam (i, v); };
    if (p.getParam ("eq1_on") < 0.5) { set ("eq1_type", 3); set ("eq1_f", 24); set ("eq1_slope", 1); set ("eq1_on", 1); }
    const double xo[] = { 45, 300, 2300, 10000 }; set ("mb_on", 1);
    for (int b = 0; b < 4; ++b) { const int i = jlimit (0, mc::kMatchPts - 1, (int) (std::log (xo[b] / 20.0) / std::log (1000.0) * (mc::kMatchPts - 1))); const String s = "mb" + String (b + 1) + "_"; set (s + "thr", jlimit (-60.0, 0.0, Listener::pct (ls.bands[b], 0.9) + 0.5 * d[(size_t) i] - 0.5)); set (s + "ratio", 1.6); set (s + "on", 1); }
    set ("comp_on", 1); set ("cp_on1", 1); set ("cp_on2", 0); set ("cp_thr1", jlimit (-48.0, 0.0, Listener::pct (ls.lvl, 0.9) + 1.0)); set ("cp_hpf", 120); set ("cp_trafo", 1); set ("cp_color", 25);
    set ("wide_on", 1); set ("wd_mono", 110); for (int b = 2; b < 4; ++b) { const double r = ls.es[(size_t) b] / (ls.em[(size_t) b] + 1e-20); set ("wd" + String (b + 1) + "_width", r < 0.05 ? 135 : r < 0.15 ? 122 : r < 0.35 ? 110 : 100); }
    set ("clip_on", 1); set ("cl_drive", target > -9 ? 2.0 : 0.5); set ("cl_ceil", -0.3); set ("cl_soft", 25); set ("lim_on", 1); set ("lm_algo", curve <= 1 && target > -9 ? 5 : 4); set ("lm_ceil", target < -12 ? -1.0 : -0.5); set ("lm_trans", target > -9 ? 30 : 10);
    set ("lm_gain", jlimit (0.0, 24.0, target - (linN ? lin / linN : -14.0) - p.getParam ("cl_drive"))); st = trimming; ticks = 0; progress = 0; msg = T ("Catena impostata, ora regolo il volume");
}
} // namespace ui

using namespace ui;
// ============================================================================ editor
void MasterchainEditor::Drawer::paint (Graphics& g) { g.setColour (Colour (0xff12191b)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.f); g.setColour (pal::faint); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 6.f, 1.f); }

MasterchainEditor::MasterchainEditor (MasterchainProcessor& pr) : AudioProcessorEditor (pr), p (pr), root (*this), strip (pr), meters (pr), assistant (pr)
{
    LookAndFeel::setDefaultLookAndFeel (nullptr); setLookAndFeel (&look); tips.setLookAndFeel (&look); addAndMakeVisible (root); root.setBounds (0, 0, 1240, 780);
    for (auto* c : std::initializer_list<Component*> { &preset, &prev, &next, &save, &a, &b, &copy, &undoB, &redoB, &asst, &refB, &lat, &strip, &meters }) root.addAndMakeVisible (c);
    int x = 212; auto put = [&x] (Component& c, int w, int gap = 6) { c.setBounds (x, 11, w, 28); x += w + gap; };
    prev.setButtonText ("<"); next.setButtonText (">"); put (prev, 26, 2); put (preset, 170, 2); put (next, 26, 6); put (save, 54, 18); put (a, 30, 2); put (b, 30, 6); put (copy, 72, 18); put (undoB, 58, 2); put (redoB, 50, 18); put (asst, 100, 6); put (refB, 100, 6); lat.setBounds (1026, 11, 202, 28);
    strip.setBounds (12, 50, 1216, 78); meters.setBounds (1008, 138, 220, 630); strip.onSelect = [this] (int i) { openDrawer (-1); show (i); };
    asst.setClickingTogglesState (true); refB.setClickingTogglesState (true); asst.onClick = [this] { openDrawer (asst.getToggleState() ? 0 : -1); }; refB.onClick = [this] { openDrawer (refB.getToggleState() ? 1 : -1); };
    asst.setTooltip (T ("Ascolta il brano e imposta un punto di partenza")); refB.setTooltip (T ("Confronta con un brano finito, a pari volume")); copy.setTooltip (T ("Copia la versione che stai ascoltando nell'altra"));
    preset.onClick = [this] { presetMenu(); }; save.onClick = [this] { savePreset(); }; a.onClick = [this] { p.switchAB (0); updateHeader(); }; b.onClick = [this] { p.switchAB (1); updateHeader(); }; copy.onClick = [this] { p.copyAB(); }; undoB.onClick = [this] { p.undo.undo(); }; redoB.onClick = [this] { p.undo.redo(); };
    auto step = [this] (int d) { auto n = MasterchainProcessor::factoryNames(); int i = n.indexOf (p.presetName); i = i < 0 ? 0 : (i + d + n.size()) % n.size(); p.loadFactory (i); updateHeader(); }; prev.onClick = [step] { step (-1); }; next.onClick = [step] { step (1); };
    lat.setTooltip (T ("Massima qualità: filtri lunghi. Compatta: metà latenza, bassi meno precisi. Cubase compensa in entrambi i casi"));
    lat.onClick = [this] { PopupMenu m; m.setLookAndFeel (&look); m.addItem (1, T ("Massima qualità (consigliata)"), true, ! p.isCompact()); m.addItem (2, T ("Compatta, meno latenza"), true, p.isCompact()); m.showMenuAsync (PopupMenu::Options().withTargetComponent (lat), [this] (int r) { if (r) p.setCompact (r == 2); updateHeader(); }); };
    root.addChildComponent (dAssist); root.addChildComponent (dRef); buildAssistant(); buildReference(); root.sendLookAndFeelChange();
    strip.selected = p.chain.selected.load(); show (strip.selected); updateHeader(); setResizable (true, true); getConstrainer()->setFixedAspectRatio (1240.0 / 780.0); getConstrainer()->setSizeLimits (868, 546, 2480, 1560); setSize (p.uiWidth, roundToInt (p.uiWidth * 780.0 / 1240.0)); startTimerHz (30);
}
MasterchainEditor::~MasterchainEditor() { stopTimer(); p.chain.delta = -1; p.chain.eq.solo = -1; p.chain.mb.soloMask = 0; p.chain.wide.soloMask = 0; p.ref.on = false; tips.setLookAndFeel (nullptr); setLookAndFeel (nullptr); }
void MasterchainEditor::paint (Graphics& g) { g.fillAll (pal::bg); }
void MasterchainEditor::resized() { p.uiWidth = getWidth(); root.setTransform (AffineTransform::scale ((float) getWidth() / 1240.f)); }
void MasterchainEditor::Root::paint (Graphics& g)
{
    g.fillAll (pal::bg); for (int i = 0; i < 3; ++i) { g.setColour (hue (i * 4)); g.drawRoundedRectangle (Rectangle<float> (15, 9).withCentre ({ 24.f + (float) i * 10.f, 25.f }), 4.5f, 2.2f); } g.setColour (pal::text); g.setFont (font (22.f, 2)); g.drawText ("MASTERCHAIN", 60, 11, 146, 28, Justification::centredLeft, false);
}
void MasterchainEditor::show (int id)
{
    p.chain.delta = -1; p.chain.eq.solo = -1; p.chain.mb.soloMask = 0; p.chain.wide.soloMask = 0; p.chain.selected = id; strip.selected = id; panel = std::make_unique<Panel> (p, id); root.addAndMakeVisible (*panel); panel->sendLookAndFeelChange(); panel->setTopLeftPosition (12, 138); dAssist.toFront (false); dRef.toFront (false); strip.repaint();
}
void MasterchainEditor::openDrawer (int w) { drawer = w; dAssist.setVisible (w == 0); dRef.setVisible (w == 1); asst.setToggleState (w == 0, dontSendNotification); refB.setToggleState (w == 1, dontSendNotification); if (w != 1) p.ref.on = false; }
void MasterchainEditor::updateHeader()
{
    preset.setButtonText (p.presetName); a.setToggleState (p.abIndex() == 0, dontSendNotification); b.setToggleState (p.abIndex() == 1, dontSendNotification); undoB.setEnabled (p.undo.canUndo()); redoB.setEnabled (p.undo.canRedo());
    const double fs = p.getSampleRate(); lat.setButtonText (String (p.isCompact() ? "Compatta" : T ("Massima qualità")) + (fs > 0 ? ", " + String (roundToInt (p.getLatencySamples() / fs * 1000)) + " ms" : String()));
}
void MasterchainEditor::timerCallback()
{
    ++frames; if (panel != nullptr) { for (auto* v : panel->views) v->tick(); if (panel->onTick) panel->onTick(); if (frames % 6 == 0) panel->repaint(); } strip.repaint(); meters.tick(); assistant.tick(); if (drawer == 0 && dAssist.onTick) dAssist.onTick(); if (drawer == 1 && dRef.onTick) dRef.onTick(); if (frames % 8 == 0) updateHeader();
}
void MasterchainEditor::presetMenu()
{
    PopupMenu m; m.setLookAndFeel (&look); m.addSectionHeader ("Di fabbrica"); auto n = MasterchainProcessor::factoryNames(); for (int i = 0; i < n.size(); ++i) m.addItem (i + 1, n[i], true, n[i] == p.presetName);
    auto files = p.presetDir().findChildFiles (File::findFiles, false, "*.mchain"); files.sort(); if (! files.isEmpty()) { m.addSectionHeader ("I tuoi"); for (int i = 0; i < files.size(); ++i) m.addItem (1000 + i, files[i].getFileNameWithoutExtension(), true, files[i].getFileNameWithoutExtension() == p.presetName); }
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (preset), [this, files] (int r) { if (r >= 1000) { if (auto x = parseXML (files[r - 1000])) { p.undo.beginNewTransaction(); p.applyXml (*x); p.presetName = files[r - 1000].getFileNameWithoutExtension(); } } else if (r > 0) p.loadFactory (r - 1); updateHeader(); });
}
void MasterchainEditor::savePreset()
{
    ask = std::make_unique<AlertWindow> ("Salva preset", "Nome del preset", MessageBoxIconType::NoIcon, this); ask->setLookAndFeel (&look); ask->addTextEditor ("n", p.presetName == "Init" ? String ("Il mio master") : p.presetName); ask->addButton ("Salva", 1, KeyPress (KeyPress::returnKey)); ask->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
    ask->enterModalState (true, ModalCallbackFunction::create ([this] (int r) { if (r == 1) { const String n = File::createLegalFileName (ask->getTextEditorContents ("n").trim()); if (n.isNotEmpty()) { p.presetName = n; p.presetDir().createDirectory(); p.captureXml()->writeTo (p.presetDir().getChildFile (n + ".mchain")); updateHeader(); } } ask->setLookAndFeel (nullptr); ask.reset(); }), false);
}
void MasterchainEditor::loadRef (const File& f)
{
    const double fs = p.getSampleRate() > 0 ? p.getSampleRate() : 48000.0; if (auto d = RefTrack::load (f, fs)) p.ref.set (d); else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Riferimento", T ("Non riesco a leggere questo file. Prova con un WAV, AIFF, FLAC o MP3."));
}
void MasterchainEditor::filesDropped (const StringArray& f, int, int) { if (f.size() > 0) { openDrawer (1); loadRef (File (f[0])); } }

namespace { struct Pick : Component { StringArray items; int sel = 0; Colour col; std::function<void()> onChange; Pick (StringArray i, int s, Colour c) : items (std::move (i)), sel (s), col (c) {}
    Rectangle<int> cell (int i) const { const int n = items.size(); return { getWidth() * i / n, 0, getWidth() * (i + 1) / n - getWidth() * i / n, getHeight() }; }
    void paint (Graphics& g) override { g.setColour (pal::well); g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.f); for (int i = 0; i < items.size(); ++i) { auto c = cell (i).toFloat().reduced (2.f); if (i == sel) { g.setColour (col); g.fillRoundedRectangle (c, 3.f); } g.setColour (i == sel ? pal::bg : pal::text); g.setFont (font (14.5f, i == sel ? 2 : 0)); g.drawFittedText (items[i], c.toNearestInt().reduced (2, 0), Justification::centred, 1, 0.8f); } }
    void mouseDown (const MouseEvent& e) override { for (int i = 0; i < items.size(); ++i) if (cell (i).contains (e.getPosition())) { sel = i; repaint(); if (onChange) onChange(); } } }; }

void MasterchainEditor::buildAssistant()
{
    dAssist.setBounds (212, 146, 640, 262); auto add = [this] (auto* c, int x, int y, int w, int h) { dAssist.kids.add (c); dAssist.addAndMakeVisible (c); c->setBounds (x, y, w, h); return c; };
    add (new Caption ("Assistente", 22.f, 2, pal::text), 20, 12, 300, 30); add (new Caption (T ("Ascolta undici secondi, imposta EQ, dinamica, larghezza e limiter, poi porta il volume al bersaglio. È un punto di partenza: ogni manopola resta tua."), 14.5f, 0, pal::dim), 20, 42, 600, 38);
    StringArray cs; for (auto& c : genreCurves()) cs.add (c.name); cs.add ("Dal riferimento"); add (new Caption ("Equilibrio tonale", 14.f, 0, pal::dim), 20, 86, 200, 18); auto* cu = add (new Pick (cs, 0, hue (0)), 20, 106, 600, 30);
    add (new Caption ("Volume (LUFS)", 14.f, 0, pal::dim), 20, 144, 200, 18); auto* lu = add (new Pick ({ T ("−14 streaming"), T ("−10"), T ("−8 club"), T ("−7"), T ("−6 hi-tech") }, 2, hue (8)), 20, 164, 600, 30);
    auto* go = add (new TextButton ("Ascolta e imposta"), 20, 212, 160, 32); go->setColour (TextButton::buttonOnColourId, pal::text); go->setToggleState (true, dontSendNotification); auto* st = add (new Caption ("", 14.5f, 1, pal::text), 196, 210, 424, 36);
    go->onClick = [this, cu, lu, st] { if (assistant.st == Assistant::listening || assistant.st == Assistant::trimming) { assistant.cancel(); return; } if (cu->sel == (int) genreCurves().size() && p.ref.get() == nullptr) { assistant.st = Assistant::done; assistant.msg = T ("Prima carica un brano in Riferimento"); st->set (assistant.msg); return; } const double t[] = { -14, -10, -8, -7, -6 }; assistant.begin (cu->sel, t[lu->sel], false); };
    dAssist.onTick = [this, go, st] { const bool run = assistant.st == Assistant::listening || assistant.st == Assistant::trimming; go->setButtonText (run ? "Ferma" : "Ascolta e imposta"); st->set (run ? assistant.msg + "  " + String (roundToInt (assistant.progress * 100)) + "%" : assistant.msg); };
}
void MasterchainEditor::buildReference()
{
    dRef.setBounds (212, 146, 640, 262); auto add = [this] (auto* c, int x, int y, int w, int h) { dRef.kids.add (c); dRef.addAndMakeVisible (c); c->setBounds (x, y, w, h); return c; };
    add (new Caption ("Riferimento", 22.f, 2, pal::text), 20, 12, 160, 30); auto* nm = add (new Caption ("", 14.5f, 0, pal::dim), 180, 14, 300, 28); auto* lo = add (new TextButton (T ("Scegli file…")), 510, 14, 110, 28); auto* w = add (new RefWave (p), 20, 52, 600, 110);
    lo->onClick = [this] { chooser = std::make_unique<FileChooser> ("Brano di riferimento", File::getSpecialLocation (File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a;*.ogg"); chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& c) { if (c.getResult().existsAsFile()) loadRef (c.getResult()); }); };
    auto* on = add (new TextButton ("Ascolta il riferimento"), 20, 176, 180, 32); on->setClickingTogglesState (true); on->setColour (TextButton::buttonOnColourId, hue (6)); on->onClick = [this, on] { p.ref.on = on->getToggleState() && p.ref.get() != nullptr; if (! p.ref.on) on->setToggleState (false, dontSendNotification); }; on->setTooltip (T ("Sostituisce l'uscita, portato allo stesso volume del tuo master"));
    auto* ma = add (new TextButton ("Copia l'equilibrio tonale"), 210, 176, 190, 32); ma->setTooltip (T ("Ascolta undici secondi del tuo brano e calcola la curva di Match EQ verso il riferimento")); ma->onClick = [this] { if (p.ref.get() != nullptr) assistant.begin ((int) genreCurves().size(), -8, true); };
    auto* st = add (new Caption ("", 14.5f, 1, pal::text), 20, 216, 600, 32);
    dRef.onTick = [this, nm, st, w, on] { auto d = p.ref.get(); nm->set (d ? d->name + "   " + dbs (d->lufs) + " LUFS" : String()); st->set (! assistant.only ? String() : assistant.st == Assistant::listening ? assistant.msg + "  " + String (roundToInt (assistant.progress * 100)) + "%" : assistant.msg); on->setToggleState (p.ref.on.load(), dontSendNotification); w->repaint(); };
}
