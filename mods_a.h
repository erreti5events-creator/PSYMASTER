// MASTERCHAIN - EQ dinamico, risonanze, multibanda, compressore
#pragma once
#include "dsp_core.h"
#include "params.h"
#include <mutex>

namespace mc
{
class Module
{
public:
    virtual ~Module() = default;
    virtual void prepare (double sampleRate, bool compact) = 0;
    virtual void reset() = 0;
    virtual int  latency() const = 0;
    virtual void design (const ChainParams&, bool /*force*/) {} // calcolo dei filtri: thread dedicato (o audio in export)
    virtual void adopt() {}
    virtual void setParams (const ChainParams&) = 0;            // thread audio, a ogni blocco
    virtual void process (double* L, double* R, int n) = 0;     // in place, n <= kMaxBlock
    std::atomic<float> gr { 0.f };
    std::atomic<float> bandGr[32] {};
};

// ======================================================================= EQ DINAMICO
inline double eqMag (const EqBandP& b, double g, double f)
{
    const double w = f / b.f, w2 = w * w;
    const int type = (int) (b.type + 0.5);
    if (type == 3 || type == 4)
    {
        const int order[] = { 2, 4, 8, 16 };
        const double p = std::pow (std::max (1e-9, w), 2.0 * order[(int) clampd (b.slope + 0.5, 0, 3)]);
        return type == 3 ? std::sqrt (p / (1 + p)) : std::sqrt (1 / (1 + p));
    }
    if (type == 5) return db2lin (g * (w2 - 1) / (w2 + 1));
    const double A = std::pow (10.0, g / 40.0);
    if (type == 0)
    {
        const double u = (1 - w2) * (1 - w2), n = w * A / b.q, d = w / (A * b.q);
        return std::sqrt ((u + n * n) / (u + d * d));
    }
    const double k = A * w2 / (b.q * b.q); // (sqrt(A)/Q * w)^2
    const double lowN = (A - w2) * (A - w2) + k, lowD = (1 - A * w2) * (1 - A * w2) + k;
    if (type == 1) return A * std::sqrt (lowN / lowD);
    const double hiN = (1 - A * w2) * (1 - A * w2) + k, hiD = (A - w2) * (A - w2) + k;
    return A * std::sqrt (hiN / hiD);
}
inline bool eqHasDyn (const EqBandP& b) { return b.dyn > 0.5 && b.type < 2.5; }
// peso 0..1 della parte dinamica: a escursione piena la curva e' esattamente quella analogica
inline double eqDynWeight (const EqBandP& b, double f)
{
    double r = b.range; if (std::abs (r) < 1.0) r = r < 0 ? -1.0 : 1.0;
    return (eqMag (b, r, f) - 1.0) / (db2lin (r) - 1.0);
}

constexpr int kMatchPts = 128;
inline double matchFreq (int i) { return 20.0 * std::pow (1000.0, (double) i / (kMatchPts - 1)); }

class EqModule : public Module
{
public:
    static constexpr int CB = 16;
    void prepare (double sampleRate, bool compact) override
    {
        fs = sampleRate; const int R = rateMul (fs);
        const int K = (compact ? 4096 : 16384) * R, hop = (compact ? 256 : 512) * R;
        bank.prepare (hop, K, 1 + kEqBands, ((int) (0.004 * fs) / CB) * CB, 1);
        des.prepare (K, 5.0); dry.prepare (bank.latency());
        const size_t nb = (size_t) des.bins();
        for (auto* v : { &hc, &hl, &hr, &hm, &hs, &m1, &m2 }) v->assign (nb, 0.0);
        for (auto* v : { &t1, &t2, &t3, &t4 }) v->assign ((size_t) K, 0.0);
        have = false; soloMix.prepare (0.004, fs); soloMix.snap (0);
        reset();
    }
    void reset() override { bank.reset(); dry.reset(); for (auto& d : dyn) d = {}; }
    int latency() const override { return bank.latency(); }
    void adopt() override { bank.adoptNow(); }

    void setMatchCurve (const std::array<float, kMatchPts>& db) { std::lock_guard<std::mutex> g (matchLock); matchDb = db; ++matchVer; }
    std::array<float, kMatchPts> getMatchCurve() { std::lock_guard<std::mutex> g (matchLock); return matchDb; }
    std::atomic<int> solo { -1 };

    void design (const ChainParams& p, bool force) override
    {
        const int sb = solo.load(), mv = matchVer.load();
        bool same = have && ! force && sb == lastSolo && mv == lastMatch && p.eqMatch == lastAmt;
        for (int b = 0; same && b < kEqBands; ++b)
        {
            const auto& x = p.eq[b]; const auto& y = last[b];
            const bool xa = x.on > 0.5, ya = y.on > 0.5;
            if (xa != ya) same = false;
            else if (xa && (x.type != y.type || x.f != y.f || x.g != y.g || x.q != y.q || x.slope != y.slope || x.chan != y.chan || x.dyn != y.dyn || (x.dyn > 0.5 && x.range != y.range))) same = false;
        }
        if (same) return;
        auto* k = bank.beginWrite(); if (k == nullptr) return;
        have = true; lastSolo = sb; lastMatch = mv; lastAmt = p.eqMatch;
        for (int b = 0; b < kEqBands; ++b) last[b] = p.eq[b];

        const int nb = des.bins();
        for (auto* v : { &hc, &hl, &hr, &hm, &hs }) std::fill (v->begin(), v->end(), 1.0);
        bool any = false, lr = false, ms = false;
        const double nyq = fs * 0.5;
        for (int b = 0; b < kEqBands; ++b)
        {
            const auto& e = p.eq[b]; if (e.on < 0.5) continue;
            if (e.type < 2.5 && e.g == 0.0) continue;
            any = true;
            const int ch = (int) e.chan;
            auto& h = ch == 1 ? hm : ch == 2 ? hs : ch == 3 ? hl : ch == 4 ? hr : hc;
            ms = ms || ch == 1 || ch == 2; lr = lr || ch == 3 || ch == 4;
            for (int i = 0; i < nb; ++i) h[(size_t) i] *= eqMag (e, e.g, std::min (nyq, std::max (0.01, des.freq (i, fs))));
        }
        if (p.eqMatch > 0.0)
        {
            const auto md = getMatchCurve(); any = true;
            for (int i = 0; i < nb; ++i)
            {
                const double f = clampd (des.freq (i, fs), 20.0, 20000.0);
                const double x = std::log (f / 20.0) / std::log (1000.0) * (kMatchPts - 1);
                const int a = std::min (kMatchPts - 2, (int) x); const double fr = x - a;
                hc[(size_t) i] *= db2lin (p.eqMatch * 0.01 * (md[(size_t) a] * (1 - fr) + md[(size_t) a + 1] * fr));
            }
        }
        for (int o = 0; o <= kEqBands; ++o) bank.clear (*k, o);
        if (any)
        {
            if (! lr && ! ms)
            {
                for (int i = 0; i < nb; ++i) m1[(size_t) i] = hc[(size_t) i] - 1.0;
                des.design (m1.data(), nullptr, t1.data(), nullptr);
                bank.setA (*k, 0, t1.data(), nullptr);
            }
            else
            {   // matrice 2x2 reale: prima L/R, poi M/S
                std::vector<double> a00 ((size_t) nb), a01 (a00), a10 (a00), a11 (a00);
                for (size_t i = 0; i < (size_t) nb; ++i)
                {
                    const double pp = 0.5 * (hm[i] + hs[i]) * hc[i], qq = 0.5 * (hm[i] - hs[i]) * hc[i];
                    a00[i] = pp * hl[i] - 1.0; a01[i] = qq * hr[i]; a10[i] = qq * hl[i]; a11[i] = pp * hr[i] - 1.0;
                }
                for (size_t i = 0; i < (size_t) nb; ++i) { m1[i] = 0.5 * (a00[i] + a11[i]); m2[i] = 0.5 * (a10[i] - a01[i]); }
                des.design (m1.data(), m2.data(), t1.data(), t2.data()); bank.setA (*k, 0, t1.data(), t2.data());
                for (size_t i = 0; i < (size_t) nb; ++i) { m1[i] = 0.5 * (a00[i] - a11[i]); m2[i] = 0.5 * (a10[i] + a01[i]); }
                des.design (m1.data(), m2.data(), t1.data(), t2.data()); bank.setB (*k, 0, t1.data(), t2.data());
            }
        }
        for (int b = 0; b < kEqBands; ++b)
        {
            const auto& e = p.eq[b]; if (! (e.on > 0.5 && (eqHasDyn (e) || sb == b))) continue;
            const int ch = (int) e.chan;
            const auto& h = ch == 1 ? hm : ch == 2 ? hs : ch == 3 ? hl : hr;
            for (int i = 0; i < nb; ++i)
            {
                const double f = std::min (nyq, std::max (0.01, des.freq (i, fs)));
                const double w = e.type < 2.5 ? eqDynWeight (e, f) : 1.0 - eqMag (e, 0, f);
                m1[(size_t) i] = w * hc[(size_t) i] * (ch == 0 ? 1.0 : h[(size_t) i]);
            }
            des.design (m1.data(), nullptr, t1.data(), nullptr);
            bank.setA (*k, 1 + b, t1.data(), nullptr);
        }
        bank.commit (k);
    }

    void setParams (const ChainParams& p) override
    {
        const double cr = fs / CB;
        for (int b = 0; b < kEqBands; ++b)
        {
            const auto& e = p.eq[b]; auto& d = dyn[b];
            d.active = e.on > 0.5 && eqHasDyn (e); d.chan = (int) e.chan; d.thr = e.thr; d.range = e.range; d.stat = e.g;
            d.cAtt = onePole (e.att * 0.001, cr); d.cRel = onePole (e.rel * 0.001, cr);
            d.cPow = onePole (clampd (1.5 / e.f, 0.002, 0.035), cr);
        }
        soloIdx = solo.load(); soloMix.set (soloIdx >= 0 ? 1.0 : 0.0); if (soloIdx >= 0) lastSoloIdx = soloIdx;
    }

    void process (double* L, double* R, int n) override
    {
        double dl[kMaxBlock], drr[kMaxBlock]; dry.process (L, R, dl, drr, n);
        double worst = 0; int i = 0;
        while (i < n)
        {
            const int m = std::min (n - i, std::min (bank.room(), CB - bank.position() % CB));
            bank.push (L + i, R + i, m);
            const bool ctrl = bank.position() % CB == 0;
            const double* sl = bank.outL (0); const double* sr = bank.outR (0);
            double ol[CB], orr[CB];
            for (int j = 0; j < m; ++j) { ol[j] = dl[i + j] + sl[j]; orr[j] = drr[i + j] + sr[j]; }
            for (int b = 0; b < kEqBands; ++b)
            {
                auto& d = dyn[b];
                if (! d.active && d.g1 == 1.0 && d.g0 == 1.0) { bandGr[b] = 0.f; continue; }
                if (ctrl) control (d, bank.aheadL (1 + b), bank.aheadR (1 + b));
                const double* bl = bank.outL (1 + b); const double* br = bank.outR (1 + b);
                const int off = bank.position() % CB;
                for (int j = 0; j < m; ++j)
                {
                    const double g = d.g0 + (d.g1 - d.g0) * (off + j + 1) * (1.0 / CB) - 1.0;
                    switch (d.chan)
                    {
                        case 1: { const double x = 0.5 * (bl[j] + br[j]) * g; ol[j] += x; orr[j] += x; break; }
                        case 2: { const double x = 0.5 * (bl[j] - br[j]) * g; ol[j] += x; orr[j] -= x; break; }
                        case 3: ol[j] += bl[j] * g; break;
                        case 4: orr[j] += br[j] * g; break;
                        default: ol[j] += bl[j] * g; orr[j] += br[j] * g; break;
                    }
                }
                bandGr[b] = (float) d.db; worst = std::max (worst, std::abs (d.db));
            }
            if (! (soloMix.settled() && soloMix.t == 0.0))
            {
                const double* bl = bank.outL (1 + lastSoloIdx); const double* br = bank.outR (1 + lastSoloIdx);
                for (int j = 0; j < m; ++j) { const double s = soloMix.next(); ol[j] += s * (bl[j] - ol[j]); orr[j] += s * (br[j] - orr[j]); }
            }
            for (int j = 0; j < m; ++j) { L[i + j] = ol[j]; R[i + j] = orr[j]; }
            bank.advance (m); i += m;
        }
        gr = (float) worst;
    }

private:
    struct Dyn { bool active = false; int chan = 0; double thr = 0, range = 0, stat = 0, cAtt = 0, cRel = 0, cPow = 0, pw = 0, db = 0, g0 = 1, g1 = 1; };
    void control (Dyn& d, const double* al, const double* ar)
    {
        d.g0 = d.g1;
        double p1 = 0, p2 = 0;
        for (int j = 0; j < CB; ++j)
        {
            double a = al[j], b = ar[j];
            if (d.chan == 1) { a = b = 0.5 * (a + b); } else if (d.chan == 2) { a = b = 0.5 * (a - b); }
            else if (d.chan == 3) b = 0; else if (d.chan == 4) a = 0;
            p1 += a * a; p2 += b * b;
        }
        const double pn = std::max (p1, p2) * (2.0 / CB);
        d.pw = pn + (d.pw - pn) * d.cPow;
        const double lvl = 0.5 * lin2db (d.pw) - d.stat;
        double t = 0;
        if (d.active) { t = std::min (kneeGR (lvl - d.thr, 4.0, 8.0), std::abs (d.range)); if (d.range < 0) t = -t; }
        d.db = t + (d.db - t) * (std::abs (t) > std::abs (d.db) ? d.cAtt : d.cRel);
        if (std::abs (d.db) < 1e-4 && t == 0) d.db = 0;
        d.g1 = d.db == 0 ? 1.0 : db2lin (d.db);
    }

    double fs = 48000; FirBank bank; FirDesigner des; DelayStereo dry;
    std::vector<double> hc, hl, hr, hm, hs, m1, m2, t1, t2, t3, t4;
    EqBandP last[kEqBands] {}; bool have = false; int lastSolo = -1, lastMatch = -1; double lastAmt = -1;
    Dyn dyn[kEqBands]; Smooth soloMix; int soloIdx = -1, lastSoloIdx = 0;
    std::mutex matchLock; std::array<float, kMatchPts> matchDb {}; std::atomic<int> matchVer { 0 };
};

// ======================================================================= RISONANZE (soppressore spettrale, fase zero)
class ResModule : public Module
{
public:
    void prepare (double sampleRate, bool compact) override
    {
        fs = sampleRate; N = (compact ? 1024 : 2048) * rateMul (fs); H = N / 8; fft.prepare (N); half = N / 2;
        win.resize ((size_t) N); for (int i = 0; i < N; ++i) win[(size_t) i] = std::sqrt (0.5 - 0.5 * std::cos (2 * kPi * i / N));
        for (auto* v : { &iL, &iR, &oL, &oR, &re, &im }) v->assign ((size_t) N, 0.0);
        for (auto* v : { &pdb, &pre, &fine, &red, &tgt }) v->assign ((size_t) half + 2, 0.0);
        dry.prepare (N);
        fa.resize ((size_t) half + 1); fb = fa; ba = fa; bb = fa;
        for (int k = 0; k <= half; ++k)
        {
            const double w1 = std::pow (2.0, 1.0 / 30.0), w2 = std::pow (2.0, 0.6);
            fa[(size_t) k] = std::max (0, (int) std::floor (k / w1 + 0.5)); fb[(size_t) k] = std::min (half, (int) std::ceil (k * w1 - 0.5));
            ba[(size_t) k] = std::max (1, std::min (k - 3, (int) (k / w2))); bb[(size_t) k] = std::min (half, std::max (k + 3, (int) (k * w2)));
        }
        reset();
    }
    void reset() override { for (auto* v : { &iL, &iR, &oL, &oR, &red }) std::fill (v->begin(), v->end(), 0.0); pos = H / 4; dry.reset(); }
    int latency() const override { return N; }
    void setParams (const ChainParams& p) override
    {
        depth = p.resDepth * 0.01; thr = 1.0 + 0.07 * p.resSharp; lo = p.resLo; hi = std::max (p.resHi, p.resLo * 1.2);
        const double fr = fs / H; ca = onePole (p.resAtt * 0.001, fr); cr = onePole (p.resRel * 0.001, fr);
    }
    void process (double* L, double* R, int n) override
    {
        double dl[kMaxBlock], drr[kMaxBlock]; dry.process (L, R, dl, drr, n);
        for (int i = 0; i < n; ++i)
        {
            iL[(size_t) (N - H + pos)] = L[i]; iR[(size_t) (N - H + pos)] = R[i];
            L[i] = dl[i] + oL[(size_t) pos]; R[i] = drr[i] + oR[(size_t) pos];
            if (++pos == H) { frame(); pos = 0; }
        }
    }
    // curva di riduzione per l'interfaccia (dB, 0..half)
    std::atomic<float> uiRed[256] {};
private:
    void frame()
    {
        std::memmove (oL.data(), oL.data() + H, sizeof (double) * (size_t) (N - H)); std::memmove (oR.data(), oR.data() + H, sizeof (double) * (size_t) (N - H));
        std::fill (oL.end() - H, oL.end(), 0.0); std::fill (oR.end() - H, oR.end(), 0.0);
        for (int i = 0; i < N; ++i) { re[(size_t) i] = iL[(size_t) i] * win[(size_t) i]; im[(size_t) i] = iR[(size_t) i] * win[(size_t) i]; }
        std::memmove (iL.data(), iL.data() + H, sizeof (double) * (size_t) (N - H)); std::memmove (iR.data(), iR.data() + H, sizeof (double) * (size_t) (N - H));
        fft.forward (re.data(), im.data());
        // spettro di potenza L+R, media stretta (~1/15 ottava) contro media larga in dB (~1.2 ottave)
        pre[0] = 0;
        for (int k = 0; k <= half; ++k)
        {
            const int m = (N - k) & (N - 1);
            const double p = re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k] + re[(size_t) m] * re[(size_t) m] + im[(size_t) m] * im[(size_t) m];
            pre[(size_t) k + 1] = pre[(size_t) k] + p;
        }
        const double floorP = 1e-9 * N;
        for (int k = 0; k <= half; ++k)
        {
            const int a = fa[(size_t) k], b = fb[(size_t) k];
            fine[(size_t) k] = 0.5 * lin2db (std::max (0.0, pre[(size_t) b + 1] - pre[(size_t) a]) / (b - a + 1) + floorP);
        }
        pdb[0] = 0; for (int k = 0; k <= half; ++k) pdb[(size_t) k + 1] = pdb[(size_t) k] + fine[(size_t) k];
        double worst = 0;
        for (int k = 0; k <= half; ++k)
        {
            const int a = ba[(size_t) k], b = bb[(size_t) k];
            const double broad = b >= a ? (pdb[(size_t) b + 1] - pdb[(size_t) a]) / (b - a + 1) : fine[(size_t) k];
            const double f = fs * k / N;
            const double wlo = clampd (1.0 + 3.0 * std::log2 (std::max (1.0, f) / lo), 0, 1), whi = clampd (1.0 + 3.0 * std::log2 (hi / std::max (1.0, f)), 0, 1);
            const double e = fine[(size_t) k] - broad - thr;
            tgt[(size_t) k] = e > 0 ? std::min (18.0, e * 1.4 * e / (e + 1.0)) * depth * wlo * whi : 0.0;
        }
        for (int pass = 0; pass < 2; ++pass)
        {
            double prev = tgt[0];
            for (int k = 1; k < half; ++k) { const double c = tgt[(size_t) k]; tgt[(size_t) k] = 0.25 * prev + 0.5 * c + 0.25 * tgt[(size_t) k + 1]; prev = c; }
        }
        bool any = false;
        for (int k = 0; k <= half; ++k)
        {
            double& r = red[(size_t) k]; const double t = tgt[(size_t) k];
            r = t + (r - t) * (t > r ? ca : cr);
            if (r < 1e-3) r = 0; else any = true;
            worst = std::max (worst, r);
        }
        gr = (float) worst;
        for (int u = 0; u < 256; ++u)
        {
            const double f = 20.0 * std::pow (1000.0, u / 255.0); const int k = std::min (half, (int) (f * N / fs + 0.5));
            uiRed[u] = (float) red[(size_t) k];
        }
        if (! any) return;
        for (int k = 0; k <= half; ++k)
        {
            const double g = red[(size_t) k] > 0 ? db2lin (-red[(size_t) k]) - 1.0 : 0.0; const int m = (N - k) & (N - 1);
            re[(size_t) k] *= g; im[(size_t) k] *= g; if (m != k) { re[(size_t) m] *= g; im[(size_t) m] *= g; }
        }
        fft.inverse (re.data(), im.data());
        for (int i = 0; i < N; ++i) { const double w = win[(size_t) i] * 0.25; oL[(size_t) i] += re[(size_t) i] * w; oR[(size_t) i] += im[(size_t) i] * w; }
    }
    double fs = 48000, depth = 0, thr = 4, lo = 100, hi = 16000, ca = 0, cr = 0;
    int N = 2048, H = 256, half = 1024, pos = 0; Fft fft; DelayStereo dry;
    std::vector<double> win, iL, iR, oL, oR, re, im, pdb, pre, fine, red, tgt; std::vector<int> fa, fb, ba, bb;
};

// ======================================================================= MULTIBANDA (4 bande a fase lineare)
class MbModule : public Module
{
public:
    static constexpr int CB = 16;
    void prepare (double sampleRate, bool compact) override
    {
        fs = sampleRate; const int R = rateMul (fs), K = (compact ? 2048 : 4096) * R;
        bank.phase = 192 * R; bank.prepare (256 * R, K, kMbBands, ((int) (0.002 * fs) / CB) * CB); des.prepare (K, 6.0); dry.prepare (bank.latency());
        have = false; mix.prepare (0.02, fs); reset();
    }
    void reset() override { bank.reset(); dry.reset(); for (auto& b : bs) { b.pw = b.ef = b.es = 0; b.db = 0; b.g0 = b.g1 = 1; } }
    int latency() const override { return bank.latency(); }
    void adopt() override { bank.adoptNow(); }
    std::atomic<int> soloMask { 0 };
    void design (const ChainParams& p, bool force) override
    {
        if (have && ! force && p.mbX[0] == x[0] && p.mbX[1] == x[1] && p.mbX[2] == x[2]) return;
        auto* k = bank.beginWrite(); if (k == nullptr) return;
        have = true; for (int i = 0; i < 3; ++i) x[i] = p.mbX[i];
        designBands (bank, *k, des, fs, x, 3, 3.0); bank.commit (k);
    }
    // bande complementari: la loro somma e' un ritardo puro
    static void designBands (FirBank& bank, FirBank::Kernels& k, FirDesigner& des, double fs, const double* xo, int nx, double order)
    {
        const int nb = des.bins(); double f[32]; for (int i = 0; i < nx; ++i) { f[i] = xo[i]; if (i > 0) f[i] = std::max (f[i], f[i - 1] * 1.1); }
        std::vector<double> a ((size_t) nb), t ((size_t) bank.taps());
        for (int b = 0; b <= nx; ++b)
        {
            for (int i = 0; i < nb; ++i)
            {
                const double fr = des.freq (i, fs);
                const double hi = b < nx ? xoverLp (fr, f[b], order) : 1.0, lo = b > 0 ? xoverLp (fr, f[b - 1], order) : 0.0;
                a[(size_t) i] = hi - lo;
            }
            des.design (a.data(), nullptr, t.data(), nullptr); bank.clear (k, b); bank.setA (k, b, t.data(), nullptr);
        }
    }
    void setParams (const ChainParams& p) override
    {
        const double cr = fs / CB; const int sm = soloMask.load();
        const double fc[] = { p.mbX[0] * 0.5, std::sqrt (p.mbX[0] * p.mbX[1]), std::sqrt (p.mbX[1] * p.mbX[2]), p.mbX[2] * 1.6 };
        for (int b = 0; b < kMbBands; ++b)
        {
            auto& s = bs[b]; const auto& q = p.mb[b];
            s.on = q.on > 0.5; s.thr = q.thr; s.ratio = q.ratio; s.gain = q.gain; s.punch = q.punch * 0.01; s.mute = sm != 0 && ! (sm & (1 << b));
            s.cAtt = onePole (q.att * 0.001, cr); s.cRel = onePole (q.rel * 0.001, cr); s.cPow = onePole (clampd (1.2 / fc[b], 0.0015, 0.02), cr);
        }
        cFr = onePole (0.05, cr); cSa = onePole (0.03, cr); cFa = onePole (0.0007, cr);
        mix.set (p.mbMix * 0.01);
    }
    void process (double* L, double* R, int n) override
    {
        double dl[kMaxBlock], drr[kMaxBlock]; dry.process (L, R, dl, drr, n);
        int i = 0; double worst = 0;
        while (i < n)
        {
            const int off = bank.position() % CB, m = std::min (n - i, std::min (bank.room(), CB - off));
            bank.push (L + i, R + i, m);
            double al[CB] = {}, ar[CB] = {};
            for (int b = 0; b < kMbBands; ++b)
            {
                auto& s = bs[b]; if (off == 0) control (s, bank.aheadL (b), bank.aheadR (b));
                bandGr[b] = (float) s.db; worst = std::max (worst, s.db);
                if (s.g0 == 1.0 && s.g1 == 1.0) continue;
                const double* bl = bank.outL (b); const double* br = bank.outR (b);
                for (int j = 0; j < m; ++j) { const double g = s.g0 + (s.g1 - s.g0) * (off + j + 1) * (1.0 / CB) - 1.0; al[j] += g * bl[j]; ar[j] += g * br[j]; }
            }
            for (int j = 0; j < m; ++j) { const double x = mix.next(); L[i + j] = dl[i + j] + x * al[j]; R[i + j] = drr[i + j] + x * ar[j]; }
            bank.advance (m); i += m;
        }
        gr = (float) worst;
    }
private:
    struct Band { bool on = true, mute = false; double thr = 0, ratio = 1, gain = 0, punch = 0, cAtt = 0, cRel = 0, cPow = 0, pw = 0, ef = 0, es = 0, db = 0, g0 = 1, g1 = 1; };
    void control (Band& s, const double* l, const double* r)
    {
        s.g0 = s.g1; double p1 = 0, p2 = 0;
        for (int j = 0; j < CB; ++j) { p1 += l[j] * l[j]; p2 += r[j] * r[j]; }
        const double pn = std::max (p1, p2) * (2.0 / CB);
        s.pw = pn + (s.pw - pn) * s.cPow;
        double t = s.on ? kneeGR (0.5 * lin2db (s.pw) - s.thr, s.ratio, 6.0) : 0.0;
        s.db = t + (s.db - t) * (t > s.db ? s.cAtt : s.cRel); if (s.db < 1e-4 && t == 0) s.db = 0;
        double g = -s.db;
        s.ef = pn + (s.ef - pn) * (pn > s.ef ? cFa : cFr); s.es = pn + (s.es - pn) * (pn > s.es ? cSa : cFr);
        if (s.on)
        {
            g += s.gain;
            if (s.punch != 0.0 && s.ef > 1e-9) g += s.punch * 0.55 * clampd (0.5 * lin2db (s.ef) - 0.5 * lin2db (s.es), 0.0, 12.0);
        }
        s.g1 = s.mute ? 0.0 : (g == 0.0 ? 1.0 : db2lin (g));
    }
    double fs = 48000, x[3] {}; bool have = false; FirBank bank; FirDesigner des; DelayStereo dry; Band bs[kMbBands]; Smooth mix; double cFr = 0, cSa = 0, cFa = 0;
};

// ======================================================================= COMPRESSORE a due stadi: ottico + discreto + trasformatore
class CompModule : public Module
{
public:
    void prepare (double sampleRate, bool) override
    {
        fs = sampleRate; for (auto& o : os) o.prepare (3);
        dry.prepare (os[0].latency()); wetD.prepare (os[0].latency());
        for (auto* s : { &gain, &color, &mix }) s->prepare (0.02, fs);
        reset();
    }
    void reset() override { dry.reset(); wetD.reset(); for (auto& o : os) o.reset(); for (auto& c : ch) c = {}; }
    int latency() const override { return os[0].latency(); }
    std::atomic<float> grOpt { 0.f }, grDis { 0.f };
    void setParams (const ChainParams& p) override
    {
        on1 = p.cpOn1 > 0.5; on2 = p.cpOn2 > 0.5; thr1 = p.cpThr1; thr2 = p.cpThr2; ms = p.cpMs > 0.5;
        const double rt[] = { 1.2, 2, 3, 4, 6, 10, 20 }, at[] = { 0.0001, 0.0005, 0.001, 0.005, 0.010, 0.030 }, rl[] = { 0.1, 0.25, 0.5, 0.8, 1.2, 0.09 };
        ratio = rt[(int) p.cpRatio]; knee = clampd (12.0 / ratio, 1.0, 8.0);
        cAtt = onePole (at[(int) p.cpAtt], fs); dual = (int) p.cpRel == 5; cRel = onePole (rl[(int) p.cpRel], fs); cRelSlow = onePole (1.3, fs); cAttSlow = onePole (0.05, fs);
        if (hpf != p.cpHpf) { hpf = p.cpHpf; for (auto& c : ch) c.hp.highpass (hpf, 0.7071, fs); }
        link = p.cpLink * 0.01; trafo = (int) p.cpTrafo;
        gain.set (db2lin (p.cpGain)); color.set (p.cpColor * 0.01); mix.set (p.cpMix * 0.01);
        cRms = onePole (0.004, fs);
        for (auto& c : ch) { c.oFa.set (0.012, 0.070, fs); c.oSl.set (0.15, 1.6, fs); }
        const double hi = fs * 8; cFluxI = onePole (1.0 / (2 * kPi * 110), hi); cFluxS = onePole (1.0 / (2 * kPi * 60), hi); cDc = onePole (1.0 / (2 * kPi * 4), hi);
    }
    void process (double* L, double* R, int n) override
    {
        double dl[kMaxBlock], drr[kMaxBlock], w[2][kMaxBlock]; dry.process (L, R, dl, drr, n);
        double m1 = 0, m2 = 0;
        for (int i = 0; i < n; ++i)
        {
            double x[2] = { L[i], R[i] };
            if (ms) { const double a = 0.5 * (x[0] + x[1]), b = 0.5 * (x[0] - x[1]); x[0] = a; x[1] = b; }
            double rms[2], pk[2];
            for (int c = 0; c < 2; ++c)
            {
                const double s = hpf > 21 ? ch[c].hp.tick (x[c]) : x[c];
                ch[c].pw = s * s + (ch[c].pw - s * s) * cRms; rms[c] = 2 * ch[c].pw; pk[c] = std::abs (s);
            }
            const double mr = std::max (rms[0], rms[1]), mp = std::max (pk[0], pk[1]);
            const double g = gain.next();
            for (int c = 0; c < 2; ++c)
            {
                auto& q = ch[c]; double tot = 0;
                if (on1)
                {   // stadio ottico: 2:1, rilascio in due fasi (80% rapido, 20% lento)
                    const double t = kneeGR (0.5 * lin2db (rms[c] + link * (mr - rms[c])) - thr1, 2.0, 10.0);
                    tot += 0.8 * q.oFa.tick (t) + 0.2 * q.oSl.tick (t);
                } else { q.oFa.y = q.oSl.y = 0; }
                m1 = std::max (m1, tot); double d2 = 0;
                if (on2)
                {   // stadio discreto: rilevatore disaccoppiato, attacco e recupero a scatti
                    const double t = kneeGR (lin2db (pk[c] + link * (mp - pk[c])) - thr2, ratio, knee);
                    q.a1 = std::max (t, t + (q.a1 - t) * cRel); double y = q.a1;
                    if (dual) { q.a2 = q.a1 + (q.a2 - q.a1) * (q.a1 > q.a2 ? cAttSlow : cRelSlow); y = std::max (q.a1, 0.55 * q.a2); }
                    q.y2 = y + (q.y2 - y) * cAtt; d2 = q.y2;
                } else { q.a1 = q.a2 = q.y2 = 0; }
                m2 = std::max (m2, d2); tot += d2;
                w[c][i] = x[c] * (tot > 1e-6 ? db2lin (-tot) : 1.0) * g;
            }
        }
        // trasformatore: solo il residuo non lineare passa dall'oversampling, il segnale resta intatto
        double wd[2][kMaxBlock], rs[2][kMaxBlock], hi[kMaxBlock * 8];
        wetD.process (w[0], w[1], wd[0], wd[1], n);
        for (int c = 0; c < 2; ++c)
        {
            os[c].up (w[c], hi, n);
            const double a = std::sqrt (std::max (0.0, color.v)) + 1e-9; auto& q = ch[c]; const int m = n * 8;
            if (trafo == 0)      { const double k = 0.34 * a; for (int i = 0; i < m; ++i) { const double u = hi[i]; hi[i] = std::tanh (k * u) / k - u; } }
            else if (trafo == 1)
            {
                const double k = 0.22 * a, c0 = 0.28, t0 = std::tanh (c0), nrm = 1.0 / (k * (1 - t0 * t0));
                for (int i = 0; i < m; ++i)
                {
                    const double u = hi[i]; q.fl = u + (q.fl - u) * cFluxI; const double v = 0.65 * u + 0.75 * q.fl;
                    const double r = (std::tanh (k * v + c0) - t0) * nrm - v; q.dc = r + (q.dc - r) * cDc; hi[i] = r - q.dc;
                }
            }
            else
            {
                const double k = 0.62 * a, c0 = 0.06, t0 = std::tanh (c0), nrm = 1.0 / (k * (1 - t0 * t0));
                for (int i = 0; i < m; ++i)
                {
                    const double u = hi[i]; q.fl = u + (q.fl - u) * cFluxS; const double v = 0.55 * u + 1.1 * q.fl;
                    const double r = (std::tanh (k * v + c0) - t0) * nrm - v; q.dc = r + (q.dc - r) * cDc; hi[i] = r - q.dc;
                }
            }
            os[c].down (hi, rs[c], n);
        }
        for (int i = 0; i < n; ++i)
        {
            const double cc = std::min (1.0, color.next() * 20.0), mx = mix.next();
            double a = wd[0][i] + cc * rs[0][i], b = wd[1][i] + cc * rs[1][i];
            if (ms) { const double l = a + b, r = a - b; a = l; b = r; }
            L[i] = dl[i] + mx * (a - dl[i]); R[i] = drr[i] + mx * (b - drr[i]);
        }
        grOpt = (float) m1; grDis = (float) m2; gr = (float) (m1 + m2);
    }
private:
    struct Env { double y = 0, a = 0, r = 0; void set (double at, double re, double rate) { a = onePole (at, rate); r = onePole (re, rate); } double tick (double t) { y = t + (y - t) * (t > y ? a : r); return y; } };
    struct Ch { Biquad hp; double pw = 0, a1 = 0, a2 = 0, y2 = 0, fl = 0, dc = 0; Env oFa, oSl; };
    double fs = 48000, thr1 = 0, thr2 = 0, ratio = 2, knee = 6, cAtt = 0, cRel = 0, cRelSlow = 0, cAttSlow = 0, hpf = -1, link = 1, cRms = 0, cFluxI = 0, cFluxS = 0, cDc = 0;
    bool on1 = true, on2 = true, ms = false, dual = false; int trafo = 0; Ch ch[2]; Oversampler os[2]; DelayStereo dry, wetD; Smooth gain, color, mix;
};
} // namespace mc
