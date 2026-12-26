// MASTERCHAIN - armoniche, inflator, stereo multibanda, clipper, limiter
#pragma once
#include "mods_a.h"

namespace mc
{
// ======================================================================= ARMONICHE (saturazione a 3 bande)
struct SatShapes // guadagno 1 attorno allo zero, uscita gia' divisa per la spinta
{
    static inline double run (int mode, double u)
    {
        switch (mode)
        {
            case 0: return u / std::sqrt (1.0 + 0.45 * u * u) * (1.0 / (1.0 + 0.012 * std::abs (u)));                   // nastro
            case 1: { constexpr double b = 0.35; const double t = 0.33637554433633; return (std::tanh (0.8 * u + b) - t) / (0.8 * (1 - t * t)); } // valvola
            case 2: { const double v = u / (1.0 + 0.30 * std::abs (u)); return v + 0.22 * v * v / (1.0 + 0.5 * std::abs (v)); } // triodo: seconda armonica
            default: { const double a = std::abs (u); return u / std::cbrt (1.0 + a * a * a); }                          // transistor
        }
    }
};

class ExcModule : public Module
{
public:
    void prepare (double sampleRate, bool compact) override
    {
        fs = sampleRate; const int R = rateMul (fs), K = (compact ? 1024 : 2048) * R;
        bank.phase = 64 * R; bank.prepare (256 * R, K, 3, 0); des.prepare (K, 6.0);
        for (auto& b : os) for (auto& o : b) o.prepare (3);
        dry.prepare (bank.latency() + os[0][0].latency()); have = false; mix.prepare (0.02, fs); for (auto& a : amt) a.prepare (0.02, fs);
        cDc = onePole (1.0 / (2 * kPi * 4), fs); reset();
    }
    void reset() override { bank.reset(); dry.reset(); for (auto& b : os) for (auto& o : b) o.reset(); dc[0] = dc[1] = 0; }
    int latency() const override { return dry.delay(); }
    void adopt() override { bank.adoptNow(); }
    void design (const ChainParams& p, bool force) override
    {
        if (have && ! force && p.exX[0] == x[0] && p.exX[1] == x[1]) return;
        auto* k = bank.beginWrite(); if (k == nullptr) return;
        have = true; x[0] = p.exX[0]; x[1] = p.exX[1]; MbModule::designBands (bank, *k, des, fs, x, 2, 3.0); bank.commit (k);
    }
    void setParams (const ChainParams& p) override { for (int b = 0; b < 3; ++b) { amt[b].set (p.ex[b].amt * 0.01); mode[b] = (int) p.ex[b].mode; } mix.set (p.exMix * 0.01); }
    void process (double* L, double* R, int n) override
    {
        double dl[kMaxBlock], drr[kMaxBlock], bl[3][kMaxBlock], br[3][kMaxBlock], hi[kMaxBlock * 8], sum[2][kMaxBlock] = {}, t[kMaxBlock];
        dry.process (L, R, dl, drr, n); bank.run (L, R, n, bl, br);
        for (int b = 0; b < 3; ++b)
        {
            const double a = amt[b].v; for (int i = 0; i < n; ++i) amt[b].next();
            const double a2 = amt[b].v;
            if (a == 0.0 && a2 == 0.0 && idle[b] > 256) { bandGr[b] = 0; continue; }
            idle[b] = (a == 0.0 && a2 == 0.0) ? idle[b] + n : 0;
            const double g = db2lin (18.0 * a2), ig = 1.0 / g; double e = 0;
            for (int c = 0; c < 2; ++c)
            {
                os[b][c].up (c == 0 ? bl[b] : br[b], hi, n); const int m = n * 8;
                const double k0 = std::min (1.0, a * 12.0), k1 = std::min (1.0, a2 * 12.0), dk = (k1 - k0) / m; double k = k0; const int md = mode[b];
                for (int i = 0; i < m; ++i) { k += dk; const double u = hi[i]; hi[i] = k * (SatShapes::run (md, g * u) * ig - u); }
                os[b][c].down (hi, t, n);
                for (int i = 0; i < n; ++i) { sum[c][i] += t[i]; e = std::max (e, std::abs (t[i])); }
            }
            bandGr[b] = (float) e;
        }
        for (int i = 0; i < n; ++i)
        {
            const double x2 = mix.next();
            for (int c = 0; c < 2; ++c) { dc[c] = sum[c][i] + (dc[c] - sum[c][i]) * cDc; sum[c][i] -= dc[c]; }
            L[i] = dl[i] + x2 * sum[0][i]; R[i] = drr[i] + x2 * sum[1][i];
        }
        gr = std::max (bandGr[0].load(), std::max (bandGr[1].load(), bandGr[2].load()));
    }
private:
    double fs = 48000, x[2] {}, cDc = 0, dc[2] {}; bool have = false; FirBank bank; FirDesigner des; DelayStereo dry; Oversampler os[3][2]; Smooth mix, amt[3]; int mode[3] {}, idle[3] { 1000, 1000, 1000 };
};

// ======================================================================= INFLATOR
// Cubica con f(0)=0, f(1)=1, f'(0)=a, f'(1)=0: i picchi restano dove sono, tutto il resto sale.
inline double inflate (double x, double cv) // cv in [-0.5, 0.5]
{
    const double a = std::abs (x); if (a >= 1.0) return x;
    const double y = a * ((1.5 + cv) + a * (-2.0 * cv + a * (cv - 0.5)));
    return x < 0 ? -y : y;
}

class InfModule : public Module
{
public:
    void prepare (double sampleRate, bool compact) override
    {
        fs = sampleRate; const int R = rateMul (fs), K = (compact ? 1024 : 2048) * R;
        bank.phase = 128 * R; bank.prepare (256 * R, K, 3, 0); des.prepare (K, 6.0); pre.prepare (bank.latency());
        for (auto& b : os) for (auto& o : b) o.prepare (3);
        dry.prepare (os[0][0].latency()); have = false;
        for (auto* s : { &in, &eff, &out, &curve }) s->prepare (0.02, fs);
        reset();
    }
    void reset() override { bank.reset(); dry.reset(); pre.reset(); for (auto& b : os) for (auto& o : b) o.reset(); }
    int latency() const override { return pre.delay() + dry.delay(); }
    void adopt() override { bank.adoptNow(); }
    void design (const ChainParams&, bool force) override
    {
        if (have && ! force) return; auto* k = bank.beginWrite(); if (k == nullptr) return;
        have = true; const double x[2] = { 240, 2400 }; MbModule::designBands (bank, *k, des, fs, x, 2, 3.0); bank.commit (k);
    }
    void setParams (const ChainParams& p) override { in.set (db2lin (p.ifIn)); eff.set (p.ifEff * 0.01); out.set (db2lin (p.ifOut)); curve.set (p.ifCurve * 0.01); clip = p.ifClip > 0.5; split = p.ifSplit > 0.5; }
    void process (double* L, double* R, int n) override
    {
        double bl[3][kMaxBlock], br[3][kMaxBlock], hi[kMaxBlock * 8], sum[2][kMaxBlock] = {}, t[kMaxBlock], xl[kMaxBlock], xr[kMaxBlock], gi[kMaxBlock];
        for (int i = 0; i < n; ++i) { gi[i] = in.next(); L[i] *= gi[i]; R[i] *= gi[i]; }
        pre.process (L, R, xl, xr, n); bank.run (L, R, n, bl, br);
        for (int i = 0; i < n; ++i) { eff.next(); curve.next(); }
        const double e = eff.v, cv = curve.v; const int nb = split ? 3 : 1, m = n * 8;
        for (int b = 0; b < nb; ++b) for (int c = 0; c < 2; ++c)
        {
            const double* src = split ? (c == 0 ? bl[b] : br[b]) : (c == 0 ? xl : xr);
            os[b][c].up (src, hi, n);
            if (clip && ! split) for (int i = 0; i < m; ++i) { const double u = hi[i], v = clampd (u, -1.0, 1.0); hi[i] = v + e * (inflate (v, cv) - v) - u; }
            else for (int i = 0; i < m; ++i) { const double u = hi[i]; hi[i] = e * (inflate (u, cv) - u); }
            os[b][c].down (hi, t, n); for (int i = 0; i < n; ++i) sum[c][i] += t[i];
        }
        dry.process (xl, xr, L, R, n); double pw = 0, pd = 1e-12;
        for (int i = 0; i < n; ++i) { const double o = out.next(); pd += L[i] * L[i] + R[i] * R[i]; L[i] = (L[i] + sum[0][i]) * o; R[i] = (R[i] + sum[1][i]) * o; pw += L[i] * L[i] + R[i] * R[i]; }
        gr = (float) clampd (0.5 * lin2db (pw / pd), 0.0, 12.0);
    }
private:
    double fs = 48000; bool have = false, clip = true, split = false; FirBank bank; FirDesigner des; DelayStereo pre, dry; Oversampler os[3][2]; Smooth in, eff, out, curve;
};

// ======================================================================= STEREO MULTIBANDA
class WideModule : public Module
{
public:
    void prepare (double sampleRate, bool compact) override
    {
        fs = sampleRate; const int R = rateMul (fs), K = (compact ? 2048 : 4096) * R;
        bank.phase = 64 * R; bank.prepare (256 * R, K, kWdBands + 1, 0, kWdBands + 1); des.prepare (K, 6.0); dry.prepare (bank.latency()); have = false;
        // decorrelatore: FIR "velvet" corto, alimentato dal Mid e sommato solo al Side (in mono sparisce)
        taps.clear(); uint32_t s = 0x1234567u; auto rnd = [&s] { s = s * 1664525u + 1013904223u; return (double) (s >> 8) / 16777216.0; };
        double e = 0; const int nt = 28;
        for (int i = 0; i < nt; ++i)
        {
            const double t = 0.0012 + 0.021 * (i + rnd()) / nt; const double g = std::exp (-t / 0.009) * (rnd() < 0.5 ? -1.0 : 1.0);
            taps.push_back ({ (int) (t * fs), g }); e += g * g;
        }
        for (auto& t : taps) t.g /= std::sqrt (e);
        int z = 1; while (z < (int) (0.03 * fs) + 256) z *= 2; vb.assign ((size_t) z, 0.0); vm = z - 1;
        for (auto& w : wd) { w.w.prepare (0.02, fs); w.s.prepare (0.02, fs); w.g.prepare (0.05, fs); w.g.snap (1); }
        cE = onePole (0.12, fs); reset();
    }
    void reset() override { bank.reset(); dry.reset(); std::fill (vb.begin(), vb.end(), 0.0); vp = 0; for (auto& w : wd) w.em = w.es = w.c = 0; }
    int latency() const override { return bank.latency(); }
    void adopt() override { bank.adoptNow(); }
    std::atomic<int> soloMask { 0 };
    std::atomic<float> corr[kWdBands] {};
    void design (const ChainParams& p, bool force) override
    {
        if (have && ! force && p.wdX[0] == x[0] && p.wdX[1] == x[1] && p.wdX[2] == x[2] && p.wdMono == mono) return;
        auto* k = bank.beginWrite(); if (k == nullptr) return;
        have = true; for (int i = 0; i < 3; ++i) x[i] = p.wdX[i]; mono = p.wdMono;
        double f[3] = { x[0], std::max (x[1], x[0] * 1.1), 0 }; f[2] = std::max (x[2], f[1] * 1.1);
        const int nb = des.bins(); std::vector<double> a ((size_t) nb), b (a), t1 ((size_t) bank.taps()), t2 (t1);
        for (int o = 0; o <= kWdBands; ++o)
        {
            for (int i = 0; i < nb; ++i)
            {
                const double fr = des.freq (i, fs), lpm = mono > 10.0 ? xoverLp (fr, mono, 4.0) : 0.0;
                double m = 0, s = lpm;
                if (o < kWdBands) { m = (o < 3 ? xoverLp (fr, f[o], 3.0) : 1.0) - (o > 0 ? xoverLp (fr, f[o - 1], 3.0) : 0.0); s = m * (1.0 - lpm); }
                a[(size_t) i] = 0.5 * (m + s); b[(size_t) i] = 0.5 * (m - s);
            }
            des.design (a.data(), b.data(), t1.data(), t2.data());
            bank.clear (*k, o); bank.setA (*k, o, t1.data(), nullptr); if (mono > 10.0) bank.setB (*k, o, t2.data(), nullptr);
        }
        bank.commit (k);
    }
    void setParams (const ChainParams& p) override
    {
        const int sm = soloMask.load();
        for (int b = 0; b < kWdBands; ++b) { wd[b].w.set (p.wd[b].width * 0.01); wd[b].s.set (b == 0 ? 0.0 : p.wd[b].stereo * 0.01); wd[b].mute = sm != 0 && ! (sm & (1 << b)); }
        guard = p.wdGuard > 0.5; anySolo = sm != 0;
    }
    void process (double* L, double* R, int n) override
    {
        double m[kMaxBlock] = {}, s[kMaxBlock] = {}, dm[kMaxBlock], ds[kMaxBlock], bm[kWdBands + 1][kMaxBlock], bs[kWdBands + 1][kMaxBlock], vel[kMaxBlock] = {};
        for (int i = 0; i < n; ++i) { m[i] = 0.5 * (L[i] + R[i]); s[i] = 0.5 * (L[i] - R[i]); }
        dry.process (m, s, dm, ds, n); bank.run (m, s, n, bm, bs);
        for (int i = 0; i < n; ++i) ds[i] -= bs[kWdBands][i];
        const double cn = std::pow (cE, n); double worst = 0;
        for (int b = 0; b < kWdBands; ++b)
        {
            auto& w = wd[b]; double em = 0, es = 0;
            for (int i = 0; i < n; ++i) { em += bm[b][i] * bm[b][i]; es += bs[b][i] * bs[b][i]; }
            w.em = em / n + (w.em - em / n) * cn; w.es = es / n + (w.es - es / n) * cn;
            const double want = w.w.t; double lim = 1.0;
            if (guard && want > 1.0 && w.es > 1e-12) { const double mx = std::sqrt (0.75 * w.em / w.es); lim = std::max (1.0, std::min (want, mx)) / want; }
            w.g.set (lim);
            for (int i = 0; i < n; ++i) { const double g = w.w.next() * w.g.next(); ds[i] += (g - 1.0) * bs[b][i]; }
            const double eo = w.es * w.w.v * w.w.v * w.g.v * w.g.v; corr[b] = (float) ((w.em - eo) / (w.em + eo + 1e-12));
            bandGr[b] = (float) w.g.v; worst = std::max (worst, std::abs (w.w.v - 1.0));
            if (w.s.t > 0 || ! w.s.settled()) for (int i = 0; i < n; ++i) vel[i] += w.s.next() * bm[b][i];
        }
        for (int i = 0; i < n; ++i)
        {
            vb[(size_t) (vp & vm)] = vel[i]; double y = 0;
            for (auto& t : taps) y += t.g * vb[(size_t) ((vp - t.d) & vm)];
            ds[i] += 0.8 * y; ++vp;
        }
        if (anySolo)
        {
            for (int i = 0; i < n; ++i) { dm[i] = 0; ds[i] = 0; }
            for (int b = 0; b < kWdBands; ++b) if (! wd[b].mute) for (int i = 0; i < n; ++i) { dm[i] += bm[b][i]; ds[i] += bs[b][i] * wd[b].w.v * wd[b].g.v; }
        }
        vp &= vm;
        for (int i = 0; i < n; ++i) { L[i] = dm[i] + ds[i]; R[i] = dm[i] - ds[i]; }
        gr = (float) worst;
    }
private:
    struct Tap { int d; double g; }; struct Wd { Smooth w, s, g; double em = 0, es = 0, c = 0; bool mute = false; };
    double fs = 48000, x[3] {}, mono = -1, cE = 0; bool have = false, guard = true, anySolo = false; FirBank bank; FirDesigner des; DelayStereo dry; Wd wd[kWdBands]; std::vector<Tap> taps; std::vector<double> vb; int vm = 0, vp = 0;
};

// ======================================================================= CLIPPER (16x)
struct ClipShapes // tetto normalizzato a 1, pendenza 1 sotto il ginocchio, derivata continua
{
    static inline double knee (double a, double T, int law)
    {
        if (a <= T) return a;
        const double w = 1.0 - T;
        if (w < 1e-6) return 1.0;
        const double u = (a - T) / w;
        switch (law)
        {
            case 0:  return u >= 2.0 ? 1.0 : T + w * (u - 0.25 * u * u);
            case 1:  return T + w * std::tanh (u);
            case 2:  return T + w * (1.0 - std::exp (-u));
            default: return T + w * u / std::sqrt (1.0 + u * u);
        }
    }
    static inline double kneeInt (double a, double T, int law) // primitiva di knee, serve all'antialiasing analitico
    {
        if (a <= T) return 0.5 * a * a;
        const double w = 1.0 - T, base = 0.5 * T * T + T * (a - T);
        if (w < 1e-6) return 0.5 * T * T + (a - T);
        const double u = (a - T) / w;
        switch (law)
        {
            case 0:  return u <= 2.0 ? base + w * w * (0.5 * u * u - u * u * u / 12.0) : base + w * w * (4.0 / 3.0 + (u - 2.0));
            case 1:  return base + w * w * (u + std::log1p (std::exp (-2.0 * u)) - 0.6931471805599453);
            case 2:  return base + w * w * (u + std::exp (-u) - 1.0);
            default: return base + w * w * (std::sqrt (1.0 + u * u) - 1.0);
        }
    }
    struct Law { double Tp, Tn; int lp, ln; };
    static Law law (int mode, double s)
    {
        switch (mode)
        {
            case 0:  return { 1.0 - 0.35 * s, 1.0 - 0.35 * s, 0, 0 };
            case 1:  return { 0.97 - 0.92 * s, 0.97 - 0.92 * s, 1, 1 };
            case 2:  return { 0.95 - 0.85 * s, 0.70 - 0.65 * s, 1, 2 };
            case 3:  return { 0.75 - 0.70 * s, 0.75 - 0.70 * s, 3, 3 };
            default: return { 0.55 - 0.45 * s, 0.30 - 0.25 * s, 2, 1 };
        }
    }
    static inline double run (const Law& l, double x)  { return x >= 0 ? knee (x, l.Tp, l.lp) : -knee (-x, l.Tn, l.ln); }
    static inline double prim (const Law& l, double x) { return x >= 0 ? kneeInt (x, l.Tp, l.lp) : kneeInt (-x, l.Tn, l.ln); }
};

// Clip con antialiasing analitico (ADAA) sopra l'oversampling. Restituisce solo il residuo  f(x) - x,
// centrato nel tempo e ritardato in tutto di un campione base.
class AdaaClip
{
public:
    void prepare (int factor) { d = factor - 1; reset(); }
    void reset() { x0 = p0 = r0 = 0; std::fill (z, z + 16, 0.0); w = 0; }
    double process (double* h, int m, const ClipShapes::Law& l, double C) // ritorna il massimo eccesso in dB
    {
        const double iC = 1.0 / C, safe = std::min (l.Tp, l.Tn); double pk = 0, po = 0;
        p0 = ClipShapes::prim (l, x0);
        for (int i = 0; i < m; ++i)
        {
            const double x = h[i] * iC; double r;
            if (std::abs (x) <= safe && std::abs (x0) <= safe) { r = 0.0; p0 = 0.5 * x * x; }
            else
            {
                const double p = ClipShapes::prim (l, x), dx = x - x0, mid = 0.5 * (x + x0);
                r = (std::abs (dx) > 1e-5 ? (p - p0) / dx : ClipShapes::run (l, mid)) - mid; p0 = p;
                if (std::abs (x) > pk) { pk = std::abs (x); po = std::abs (ClipShapes::run (l, x)); }
            }
            x0 = x; const double c = 0.5 * (r + r0) * C; r0 = r;
            z[w] = c; h[i] = z[(w - d) & 15]; w = (w + 1) & 15;
        }
        return po > 0 ? lin2db (pk / po) : 0.0;
    }
private:
    int d = 15, w = 0; double x0 = 0, p0 = 0, r0 = 0, z[16] {};
};

class ClipModule : public Module
{
public:
    void prepare (double sampleRate, bool) override
    {
        fs = sampleRate; for (auto& o : os) o.prepare (4); for (auto& a : ad) a.prepare (16); dry.prepare (os[0].latency() + 1);
        for (auto* s : { &drive, &ceil, &soft, &mix, &post }) s->prepare (0.015, fs);
        cDc = onePole (1.0 / (2 * kPi * 4), fs); reset();
    }
    void reset() override { dry.reset(); for (auto& o : os) o.reset(); for (auto& a : ad) a.reset(); dc[0] = dc[1] = 0; }
    int latency() const override { return dry.delay(); }
    void setParams (const ChainParams& p) override
    {
        drive.set (db2lin (p.clDrive)); ceil.set (db2lin (p.clCeil)); soft.set (p.clSoft * 0.01); mode = (int) p.clMode; mix.set (p.clMix * 0.01); post.set (p.clAuto > 0.5 ? db2lin (-p.clDrive) : 1.0);
    }
    void process (double* L, double* R, int n) override
    {
        double dl[kMaxBlock], drr[kMaxBlock], hi[kMaxBlock * 16], rs[2][kMaxBlock];
        for (int i = 0; i < n; ++i) { const double g = drive.next(); L[i] *= g; R[i] *= g; ceil.next(); soft.next(); }
        dry.process (L, R, dl, drr, n);
        const double C = ceil.v; const auto law = ClipShapes::law (mode, soft.v); double worst = 0;
        for (int c = 0; c < 2; ++c)
        {
            os[c].up (c == 0 ? L : R, hi, n); worst = std::max (worst, ad[c].process (hi, n * 16, law, C));
            os[c].down (hi, rs[c], n);
        }
        const bool asym = mode == 2 || mode == 4;
        for (int i = 0; i < n; ++i)
        {
            const double x = mix.next(), g = post.next();
            for (int c = 0; c < 2; ++c) { const double r = rs[c][i]; dc[c] = (asym ? r : 0.0) + (dc[c] - (asym ? r : 0.0)) * cDc; rs[c][i] = r - dc[c]; }
            L[i] = (dl[i] + x * rs[0][i]) * g; R[i] = (drr[i] + x * rs[1][i]) * g;
        }
        gr = (float) worst;
    }
private:
    double fs = 48000, cDc = 0, dc[2] {}; int mode = 0; Oversampler os[2]; AdaaClip ad[2]; DelayStereo dry; Smooth drive, ceil, soft, mix, post;
};

// ======================================================================= LIMITER
// Generatore di guadagno con anticipo: garantisce g <= richiesto nell'istante del picco,
// salita liscia (3 medie mobili) e rilascio a due velocita' che segue il materiale.
class GainRider
{
public:
    void prepare (int look) { L = look; mn.prepare (L + 1); const int a = L / 3, b = L / 3, c = L - a - b; b1.prepare (a + 1, 1); b2.prepare (b + 1, 1); b3.prepare (c + 1, 1); reset(); }
    void reset() { mn.reset(); b1.reset (1); b2.reset (1); b3.reset (1); f = f0 = s = s2 = 0; }
    void setTimes (double fast, double slowAtt, double slowRel, double weight, double fs, double sust = 0.0) { af = onePole (fast, fs); as = onePole (slowAtt, fs); ar = onePole (slowRel, fs); as2 = onePole (0.040, fs); ar2 = onePole (sust > 0.0 ? sust : std::min (0.060, 0.8 * fast), fs); w = weight; }
    int look() const { return L; }
    // stretch: 0 = rilascio nominale, verso 1 = molto piu' lento
    // lift: dB lasciati passare al clip che segue, ma solo sui transienti (la parte sostenuta resta al limiter)
    double tick (double req, double stretch = 0.0, double lift = 0.0)
    {
        const double m = mn.tick (req); const double t0 = m < 1.0 ? -lin2db (m) : 0.0, t = std::max (0.0, t0 - lift);
        const double a = af + (1.0 - af) * 0.85 * stretch;
        f = t > f ? t : t + (f - t) * a; f0 = t0 > f0 ? t0 : t0 + (f0 - t0) * a;
        s = f0 + (s - f0) * (f0 > s ? as : ar);
        double g = std::max (f, w * s);
        if (lift > 0.0) { s2 = f0 + (s2 - f0) * (f0 > s2 ? as2 : ar2); g = std::max (g, 0.97 * s2); }
        if (g < 1e-7) { f = f0 = g = s2 = 0; if (s < 1e-7) s = 0; }
        return b3.tick (b2.tick (b1.tick (g > 0 ? db2lin (-g) : 1.0)));
    }
private:
    int L = 1; SlidingMin mn; BoxFilter b1, b2, b3; double f = 0, f0 = 0, s = 0, s2 = 0, as2 = 0, ar2 = 0, af = 0, as = 0, ar = 0, w = 0;
};

class PeakReader // picco (true peak 4x/8x) allineato a un campione base
{
public:
    void prepare (int stages, bool wide = false) { os.prepare (stages, wide); f = os.factor(); lat = (int) std::ceil (os.upLatencyHi() / f - 0.5); prev = 0; }
    void reset() { os.reset(); prev = 0; }
    int latency() const { return lat; }
    void process (const double* in, double* pk, int n)
    {
        double hi[kMaxBlock * 8]; os.up (in, hi, n);
        for (int i = 0; i < n; ++i) { double p = 0; for (int j = 0; j < f; ++j) p = std::max (p, std::abs (hi[i * f + j])); pk[i] = std::max (p, prev); prev = p; }
    }
private:
    Oversampler os; int f = 8, lat = 0; double prev = 0;
};

class LimModule : public Module
{
public:
    static constexpr int NB = 24, CB = 32;
    void prepare (double sampleRate, bool compact) override
    {
        fs = sampleRate; const int R = rateMul (fs), K = (compact ? 1024 : 2048) * R, hop = 256 * R;
        Ls = (int) (0.0035 * fs); la = Ls + 2 * CB; bank.phase = 128 * R; bank.prepare (hop, K, NB, la); des.prepare (K, 6.0);
        dry.prepare (bank.latency());
        for (auto& p : pr1) p.prepare (2);
        for (auto& r : rd1) r.prepare (Ls);
        det1.prepare (bank.latency() - la - pr1[0].latency()); // il rivelatore vede il futuro: Ls + 2 blocchi di controllo
        for (auto& o : os) o.prepare (3); for (auto& a : ad) a.prepare (8); clipDry.prepare (os[0].latency() + 1);
        for (auto& p : pr3) p.prepare (3, true); for (auto& p : pn3) p.prepare (3); nd3.prepare (pr3[0].latency() - pn3[0].latency());
        L3 = (int) (0.0015 * fs) + 8; for (auto& r : rd3) r.prepare (L3);
        d3.prepare (L3 + pr3[0].latency()); sd3.prepare (pr3[0].latency());
        for (auto* s : { &gain, &spec, &trans }) s->prepare (0.02, fs);
        lpA = onePole (1.0 / (2 * kPi * 160), fs); pwA = onePole (0.05, fs);
        designAll(); reset();
    }
    void reset() override
    {
        bank.reset(); dry.reset(); det1.reset(); clipDry.reset(); d3.reset(); sd3.reset(); nd3.reset(); for (auto& o : os) o.reset(); for (auto& a : ad) a.reset();
        for (int c = 0; c < 2; ++c) { pr1[c].reset(); pr3[c].reset(); pn3[c].reset(); rd1[c].reset(); rd3[c].reset(); }
        std::memset (gq, 0, sizeof (gq)); std::memset (fD, 0, sizeof (fD)); std::memset (sD, 0, sizeof (sD)); std::memset (d0, 0, sizeof (d0)); std::memset (d1, 0, sizeof (d1));
        std::fill (env, env + NB, 0.0); mx[0][0] = mx[0][1] = mx[1][0] = mx[1][1] = 0; lp[0] = lp[1] = pl = pt = 0; q = 0;
        for (int b = 0; b < NB; ++b) w[b] = 1;
    }
    int latency() const override { return dry.delay() + clipDry.delay() + d3.delay(); }
    void setParams (const ChainParams& p) override
    {
        gain.set (db2lin (p.lmGain)); ceil = db2lin (p.lmCeil - (p.lmTp > 0.5 ? 0.10 : 0.0)); algo = (int) p.lmAlgo; tp = p.lmTp > 0.5; link = p.lmLink * 0.01;
        const double k = std::pow (4.0, 1.0 - 2.0 * p.lmChar * 0.01), t = p.lmTrans * 0.01; trans.set (t);
        spec.set (algo >= 3 ? 1.0 : 0.0);
        lift = 2.5 * t; if (algo == 5) lift += 1.0;
        double f1 = 0.06, a = 0.05, r = 0.3, wt = 0.0; adapt = algo == 2;
        if (algo == 0) { f1 = 0.055 * k; }
        if (algo == 1) { f1 = 0.045 * k; a = 0.06; r = 0.40 * k; wt = 0.80; }
        if (algo == 2) { f1 = 0.030 * k; a = 0.08; r = 0.60 * k; wt = 0.90; }
        if (algo >= 3) f1 = 0.004;
        for (auto& x : rd1) x.setTimes (f1, a, r, wt, fs, algo >= 3 ? 0.050 : 0.0);
        for (auto& x : rd3) x.setTimes (0.030 * std::sqrt (k), 0.03, 0.18 * k, 0.75, fs);
        shape = algo == 3 ? 0.28 : (algo == 4 ? 0.45 : 0.40); hiSpare = algo == 5 ? 1.5 : 1.0; slowW = algo == 3 ? 0.75 : 0.55;
        const double rl = algo == 3 ? 0.11 : (algo == 4 ? 0.075 : 0.055), rh = algo == 3 ? 0.045 : (algo == 4 ? 0.018 : 0.010), cr = fs / CB;
        for (int b = 0; b < NB; ++b) { const double x = (double) b / (NB - 1); cR[b] = onePole ((rl * std::pow (rh / rl, x)) * k, cr); }
        cSa = onePole (0.08, cr); cSr = onePole (0.25 * k, cr); cEnv = onePole (0.030, cr); cW = onePole (0.004, cr);
    }
    void process (double* L, double* R, int n) override
    {
        for (int i = 0; i < n; ++i) { const double g = gain.next(); L[i] *= g; R[i] *= g; }
        const double inPk = blockPeak (L, R, n); (void) inPk;
        double dl[kMaxBlock], drr[kMaxBlock], el[kMaxBlock], er[kMaxBlock], p0[kMaxBlock], p1[kMaxBlock];
        // ---- stadio 1: rivelatore in anticipo
        det1.process (L, R, el, er, n);
        if (tp) { pr1[0].process (el, p0, n); pr1[1].process (er, p1, n); }
        else { double a[kMaxBlock], b[kMaxBlock]; pr1[0].process (el, a, n); pr1[1].process (er, b, n); for (int i = 0; i < n; ++i) { p0[i] = a[i]; p1[i] = b[i]; } }
        dry.process (L, R, dl, drr, n);
        const double C1 = ceil; double wide = 0; int i = 0;
        while (i < n)
        {
            const int off = bank.position() % CB, m = std::min (n - i, std::min (bank.room(), CB - off));
            bank.push (L + i, R + i, m);
            const double sp = spec.v; for (int j = 0; j < m; ++j) spec.next();
            if (off == 0) controlBands();
            double G[2][CB];
            for (int j = 0; j < m; ++j)
            {
                const double a = std::min (1.0, C1 / std::max (1e-9, p0[i + j])), b = std::min (1.0, C1 / std::max (1e-9, p1[i + j])), mm = std::min (a, b);
                double st = 0;
                if (adapt)
                {
                    const double x = el[i + j] + er[i + j]; lp[0] = x + (lp[0] - x) * lpA; pl = lp[0] * lp[0] + (pl - lp[0] * lp[0]) * pwA; pt = x * x + (pt - x * x) * pwA;
                    st = clampd (1.15 * pl / (pt + 1e-12), 0.0, 1.0);
                }
                const double ga = rd1[0].tick (a + link * (mm - a), st, lift), gb = rd1[1].tick (b + link * (mm - b), st, lift);
                const int wq = (q + 2 * CB) & (QN - 1);
                gq[0][wq] = 1.0 - ga; gq[1][wq] = 1.0 - gb; mx[1][0] = std::max (mx[1][0], gq[0][wq]); mx[1][1] = std::max (mx[1][1], gq[1][wq]);
                G[0][j] = gq[0][q]; G[1][j] = gq[1][q]; q = (q + 1) & (QN - 1);
                wide = std::max (wide, std::max (G[0][j], G[1][j]));
            }
            double* o[2] = { dl + i, drr + i };
            if (sp > 0.0 || spec.v > 0.0)
            {
                const double sg = spec.v;
                for (int b = 0; b < NB; ++b) for (int c = 0; c < 2; ++c)
                {
                    if (d0[c][b] == 0.0 && d1[c][b] == 0.0) continue;
                    const double* x = c == 0 ? bank.outL (b) : bank.outR (b); const double a = d0[c][b] * sg, s = (d1[c][b] - d0[c][b]) * sg / CB; double* y = o[c];
                    for (int j = 0; j < m; ++j) y[j] -= (a + s * (off + j + 1)) * x[j];
                }
                if (sg < 1.0) for (int c = 0; c < 2; ++c) for (int j = 0; j < m; ++j) o[c][j] *= 1.0 - (1.0 - sg) * G[c][j];
            }
            else for (int c = 0; c < 2; ++c) for (int j = 0; j < m; ++j) o[c][j] *= 1.0 - G[c][j];
            bank.advance (m); i += m;
        }
        // ---- stadio 2: clip dei transienti, 8x, solo il residuo
        double hi[kMaxBlock * 8], rs[2][kMaxBlock], cl[kMaxBlock], cr2[kMaxBlock];
        for (int j = 0; j < n; ++j) trans.next();
        const double t = trans.v, T = 1.0 - 0.22 * std::min (1.0, t + (algo == 5 ? 0.3 : 0.0)); const bool doClip = t > 0.0 || algo == 5; const double C2 = ceil * 0.995;
        clipDry.process (dl, drr, cl, cr2, n);
        for (int c = 0; c < 2; ++c)
        {
            os[c].up (c == 0 ? dl : drr, hi, n);
            if (doClip) ad[c].process (hi, n * 8, ClipShapes::Law { T, T, 0, 0 }, C2);
            else std::fill (hi, hi + n * 8, 0.0);
            os[c].down (hi, rs[c], n);
        }
        for (int j = 0; j < n; ++j) { cl[j] += rs[0][j]; cr2[j] += rs[1][j]; }
        // ---- stadio 3: muro true peak 8x
        double s0[kMaxBlock], s1[kMaxBlock];
        if (tp)
        {   // due letture (banda piena e banda ~21.8k): i misuratori in giro usano filtri diversi, qui vince la peggiore
            double a[kMaxBlock], b[kMaxBlock]; pr3[0].process (cl, p0, n); pr3[1].process (cr2, p1, n); nd3.process (cl, cr2, a, b, n); double e0[kMaxBlock], e1[kMaxBlock]; pn3[0].process (a, e0, n); pn3[1].process (b, e1, n);
            for (int j = 0; j < n; ++j) { p0[j] = std::max (p0[j], e0[j]); p1[j] = std::max (p1[j], e1[j]); }
            sd3.process (cl, cr2, s0, s1, n);
        }
        else { double a[kMaxBlock]; pr3[0].process (cl, a, n); pr3[1].process (cr2, a, n); sd3.process (cl, cr2, s0, s1, n); for (int j = 0; j < n; ++j) { p0[j] = std::abs (s0[j]); p1[j] = std::abs (s1[j]); } }
        d3.process (cl, cr2, L, R, n); double g3 = 1;
        for (int j = 0; j < n; ++j)
        {
            const double a = std::min (1.0, ceil / std::max (1e-9, p0[j])), b = std::min (1.0, ceil / std::max (1e-9, p1[j])), mm = std::min (a, b);
            const double ga = rd3[0].tick (a + link * (mm - a)), gb = rd3[1].tick (b + link * (mm - b));
            L[j] *= ga; R[j] *= gb; g3 = std::min (g3, std::min (ga, gb));
        }
        gr = (float) (-lin2db (1.0 - std::min (0.99, wide)) - lin2db (g3)); gr3 = (float) -lin2db (g3);
    }
    std::atomic<float> gr3 { 0.f };
    static double edge (int i) // 23 tagli a passo mel, da 90 Hz a 16.5 kHz
    {
        auto mel = [] (double f) { return 2595.0 * std::log10 (1.0 + f / 700.0); };
        const double a = mel (90), b = mel (16500), m = a + (b - a) * i / (NB - 2); return 700.0 * (std::pow (10.0, m / 2595.0) - 1.0);
    }
private:
    static double blockPeak (const double* a, const double* b, int n) { double p = 0; for (int i = 0; i < n; ++i) p = std::max (p, std::max (std::abs (a[i]), std::abs (b[i]))); return p; }
    void designAll()
    {
        auto* k = bank.beginWrite(); if (k == nullptr) return; double e[NB]; for (int i = 0; i < NB - 1; ++i) e[i] = edge (i);
        MbModule::designBands (bank, *k, des, fs, e, NB - 1, 7.0); bank.commit (k); bank.adoptNow();
    }
    // Distribuzione della riduzione: chi contribuisce di piu' al picco cede di piu', gli altri di meno.
    // Con quote c_i (somma 1) e pesi v_i si cerca k tale che  sum c_i 10^(-k G v_i / 20) = 10^(-G / 20):
    // la somma scende quanto serve, ma il materiale fuori dal picco resta piu' aperto.
    void controlBands()
    {
        double sum = 1e-12, top = 1e-12;
        for (int b = 0; b < NB; ++b)
        {
            const double* l = bank.aheadL (b) - CB; const double* r = bank.aheadR (b) - CB; double p = 0;
            for (int j = 0; j < CB; ++j) p = std::max (p, std::max (std::abs (l[j]), std::abs (r[j])));
            env[b] = std::max (p, env[b] * cEnv); sum += env[b]; top = std::max (top, env[b]);
        }
        for (int b = 0; b < NB; ++b) { const double t = 1.0 - shape * (1.0 - env[b] / top) * (b > 13 ? hiSpare : 1.0); w[b] = t + (w[b] - t) * cW; }
        double G[2];
        for (int c = 0; c < 2; ++c) { G[c] = -lin2db (1.0 - std::min (0.97, std::max (mx[0][c], mx[1][c]))); mx[0][c] = mx[1][c]; mx[1][c] = 0; }
        const double gm = std::max (G[0], G[1]) * 0.11512925464970229; double k = 1.0;
        if (gm > 1e-4)
        {
            const double goal = std::exp (-gm);
            for (int it = 0; it < 3; ++it)
            {
                double F = -goal, dF = 1e-12;
                for (int b = 0; b < NB; ++b) { const double e = env[b] / sum * std::exp (-k * gm * w[b]); F += e; dF += gm * w[b] * e; }
                k += F / dF;
            }
            k = clampd (k, 1.0, 1.3);
        }
        for (int c = 0; c < 2; ++c) for (int b = 0; b < NB; ++b)
        {
            const double t = G[c] * k * w[b]; double& f = fD[c][b]; double& s = sD[c][b];
            f = t > f ? t : t + (f - t) * cR[b]; s = f + (s - f) * (f > s ? cSa : cSr);
            double d = std::max (f, slowW * s); if (d < 1e-5) { d = 0; f = 0; if (s < 1e-5) s = 0; }
            d0[c][b] = d1[c][b]; d1[c][b] = d > 0 ? 1.0 - db2lin (-d) : 0.0;
        }
        for (int b = 0; b < NB; ++b) bandGr[b] = spec.v > 0.5 ? (float) -lin2db (1.0 - std::max (d1[0][b], d1[1][b])) : 0.f;
    }
    static constexpr int QN = 256;
    double fs = 48000, ceil = 1, link = 1, lift = 0, shape = 0.5, slowW = 0.6, hiSpare = 1, cR[NB] {}, cSa = 0, cSr = 0, cEnv = 0, cW = 0, lpA = 0, pwA = 0, lp[2] {}, pl = 0, pt = 0;
    int Ls = 0, la = 0, L3 = 0, algo = 0, q = 0; bool tp = true, adapt = false;
    FirBank bank; FirDesigner des; DelayStereo dry, det1, clipDry, d3, sd3, nd3; PeakReader pr1[2], pr3[2], pn3[2]; GainRider rd1[2], rd3[2]; Oversampler os[2]; AdaaClip ad[2]; Smooth gain, spec, trans;
    double gq[2][QN] {}, mx[2][2] {}, fD[2][NB] {}, sD[2][NB] {}, d0[2][NB] {}, d1[2][NB] {}, env[NB] {}, w[NB] {};
};
} // namespace mc
