// MASTERCHAIN - la catena: ordine libero, latenza costante, ascolto delta e a pari volume
#pragma once
#include "metering.h"

namespace mc
{
class Slot
{
public:
    Module* m = nullptr; std::atomic<float> gr { 0.f }; HistRing hist;
    void prepare (double fs) { dry.prepare (m->latency()); mix.prepare (0.008, fs); first = true; idleMax = (int64_t) (30 * fs); hist.cell = (int) (fs / 100); warm = false; idle = fed = 0; }
    void hardReset() { dry.reset(); m->reset(); fed = (int64_t) 1 << 40; } // tutto a zero: nessuna dissolvenza da aspettare
    void process (double* L, double* R, int n, bool on, AudioTap* pre, AudioTap* post, bool delta)
    {
        if (first) { first = false; warm = on; fed = (int64_t) 1 << 40; mix.snap (on ? 1.0 : 0.0); }
        if (on && ! warm) { m->reset(); warm = true; fed = 0; }
        if (! on && mix.settled() && mix.v == 0.0) { idle += n; if (idle > idleMax) warm = false; } else idle = 0;
        double dl[kMaxBlock], dr[kMaxBlock]; dry.process (L, R, dl, dr, n);
        if (warm) { m->process (L, R, n); fed = std::min (fed + n, (int64_t) 1 << 40); }
        mix.set (on && warm && fed > 2 * m->latency() + 512 ? 1.0 : 0.0);
        if (mix.settled() && mix.v == 0.0) { std::memcpy (L, dl, sizeof (double) * (size_t) n); std::memcpy (R, dr, sizeof (double) * (size_t) n); }
        else if (! (mix.settled() && mix.v == 1.0)) for (int i = 0; i < n; ++i) { const double x = mix.next(); L[i] = dl[i] + x * (L[i] - dl[i]); R[i] = dr[i] + x * (R[i] - dr[i]); }
        const float g = on ? m->gr.load() : 0.f; gr = g; hist.push (dl, dr, L, R, n, g);
        if (pre) pre->push (dl, dr, n);
        if (post) post->push (L, R, n);
        if (delta) for (int i = 0; i < n; ++i) { L[i] -= dl[i]; R[i] -= dr[i]; }
    }
private:
    DelayStereo dry; Smooth mix; bool first = true, warm = false; int64_t idle = 0, fed = 0, idleMax = 0;
};

inline uint64_t packOrder (const int* o) { uint64_t v = 0; for (int i = 0; i < kNumFree; ++i) v |= (uint64_t) o[i] << (4 * i); return v; }
inline bool unpackOrder (uint64_t v, int* o) { int seen = 0; for (int i = 0; i < kNumFree; ++i) { o[i] = (int) ((v >> (4 * i)) & 15); if (o[i] >= kNumFree) return false; seen |= 1 << o[i]; } return seen == (1 << kNumFree) - 1; }
inline uint64_t defaultOrder() { const int o[kNumFree] = { mEQ, mRES, mMB, mCOMP, mEXC, mINF, mWIDE, mCLIP }; return packOrder (o); }

class Chain
{
public:
    EqModule eq; ResModule res; MbModule mb; CompModule comp; ExcModule exc; InfModule inf; WideModule wide; ClipModule clip; LimModule lim;
    Slot slot[kNumMods]; LoudnessMeter loud, loudIn; AudioTap tapIn, tapOut, selPre, selPost;
    std::atomic<uint64_t> order { defaultOrder() }; std::atomic<int> selected { mEQ }, delta { -1 }; std::atomic<bool> offline { false };
    std::atomic<float> inPk[2] {}, outPk[2] {}, tpMax { 0.f }, corr { 0.f }, matchDb { 0.f };
    std::atomic<bool> resetPeaks { false };

    Chain() { Module* ms[kNumMods] = { &eq, &res, &mb, &comp, &exc, &inf, &wide, &clip, &lim }; for (int i = 0; i < kNumMods; ++i) slot[i].m = ms[i]; }

    void prepare (double sampleRate, bool compact, const ChainParams& p)
    {
        fs = sampleRate; lat = 0;
        for (auto& s : slot) { s.m->prepare (fs, compact); s.m->design (p, true); s.m->adopt(); s.prepare (fs); lat += s.m->latency(); }
        byp.prepare (lat); bypMix.prepare (0.008, fs); bypMix.snap (p.bypass > 0.5 ? 1 : 0); inG.prepare (0.02, fs); inG.snap (db2lin (p.inGain));
        cur = order.load(); if (! unpackOrder (cur, ord)) { cur = defaultOrder(); order = cur; unpackOrder (cur, ord); }
        loud.prepare (fs); loudIn.prepare (fs); for (auto& t : tp) t.prepare (2, true); dith.prepare (fs); mk[0].prepare (fs); mk[1].prepare (fs); mk[2].prepare (fs); mk[3].prepare (fs);
        cMatch = onePole (1.5, fs); eIn = eOut = 0; mg.prepare (0.15, fs); mg.snap (1); duck = 1; state = 0; cc = onePole (0.25, fs); sLR = sLL = sRR = 0; deltaMix = 0;
        setParams (p);
    }
    int latency() const { return lat; }
    void design (const ChainParams& p) { for (auto& s : slot) s.m->design (p, false); }
    void setParams (const ChainParams& p) { P = p; for (auto& s : slot) s.m->setParams (p); inG.set (db2lin (p.inGain)); bypMix.set (p.bypass > 0.5 ? 1.0 : 0.0); }

    void process (double* L, double* R, int n)
    {
        for (int i = 0; i < n; i += kMaxBlock) sub (L + i, R + i, std::min (kMaxBlock, n - i));
    }

private:
    void sub (double* L, double* R, int n)
    {
        const bool off = offline.load();
        const uint64_t want = order.load(); if (want != cur && state == 0) state = 1;
        for (int i = 0; i < n; ++i) { const double g = inG.next(); L[i] *= g; R[i] *= g; }
        double bl[kMaxBlock], br[kMaxBlock]; tapIn.push (L, R, n); loudIn.process (L, R, n);
        double a = 0, b = 0; for (int i = 0; i < n; ++i) { a = std::max (a, std::abs (L[i])); b = std::max (b, std::abs (R[i])); }
        hold (inPk[0], a, n); hold (inPk[1], b, n);
        byp.process (L, R, bl, br, n);
        const int sel = selected.load(), dm = off ? -1 : delta.load(); bool dead = false;
        auto run = [&] (int id) { slot[id].process (L, R, n, P.on[id] > 0.5 && ! dead, id == sel ? &selPre : nullptr, id == sel ? &selPost : nullptr, id == dm); if (id == dm) dead = true; };
        for (int k = 0; k < kNumFree; ++k) run (ord[k]);
        run (mLIM);
        if (! (bypMix.settled() && bypMix.v == 0.0)) for (int i = 0; i < n; ++i) { const double x = bypMix.next(); L[i] += x * (bl[i] - L[i]); R[i] += x * (br[i] - R[i]); }
        loud.process (L, R, n);
        double pk[kMaxBlock]; if (resetPeaks.exchange (false)) tpMax = 0.f;
        for (int c = 0; c < 2; ++c) { tp[c].process (c == 0 ? L : R, pk, n); double m = 0; for (int i = 0; i < n; ++i) m = std::max (m, pk[i]); hold (outPk[c], m, n); if (m > tpMax) tpMax = (float) m; }
        for (int i = 0; i < n; ++i) { sLR = L[i] * R[i] + (sLR - L[i] * R[i]) * cc; sLL = L[i] * L[i] + (sLL - L[i] * L[i]) * cc; sRR = R[i] * R[i] + (sRR - R[i] * R[i]) * cc; }
        corr = (float) (sLR / std::sqrt (sLL * sRR + 1e-20));
        tapOut.push (L, R, n);
        // ascolto a pari volume: solo monitoraggio, mai in export
        for (int i = 0; i < n; ++i)
        {
            const double x0 = mk[0].tick (bl[i]), x1 = mk[1].tick (br[i]), y0 = mk[2].tick (L[i]), y1 = mk[3].tick (R[i]);
            const double ei = x0 * x0 + x1 * x1, eo = y0 * y0 + y1 * y1; eIn = ei + (eIn - ei) * cMatch; eOut = eo + (eOut - eo) * cMatch;
        }
        const double d = eIn > 1e-6 && eOut > 1e-6 ? clampd (0.5 * lin2db (eIn / eOut), -24.0, 0.0) : 0.0;
        matchDb = (float) d; const bool gm = P.gainMatch > 0.5 && ! off && P.bypass < 0.5 && dm < 0; mg.set (gm ? db2lin (d) : 1.0);
        if (! gm) dith.process (L, R, n, P.bypass > 0.5 ? 0 : (int) P.dither);
        if (! (mg.settled() && mg.v == 1.0)) for (int i = 0; i < n; ++i) { const double g = off ? 1.0 : mg.next(); L[i] *= g; R[i] *= g; }
        // cambio di ordine: dissolvenza, svuotamento, ripartenza
        if (state != 0)
        {
            const double st = 1.0 / (0.012 * fs);
            for (int i = 0; i < n; ++i) { if (state == 1) duck = std::max (0.0, duck - st); else if (state == 3) duck = std::min (1.0, duck + st); L[i] *= duck; R[i] *= duck; }
            if (state == 1 && duck == 0.0) { cur = want; if (! unpackOrder (cur, ord)) unpackOrder (defaultOrder(), ord); for (auto& s : slot) s.hardReset(); wait = lat + 512; state = 2; }
            else if (state == 2) { wait -= n; if (wait <= 0) state = 3; }
            else if (state == 3 && duck == 1.0) state = 0;
        }
    }
    void hold (std::atomic<float>& h, double v, int n) { const float d = (float) std::exp (-n / (0.35 * fs)); h = std::max ((float) v, h.load() * d); }

    double fs = 48000; int lat = 0, ord[kNumFree] {}; uint64_t cur = 0; ChainParams P {}; DelayStereo byp; Smooth bypMix, inG, mg; Dither dith; PeakReader tp[2]; KWeight mk[4];
    double eIn = 0, eOut = 0, cMatch = 0, duck = 1, cc = 0, sLR = 0, sLL = 0, sRR = 0, deltaMix = 0; int state = 0, wait = 0;
};
} // namespace mc
