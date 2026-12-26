// MASTERCHAIN - processore
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "analysis.h"

struct GenreCurve { const char* name; std::vector<std::pair<double, double>> pts; };
const std::vector<GenreCurve>& genreCurves();

// Traccia di riferimento: caricata in memoria, ascoltata a pari volume, usata anche per il Match EQ
class RefTrack
{
public:
    struct Data { juce::AudioBuffer<float> buf; double fs = 0; float lufs = -120, peak = 0; std::array<float, mc::kMatchPts> spec {}; juce::String name; juce::File file; std::vector<float> wave; };
    std::shared_ptr<Data> get() const { const juce::SpinLock::ScopedLockType l (lock); return data; }
    void set (std::shared_ptr<Data> d) { const juce::SpinLock::ScopedLockType l (lock); std::swap (data, d); pos = 0.0; }
    std::atomic<bool> on { false }; std::atomic<double> pos { 0.0 };
    void prepare (double fs) { mix.prepare (0.02, fs); mix.snap (0); gain.prepare (0.3, fs); gain.snap (1); }
    void process (double* L, double* R, int n, float outLufs, bool offline);
    static std::shared_ptr<Data> load (const juce::File&, double fs);
private:
    mutable juce::SpinLock lock; std::shared_ptr<Data> data; mc::Smooth mix, gain;
};

class MasterchainProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    MasterchainProcessor();
    ~MasterchainProcessor() override;

    const juce::String getName() const override { return "MASTERCHAIN"; }
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "MASTERCHAIN"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter ("bypass"); }

    // ---- usato dall'interfaccia
    juce::UndoManager undo; juce::AudioProcessorValueTreeState apvts; mc::Chain chain; RefTrack ref;
    void setParam (const juce::String& id, double value);
    double getParam (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    std::unique_ptr<juce::XmlElement> captureXml(); void applyXml (const juce::XmlElement&, bool keepRef = true);
    bool isCompact() const { return compact.load(); }
    void setCompact (bool);
    void setOrder (uint64_t o) { chain.order = o; }
    void switchAB (int); int abIndex() const { return ab; } void copyAB();
    void initAll(); static juce::StringArray factoryNames(); void loadFactory (int);
    juce::File presetDir() const; juce::String presetName { "Init" };
    int uiWidth = 1240;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void run() override;
    mc::ChainParams read() const;
    template <typename T> void processT (juce::AudioBuffer<T>&, bool bypassed);
    std::vector<std::pair<std::atomic<float>*, int>> links; std::atomic<bool> compact { false }; juce::CriticalSection designLock, prepLock; double fs = 0; int ab = 0; std::unique_ptr<juce::XmlElement> abState[2]; juce::AudioBuffer<double> tmp;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterchainProcessor)
};
