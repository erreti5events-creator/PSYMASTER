// MASTERCHAIN - tutti i parametri, in un solo punto. Ogni parametro e' un double.
#pragma once
#include <string>
#include <vector>
#include <cstddef>

namespace mc
{
enum ModId { mEQ = 0, mRES, mMB, mCOMP, mEXC, mINF, mWIDE, mCLIP, mLIM, kNumMods };
constexpr int kNumFree = mLIM; // il limiter resta sempre ultimo
constexpr int kEqBands = 8, kMbBands = 4, kExBands = 3, kWdBands = 4;

struct EqBandP { double on, type, f, g, q, slope, chan, dyn, thr, range, att, rel; };
struct MbBandP { double on, thr, ratio, att, rel, gain, punch; };
struct WdBandP { double width, stereo; };
struct ExBandP { double amt, mode; };

struct ChainParams
{
    double inGain, bypass, gainMatch;
    double on[kNumMods];
    EqBandP eq[kEqBands]; double eqMatch;
    double resDepth, resSharp, resLo, resHi, resAtt, resRel;
    double mbX[3]; MbBandP mb[kMbBands]; double mbMix;
    double cpOn1, cpThr1, cpOn2, cpThr2, cpRatio, cpAtt, cpRel, cpHpf, cpLink, cpMs, cpGain, cpTrafo, cpColor, cpMix;
    double exX[2]; ExBandP ex[kExBands]; double exMix;
    double ifIn, ifEff, ifCurve, ifClip, ifSplit, ifOut;
    double wdX[3]; WdBandP wd[kWdBands]; double wdMono, wdGuard;
    double clDrive, clCeil, clSoft, clMode, clAuto, clMix;
    double lmGain, lmCeil, lmAlgo, lmChar, lmTrans, lmLink, lmTp;
    double dither;
};
constexpr int kNumParams = (int) (sizeof (ChainParams) / sizeof (double));

struct ParamDef
{
    enum Kind { Float, Bool, Choice };
    std::string id, name; Kind kind = Float;
    double lo = 0, hi = 1, def = 0, mid = 0; // mid != 0 -> scala asimmetrica con quel centro
    double step = 0; std::string unit; std::vector<std::string> choices; int index = 0;
};

inline const std::vector<ParamDef>& paramTable()
{
    static const std::vector<ParamDef> table = []
    {
        std::vector<ParamDef> t; static ChainParams P {};
        auto ix = [] (const double& r) { return (int) (&r - reinterpret_cast<const double*> (&P)); };
        auto F = [&] (const double& r, std::string id, std::string nm, double lo, double hi, double def, std::string unit, double mid = 0, double step = 0)
        { ParamDef d; d.id = std::move (id); d.name = std::move (nm); d.lo = lo; d.hi = hi; d.def = def; d.unit = std::move (unit); d.mid = mid; d.step = step; d.index = ix (r); t.push_back (d); };
        auto B = [&] (const double& r, std::string id, std::string nm, bool def)
        { ParamDef d; d.kind = ParamDef::Bool; d.id = std::move (id); d.name = std::move (nm); d.def = def ? 1 : 0; d.step = 1; d.index = ix (r); t.push_back (d); };
        auto C = [&] (const double& r, std::string id, std::string nm, std::vector<std::string> ch, int def)
        { ParamDef d; d.kind = ParamDef::Choice; d.id = std::move (id); d.name = std::move (nm); d.hi = (double) ch.size() - 1; d.def = def; d.step = 1; d.choices = std::move (ch); d.index = ix (r); t.push_back (d); };

        F (P.inGain, "in_gain", "Ingresso", -24, 24, 0, "dB");
        B (P.bypass, "bypass", "Bypass totale", false);
        B (P.gainMatch, "gain_match", "Ascolto a pari volume", false);

        const char* mid[] = { "eq", "res", "mb", "comp", "exc", "inf", "wide", "clip", "lim" };
        const char* mnm[] = { "EQ", "Risonanze", "Multibanda", "Compressore", "Armoniche", "Inflator", "Stereo", "Clipper", "Limiter" };
        for (int i = 0; i < kNumMods; ++i) B (P.on[i], std::string (mid[i]) + "_on", std::string (mnm[i]) + " acceso", i == mEQ || i == mLIM);

        const double ef[] = { 28, 60, 140, 400, 1200, 3200, 7000, 12000 };
        const int et[] = { 3, 1, 0, 0, 0, 0, 0, 2 };
        for (int i = 0; i < kEqBands; ++i)
        {
            auto& b = P.eq[i]; const std::string s = "eq" + std::to_string (i + 1) + "_", n = "EQ " + std::to_string (i + 1) + " ";
            B (b.on, s + "on", n + "acceso", false);
            C (b.type, s + "type", n + "tipo", { "Campana", "Shelf bassi", "Shelf alti", "Taglia bassi", "Taglia alti", "Tilt" }, et[i]);
            F (b.f, s + "f", n + "frequenza", 10, 22000, ef[i], "Hz", 640);
            F (b.g, s + "g", n + "guadagno", -18, 18, 0, "dB");
            F (b.q, s + "q", n + "Q", 0.1, 20, i == 1 || i == 7 ? 0.7 : 1.0, "", 1.0);
            C (b.slope, s + "slope", n + "pendenza", { "12 dB", "24 dB", "48 dB", "96 dB" }, 1);
            C (b.chan, s + "chan", n + "canale", { "Stereo", "Mid", "Side", "Sinistro", "Destro" }, 0);
            B (b.dyn, s + "dyn", n + "dinamico", false);
            F (b.thr, s + "thr", n + "soglia", -60, 0, -24, "dB");
            F (b.range, s + "range", n + "escursione", -18, 18, -4, "dB");
            F (b.att, s + "att", n + "attacco", 0.5, 200, 10, "ms", 15);
            F (b.rel, s + "rel", n + "rilascio", 10, 1500, 120, "ms", 150);
        }
        F (P.eqMatch, "eq_match", "Match EQ quantità", 0, 100, 0, "%");

        F (P.resDepth, "res_depth", "Risonanze profondità", 0, 100, 35, "%");
        F (P.resSharp, "res_sharp", "Risonanze selettività", 0, 100, 50, "%");
        F (P.resLo, "res_lo", "Risonanze da", 20, 8000, 180, "Hz", 500);
        F (P.resHi, "res_hi", "Risonanze a", 500, 22000, 16000, "Hz", 5000);
        F (P.resAtt, "res_att", "Risonanze attacco", 1, 200, 12, "ms", 20);
        F (P.resRel, "res_rel", "Risonanze rilascio", 10, 1000, 90, "ms", 120);

        F (P.mbX[0], "mb_x1", "Multibanda taglio 1", 40, 500, 110, "Hz", 140);
        F (P.mbX[1], "mb_x2", "Multibanda taglio 2", 200, 4000, 900, "Hz", 900);
        F (P.mbX[2], "mb_x3", "Multibanda taglio 3", 1500, 16000, 6000, "Hz", 5000);
        const double mt[] = { -14, -18, -22, -26 }, ma[] = { 25, 15, 8, 4 }, mr[] = { 160, 120, 90, 60 };
        for (int i = 0; i < kMbBands; ++i)
        {
            auto& b = P.mb[i]; const std::string s = "mb" + std::to_string (i + 1) + "_", n = "Multibanda " + std::to_string (i + 1) + " ";
            B (b.on, s + "on", n + "attiva", true);
            F (b.thr, s + "thr", n + "soglia", -60, 0, mt[i], "dB");
            F (b.ratio, s + "ratio", n + "rapporto", 1, 10, 2, ":1", 3);
            F (b.att, s + "att", n + "attacco", 0.1, 200, ma[i], "ms", 15);
            F (b.rel, s + "rel", n + "rilascio", 5, 1500, mr[i], "ms", 150);
            F (b.gain, s + "gain", n + "guadagno", -12, 12, 0, "dB");
            F (b.punch, s + "punch", n + "punch", -100, 100, 0, "%");
        }
        F (P.mbMix, "mb_mix", "Multibanda mix", 0, 100, 100, "%");

        B (P.cpOn1, "cp_on1", "Comp ottico acceso", true);
        F (P.cpThr1, "cp_thr1", "Comp ottico soglia", -48, 0, -16, "dB");
        B (P.cpOn2, "cp_on2", "Comp discreto acceso", true);
        F (P.cpThr2, "cp_thr2", "Comp discreto soglia", -48, 0, -10, "dB");
        C (P.cpRatio, "cp_ratio", "Comp rapporto", { "1.2:1", "2:1", "3:1", "4:1", "6:1", "10:1", "Flood" }, 1);
        C (P.cpAtt, "cp_att", "Comp attacco", { "0.1 ms", "0.5 ms", "1 ms", "5 ms", "10 ms", "30 ms" }, 5);
        C (P.cpRel, "cp_rel", "Comp recupero", { "0.1 s", "0.25 s", "0.5 s", "0.8 s", "1.2 s", "Doppio" }, 5);
        F (P.cpHpf, "cp_hpf", "Comp filtro sidechain", 20, 400, 90, "Hz", 100);
        F (P.cpLink, "cp_link", "Comp link stereo", 0, 100, 100, "%");
        C (P.cpMs, "cp_ms", "Comp canali", { "L/R", "M/S" }, 0);
        F (P.cpGain, "cp_gain", "Comp guadagno", -6, 18, 0, "dB");
        C (P.cpTrafo, "cp_trafo", "Comp trasformatore", { "Nickel", "Ferro", "Acciaio" }, 1);
        F (P.cpColor, "cp_color", "Comp colore", 0, 100, 30, "%");
        F (P.cpMix, "cp_mix", "Comp mix", 0, 100, 100, "%");

        F (P.exX[0], "ex_x1", "Armoniche taglio 1", 80, 1000, 250, "Hz", 280);
        F (P.exX[1], "ex_x2", "Armoniche taglio 2", 1000, 12000, 3500, "Hz", 3500);
        for (int i = 0; i < kExBands; ++i)
        {
            const std::string s = "ex" + std::to_string (i + 1) + "_", n = "Armoniche " + std::to_string (i + 1) + " ";
            F (P.ex[i].amt, s + "amt", n + "quantità", 0, 100, 0, "%");
            C (P.ex[i].mode, s + "mode", n + "carattere", { "Nastro", "Valvola", "Triodo", "Transistor" }, i == 0 ? 0 : (i == 1 ? 1 : 2));
        }
        F (P.exMix, "ex_mix", "Armoniche mix", 0, 100, 100, "%");

        F (P.ifIn, "if_in", "Inflator ingresso", -6, 12, 0, "dB");
        F (P.ifEff, "if_eff", "Inflator effetto", 0, 100, 50, "%");
        F (P.ifCurve, "if_curve", "Inflator curva", -50, 50, 0, "");
        B (P.ifClip, "if_clip", "Inflator clip a 0 dB", true);
        B (P.ifSplit, "if_split", "Inflator tre bande", false);
        F (P.ifOut, "if_out", "Inflator uscita", -12, 0, 0, "dB");

        F (P.wdX[0], "wd_x1", "Stereo taglio 1", 60, 600, 180, "Hz", 200);
        F (P.wdX[1], "wd_x2", "Stereo taglio 2", 300, 5000, 1200, "Hz", 1200);
        F (P.wdX[2], "wd_x3", "Stereo taglio 3", 2000, 16000, 6000, "Hz", 6000);
        const double ww[] = { 100, 100, 100, 100 };
        for (int i = 0; i < kWdBands; ++i)
        {
            const std::string s = "wd" + std::to_string (i + 1) + "_", n = "Stereo " + std::to_string (i + 1) + " ";
            F (P.wd[i].width, s + "width", n + "larghezza", 0, 250, ww[i], "%", 100);
            F (P.wd[i].stereo, s + "stereo", n + "stereoize", 0, 100, 0, "%");
        }
        F (P.wdMono, "wd_mono", "Stereo mono sotto", 0, 300, 100, "Hz");
        B (P.wdGuard, "wd_guard", "Stereo protezione mono", true);

        F (P.clDrive, "cl_drive", "Clipper spinta", 0, 18, 0, "dB");
        F (P.clCeil, "cl_ceil", "Clipper tetto", -12, 0, -0.5, "dB");
        F (P.clSoft, "cl_soft", "Clipper morbidezza", 0, 100, 20, "%");
        C (P.clMode, "cl_mode", "Clipper modo", { "Secco", "Morbido", "Valvola", "Nastro", "Germanio" }, 0);
        B (P.clAuto, "cl_auto", "Clipper compensa volume", false);
        F (P.clMix, "cl_mix", "Clipper mix", 0, 100, 100, "%");

        F (P.lmGain, "lm_gain", "Limiter spinta", 0, 24, 0, "dB");
        F (P.lmCeil, "lm_ceil", "Limiter tetto", -12, 0, -1, "dB");
        C (P.lmAlgo, "lm_algo", "Limiter algoritmo", { "I Rapido", "II Bilanciato", "III Adattivo", "IV Classic", "IV Modern", "IV Transient" }, 4);
        F (P.lmChar, "lm_char", "Limiter carattere", 0, 100, 40, "%");
        F (P.lmTrans, "lm_trans", "Limiter transienti", 0, 100, 20, "%");
        F (P.lmLink, "lm_link", "Limiter link stereo", 0, 100, 80, "%");
        B (P.lmTp, "lm_tp", "Limiter true peak", true);

        C (P.dither, "dither", "Dither", { "Spento", "24 bit", "16 bit", "16 bit sagomato" }, 0);
        return t;
    }();
    return table;
}

inline ChainParams defaultParams()
{
    ChainParams p {}; double* d = reinterpret_cast<double*> (&p);
    for (auto& t : paramTable()) d[t.index] = t.def;
    return p;
}
inline int paramIndex (const std::string& id)
{
    for (auto& t : paramTable()) if (t.id == id) return t.index;
    return -1;
}
} // namespace mc
