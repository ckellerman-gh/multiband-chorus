#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>

namespace ParamIDs
{
    inline constexpr const char* lowMidFreq  = "lowMidFreq";
    inline constexpr const char* midHighFreq = "midHighFreq";
    inline constexpr const char* globalMix   = "globalMix";
    inline constexpr const char* outputGain  = "outputGain";

    inline constexpr std::array<const char*, 3> bandPrefixes { "low", "mid", "high" };

    inline juce::String bandParamId (size_t bandIndex, const char* suffix)
    {
        return juce::String (bandPrefixes[bandIndex]) + "_" + suffix;
    }
}

class MultibandChorusAudioProcessor final : public juce::AudioProcessor
{
public:
    static constexpr size_t numBands = 3;

    MultibandChorusAudioProcessor();
    ~MultibandChorusAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    struct BandParamPointers
    {
        std::atomic<float>* rate     = nullptr;
        std::atomic<float>* depth    = nullptr;
        std::atomic<float>* delay    = nullptr;
        std::atomic<float>* feedback = nullptr;
        std::atomic<float>* width    = nullptr;
        std::atomic<float>* mix      = nullptr;
        std::atomic<float>* bypass   = nullptr;
    };

    void updateCrossoverCutoffs (float fc1, float fc2);

    juce::AudioProcessorValueTreeState apvts;

    // Cached atomic pointers into APVTS (safe to load on audio thread)
    std::atomic<float>* lowMidFreqParam  = nullptr;
    std::atomic<float>* midHighFreqParam = nullptr;
    std::atomic<float>* globalMixParam   = nullptr;
    std::atomic<float>* outputGainParam  = nullptr;
    std::array<BandParamPointers, numBands> bandParams {};

    // Phase-coherent 3-band LR4 crossover:
    // Split 1 (fc1): input -> lowRaw (LP), midHigh (HP)
    // Split 2 (fc2): midHigh -> mid (LP), high (HP)
    // Compensation: lowRaw -> lowAllpass (AP @ fc2) -> low
    juce::dsp::LinkwitzRileyFilter<float> split1Filter;
    juce::dsp::LinkwitzRileyFilter<float> split2Filter;
    juce::dsp::LinkwitzRileyFilter<float> lowAllpassFilter;

    // Per-band stereo chorus processors
    std::array<juce::dsp::Chorus<float>, numBands> bandChorus;

    // Parameter smoothers (updated in prepareToPlay, consumed per-sample in processBlock)
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> lowMidFreqSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> midHighFreqSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> globalMixSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> outputGainSmooth;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, numBands> widthSmooth;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, numBands> activeSmooth;

    // Pre-allocated scratch buffers (never resized in processBlock)
    juce::AudioBuffer<float> dryBuffer;
    std::array<juce::AudioBuffer<float>, numBands> bandBuffers;
    juce::AudioBuffer<float> bandDryBuffer;

    double currentSampleRate = 44100.0;
    int preparedBlockSize = 512;
    int preparedChannels = 2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MultibandChorusAudioProcessor)
};
