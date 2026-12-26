// MASTERCHAIN - blocchi DSP di base (tutto a 64 bit, nessuna dipendenza da JUCE)
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#if defined(__clang__) || defined(__GNUC__)
 #define MC_RESTRICT __restrict__
#else
 #define MC_RESTRICT __restrict
#endif

namespace mc
{
constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxBlock = 64; // sotto-blocco interno

inline double db2lin (double d) { return std::exp (d * 0.11512925464970229); }
inline double lin2db (double x) { return 8.685889638065037 * std::log (x < 1.0e-12 ? 1.0e-12 : x); }
inline double clampd (double x, double a, double b) { return x < a ? a : (x > b ? b : x); }
inline double onePole (double seconds, double rate) { return seconds <= 0.0 ? 0.0 : std::exp (-1.0 / (seconds * rate)); }

inline double besselI0 (double x)
{
    double s = 1.0, t = 1.0;
    for (int k = 1; k < 60; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; if (t < 1e-18 * s) break; }
    return s;
}

// ---------------------------------------------------------------- FFT complessa (Stockham radix-4, formato split)
class Fft
{
public:
    void prepare (int size)
    {
        if (size == n) return;
        n = size;
        wr.assign ((size_t) n, 0.0); wi.assign ((size_t) n, 0.0);
        tw.clear(); stageOffset.clear();
        for (int m = n; m >= 4; m /= 4)
        {
            stageOffset.push_back ((int) tw.size());
            const int q = m / 4;
            const size_t base = tw.size();
            tw.resize (base + (size_t) q * 6);
            for (int p = 0; p < q; ++p)
                for (int k = 1; k <= 3; ++k)
                {
                    const double a = -2.0 * kPi * (double) p * k / m;
                    tw[base + (size_t) ((k - 1) * 2) * (size_t) q + (size_t) p]     = std::cos (a);
                    tw[base + (size_t) ((k - 1) * 2 + 1) * (size_t) q + (size_t) p] = std::sin (a);
                }
        }
    }
    int size() const { return n; }

    void forward (double* re, double* im) { run (re, im); }
    void inverse (double* re, double* im)
    {
        run (im, re);
        const double s = 1.0 / n;
        for (int i = 0; i < n; ++i) { re[i] *= s; im[i] *= s; }
    }

private:
    void run (double* re, double* im)
    {
        double* xr = re; double* xi = im; double* yr = wr.data(); double* yi = wi.data();
        int m = n, s = 1; size_t st = 0;
        while (m >= 4)
        {
            const int q = m / 4;
            const double* t = tw.data() + stageOffset[st++];
            if (s == 1) first (q, t, xr, xi, yr, yi); else pass (q, s, t, xr, xi, yr, yi);
            std::swap (xr, yr); std::swap (xi, yi);
            m = q; s *= 4;
        }
        if (m == 2)
        {
            const double* MC_RESTRICT ar = xr; const double* MC_RESTRICT ai = xi;
            double* MC_RESTRICT br = yr; double* MC_RESTRICT bi = yi;
            for (int k = 0; k < s; ++k)
            {
                br[k] = ar[k] + ar[k + s]; bi[k] = ai[k] + ai[k + s];
                br[k + s] = ar[k] - ar[k + s]; bi[k + s] = ai[k] - ai[k + s];
            }
            std::swap (xr, yr); std::swap (xi, yi);
        }
        if (xr != re) { std::memcpy (re, xr, sizeof (double) * (size_t) n); std::memcpy (im, xi, sizeof (double) * (size_t) n); }
    }

    static void first (int q, const double* MC_RESTRICT t, const double* MC_RESTRICT xr, const double* MC_RESTRICT xi,
                       double* MC_RESTRICT yr, double* MC_RESTRICT yi)
    {
        for (int p = 0; p < q; ++p)
        {
            const double ar = xr[p], ai = xi[p], br = xr[p + q], bi = xi[p + q];
            const double cr = xr[p + 2 * q], ci = xi[p + 2 * q], dr = xr[p + 3 * q], di = xi[p + 3 * q];
            const double sr = ar + cr, si = ai + ci, er = ar - cr, ei = ai - ci;
            const double tr = br + dr, ti = bi + di, jr = -(bi - di), ji = br - dr;
            const double r1 = er - jr, i1 = ei - ji, r2 = sr - tr, i2 = si - ti, r3 = er + jr, i3 = ei + ji;
            yr[4 * p] = sr + tr;  yi[4 * p] = si + ti;
            yr[4 * p + 1] = r1 * t[p] - i1 * t[p + q];             yi[4 * p + 1] = r1 * t[p + q] + i1 * t[p];
            yr[4 * p + 2] = r2 * t[p + 2 * q] - i2 * t[p + 3 * q]; yi[4 * p + 2] = r2 * t[p + 3 * q] + i2 * t[p + 2 * q];
            yr[4 * p + 3] = r3 * t[p + 4 * q] - i3 * t[p + 5 * q]; yi[4 * p + 3] = r3 * t[p + 5 * q] + i3 * t[p + 4 * q];
        }
    }

    static void pass (int q, int s, const double* t, const double* xr0, const double* xi0, double* yr0, double* yi0)
    {
        for (int p = 0; p < q; ++p)
        {
            const double w1r = t[p], w1i = t[p + q], w2r = t[p + 2 * q], w2i = t[p + 3 * q], w3r = t[p + 4 * q], w3i = t[p + 5 * q];
            const double* MC_RESTRICT xr = xr0 + p * s; const double* MC_RESTRICT xi = xi0 + p * s;
            double* MC_RESTRICT yr = yr0 + 4 * p * s;   double* MC_RESTRICT yi = yi0 + 4 * p * s;
            const int h = q * s;
            for (int k = 0; k < s; ++k)
            {
                const double ar = xr[k], ai = xi[k], br = xr[k + h], bi = xi[k + h];
                const double cr = xr[k + 2 * h], ci = xi[k + 2 * h], dr = xr[k + 3 * h], di = xi[k + 3 * h];
                const double sr = ar + cr, si = ai + ci, er = ar - cr, ei = ai - ci;
                const double tr = br + dr, ti = bi + di, jr = -(bi - di), ji = br - dr;
                const double r1 = er - jr, i1 = ei - ji, r2 = sr - tr, i2 = si - ti, r3 = er + jr, i3 = ei + ji;
                yr[k] = sr + tr;                       yi[k] = si + ti;
                yr[k + s] = r1 * w1r - i1 * w1i;       yi[k + s] = r1 * w1i + i1 * w1r;
                yr[k + 2 * s] = r2 * w2r - i2 * w2i;   yi[k + 2 * s] = r2 * w2i + i2 * w2r;
                yr[k + 3 * s] = r3 * w3r - i3 * w3i;   yi[k + 3 * s] = r3 * w3i + i3 * w3r;
            }
        }
    }

    int n = 0;
    std::vector<double> tw, wr, wi;
    std::vector<int> stageOffset;
};

// ---------------------------------------------------------------- ritardo stereo
class DelayStereo
{
public:
    void prepare (int delaySamples)
    {
        d = delaySamples;
        int sz = 1; while (sz < d + 2 * kMaxBlock + 2) sz *= 2;
        mask = sz - 1; l.assign ((size_t) sz, 0.0); r.assign ((size_t) sz, 0.0); w = 0;
    }
    void reset() { std::fill (l.begin(), l.end(), 0.0); std::fill (r.begin(), r.end(), 0.0); w = 0; }
    void process (const double* il, const double* ir, double* ol, double* orr, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const int p = (w + i) & mask;
            const double a = il[i], b = ir[i];
            l[(size_t) p] = a; r[(size_t) p] = b;
            const int q = (w + i - d) & mask;
            ol[i] = l[(size_t) q]; orr[i] = r[(size_t) q];
        }
        w = (w + n) & mask;
    }
    int delay() const { return d; }
private:
    int d = 0, mask = 0, w = 0;
    std::vector<double> l, r;
};

// ---------------------------------------------------------------- smoothing
struct Smooth
{
    double v = 0, t = 0, c = 0; bool fresh = true;
    void prepare (double seconds, double rate) { c = onePole (seconds, rate); fresh = true; }
    void snap (double x) { v = t = x; fresh = false; }
    void set (double x) { if (fresh) snap (x); else t = x; }  // il primo valore dopo prepare() entra subito
    double next() { v = t + (v - t) * c; if (std::abs (v - t) < 1e-9) v = t; return v; }
    bool settled() const { return v == t; }
};

// ---------------------------------------------------------------- oversampling half-band a fase lineare
struct HalfBand
{
    int k = 0;                 // meta' delle prese pari
    std::vector<double> h;     // h[2j]*2, j = 0..k-1 (simmetriche)
    void design (int kk, double beta)
    {
        k = kk; h.resize ((size_t) k);
        const int c = 2 * k - 1, N = 4 * k - 1;
        const double i0b = besselI0 (beta);
        double sum = 0;
        for (int j = 0; j < k; ++j)
        {
            const double x = (double) (2 * j - c);
            const double r = 2.0 * (2 * j) / (N - 1) - 1.0;
            const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
            h[(size_t) j] = std::sin (kPi * x * 0.5) / (kPi * x) * w;
            sum += 2.0 * h[(size_t) j];
        }
        for (auto& v : h) v *= 1.0 / sum; // guadagno unitario in DC per ogni ramo
    }
};

template <int MaxIn>
struct HalfUp // MaxIn = campioni max in ingresso
{
    const HalfBand* hb = nullptr;
    std::vector<double> buf;
    int hist = 0;
    void prepare (const HalfBand* f) { hb = f; hist = 2 * f->k; buf.assign ((size_t) (hist + MaxIn), 0.0); }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0); }
    void process (const double* in, double* out, int n)
    {
        std::memcpy (buf.data() + hist, in, sizeof (double) * (size_t) n);
        double acc[MaxIn];
        const double* x = buf.data() + hist;
        for (int i = 0; i < n; ++i) acc[i] = 0.0;
        const int k = hb->k;
        for (int j = 0; j < k; ++j)
        {
            const double c = hb->h[(size_t) j];
            const double* a = x - j; const double* b = x - (2 * k - 1 - j);
            for (int i = 0; i < n; ++i) acc[i] += c * (a[i] + b[i]);
        }
        const double* m = x - (k - 1);
        for (int i = 0; i < n; ++i) { out[2 * i] = acc[i]; out[2 * i + 1] = m[i]; }
        std::memmove (buf.data(), buf.data() + n, sizeof (double) * (size_t) hist);
    }
};

template <int MaxOut>
struct HalfDown
{
    const HalfBand* hb = nullptr;
    std::vector<double> ev, od;
    int hist = 0, pad = 0; double z = 0;
    void prepare (const HalfBand* f, int padOne) { hb = f; hist = 2 * f->k + 1; pad = padOne; ev.assign ((size_t) (hist + MaxOut), 0.0); od = ev; z = 0; }
    void reset() { std::fill (ev.begin(), ev.end(), 0.0); std::fill (od.begin(), od.end(), 0.0); z = 0; }
    void process (const double* in, double* out, int n) // n = campioni in uscita
    {
        double* e = ev.data() + hist; double* o = od.data() + hist;
        for (int i = 0; i < n; ++i) { e[i] = in[2 * i]; o[i] = in[2 * i + 1]; }
        double acc[MaxOut];
        const int k = hb->k;
        // v[2n - c], c = 2k-1 dispari -> campione dispari indice n-k
        const double* m = o - k;
        for (int i = 0; i < n; ++i) acc[i] = m[i];
        for (int j = 0; j < k; ++j)
        {
            const double c = hb->h[(size_t) j];
            const double* a = e - j; const double* b = e - (2 * k - 1 - j);
            for (int i = 0; i < n; ++i) acc[i] += c * (a[i] + b[i]);
        }
        if (pad) { double p = z; for (int i = 0; i < n; ++i) { out[i] = 0.5 * p; p = acc[i]; } z = p; }
        else for (int i = 0; i < n; ++i) out[i] = 0.5 * acc[i];
        std::memmove (ev.data(), ev.data() + n, sizeof (double) * (size_t) hist);
        std::memmove (od.data(), od.data() + n, sizeof (double) * (size_t) hist);
    }
};

struct OsFilters
{
    HalfBand s1, s2, s3, s4, wide; // wide: banda passante fino a 0.485 fs, per leggere i true peak
    OsFilters() { wide.design (110, 10.0); s1.design (46, 12.8); s2.design (10, 12.8); s3.design (7, 12.8); s4.design (6, 12.8); }
    static const OsFilters& get() { static const OsFilters f; return f; }
};

// Un canale, fattore 2^stages (max 16x). Latenza di andata e ritorno intera.
class Oversampler
{
public:
    void prepare (int stages_, bool wideBand = false)
    {
        stages = stages_;
        const auto& f = OsFilters::get();
        const HalfBand* hb[4] = { wideBand ? &f.wide : &f.s1, &f.s2, &f.s3, &f.s4 };
        int inner = 0; // latenza interna al livello piu' alto, in campioni di quel livello
        int pads[4] = { 0, 0, 0, 0 };
        for (int s = stages - 1; s >= 0; --s)
        {
            int d = (2 * hb[s]->k - 1) + inner / 2; // al livello s (rate base * 2^s)
            if (s > 0 && (d & 1)) { pads[s] = 1; ++d; }
            inner = d;
        }
        lat = inner;
        u1.prepare (hb[0]); d1.prepare (hb[0], pads[0]);
        u2.prepare (hb[1]); d2.prepare (hb[1], pads[1]);
        u3.prepare (hb[2]); d3.prepare (hb[2], pads[2]);
        u4.prepare (hb[3]); d4.prepare (hb[3], pads[3]);
        // ritardo della sola salita, in campioni del rate massimo
        double up = 0, sc = 1; for (int s = 0; s < stages; ++s) { up = up * 2 + (2 * hb[s]->k - 1); sc *= 2; }
        upLatency = up; (void) sc;
    }
    void reset() { u1.reset(); u2.reset(); u3.reset(); u4.reset(); d1.reset(); d2.reset(); d3.reset(); d4.reset(); }
    int latency() const { return lat; }
    double upLatencyHi() const { return upLatency; } // campioni al rate massimo
    int factor() const { return 1 << stages; }

    void up (const double* in, double* out, int n)
    {
        if (stages == 1) { u1.process (in, out, n); return; }
        u1.process (in, a, n);
        if (stages == 2) { u2.process (a, out, n * 2); return; }
        u2.process (a, b, n * 2);
        if (stages == 3) { u3.process (b, out, n * 4); return; }
        u3.process (b, c, n * 4);
        u4.process (c, out, n * 8);
    }
    void down (const double* in, double* out, int n)
    {
        const double* x = in;
        if (stages >= 4) { d4.process (x, c, n * 8); x = c; }
        if (stages >= 3) { d3.process (x, b, n * 4); x = b; }
        if (stages >= 2) { d2.process (x, a, n * 2); x = a; }
        d1.process (x, out, n);
    }

private:
    int stages = 3, lat = 0; double upLatency = 0;
    HalfUp<kMaxBlock> u1; HalfUp<kMaxBlock * 2> u2; HalfUp<kMaxBlock * 4> u3; HalfUp<kMaxBlock * 8> u4;
    HalfDown<kMaxBlock> d1; HalfDown<kMaxBlock * 2> d2; HalfDown<kMaxBlock * 4> d3; HalfDown<kMaxBlock * 8> d4;
    double a[kMaxBlock * 2], b[kMaxBlock * 4], c[kMaxBlock * 8];
};

// ---------------------------------------------------------------- banco di filtri FIR a fase lineare, partizionato
// L e R viaggiano come parte reale e immaginaria di un solo segnale complesso z = L + jR.
// Uscita o:  Y = A_o Z + B_o conj(Z)   (B serve solo per matrici L/R o M/S diverse fra i canali)
class FirBank
{
public:
    struct Kernels
    {
        std::vector<double> ar, ai, br, bi;
        std::vector<char> active, hasB;
        std::atomic<int> state { 0 }; // 0 libero, 1 in scrittura, 2 pronto, 3 in uso
    };

    void prepare (int hopSize, int tapCount, int outputs, int lookahead, int outputsWithB = 0)
    {
        nB = outputsWithB; P = hopSize; K = tapCount; M = outputs; la = lookahead; F = 2 * P; NP = K / P;
        fft.prepare (F); dfft.prepare (F);
        inL.assign ((size_t) F, 0.0); inR = inL;
        fdlR.assign ((size_t) (NP * F), 0.0); fdlI = fdlR;
        tr.assign ((size_t) F, 0.0); ti = tr; yr = tr; yi = tr; nr = tr; ni = tr; dr = tr; di = tr;
        out.assign ((size_t) M, {});
        for (auto& o : out) { o.l.assign ((size_t) (la + P), 0.0); o.r = o.l; }
        for (auto& k : ks)
        {
            const size_t n = (size_t) (M * NP * F);
            k.ar.assign (n, 0.0); k.ai.assign (n, 0.0);
            const size_t nb = (size_t) (nB * NP * F); k.br.assign (nb, 0.0); k.bi.assign (nb, 0.0);
            k.active.assign ((size_t) M, 0); k.hasB.assign ((size_t) M, 0); k.state = 0;
        }
        cur = &ks[0]; cur->state = 3;
        fade.resize ((size_t) P);
        for (int i = 0; i < P; ++i) { const double x = (i + 0.5) / P; fade[(size_t) i] = x * x * (3 - 2 * x); }
        pos = phase; head = 0;
    }

    void reset()
    {
        std::fill (inL.begin(), inL.end(), 0.0); std::fill (inR.begin(), inR.end(), 0.0);
        std::fill (fdlR.begin(), fdlR.end(), 0.0); std::fill (fdlI.begin(), fdlI.end(), 0.0);
        for (auto& o : out) { std::fill (o.l.begin(), o.l.end(), 0.0); std::fill (o.r.begin(), o.r.end(), 0.0); }
        pos = phase; head = 0;
    }

    int phase = 0; // sfasa i blocchi FFT fra i moduli: stesso ritardo, carico distribuito fra le callback
    int latency() const { return P + K / 2 + la; }
    int taps() const { return K; }
    int hop() const { return P; }

    // ---- lato progetto (un solo thread alla volta)
    Kernels* beginWrite()
    {
        for (int tries = 0; tries < 2; ++tries)
            for (auto& k : ks)
            {
                int want = tries == 0 ? 0 : 2;
                if (k.state.compare_exchange_strong (want, 1)) return &k;
            }
        return nullptr;
    }
    void commit (Kernels* k)
    {
        for (auto& o : ks) if (&o != k) { int want = 2; o.state.compare_exchange_strong (want, 0); }
        k->state = 2; // l'ultimo pronto vince
    }
    void adoptNow() // solo ad audio fermo: niente dissolvenza iniziale
    {
        for (auto& k : ks) if (k.state == 2) { cur->state = 0; cur = &k; cur->state = 3; break; }
    }
    void clear (Kernels& k, int o) { k.active[(size_t) o] = 0; k.hasB[(size_t) o] = 0; }
    // prese complesse (re, im) di lunghezza K
    void setA (Kernels& k, int o, const double* re, const double* im) { load (k.ar, k.ai, o, re, im); k.active[(size_t) o] = 1; }
    void setB (Kernels& k, int o, const double* re, const double* im) { load (k.br, k.bi, o, re, im); k.hasB[(size_t) o] = 1; k.active[(size_t) o] = 1; }

    // ---- lato audio
    int room() const { return P - pos; }
    void push (const double* l, const double* r, int n)
    {
        std::memcpy (inL.data() + P + pos, l, sizeof (double) * (size_t) n);
        std::memcpy (inR.data() + P + pos, r, sizeof (double) * (size_t) n);
    }
    bool isActive (int o) const { return cur->active[(size_t) o] != 0; }
    const double* outL (int o) const { return out[(size_t) o].l.data() + pos; }       // ritardata del lookahead
    const double* outR (int o) const { return out[(size_t) o].r.data() + pos; }
    const double* aheadL (int o) const { return out[(size_t) o].l.data() + pos + la; } // in anticipo
    const double* aheadR (int o) const { return out[(size_t) o].r.data() + pos + la; }
    void advance (int n) { pos += n; if (pos == P) { compute(); pos = 0; } }
    int position() const { return pos; }
    // forma comoda: spinge n campioni e copia tutte le uscite in bl[o], br[o]
    void run (const double* l, const double* r, int n, double (*bl)[kMaxBlock], double (*brr)[kMaxBlock])
    {
        int i = 0;
        while (i < n)
        {
            const int m = std::min (n - i, room());
            push (l + i, r + i, m);
            for (int o = 0; o < M; ++o)
            {
                std::memcpy (bl[o] + i, outL (o), sizeof (double) * (size_t) m);
                std::memcpy (brr[o] + i, outR (o), sizeof (double) * (size_t) m);
            }
            advance (m); i += m;
        }
    }

private:
    struct Out { std::vector<double> l, r; };

    void load (std::vector<double>& dstR, std::vector<double>& dstI, int o, const double* re, const double* im)
    {
        for (int p = 0; p < NP; ++p)
        {
            double* a = dstR.data() + (size_t) ((o * NP + p) * F); double* b = dstI.data() + (size_t) ((o * NP + p) * F);
            for (int i = 0; i < P; ++i) { a[i] = re ? re[p * P + i] : 0.0; b[i] = im ? im[p * P + i] : 0.0; a[P + i] = b[P + i] = 0.0; }
            dfft.forward (a, b);
        }
    }

    void mac (const Kernels& k, int o, double* MC_RESTRICT sr, double* MC_RESTRICT si)
    {
        std::fill (sr, sr + F, 0.0); std::fill (si, si + F, 0.0);
        for (int p = 0; p < NP; ++p)
        {
            const int s = (head - p + NP) % NP;
            const double* MC_RESTRICT xr = fdlR.data() + (size_t) (s * F); const double* MC_RESTRICT xi = fdlI.data() + (size_t) (s * F);
            const double* MC_RESTRICT hr = k.ar.data() + (size_t) ((o * NP + p) * F); const double* MC_RESTRICT hi = k.ai.data() + (size_t) ((o * NP + p) * F);
            for (int i = 0; i < F; ++i) { sr[i] += xr[i] * hr[i] - xi[i] * hi[i]; si[i] += xr[i] * hi[i] + xi[i] * hr[i]; }
            if (k.hasB[(size_t) o])
            {
                const double* MC_RESTRICT br = k.br.data() + (size_t) ((o * NP + p) * F); const double* MC_RESTRICT bi = k.bi.data() + (size_t) ((o * NP + p) * F);
                for (int i = 0; i < F; ++i)
                {
                    const int m = (F - i) & (F - 1);
                    const double cr = xr[m], ci = -xi[m];
                    sr[i] += cr * br[i] - ci * bi[i]; si[i] += cr * bi[i] + ci * br[i];
                }
            }
        }
        fft.inverse (sr, si);
    }

    void compute()
    {
        head = (head + 1) % NP;
        double* fr = fdlR.data() + (size_t) (head * F); double* fi = fdlI.data() + (size_t) (head * F);
        std::memcpy (fr, inL.data(), sizeof (double) * (size_t) F); std::memcpy (fi, inR.data(), sizeof (double) * (size_t) F);
        fft.forward (fr, fi);
        std::memcpy (inL.data(), inL.data() + P, sizeof (double) * (size_t) P); std::memcpy (inR.data(), inR.data() + P, sizeof (double) * (size_t) P);

        Kernels* nx = nullptr;
        for (auto& k : ks) { int want = 2; if (k.state.compare_exchange_strong (want, 3)) { nx = &k; break; } }

        for (int o = 0; o < M; ++o)
        {
            auto& ob = out[(size_t) o];
            if (la > 0) { std::memmove (ob.l.data(), ob.l.data() + P, sizeof (double) * (size_t) la); std::memmove (ob.r.data(), ob.r.data() + P, sizeof (double) * (size_t) la); }
            double* dl = ob.l.data() + la; double* drr = ob.r.data() + la;
            const bool ca = cur->active[(size_t) o] != 0, na = nx != nullptr && nx->active[(size_t) o] != 0;
            if (ca) { mac (*cur, o, yr.data(), yi.data()); std::memcpy (dl, yr.data() + P, sizeof (double) * (size_t) P); std::memcpy (drr, yi.data() + P, sizeof (double) * (size_t) P); }
            else { std::fill (dl, dl + P, 0.0); std::fill (drr, drr + P, 0.0); }
            if (nx != nullptr && (ca || na))
            {
                if (na) mac (*nx, o, nr.data(), ni.data());
                for (int i = 0; i < P; ++i)
                {
                    const double g = fade[(size_t) i];
                    dl[i]  += g * ((na ? nr[(size_t) (P + i)] : 0.0) - dl[i]);
                    drr[i] += g * ((na ? ni[(size_t) (P + i)] : 0.0) - drr[i]);
                }
            }
        }
        if (nx != nullptr) { cur->state = 0; cur = nx; }
    }

    int P = 0, K = 0, M = 0, F = 0, NP = 0, la = 0, pos = 0, head = 0, nB = 0;
    Fft fft, dfft;
    std::vector<double> inL, inR, fdlR, fdlI, tr, ti, yr, yi, nr, ni, dr, di, fade;
    std::vector<Out> out;
    Kernels ks[3];
    Kernels* cur = nullptr;
};

// ---------------------------------------------------------------- progetto FIR a fase lineare da una curva di ampiezza
class FirDesigner
{
public:
    void prepare (int tapCount, double beta)
    {
        K = tapCount; N = K * 2; fft.prepare (N);
        re.assign ((size_t) N, 0.0); im = re; win.resize ((size_t) K);
        const double i0 = besselI0 (beta);
        for (int i = 0; i < K; ++i)
        {
            const double r = 2.0 * i / K - 1.0;
            win[(size_t) i] = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0;
        }
        win[0] = 0.0; // simmetria esatta attorno a K/2
    }
    int bins() const { return N / 2 + 1; }
    double freq (int k, double fs) const { return fs * k / N; }
    // due curve reali in un colpo solo (la seconda puo' essere nulla)
    void design (const double* magA, const double* magB, double* tapsA, double* tapsB)
    {
        const int H = N / 2;
        for (int k = 0; k <= H; ++k)
        {
            const double a = magA[k], b = magB ? magB[k] : 0.0;
            re[(size_t) k] = a; im[(size_t) k] = b;
            if (k > 0 && k < H) { re[(size_t) (N - k)] = a; im[(size_t) (N - k)] = b; }
        }
        fft.inverse (re.data(), im.data());
        for (int i = 0; i < K; ++i)
        {
            const int s = (i - K / 2 + N) & (N - 1);
            tapsA[i] = re[(size_t) s] * win[(size_t) i];
            if (tapsB) tapsB[i] = im[(size_t) s] * win[(size_t) i];
        }
    }
private:
    int K = 0, N = 0; Fft fft;
    std::vector<double> re, im, win;
};

// Crossover complementari: lp = 1/(1+(f/fc)^2n), la somma delle bande e' esattamente 1
inline double xoverLp (double f, double fc, double n) { return 1.0 / (1.0 + std::pow (f / fc, 2.0 * n)); }

// ---------------------------------------------------------------- minimo mobile (deque monotona)
class SlidingMin
{
public:
    void prepare (int window) { W = window; int s = 1; while (s < W + 2) s *= 2; m = s - 1; v.assign ((size_t) s, 1.0); t.assign ((size_t) s, 0); reset(); }
    void reset() { h = q = 0; n = 0; }
    double tick (double x)
    {
        while (q != h && v[(size_t) ((q - 1) & m)] >= x) --q;
        v[(size_t) (q & m)] = x; t[(size_t) (q & m)] = n; ++q;
        while (t[(size_t) (h & m)] <= n - W) ++h;
        ++n;
        return v[(size_t) (h & m)];
    }
private:
    int W = 1; int64_t m = 0, h = 0, q = 0, n = 0;
    std::vector<double> v; std::vector<int64_t> t;
};

class BoxFilter
{
public:
    void prepare (int len, double init) { L = std::max (1, len); b.assign ((size_t) L, init); reset (init); }
    void reset (double init) { std::fill (b.begin(), b.end(), init); s = init * L; p = 0; }
    double tick (double x)
    {
        s += x - b[(size_t) p]; b[(size_t) p] = x;
        if (++p == L) { p = 0; double e = 0; for (double y : b) e += y; s = e; } // azzera l'errore accumulato
        return s / L;
    }
private:
    int L = 1, p = 0; double s = 0; std::vector<double> b;
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    double tick (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void highpass (double f, double q, double fs)
    {
        const double w = 2 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
        b0 = (1 + c) / 2 / a0; b1 = -(1 + c) / a0; b2 = b0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
    }
};

// compressione statica con ginocchio morbido: dB di riduzione (>=0)
inline double kneeGR (double over, double ratio, double knee)
{
    const double s = 1.0 - 1.0 / std::max (1.0, ratio);
    if (over <= -knee * 0.5) return 0.0;
    if (over >= knee * 0.5) return s * over;
    const double x = over + knee * 0.5;
    return s * x * x / (2.0 * knee);
}

inline int rateMul (double fs) { return fs > 150000.0 ? 4 : (fs > 70000.0 ? 2 : 1); }
} // namespace mc
