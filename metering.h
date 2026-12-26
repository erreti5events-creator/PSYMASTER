// MASTERCHAIN - misura (ITU-R BS.1770 / EBU R128), dither, anelli per l'interfaccia
#pragma once
#include "mods_b.h"

namespace mc
{
struct KWeight
{
    Biquad a, b;
    void prepare (double fs)
    {
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196, K = std::tan (kPi * f0 / fs), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416), a0 = 1 + K / Q + K * K;
            a.b0 = (Vh + Vb * K / Q + K * K) / a0; a.b1 = 2 * (K * K - Vh) / a0; a.b2 = (Vh - Vb * K / Q + K * K) / a0; a.a1 = 2 * (K * K - 1) / a0; a.a2 = (1 - K / Q + K * K) / a0;
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773, K = std::tan (kPi * f0 / fs), a0 = 1 + K / Q + K * K;
            b.b0 = 1; b.b1 = -2; b.b2 = 1; b.a1 = 2 * (K * K - 1) / a0; b.a2 = (1 - K / Q + K * K) / a0;
        }
        reset();
    }
    void reset() { a.reset(); b.reset(); }
    double tick (double x) { return b.tick (a.tick (x)); }
};
inline double lufs (double meanSq) { return -0.691 + 0.5 * lin2db (meanSq); }

class LoudnessMeter
{
public:
    void prepare (double sampleRate) { (void) binE (0); fs = sampleRate; hop = (int) (fs * 0.1 + 0.5); kl.prepare (fs); kr.prepare (fs); resetAll(); }
    void resetAll() { kl.reset(); kr.reset(); acc = 0; cnt = 0; std::fill (ring, ring + 30, 0.0); n100 = 0; clearInt(); }
    void requestReset() { wantReset = true; }
    void process (const double* L, const double* R, int n)
    {
        if (wantReset.exchange (false)) clearInt();
        for (int i = 0; i < n; ++i)
        {
            const double a = kl.tick (L[i]), b = kr.tick (R[i]); acc += a * a + b * b;
            if (++cnt == hop) { step (acc / hop); acc = 0; cnt = 0; }
        }
    }
    std::atomic<float> M { -120.f }, S { -120.f }, Integ { -120.f }, LRA { 0.f }, maxS { -120.f };
private:
    void clearInt() { std::fill (hb, hb + NBIN, 0); std::fill (hs, hs + NBIN, 0); Integ = -120.f; LRA = 0.f; maxS = -120.f; valid = 0; }
    static int bin (double l) { return (int) clampd ((l + 70.0) * 100.0, 0, NBIN - 1); } // passo 0.01 LU
    static double binE (int b) { static const std::vector<double> t = [] { std::vector<double> v ((size_t) NBIN); for (int i = 0; i < NBIN; ++i) v[(size_t) i] = std::pow (10.0, ((i + 0.5) * 0.01 - 70.0 + 0.691) / 10.0); return v; }(); return t[(size_t) b]; }
    void step (double e)
    {
        ring[n100 % 30] = e; ++n100; ++valid; double m = 0, s = 0;
        for (int i = 0; i < 4; ++i) m += ring[(n100 - 1 - i + 300) % 30]; for (int i = 0; i < 30; ++i) s += ring[i];
        const double ml = lufs (m / 4), sl = lufs (s / 30); M = (float) ml; S = (float) sl;
        if (n100 >= 3000000) n100 = n100 % 30 + 300;
        if (valid >= 4 && ml > -70) ++hb[bin (ml)];
        if (valid >= 30) { if (sl > -70) ++hs[bin (sl)]; if (sl > maxS) maxS = (float) sl; }
        // integrata con doppia soglia
        double E = 0; int64_t c = 0; for (int b = 0; b < NBIN; ++b) if (hb[b]) { E += hb[b] * binE (b); c += hb[b]; }
        if (c > 0)
        {
            const int g = bin (lufs (E / (double) c) - 10.0); E = 0; c = 0; for (int b = g; b < NBIN; ++b) if (hb[b]) { E += hb[b] * binE (b); c += hb[b]; }
            if (c > 0) Integ = (float) lufs (E / (double) c);
        }
        E = 0; c = 0; for (int b = 0; b < NBIN; ++b) if (hs[b]) { E += hs[b] * binE (b); c += hs[b]; }
        if (c > 0)
        {
            const int g = bin (lufs (E / (double) c) - 20.0); c = 0; for (int b = g; b < NBIN; ++b) c += hs[b];
            int64_t a = 0; int lo = g, hi = NBIN - 1; bool gl = false; for (int b = g; b < NBIN; ++b) { a += hs[b]; if (! gl && a >= 0.10 * (double) c) { lo = b; gl = true; } if (a >= 0.95 * (double) c) { hi = b; break; } }
            LRA = (float) ((hi - lo) * 0.01);
        }
    }
    static constexpr int NBIN = 9000;
    double fs = 48000, acc = 0, ring[30] {}; int hop = 4800, cnt = 0, n100 = 0, valid = 0; KWeight kl, kr; int64_t hb[NBIN] {}, hs[NBIN] {}; std::atomic<bool> wantReset { false };
};

class Dither
{
public:
    void prepare (double fs) { hiRate = fs > 50000; std::memset (e, 0, sizeof (e)); }
    void process (double* L, double* R, int n, int mode)
    {
        if (mode == 0) return;
        const double q = mode == 1 ? 8388608.0 : 32768.0, iq = 1.0 / q; double* ch[2] = { L, R };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i)
        {
            double x = ch[c][i] * q; double* z = e[c];
            if (mode == 3) x -= hiRate ? (1.6 * z[0] - 0.8 * z[1]) : (2.033 * z[0] - 2.165 * z[1] + 1.959 * z[2] - 1.590 * z[3] + 0.6149 * z[4]);
            const double y = std::floor (x + rnd() - rnd() + 0.5);
            if (mode == 3) { z[4] = z[3]; z[3] = z[2]; z[2] = z[1]; z[1] = z[0]; z[0] = y - x; }
            ch[c][i] = clampd (y * iq, -1.0, 1.0 - iq);
        }
    }
private:
    double rnd() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (double) (s >> 11) * (1.0 / 9007199254740992.0); }
    uint64_t s = 0x9E3779B97F4A7C15ull; double e[2][5] {}; bool hiRate = false;
};

struct AudioTap // ultimi campioni, letti dall'interfaccia
{
    static constexpr int N = 32768;
    std::vector<float> l, r; std::atomic<int> w { 0 };
    AudioTap() : l ((size_t) N, 0.f), r ((size_t) N, 0.f) {}
    void push (const double* a, const double* b, int n) { int p = w.load (std::memory_order_relaxed); for (int i = 0; i < n; ++i) { l[(size_t) p] = (float) a[i]; r[(size_t) p] = (float) b[i]; p = (p + 1) & (N - 1); } w.store (p, std::memory_order_release); }
    void read (float* a, float* b, int n) const { int p = (w.load (std::memory_order_acquire) - n + N) & (N - 1); for (int i = 0; i < n; ++i) { a[i] = l[(size_t) p]; b[i] = r[(size_t) p]; p = (p + 1) & (N - 1); } }
};

struct HistRing // picchi in/out e riduzione, una cella ogni 10 ms
{
    static constexpr int N = 1024; float in[N] {}, out[N] {}, gr[N] {}; std::atomic<int> w { 0 };
    int cell = 480, c = 0; float a = 0, b = 0, g = 0;
    void push (const double* il, const double* ir, const double* ol, const double* orr, int n, float grDb)
    {
        for (int i = 0; i < n; ++i) { a = std::max (a, (float) std::max (std::abs (il[i]), std::abs (ir[i]))); b = std::max (b, (float) std::max (std::abs (ol[i]), std::abs (orr[i]))); }
        g = std::max (g, grDb); c += n;
        if (c >= cell) { const int p = w.load (std::memory_order_relaxed); in[p] = a; out[p] = b; gr[p] = g; a = b = g = 0; c -= cell; w.store ((p + 1) & (N - 1), std::memory_order_release); }
    }
};
} // namespace mc
