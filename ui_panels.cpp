// MASTERCHAIN - i pannelli dei moduli
#include "PluginEditor.h"

namespace ui
{
Panel::Panel (MasterchainProcessor& pr, int moduleId) : id (moduleId), p (pr), col (hue (moduleId))
{
    setSize (984, 630); add (new Caption (T (modName (id)), 25.f, 2, pal::text), 16, 6, 300, 32);
    delta.setButtonText (T ("Senti solo la differenza")); delta.setClickingTogglesState (true); delta.setColour (TextButton::buttonOnColourId, pal::warn); delta.setToggleState (p.chain.delta.load() == id, dontSendNotification);
    delta.setTooltip (T ("Ascolti soltanto ciò che questo modulo aggiunge o toglie. I moduli dopo restano fermi. In export non ha effetto."));
    delta.onClick = [this] { p.chain.delta = delta.getToggleState() ? id : -1; }; addAndMakeVisible (delta); delta.setBounds (984 - 16 - 170, 9, 170, 26);
    switch (id) { case mc::mEQ: buildEq(); break; case mc::mRES: buildRes(); break; case mc::mMB: buildMb(); break; case mc::mCOMP: buildComp(); break; case mc::mEXC: buildExc(); break; case mc::mINF: buildInf(); break; case mc::mWIDE: buildWide(); break; case mc::mCLIP: buildClip(); break; default: buildLim(); break; }
}
void Panel::paint (Graphics& g)
{
    g.setColour (pal::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.f); g.setColour (pal::bg.withAlpha (0.55f)); for (auto& b : boxes) g.fillRoundedRectangle (b.toFloat(), 5.f);
}
TextButton* Panel::button (const String& t, int x, int y, int w, int h, std::function<void()> f, const String& tip, bool toggles)
{
    auto* b = new TextButton (t); b->setClickingTogglesState (toggles); b->setColour (TextButton::buttonOnColourId, col); b->setTooltip (tip); b->onClick = std::move (f); return add (b, x, y, w, h);
}

void Panel::buildEq()
{
    auto* v = add (new EqView (p), 12, 44, 960, 330);
    struct Band : Component { OwnedArray<Component> k; }; auto bands = std::make_shared<std::vector<Band*>>(); auto chips = std::make_shared<std::vector<TextButton*>>();
    auto select = [this, v, bands, chips] (int s) { v->sel = s; for (int i = 0; i < 8; ++i) { (*bands)[(size_t) i]->setVisible (i == s); (*chips)[(size_t) i]->repaint(); } if (p.chain.eq.solo.load() >= 0) p.chain.eq.solo = s; };
    struct Chip : TextButton
    {
        Chip (MasterchainProcessor& pr, int band, EqView* view) : p (pr), b (band), v (view) {} MasterchainProcessor& p; int b; EqView* v;
        void paintButton (Graphics& g, bool over, bool) override
        {
            const bool on = p.getParam (EqView::pid (b, "on")) > 0.5, sl = v->sel == b, dy = p.getParam (EqView::pid (b, "dyn")) > 0.5; auto r = getLocalBounds().toFloat().reduced (1.f); const Colour c = EqView::bandCol (b);
            g.setColour (on ? c.withAlpha (sl ? 1.f : 0.55f) : pal::raised.brighter (over ? 0.12f : 0.f)); g.fillRoundedRectangle (r, 4.f); if (sl) { g.setColour (pal::text); g.drawRoundedRectangle (r, 4.f, 1.6f); }
            g.setColour (on ? pal::bg : pal::dim); g.setFont (font (15.f, 2)); g.drawText (String (b + 1) + (on && dy ? " D" : ""), r, Justification::centred, false);
        }
    };
    cap ("Banda", 16, 384, 50, 28, 15.f, 1, pal::dim);
    for (int i = 0; i < 8; ++i) { auto* c = add (new Chip (p, i, v), 66 + i * 50, 384, 46, 28); c->setTooltip (T ("Clic: seleziona. Doppio clic sul grafico: aggiunge o spegne una banda.")); c->onClick = [select, i] { select (i); }; chips->push_back (c); }
    for (int i = 0; i < 8; ++i)
    {
        auto* b = add (new Band(), 12, 420, 840, 206); bands->push_back (b); const Colour bc = EqView::bandCol (i);
        auto put = [b] (Component* c, int x, int y, int w, int h) { b->k.add (c); b->addAndMakeVisible (c); c->setBounds (x, y, w, h); }; auto id2 = [i] (const char* s) { return EqView::pid (i, s); };
        put (new Toggle (p, id2 ("on"), "Attiva", bc), 4, 19, 66, 28); auto* ty = new Seg (p, id2 ("type"), "Tipo", bc); put (ty, 82, 0, 430, 47); auto* sl = new Seg (p, id2 ("slope"), "Pendenza", bc, {}, { "12", "24", "48", "96" }); put (sl, 524, 0, 130, 47);
        put (new Seg (p, id2 ("chan"), "Canale", bc, T ("Su quale parte del segnale lavora la banda"), { "ST", "M", "S", "L", "R" }), 666, 0, 170, 47);
        auto kn = [&] (const char* s, const char* n, int x, const char* tip = "") { auto* k = new Knob (p, id2 (s), T (n), bc, T (tip)); put (k, x, 64, 84, 104); return k; };
        kn ("f", "Frequenza", 0); auto* kg = kn ("g", "Guadagno", 88); auto* kq = kn ("q", "Q", 176); put (new Toggle (p, id2 ("dyn"), "Dinamica", bc, T ("Il guadagno si muove solo quando la banda supera la soglia, sempre a fase lineare")), 286, 100, 84, 28);
        std::vector<Component*> dy { kn ("thr", "Soglia", 384, "Livello della banda oltre il quale parte il movimento"), kn ("range", "Escursione", 472, "Quanto può muoversi al massimo: negativo abbassa, positivo alza"), kn ("att", "Attacco", 560), kn ("rel", "Rilascio", 648) };
        auto upd = [this, kg, kq, sl, dy, i] { const double t = p.getParam (EqView::pid (i, "type")); const bool cut = t > 2.5 && t < 4.5; kg->setEnabled (! cut); kq->setEnabled (t < 2.5); sl->setEnabled (cut); const bool d = p.getParam (EqView::pid (i, "dyn")) > 0.5 && t < 2.5; for (auto* c : dy) c->setEnabled (d); };
        auto old = onTick; onTick = [old, upd] { if (old) old(); upd(); };
    }
    auto* so = button ("Ascolta banda", 870, 439, 100, 28, {}, T ("Senti da sola la zona su cui lavora la banda scelta"), true); so->setToggleState (p.chain.eq.solo.load() >= 0, dontSendNotification); so->onClick = [this, v, so] { p.chain.eq.solo = so->getToggleState() ? v->sel : -1; };
    knob ("eq_match", "Match EQ", 878, 484, 84, 104, T ("Quanta della curva calcolata da Assistente o Riferimento viene applicata"));
    v->onSelect = select; int first = 3; for (int i = 7; i >= 0; --i) if (p.getParam (EqView::pid (i, "on")) > 0.5) first = i; select (first);
}

void Panel::buildRes()
{
    add (new ResView (p), 12, 44, 960, 420); boxes.push_back ({ 12, 476, 960, 142 }); const int y = 492;
    knob ("res_depth", T ("Profondità"), 40, y, 100, 114, T ("Quanto vengono abbassati i picchi")); knob ("res_sharp", T ("Selettività"), 160, y, 100, 114, T ("Alta: interviene solo sulle risonanze più evidenti"));
    knob ("res_lo", "Da", 330, y, 90, 114); knob ("res_hi", "A", 430, y, 90, 114); knob ("res_att", "Attacco", 590, y, 90, 114); knob ("res_rel", "Rilascio", 690, y, 90, 114);
    cap (T ("Trova da solo le frequenze che sporgono e le abbassa, anche se si spostano."), 800, y + 20, 160, 76, 14.f, 0, pal::dim);
}

static void soloButton (TextButton* b, std::atomic<int>& mask, int bit) { b->setToggleState ((mask.load() >> bit) & 1, dontSendNotification); b->onClick = [b, &mask, bit] { int m = mask.load(); m = b->getToggleState() ? (m | (1 << bit)) : (m & ~(1 << bit)); mask = m; }; }

void Panel::buildMb()
{
    auto* v = add (new BandView (p, id, { "mb_x1", "mb_x2", "mb_x3" }), 12, 44, 960, 272);
    v->overlay = [this] (Graphics& g, int b, Rectangle<float> r)
    {
        const float d = p.chain.mb.bandGr[b].load(); const bool on = p.getParam ("mb" + String (b + 1) + "_on") > 0.5; if (! on) { g.setColour (pal::well.withAlpha (0.55f)); g.fillRect (r); return; }
        g.setColour (col.withAlpha (0.38f)); g.fillRect (r.withHeight (jlimit (0.f, 1.f, d / 12.f) * r.getHeight() * 0.8f)); if (r.getWidth() > 60) { g.setColour (pal::text); g.setFont (font (18.f, 1)); g.drawText (dbs (-d), r.reduced (10, 8), Justification::topLeft, false); }
    };
    const char* nm[] = { "Bassi", "Medio-bassi", "Medio-alti", "Alti" };
    for (int b = 0; b < 4; ++b)
    {
        const int x = 12 + b * 219; const String s = "mb" + String (b + 1) + "_"; boxes.push_back ({ x, 326, 212, 292 }); cap (nm[b], x + 12, 332, 92, 28, 17.f);
        auto* so = button ("Solo", x + 104, 333, 46, 25, {}, {}, true); soloButton (so, p.chain.mb.soloMask, b); add (new Toggle (p, s + "on", "Attiva", col), x + 154, 333, 50, 25);
        const int kw = 70, y1 = 372, y2 = 494; knob (s + "thr", "Soglia", x + 1, y1, kw, 108); knob (s + "ratio", "Rapporto", x + 71, y1, kw, 108); knob (s + "gain", "Guadagno", x + 141, y1, kw, 108);
        knob (s + "att", "Attacco", x + 1, y2, kw, 108); knob (s + "rel", "Rilascio", x + 71, y2, kw, 108); knob (s + "punch", "Punch", x + 141, y2, kw, 108, T ("Positivo: più attacco. Negativo: transienti più morbidi"));
    }
    knob ("mb_mix", "Mix", 890, 372, 80, 108, T ("Sotto il 100% è compressione parallela"));
}

class GrBars : public View // le due riduzioni del compressore
{
public:
    GrBars (MasterchainProcessor& pr) : View (pr, mc::mCOMP) {}
    void paint (Graphics& g) override
    {
        frame (g); auto r = getLocalBounds().toFloat().reduced (14, 12); const float v[] = { p.chain.comp.grOpt.load(), p.chain.comp.grDis.load() }; const char* n[] = { "Ottico", "Discreto" }; const float h = r.getHeight() / 2;
        for (int i = 0; i < 2; ++i)
        {
            auto c = r.removeFromTop (h).withTrimmedBottom (8); s[i] = v[i] > s[i] ? v[i] : s[i] + (v[i] - s[i]) * 0.15f; auto top = c.removeFromTop (26); g.setColour (pal::dim); g.setFont (font (15.f, 1)); g.drawText (n[i], top, Justification::centredLeft, false); g.setColour (pal::text); g.setFont (font (22.f, 1)); g.drawText (dbs (-s[i]) + " dB", top, Justification::centredRight, false);
            auto bar = c.removeFromTop (16); g.setColour (pal::raised); g.fillRoundedRectangle (bar, 3.f); g.setColour (col); const float w = jlimit (0.f, 1.f, s[i] / 10.f) * bar.getWidth(); if (w > 1) g.fillRoundedRectangle (bar.removeFromRight (w), 3.f);
            auto sc = c.removeFromTop (16); g.setColour (pal::faint.brighter (0.25f)); g.setFont (font (12.f)); for (int d : { 0, 2, 4, 6, 8, 10 }) g.drawText (String (d), Rectangle<float> (24, 14).withCentre ({ jlimit (sc.getX() + 6, sc.getRight() - 5, sc.getRight() - sc.getWidth() * (float) d / 10.f), sc.getCentreY() }), Justification::centred, false);
        }
    }
private:
    float s[2] {};
};

void Panel::buildComp()
{
    add (new HistView (p, id, 10.f), 12, 44, 660, 190); add (new GrBars (p), 684, 44, 288, 190);
    boxes = { { 12, 246, 190, 210 }, { 214, 246, 458, 210 }, { 684, 246, 288, 210 }, { 12, 468, 960, 150 } };
    cap ("Stadio ottico", 26, 252, 110, 28, 17.f); add (new Toggle (p, "cp_on1", "Attivo", col), 142, 254, 52, 25); knob ("cp_thr1", "Soglia", 52, 300, 110, 130, T ("2:1 fisso, lento. Il rilascio ha due fasi: quasi tutto subito, il resto in più di un secondo"));
    cap ("Stadio discreto", 228, 252, 130, 28, 17.f); add (new Toggle (p, "cp_on2", "Attivo", col), 612, 254, 52, 25); knob ("cp_thr2", "Soglia", 224, 300, 110, 130);
    add (new Seg (p, "cp_ratio", "Rapporto", col, {}, { "1.2", "2", "3", "4", "6", "10", "Flood" }), 344, 286, 318, 46); add (new Seg (p, "cp_att", "Attacco (ms)", col, {}, { "0.1", "0.5", "1", "5", "10", "30" }), 344, 340, 318, 46); add (new Seg (p, "cp_rel", "Recupero (s)", col, T ("Doppio: rapido sui picchi, lento sul materiale continuo"), { "0.1", "0.25", "0.5", "0.8", "1.2", "Doppio" }), 344, 394, 318, 46);
    cap ("Trasformatore", 698, 252, 160, 28, 17.f); add (new Seg (p, "cp_trafo", "", col, T ("Nickel: il più pulito. Ferro: seconda armonica, corpo. Acciaio: il più colorato, soprattutto in basso")), 698, 286, 260, 30); knob ("cp_color", "Colore", 773, 322, 110, 126, T ("Quanta saturazione aggiunge il trasformatore"));
    const int y = 486; knob ("cp_hpf", "Filtro sidechain", 32, y, 104, 114, T ("I bassi sotto questa frequenza non fanno scattare il compressore. L'audio non viene filtrato")); knob ("cp_link", "Link stereo", 148, y, 90, 114); add (new Seg (p, "cp_ms", "Canali", col), 268, y + 24, 140, 47);
    knob ("cp_gain", "Guadagno", 460, y, 90, 114); auto* mk = button ("Compensa", 560, y + 44, 90, 28, {}, T ("Imposta il guadagno uguale alla riduzione media degli ultimi secondi"));
    mk->onClick = [this] { auto& h = p.chain.slot[mc::mCOMP].hist; double s = 0; int n = 0; for (int i = 1; i <= 400; ++i) { const int k = (h.w.load() - i + mc::HistRing::N) & (mc::HistRing::N - 1); if (h.in[k] > 0.003f) { s += h.gr[k]; ++n; } } if (n > 0) p.setParam ("cp_gain", jlimit (0.0, 18.0, s / n)); };
    knob ("cp_mix", "Mix", 700, y, 90, 114, T ("Sotto il 100% è compressione parallela, già allineata in fase"));
}

void Panel::buildExc()
{
    auto* v = add (new BandView (p, id, { "ex_x1", "ex_x2" }), 12, 44, 960, 300);
    v->overlay = [this] (Graphics& g, int b, Rectangle<float> r) { const float d = jlimit (0.f, 1.f, p.chain.exc.bandGr[b].load() * 5.f); g.setGradientFill (ColourGradient (col.withAlpha (0.45f * d), 0, r.getBottom(), col.withAlpha (0.f), 0, r.getY(), false)); g.fillRect (r); };
    const char* nm[] = { "Bassi", "Medi", "Alti" };
    for (int b = 0; b < 3; ++b)
    {
        const int x = 12 + b * 288; const String s = "ex" + String (b + 1) + "_"; boxes.push_back ({ x, 356, 278, 262 }); cap (nm[b], x + 14, 362, 120, 28, 17.f);
        knob (s + "amt", T ("Quantità"), x + 64, 394, 150, 150); add (new Seg (p, s + "mode", "", col, T ("Nastro: morbido. Valvola: calda. Triodo: seconda armonica pulita. Transistor: più duro")), x + 10, 566, 258, 32);
    }
    knob ("ex_mix", "Mix", 884, 420, 84, 108);
}

void Panel::buildInf()
{
    add (new TransferView (p, id, [this] (double x) { const double g = mc::db2lin (p.getParam ("if_in")), e = p.getParam ("if_eff") * 0.01, c = p.getParam ("if_curve") * 0.01; double u = x * g; if (p.getParam ("if_clip") > 0.5) u = mc::clampd (u, -1, 1); return (u + e * (mc::inflate (u, c) - u)) * mc::db2lin (p.getParam ("if_out")); }), 12, 44, 380, 380);
    auto* h = add (new HistView (p, id, 12.f, false), 404, 44, 568, 380); juce::ignoreUnused (h); boxes.push_back ({ 12, 436, 960, 182 }); const int y = 456;
    knob ("if_in", "Ingresso", 34, y, 100, 124); knob ("if_eff", "Effetto", 160, y - 8, 140, 144, T ("Quanto segnale passa dalla curva")); knob ("if_curve", "Curva", 326, y, 100, 124, T ("Positiva: più volume. Negativa: più dinamica"));
    add (new Toggle (p, "if_clip", "Clip a 0 dB", col, T ("Taglia quello che supera 0 dB in ingresso")), 474, y + 22, 130, 30); add (new Toggle (p, "if_split", "Tre bande", col, T ("Lavora su bassi, medi e alti separati (240 Hz e 2.4 kHz, fase lineare): meno intermodulazione")), 474, y + 62, 130, 30); knob ("if_out", "Uscita", 640, y, 100, 124);
    cap (T ("Alza tutto quello che sta sotto i picchi senza spostare i picchi: più volume percepito, stesso livello massimo."), 764, y + 20, 196, 90, 14.f, 0, pal::dim);
}

void Panel::buildWide()
{
    auto* v = add (new BandView (p, id, { "wd_x1", "wd_x2", "wd_x3" }), 12, 44, 960, 280);
    v->overlay = [this] (Graphics& g, int b, Rectangle<float> r)
    {
        const float w = (float) p.getParam ("wd" + String (b + 1) + "_width") * 0.01f * p.chain.wide.bandGr[b].load(); auto c = r.getCentre(); const float hw = jmin (r.getWidth() * 0.46f, r.getWidth() * 0.18f * w); g.setColour (col.withAlpha (0.30f)); g.fillRoundedRectangle (Rectangle<float> (hw * 2, r.getHeight() * 0.42f).withCentre ({ c.x, c.y - 10 }), 5.f); g.setColour (col); g.drawVerticalLine (roundToInt (c.x - hw), c.y - 10 - r.getHeight() * 0.21f, c.y - 10 + r.getHeight() * 0.21f); g.drawVerticalLine (roundToInt (c.x + hw), c.y - 10 - r.getHeight() * 0.21f, c.y - 10 + r.getHeight() * 0.21f);
        if (r.getWidth() > 66) { const float k = p.chain.wide.corr[b].load(); g.setColour (k < 0 ? pal::warn : pal::text); g.setFont (font (15.f, 1)); g.drawText ("corr " + dbs (k, 2), r.reduced (6, 8), Justification::centredTop, false); }
    };
    const char* nm[] = { "Bassi", "Medio-bassi", "Medio-alti", "Alti" };
    for (int b = 0; b < 4; ++b)
    {
        const int x = 12 + b * 206; const String s = "wd" + String (b + 1) + "_"; boxes.push_back ({ x, 336, 198, 282 }); cap (nm[b], x + 12, 342, 110, 28, 17.f); auto* so = button ("Solo", x + 144, 343, 46, 25, {}, {}, true); soloButton (so, p.chain.wide.soloMask, b);
        knob (s + "width", "Larghezza", x + 34, 374, 130, 134); if (b > 0) knob (s + "stereo", "Stereoize", x + 54, 512, 90, 100, T ("Crea larghezza da materiale mono. Entra solo nel Side: sommando in mono sparisce del tutto"));
    }
    boxes.push_back ({ 836, 336, 136, 282 }); knob ("wd_mono", "Mono sotto", 850, 374, 108, 120, T ("I bassi sotto questa frequenza diventano mono, a fase lineare")); add (new Toggle (p, "wd_guard", "Protezione mono", col, T ("Frena l'allargamento quando il Side sta per superare il Mid")), 846, 526, 116, 30);
}

void Panel::buildClip()
{
    add (new TransferView (p, id, [this] (double x) { const double C = mc::db2lin (p.getParam ("cl_ceil")), u = x * mc::db2lin (p.getParam ("cl_drive")), y = mc::ClipShapes::run (mc::ClipShapes::law ((int) p.getParam ("cl_mode"), p.getParam ("cl_soft") * 0.01), u / C) * C, m = p.getParam ("cl_mix") * 0.01; return u + m * (y - u); }), 12, 44, 380, 380);
    add (new HistView (p, id, 9.f), 404, 44, 568, 380); boxes.push_back ({ 12, 436, 960, 182 }); add (new Seg (p, "cl_mode", "Modo", col, T ("Secco: taglio netto. Morbido: curva larga. Valvola e Germanio: asimmetrici, armoniche pari. Nastro: arrotonda presto")), 34, 446, 440, 48);
    const int y = 502; knob ("cl_drive", "Spinta", 34, y, 110, 114); knob ("cl_ceil", "Tetto", 164, y, 96, 114); knob ("cl_soft", "Morbidezza", 280, y, 96, 114); knob ("cl_mix", "Mix", 396, y, 96, 114); add (new Toggle (p, "cl_auto", "Compensa volume", col, T ("Riabbassa l'uscita della stessa quantità della spinta, per sentire solo il suono")), 540, y + 42, 140, 30);
    cap (T ("16x di oversampling più antialiasing analitico. Taglia i picchi della cassa prima che il limiter debba muoversi."), 720, 470, 236, 90, 14.f, 0, pal::dim);
}

void Panel::buildLim()
{
    add (new HistView (p, id, 12.f), 12, 44, 960, 222); add (new LimBandsView (p), 12, 274, 960, 122); boxes.push_back ({ 12, 408, 960, 210 });
    add (new Seg (p, "lm_algo", "Algoritmo", col, T ("I: rilascio singolo, veloce. II: doppio rilascio. III: rallenta quando dominano i bassi. IV: 24 bande, cede di più chi causa il picco")), 30, 416, 924, 50); const int y = 476;
    knob ("lm_gain", "Spinta", 40, y - 4, 150, 144); knob ("lm_ceil", "Tetto", 214, y + 8, 110, 126); knob ("lm_char", "Carattere", 356, y + 8, 110, 126, T ("0: lento e trasparente. 100: veloce e aggressivo")); knob ("lm_trans", "Transienti", 482, y + 8, 110, 126, T ("Lascia passare l'attacco dei colpi e lo arrotonda con un clip 8x, invece di abbassare tutto")); knob ("lm_link", "Link stereo", 608, y + 8, 110, 126);
    add (new Toggle (p, "lm_tp", "True Peak", col, T ("Controlla anche i picchi fra un campione e l'altro (8x)")), 760, y + 26, 160, 32); auto* tp = cap ("", 760, y + 66, 200, 40, 14.f, 0, pal::dim); onTick = [this, tp] { tp->set (T ("Muro finale: ") + dbs (-p.chain.lim.gr3.load()) + " dB"); };
}
} // namespace ui
