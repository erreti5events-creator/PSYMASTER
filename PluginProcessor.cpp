#include "PluginProcessor.h"
#include "PluginEditor.h"

using juce::String;

const std::vector<GenreCurve>& genreCurves()
{   // livello per terzo d'ottava rispetto a 1 kHz: orientative, non misurate su dischi commerciali
    static const std::vector<GenreCurve> g {
        { "Psytrance hi-tech", { { 20, -14 }, { 32, 1 }, { 45, 8.5 }, { 60, 10.5 }, { 90, 8.5 }, { 130, 5 }, { 200, 3 }, { 400, 1.2 }, { 800, 0.2 }, { 1500, -0.3 }, { 3000, -1 }, { 6000, -2.5 }, { 10000, -4.5 }, { 14000, -8 }, { 20000, -18 } } },
        { "Psytrance full-on", { { 20, -14 }, { 32, 2 }, { 45, 9.5 }, { 60, 11.5 }, { 90, 9.5 }, { 130, 6 }, { 200, 3.5 }, { 400, 1.5 }, { 800, 0.3 }, { 1500, -0.8 }, { 3000, -2 }, { 6000, -4 }, { 10000, -6 }, { 14000, -9.5 }, { 20000, -20 } } },
        { "Techno da club",    { { 20, -10 }, { 32, 6 }, { 45, 12 }, { 60, 12.5 }, { 90, 10 }, { 130, 6.5 }, { 200, 4 }, { 400, 2 }, { 800, 0.5 }, { 1500, -1 }, { 3000, -3 }, { 6000, -5 }, { 10000, -7.5 }, { 14000, -11 }, { 20000, -22 } } },
        { "Neutro",            { { 20, -12 }, { 32, 0 }, { 45, 5 }, { 60, 7 }, { 90, 6.5 }, { 130, 5 }, { 200, 3.8 }, { 400, 2 }, { 800, 0.5 }, { 1500, -1 }, { 3000, -2.8 }, { 6000, -5 }, { 10000, -7.5 }, { 14000, -11 }, { 20000, -22 } } } };
    return g;
}

// ============================================================================ riferimento
void RefTrack::process (double* L, double* R, int n, float outLufs, bool offline)
{
    const juce::SpinLock::ScopedTryLockType l (lock);
    const bool active = on.load() && ! offline && l.isLocked() && data != nullptr && data->buf.getNumSamples() > 0;
    mix.set (active ? 1.0 : 0.0);
    if ((mix.settled() && mix.v == 0.0) || ! l.isLocked() || data == nullptr) return;
    double g = outLufs > -60.f && data->lufs > -60.f ? mc::db2lin (outLufs - data->lufs) : 1.0;
    if (data->peak > 0) g = std::min (g, 0.98 / data->peak);
    gain.set (g);
    const int len = data->buf.getNumSamples(); if (len == 0) return;
    int p = (int) (pos.load() * len); p = juce::jlimit (0, len - 1, p);
    const float* a = data->buf.getReadPointer (0); const float* b = data->buf.getReadPointer (1);
    for (int i = 0; i < n; ++i) { const double x = mix.next(), k = gain.next(); L[i] += x * (a[p] * k - L[i]); R[i] += x * (b[p] * k - R[i]); if (++p >= len) p = 0; }
    pos = (double) p / len;
}

std::shared_ptr<RefTrack::Data> RefTrack::load (const juce::File& f, double fs)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f)); if (r == nullptr || r->lengthInSamples < 1024 || r->sampleRate <= 0) return nullptr;
    const int n = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 900));
    juce::AudioBuffer<float> src (2, n); r->read (&src, 0, n, 0, true, true); if (r->numChannels == 1) src.copyFrom (1, 0, src, 0, 0, n);
    auto d = std::make_shared<Data>(); d->fs = fs; d->file = f; d->name = f.getFileNameWithoutExtension();
    if (std::abs (r->sampleRate - fs) < 0.5) d->buf = std::move (src);
    else
    {
        const double ratio = r->sampleRate / fs; const int m = (int) (n / ratio) - 200; if (m < 1024) return nullptr; d->buf.setSize (2, m);
        for (int c = 0; c < 2; ++c) { juce::WindowedSincInterpolator w; w.process (ratio, src.getReadPointer (c), d->buf.getWritePointer (c), m, n, 0); }
    }
    const int m = d->buf.getNumSamples(); d->peak = d->buf.getMagnitude (0, m);
    auto lm = std::make_unique<mc::LoudnessMeter>(); lm->prepare (fs); std::vector<double> a (4096), b (4096);
    mc::Fft fft; const int N = 8192; fft.prepare (N); std::vector<double> re ((size_t) N), im ((size_t) N), pw ((size_t) N / 2 + 1, 0.0);
    for (int i = 0; i + 4096 <= m; i += 4096) { for (int j = 0; j < 4096; ++j) { a[(size_t) j] = d->buf.getSample (0, i + j); b[(size_t) j] = d->buf.getSample (1, i + j); } lm->process (a.data(), b.data(), 4096); }
    d->lufs = lm->Integ;
    const int step = std::max (N, m / 600);
    for (int i = 0; i + N <= m; i += step)
    {
        for (int j = 0; j < N; ++j) { const double w = 0.5 - 0.5 * std::cos (2 * mc::kPi * j / N); re[(size_t) j] = w * d->buf.getSample (0, i + j); im[(size_t) j] = w * d->buf.getSample (1, i + j); }
        fft.forward (re.data(), im.data());
        for (int k = 0; k <= N / 2; ++k) { const int q = (N - k) & (N - 1); pw[(size_t) k] += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k] + re[(size_t) q] * re[(size_t) q] + im[(size_t) q] * im[(size_t) q]; }
    }
    d->spec = powerToThirds (pw, fs, N);
    const int W = 600; d->wave.resize ((size_t) W); for (int i = 0; i < W; ++i) { const int s0 = (int) ((juce::int64) m * i / W), s1 = (int) ((juce::int64) m * (i + 1) / W); d->wave[(size_t) i] = d->buf.getMagnitude (s0, std::max (1, s1 - s0)); }
    return d;
}

// ============================================================================ parametri
juce::AudioProcessorValueTreeState::ParameterLayout MasterchainProcessor::layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (auto& t : mc::paramTable())
    {
        const juce::ParameterID id { t.id, 1 };
        if (t.kind == mc::ParamDef::Bool) { l.add (std::make_unique<juce::AudioParameterBool> (id, String::fromUTF8 (t.name.c_str()), t.def > 0.5)); continue; }
        if (t.kind == mc::ParamDef::Choice) { juce::StringArray c; for (auto& s : t.choices) c.add (s); l.add (std::make_unique<juce::AudioParameterChoice> (id, String::fromUTF8 (t.name.c_str()), c, (int) t.def)); continue; }
        const float lo = (float) t.lo, hi = (float) t.hi; juce::NormalisableRange<float> r (lo, hi);
        const String unit (t.unit);
        if (unit == "Hz" && lo > 0) r = { lo, hi, [] (float a, float b, float x) { return a * std::pow (b / a, x); }, [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); }, [] (float a, float b, float v) { return juce::jlimit (a, b, v); } };
        else if (t.mid != 0) r.setSkewForCentre ((float) t.mid);
        auto toText = [unit] (float v, int) -> String
        {
            if (unit == "Hz") return v < 5 ? String ("Off") : v >= 10000 ? String (v / 1000.f, 1) + " kHz" : v >= 1000 ? String (v / 1000.f, 2) + " kHz" : String (juce::roundToInt (v)) + " Hz";
            if (unit == "dB") { const float q = std::abs (v) < 0.05f ? 0.f : v; return (q > 0 ? "+" : "") + String (q, 1) + " dB"; }
            if (unit == "%") return String (juce::roundToInt (v)) + " %";
            if (unit == "ms") return v < 10 ? String (v, 1) + " ms" : String (juce::roundToInt (v)) + " ms";
            if (unit == ":1") return String (v, v < 3 ? 2 : 1) + ":1";
            return unit.isEmpty() ? String (v, std::abs (v) < 10 ? 2 : 0) : String (v, 2) + " " + unit;
        };
        auto fromText = [unit] (const String& s) -> float
        {
            const String t2 = s.trim().replaceCharacter (',', '.').toLowerCase(); if (t2.startsWith ("off")) return 0.f;
            const float v = t2.retainCharacters ("0123456789.-+").getFloatValue(); return unit == "Hz" && t2.contains ("k") ? v * 1000.f : v;
        };
        l.add (std::make_unique<juce::AudioParameterFloat> (id, String::fromUTF8 (t.name.c_str()), r, (float) t.def, juce::AudioParameterFloatAttributes().withStringFromValueFunction (toText).withValueFromStringFunction (fromText)));
    }
    return l;
}

MasterchainProcessor::MasterchainProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      Thread ("MASTERCHAIN filtri"), apvts (*this, &undo, "MASTERCHAIN", layout())
{
    for (auto& t : mc::paramTable()) links.push_back ({ apvts.getRawParameterValue (t.id), t.index });
}
MasterchainProcessor::~MasterchainProcessor() { stopThread (2000); }

mc::ChainParams MasterchainProcessor::read() const
{
    mc::ChainParams p {}; double* d = reinterpret_cast<double*> (&p);
    for (auto& l : links) d[l.second] = (double) l.first->load (std::memory_order_relaxed);
    return p;
}
void MasterchainProcessor::setParam (const String& id, double v)
{
    if (auto* p = apvts.getParameter (id)) { p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 ((float) v)); p->endChangeGesture(); }
}

bool MasterchainProcessor::isBusesLayoutSupported (const BusesLayout& l) const { return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }

void MasterchainProcessor::prepareToPlay (double sampleRate, int block)
{
    const juce::ScopedLock sl (designLock);
    const bool rateChanged = std::abs (sampleRate - fs) > 0.5; fs = sampleRate;
    chain.prepare (fs, compact.load(), read()); tmp.setSize (2, std::max (block, 64)); setLatencySamples (chain.latency()); ref.prepare (fs);
    if (auto d = ref.get(); d != nullptr && rateChanged && std::abs (d->fs - fs) > 0.5)
    {
        const auto f = d->file;
        if (auto n = RefTrack::load (f, fs)) ref.set (n);
    }
    if (! isThreadRunning()) startThread (juce::Thread::Priority::normal);
}
void MasterchainProcessor::run()
{
    while (! threadShouldExit())
    {
        if (! isNonRealtime()) { const juce::ScopedTryLock l (designLock); if (l.isLocked() && fs > 0) chain.design (read()); }
        wait (15);
    }
}
void MasterchainProcessor::setCompact (bool c)
{
    if (compact.exchange (c) == c || fs <= 0) return;
    suspendProcessing (true);
    { const juce::ScopedLock cb (getCallbackLock()); const juce::ScopedLock sl (designLock); chain.prepare (fs, c, read()); }
    setLatencySamples (chain.latency()); suspendProcessing (false);
}

template <typename T> void MasterchainProcessor::processT (juce::AudioBuffer<T>& buf, bool bypassed)
{
    juce::ScopedNoDenormals nd; const int n = buf.getNumSamples(); if (n == 0 || buf.getNumChannels() < 2 || fs <= 0) return;
    const bool off = isNonRealtime(); chain.offline = off; auto p = read(); if (bypassed) p.bypass = 1;
    if (off) { const juce::ScopedLock l (designLock); chain.design (p); } // in export i filtri seguono l'automazione al campione di blocco
    chain.setParams (p);
    for (int done = 0; done < n;)
    {
        const int m = std::min (n - done, tmp.getNumSamples()); double* a = tmp.getWritePointer (0); double* b = tmp.getWritePointer (1);
        const T* x = buf.getReadPointer (0, done); const T* y = buf.getReadPointer (1, done);
        for (int i = 0; i < m; ++i) { a[i] = std::isfinite (x[i]) ? (double) x[i] : 0.0; b[i] = std::isfinite (y[i]) ? (double) y[i] : 0.0; }
        chain.process (a, b, m); const float lo = chain.loud.Integ > -60.f ? chain.loud.Integ.load() : chain.loud.S.load(); ref.process (a, b, m, lo, off);
        T* u = buf.getWritePointer (0, done); T* v = buf.getWritePointer (1, done); for (int i = 0; i < m; ++i) { u[i] = (T) a[i]; v[i] = (T) b[i]; }
        done += m;
    }
}
void MasterchainProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT (b, false); }
void MasterchainProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT (b, false); }
void MasterchainProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT (b, true); }
void MasterchainProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT (b, true); }

// ============================================================================ stato
std::unique_ptr<juce::XmlElement> MasterchainProcessor::captureXml()
{
    auto x = apvts.copyState().createXml(); if (x == nullptr) x = std::make_unique<juce::XmlElement> ("MASTERCHAIN");
    x->setAttribute ("order", String::toHexString ((juce::int64) chain.order.load())); x->setAttribute ("preset", presetName);
    const auto m = chain.eq.getMatchCurve(); juce::StringArray s; for (float v : m) s.add (String (v, 2)); x->setAttribute ("match", s.joinIntoString (" "));
    return x;
}
void MasterchainProcessor::applyXml (const juce::XmlElement& x, bool)
{
    if (! x.hasTagName (apvts.state.getType())) return;
    juce::XmlElement c (x); for (auto* a : { "order", "preset", "match", "compact", "ref", "uiw", "sel" }) c.removeAttribute (a);
    apvts.replaceState (juce::ValueTree::fromXml (c));
    const auto o = (uint64_t) x.getStringAttribute ("order").getHexValue64(); int t[mc::kNumFree]; chain.order = mc::unpackOrder (o, t) ? o : mc::defaultOrder();
    presetName = x.getStringAttribute ("preset", "Init");
    std::array<float, mc::kMatchPts> m {}; auto s = juce::StringArray::fromTokens (x.getStringAttribute ("match"), " ", ""); if (s.size() == mc::kMatchPts) for (int i = 0; i < s.size(); ++i) m[(size_t) i] = juce::jlimit (-18.f, 18.f, s[i].getFloatValue());
    chain.eq.setMatchCurve (m);
}
void MasterchainProcessor::getStateInformation (juce::MemoryBlock& mb)
{
    auto x = captureXml(); x->setAttribute ("compact", compact.load() ? 1 : 0); x->setAttribute ("uiw", uiWidth); x->setAttribute ("sel", chain.selected.load());
    if (auto d = ref.get()) x->setAttribute ("ref", d->file.getFullPathName());
    copyXmlToBinary (*x, mb);
}
void MasterchainProcessor::setStateInformation (const void* data, int size)
{
    auto x = getXmlFromBinary (data, size); if (x == nullptr) return;
    applyXml (*x); undo.clearUndoHistory(); uiWidth = juce::jlimit (800, 2480, x->getIntAttribute ("uiw", 1240)); chain.selected = juce::jlimit (0, (int) mc::mLIM, x->getIntAttribute ("sel", 0));
    setCompact (x->getIntAttribute ("compact", 0) != 0);
    const juce::File f (x->getStringAttribute ("ref")); if (x->hasAttribute ("ref") && f.existsAsFile()) if (auto d = RefTrack::load (f, fs > 0 ? fs : 48000.0)) ref.set (d);
}
void MasterchainProcessor::switchAB (int i) { if (i == ab) return; abState[ab] = captureXml(); ab = i; if (abState[ab]) applyXml (*abState[ab]); else abState[ab] = captureXml(); }
void MasterchainProcessor::copyAB() { abState[1 - ab] = captureXml(); }
juce::File MasterchainProcessor::presetDir() const
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Audio/Presets/Erreti/MASTERCHAIN");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("MASTERCHAIN/Preset");
   #endif
}
void MasterchainProcessor::initAll()
{
    for (auto& t : mc::paramTable()) if (t.id != "bypass" && t.id != "gain_match") if (auto* p = apvts.getParameter (t.id)) p->setValueNotifyingHost (p->getDefaultValue());
    chain.order = mc::defaultOrder(); chain.eq.setMatchCurve ({}); chain.eq.solo = -1; chain.mb.soloMask = 0; chain.wide.soloMask = 0; chain.delta = -1; presetName = "Init";
}

// ---------------------------------------------------------------------------- preset di fabbrica
using PV = std::vector<std::pair<const char*, double>>;
static const std::vector<std::pair<const char*, PV>>& factory()
{
    static const std::vector<std::pair<const char*, PV>> f {
        { "Init", {} },
        { "Hi-tech da club", { { "eq1_on", 1 }, { "eq1_f", 26 }, { "eq1_slope", 1 }, { "eq4_on", 1 }, { "eq4_f", 280 }, { "eq4_g", -1 }, { "eq4_q", 0.9 }, { "eq6_on", 1 }, { "eq6_f", 3400 }, { "eq6_q", 1.1 }, { "eq6_dyn", 1 }, { "eq6_thr", -26 }, { "eq6_range", -3 }, { "eq6_att", 4 }, { "eq6_rel", 80 }, { "eq8_on", 1 }, { "eq8_f", 11500 }, { "eq8_g", 1 },
            { "res_on", 1 }, { "res_depth", 25 }, { "res_lo", 1500 }, { "mb_on", 1 }, { "mb1_ratio", 1.8 }, { "mb1_att", 30 }, { "mb1_rel", 110 }, { "mb1_punch", 12 }, { "mb2_ratio", 1.5 }, { "mb3_ratio", 1.5 }, { "mb4_ratio", 1.5 },
            { "comp_on", 1 }, { "cp_thr1", -12 }, { "cp_thr2", -7 }, { "cp_ratio", 1 }, { "cp_att", 5 }, { "cp_rel", 0 }, { "cp_hpf", 140 }, { "cp_trafo", 2 }, { "cp_color", 25 },
            { "exc_on", 1 }, { "ex2_amt", 12 }, { "ex3_amt", 18 }, { "ex3_mode", 1 }, { "inf_on", 1 }, { "if_eff", 35 }, { "wide_on", 1 }, { "wd_mono", 110 }, { "wd3_width", 118 }, { "wd4_width", 130 },
            { "clip_on", 1 }, { "cl_drive", 2.5 }, { "cl_ceil", -0.3 }, { "cl_soft", 25 }, { "lm_gain", 4 }, { "lm_ceil", -0.5 }, { "lm_algo", 5 }, { "lm_char", 55 }, { "lm_trans", 35 } } },
        { "Hi-tech dinamico", { { "eq1_on", 1 }, { "eq1_f", 25 }, { "comp_on", 1 }, { "cp_on2", 0 }, { "cp_thr1", -12 }, { "cp_hpf", 160 }, { "cp_trafo", 0 }, { "cp_color", 20 }, { "wide_on", 1 }, { "wd_mono", 100 }, { "wd3_width", 112 }, { "wd4_width", 120 }, { "clip_on", 1 }, { "cl_drive", 1.5 }, { "lm_gain", 2.5 }, { "lm_ceil", -1 }, { "lm_algo", 4 }, { "lm_trans", 25 } } },
        { "Colla e calore", { { "comp_on", 1 }, { "cp_thr1", -16 }, { "cp_thr2", -11 }, { "cp_ratio", 0 }, { "cp_att", 5 }, { "cp_rel", 5 }, { "cp_hpf", 90 }, { "cp_trafo", 1 }, { "cp_color", 45 }, { "cp_gain", 1 }, { "exc_on", 1 }, { "ex1_amt", 14 }, { "ex1_mode", 0 }, { "ex2_amt", 14 }, { "ex2_mode", 1 }, { "lm_gain", 2 }, { "lm_algo", 3 } } },
        { "Kick e basso solidi", { { "eq1_on", 1 }, { "eq1_f", 28 }, { "eq1_slope", 2 }, { "eq3_on", 1 }, { "eq3_f", 95 }, { "eq3_q", 1.2 }, { "eq3_dyn", 1 }, { "eq3_thr", -16 }, { "eq3_range", -3 }, { "eq3_att", 25 }, { "eq3_rel", 90 }, { "mb_on", 1 }, { "mb1_ratio", 2.5 }, { "mb1_att", 35 }, { "mb1_rel", 100 }, { "mb1_punch", 25 }, { "mb1_gain", 1 }, { "mb2_ratio", 1 }, { "mb3_ratio", 1 }, { "mb4_ratio", 1 }, { "wide_on", 1 }, { "wd_mono", 130 }, { "lm_gain", 3 }, { "lm_algo", 4 }, { "lm_trans", 30 } } },
        { "Largo e aperto", { { "wide_on", 1 }, { "wd_mono", 120 }, { "wd2_width", 110 }, { "wd3_width", 130 }, { "wd4_width", 155 }, { "wd3_stereo", 12 }, { "wd4_stereo", 22 }, { "eq8_on", 1 }, { "eq8_f", 12000 }, { "eq8_g", 1.5 }, { "eq6_on", 1 }, { "eq6_f", 5000 }, { "eq6_g", 1 }, { "eq6_q", 0.7 }, { "eq6_chan", 2 }, { "lm_gain", 2 }, { "lm_algo", 4 } } },
        { "Doma le asprezze", { { "res_on", 1 }, { "res_depth", 45 }, { "res_sharp", 40 }, { "res_lo", 1800 }, { "res_hi", 12000 }, { "eq6_on", 1 }, { "eq6_f", 3200 }, { "eq6_q", 1.4 }, { "eq6_dyn", 1 }, { "eq6_thr", -28 }, { "eq6_range", -4 }, { "eq7_on", 1 }, { "eq7_f", 7500 }, { "eq7_q", 1.6 }, { "eq7_dyn", 1 }, { "eq7_thr", -32 }, { "eq7_range", -4 }, { "eq7_att", 2 }, { "eq7_rel", 60 }, { "lm_gain", 2 }, { "lm_algo", 4 } } },
        { "Streaming -14 LUFS", { { "eq1_on", 1 }, { "eq1_f", 25 }, { "comp_on", 1 }, { "cp_on2", 0 }, { "cp_thr1", -14 }, { "cp_trafo", 0 }, { "cp_color", 15 }, { "lm_ceil", -1 }, { "lm_algo", 2 }, { "lm_trans", 0 }, { "lm_char", 30 } } },
        { "Solo limiter", { { "eq_on", 0 }, { "lm_gain", 4 }, { "lm_algo", 4 } } } };
    return f;
}
juce::StringArray MasterchainProcessor::factoryNames() { juce::StringArray s; for (auto& p : factory()) s.add (p.first); return s; }
void MasterchainProcessor::loadFactory (int i)
{
    if (! juce::isPositiveAndBelow (i, (int) factory().size())) return;
    undo.beginNewTransaction(); initAll(); for (auto& v : factory()[(size_t) i].second) setParam (v.first, v.second); presetName = factory()[(size_t) i].first;
}

juce::AudioProcessorEditor* MasterchainProcessor::createEditor() { return new MasterchainEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MasterchainProcessor(); }
