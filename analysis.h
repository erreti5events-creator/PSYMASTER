// MASTERCHAIN - spettri a terzi d'ottava, analizzatore per l'interfaccia, assistente
#pragma once
#include "chain.h"

inline std::array<float, mc::kMatchPts> powerToThirds (const std::vector<double>& pw, double fs, int N)
{
    std::vector<double> c (pw.size() + 1, 0.0); for (size_t i = 0; i < pw.size(); ++i) c[i + 1] = c[i] + pw[i];
    std::array<float, mc::kMatchPts> o {}; const double r = std::pow (2.0, 1.0 / 6.0);
    auto cum = [&] (double x) { x = mc::clampd (x, 0.0, (double) pw.size() - 1e-6); const size_t i = (size_t) x; return c[i] + (x - (double) i) * pw[i]; };
    for (int i = 0; i < mc::kMatchPts; ++i) { const double f = mc::matchFreq (i); o[(size_t) i] = (float) (0.5 * mc::lin2db (std::max (1e-20, cum (f * r * N / fs + 0.5) - cum (f / r * N / fs + 0.5)))); }
    return o;
}

class Analyzer
{
public:
    static constexpr int N = 8192, COL = 300;
    Analyzer() { fft.prepare (N); for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5 - 0.5 * std::cos (2 * mc::kPi * i / N); db.fill (-140.f); }
    void update (const mc::AudioTap& t, double fs)
    {
        t.read (a.data(), b.data(), N); double e = 0;
        for (int i = 0; i < N; ++i) { re[(size_t) i] = a[(size_t) i] * win[(size_t) i]; im[(size_t) i] = b[(size_t) i] * win[(size_t) i]; e += std::abs (a[(size_t) i]); }
        if (e > 1e-6) fft.forward (re.data(), im.data());
        const double nrm = 2.0 / N * 1.4142;
        for (int c = 0; c < COL; ++c)
        {
            const double f0 = 20.0 * std::pow (1000.0, (c - 0.5) / (COL - 1)), f1 = 20.0 * std::pow (1000.0, (c + 0.5) / (COL - 1)); double p = 0;
            if (e > 1e-6)
            {
                const double x0 = f0 * N / fs, x1 = f1 * N / fs;
                if (x1 - x0 < 1.5) { const double x = 0.5 * (x0 + x1); const int k = (int) x; const double fr = x - k, s = fr * fr * (3 - 2 * fr); p = bin (k) * (1 - s) + bin (k + 1) * s; }
                else for (int k = (int) x0; k <= (int) x1 && k < N / 2; ++k) p = std::max (p, bin (k));
            }
            const float d = (float) (0.5 * mc::lin2db (p * nrm * nrm + 1e-14) + 4.5 * std::log2 (0.5 * (f0 + f1) / 1000.0)); // inclinazione 4.5 dB/ott
            float& y = db[(size_t) c]; y += (d - y) * (d > y ? 0.55f : 0.14f);
        }
    }
    std::array<float, COL> db;
private:
    double bin (int k) const { const int q = (N - k) & (N - 1); const size_t i = (size_t) k, j = (size_t) q; return 0.25 * (re[i] * re[i] + im[i] * im[i] + re[j] * re[j] + im[j] * im[j]); }
    mc::Fft fft; std::array<double, N> win {}, re {}, im {}; std::array<float, N> a {}, b {};
};

// Media nel tempo dello spettro in ingresso, piu' le statistiche che servono all'assistente
class Listener
{
public:
    static constexpr int N = 8192;
    void start() { pw.assign ((size_t) N / 2 + 1, 0.0); frames = 0; lvl.clear(); for (auto& b : bands) b.clear(); fft.prepare (N); re.assign ((size_t) N, 0.0); im = re; em = es = {}; }
    // ritorna false se c'e' silenzio
    bool add (const mc::AudioTap& t, double fs, const double* xo)
    {
        std::array<float, N> a, b; t.read (a.data(), b.data(), N); double e = 0;
        for (int i = 0; i < N; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * mc::kPi * i / N), m = 0.5 * (a[(size_t) i] + b[(size_t) i]), s = 0.5 * (a[(size_t) i] - b[(size_t) i]); re[(size_t) i] = w * m; im[(size_t) i] = w * s; e += a[(size_t) i] * a[(size_t) i] + b[(size_t) i] * b[(size_t) i]; }
        if (e / N < 1e-6) return false;
        fft.forward (re.data(), im.data()); double be[4] = {};
        for (int k = 0; k <= N / 2; ++k)
        {
            const size_t i = (size_t) k, q = (size_t) ((N - k) & (N - 1));
            const double mr = 0.5 * (re[i] + re[q]), mi = 0.5 * (im[i] - im[q]), sr = 0.5 * (im[i] + im[q]), si = -0.5 * (re[i] - re[q]);
            const double pm = mr * mr + mi * mi, ps = sr * sr + si * si; pw[i] += 2 * (pm + ps);
            const double f = fs * k / N; const int bd = f < xo[0] ? 0 : f < xo[1] ? 1 : f < xo[2] ? 2 : 3; be[bd] += pm + ps; em[(size_t) bd] += pm; es[(size_t) bd] += ps;
        }
        // energia di banda -> livello riferito al seno (finestra di Hann)
        for (int j = 0; j < 4; ++j) bands[j].push_back (0.5 * mc::lin2db (be[j] * 2.0 / (0.375 * (double) N * N) * 2.0 + 1e-14));
        lvl.push_back (0.5 * mc::lin2db (e / N)); ++frames; return true;
    }
    static double pct (std::vector<double> v, double p) { if (v.empty()) return -60; std::sort (v.begin(), v.end()); return v[(size_t) (p * (double) (v.size() - 1))]; }
    std::vector<double> pw, lvl, bands[4]; std::array<double, 4> em {}, es {}; int frames = 0;
private:
    mc::Fft fft; std::vector<double> re, im;
};
