#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace
{
    struct BandDefaults
    {
        float rate;
        float depth;
        float delay;
        float feedback;
        float width;
        float mix;
    };

    constexpr std::array<BandDefaults, 3> kBandDefaults {{
        { 0.40f, 20.0f, 12.0f,  0.0f,  25.0f, 25.0f }, // Low
        { 0.80f, 35.0f,  8.0f, 10.0f, 100.0f, 50.0f }, // Mid
        { 1.40f, 45.0f,  5.0f, 15.0f, 150.0f, 65.0f }  // High
    }};

    constexpr std::array<const char*, 3> kBandNames { "Low", "Mid", "High" };

    void addBandParams (juce::AudioProcessorValueTreeState::ParameterLayout& layout, size_t bandIdx)
    {
        const auto& defaults = kBandDefaults[bandIdx];
        const juce::String prefix (kBandNames[bandIdx]);

        auto makeId = [bandIdx] (const char* suffix)
        {
            return juce::ParameterID { ParamIDs::bandParamId (bandIdx, suffix), 1 };
        };

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            makeId ("rate"),
            prefix + " Rate",
            juce::NormalisableRange<float> (0.05f, 10.0f, 0.01f, 0.35f),
            defaults.rate,
            juce::AudioParameterFloatAttributes().withLabel ("Hz")));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            makeId ("depth"),
            prefix + " Depth",
            juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
            defaults.depth,
            juce::AudioParameterFloatAttributes().withLabel ("%")));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            makeId ("delay"),
            prefix + " Centre Delay",
            juce::NormalisableRange<float> (1.0f, 40.0f, 0.1f, 0.5f),
            defaults.delay,
            juce::AudioParameterFloatAttributes().withLabel ("ms")));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            makeId ("feedback"),
            prefix + " Feedback",
            juce::NormalisableRange<float> (-95.0f, 95.0f, 0.1f),
            defaults.feedback,
            juce::AudioParameterFloatAttributes().withLabel ("%")));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            makeId ("width"),
            prefix + " Stereo Width",
            juce::NormalisableRange<float> (0.0f, 200.0f, 0.5f),
            defaults.width,
            juce::AudioParameterFloatAttributes().withLabel ("%")));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            makeId ("mix"),
            prefix + " Mix",
            juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
            defaults.mix,
            juce::AudioParameterFloatAttributes().withLabel ("%")));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            makeId ("bypass"),
            prefix + " Bypass",
            false));
    }
}

MultibandChorusAudioProcessor::MultibandChorusAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    lowMidFreqParam  = apvts.getRawParameterValue (ParamIDs::lowMidFreq);
    midHighFreqParam = apvts.getRawParameterValue (ParamIDs::midHighFreq);
    globalMixParam   = apvts.getRawParameterValue (ParamIDs::globalMix);
    outputGainParam  = apvts.getRawParameterValue (ParamIDs::outputGain);

    for (size_t b = 0; b < numBands; ++b)
    {
        bandParams[b].rate     = apvts.getRawParameterValue (ParamIDs::bandParamId (b, "rate"));
        bandParams[b].depth    = apvts.getRawParameterValue (ParamIDs::bandParamId (b, "depth"));
        bandParams[b].delay    = apvts.getRawParameterValue (ParamIDs::bandParamId (b, "delay"));
        bandParams[b].feedback = apvts.getRawParameterValue (ParamIDs::bandParamId (b, "feedback"));
        bandParams[b].width    = apvts.getRawParameterValue (ParamIDs::bandParamId (b, "width"));
        bandParams[b].mix      = apvts.getRawParameterValue (ParamIDs::bandParamId (b, "mix"));
        bandParams[b].bypass   = apvts.getRawParameterValue (ParamIDs::bandParamId (b, "bypass"));
    }

    split1Filter.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    split2Filter.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
    lowAllpassFilter.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
}

juce::AudioProcessorValueTreeState::ParameterLayout MultibandChorusAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::lowMidFreq, 1 },
        "Low/Mid Crossover",
        juce::NormalisableRange<float> (40.0f, 1000.0f, 0.1f, 0.4f),
        250.0f,
        juce::AudioParameterFloatAttributes().withLabel ("Hz")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::midHighFreq, 1 },
        "Mid/High Crossover",
        juce::NormalisableRange<float> (500.0f, 12000.0f, 0.1f, 0.4f),
        2500.0f,
        juce::AudioParameterFloatAttributes().withLabel ("Hz")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::globalMix, 1 },
        "Dry/Wet Mix",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f),
        100.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::outputGain, 1 },
        "Output Gain",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f),
        0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    for (size_t b = 0; b < numBands; ++b)
        addBandParams (layout, b);

    return layout;
}

const juce::String MultibandChorusAudioProcessor::getName() const { return JucePlugin_Name; }
bool MultibandChorusAudioProcessor::acceptsMidi() const { return false; }
bool MultibandChorusAudioProcessor::producesMidi() const { return false; }
bool MultibandChorusAudioProcessor::isMidiEffect() const { return false; }
double MultibandChorusAudioProcessor::getTailLengthSeconds() const { return 0.1; }

int MultibandChorusAudioProcessor::getNumPrograms() { return 1; }
int MultibandChorusAudioProcessor::getCurrentProgram() { return 0; }
void MultibandChorusAudioProcessor::setCurrentProgram (int) {}
const juce::String MultibandChorusAudioProcessor::getProgramName (int) { return {}; }
void MultibandChorusAudioProcessor::changeProgramName (int, const juce::String&) {}

bool MultibandChorusAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& mainOut = layouts.getMainOutputChannelSet();
    const auto& mainIn  = layouts.getMainInputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    return mainIn == mainOut;
}

void MultibandChorusAudioProcessor::updateCrossoverCutoffs (float fc1, float fc2)
{
    const float maxCutoff = static_cast<float> (currentSampleRate) * 0.45f;
    const float clampedFc1 = std::clamp (fc1, 20.0f, std::max (25.0f, maxCutoff - 20.0f));
    const float clampedFc2 = std::clamp (fc2, clampedFc1 + 20.0f, std::max (45.0f, maxCutoff));

    split1Filter.setCutoffFrequency (clampedFc1);
    split2Filter.setCutoffFrequency (clampedFc2);
    lowAllpassFilter.setCutoffFrequency (clampedFc2);
}

void MultibandChorusAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = std::max (sampleRate, 1.0);
    preparedBlockSize = std::max (samplesPerBlock, 1);
    preparedChannels  = std::clamp (std::max (getTotalNumInputChannels(), getTotalNumOutputChannels()), 1, 2);

    const juce::dsp::ProcessSpec spec {
        currentSampleRate,
        static_cast<juce::uint32> (preparedBlockSize),
        static_cast<juce::uint32> (preparedChannels)
    };

    split1Filter.prepare (spec);
    split2Filter.prepare (spec);
    lowAllpassFilter.prepare (spec);

    split1Filter.reset();
    split2Filter.reset();
    lowAllpassFilter.reset();

    for (auto& chorus : bandChorus)
    {
        chorus.prepare (spec);
        chorus.reset();
    }

    dryBuffer.setSize (preparedChannels, preparedBlockSize, false, true, true);
    bandDryBuffer.setSize (preparedChannels, preparedBlockSize, false, true, true);
    for (auto& bandBuf : bandBuffers)
        bandBuf.setSize (preparedChannels, preparedBlockSize, false, true, true);

    constexpr double smoothSeconds = 0.02;

    const float rawFc1 = lowMidFreqParam->load (std::memory_order_relaxed);
    const float rawFc2 = std::max (midHighFreqParam->load (std::memory_order_relaxed), rawFc1 + 20.0f);

    lowMidFreqSmooth.reset (currentSampleRate, smoothSeconds);
    lowMidFreqSmooth.setCurrentAndTargetValue (rawFc1);

    midHighFreqSmooth.reset (currentSampleRate, smoothSeconds);
    midHighFreqSmooth.setCurrentAndTargetValue (rawFc2);

    updateCrossoverCutoffs (rawFc1, rawFc2);

    globalMixSmooth.reset (currentSampleRate, smoothSeconds);
    globalMixSmooth.setCurrentAndTargetValue (globalMixParam->load (std::memory_order_relaxed) * 0.01f);

    outputGainSmooth.reset (currentSampleRate, smoothSeconds);
    outputGainSmooth.setCurrentAndTargetValue (
        juce::Decibels::decibelsToGain (outputGainParam->load (std::memory_order_relaxed)));

    for (size_t b = 0; b < numBands; ++b)
    {
        widthSmooth[b].reset (currentSampleRate, smoothSeconds);
        widthSmooth[b].setCurrentAndTargetValue (bandParams[b].width->load (std::memory_order_relaxed) * 0.01f);

        const bool bypassed = bandParams[b].bypass->load (std::memory_order_relaxed) >= 0.5f;
        activeSmooth[b].reset (currentSampleRate, smoothSeconds);
        activeSmooth[b].setCurrentAndTargetValue (bypassed ? 0.0f : 1.0f);
    }
}

void MultibandChorusAudioProcessor::releaseResources()
{
}

void MultibandChorusAudioProcessor::reset()
{
    split1Filter.reset();
    split2Filter.reset();
    lowAllpassFilter.reset();

    for (auto& chorus : bandChorus)
        chorus.reset();
}

void MultibandChorusAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalNumInputChannels  = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();

    for (int ch = totalNumInputChannels; ch < totalNumOutputChannels; ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const int totalSamples = buffer.getNumSamples();
    const int numChannels  = std::min (buffer.getNumChannels(), preparedChannels);

    if (totalSamples <= 0 || numChannels <= 0 || preparedBlockSize <= 0)
        return;

    const float rawFc1 = lowMidFreqParam->load (std::memory_order_relaxed);
    const float rawFc2 = midHighFreqParam->load (std::memory_order_relaxed);
    const float clampedFc1 = std::min (rawFc1, rawFc2 - 20.0f);
    const float clampedFc2 = std::max (rawFc2, clampedFc1 + 20.0f);

    lowMidFreqSmooth.setTargetValue (clampedFc1);
    midHighFreqSmooth.setTargetValue (clampedFc2);

    globalMixSmooth.setTargetValue (std::clamp (globalMixParam->load (std::memory_order_relaxed) * 0.01f, 0.0f, 1.0f));
    outputGainSmooth.setTargetValue (
        juce::Decibels::decibelsToGain (outputGainParam->load (std::memory_order_relaxed)));

    for (size_t b = 0; b < numBands; ++b)
    {
        const float rate     = std::clamp (bandParams[b].rate->load (std::memory_order_relaxed), 0.05f, 20.0f);
        const float depth    = std::clamp (bandParams[b].depth->load (std::memory_order_relaxed) * 0.01f, 0.0f, 1.0f);
        const float delayMs  = std::clamp (bandParams[b].delay->load (std::memory_order_relaxed), 1.0f, 100.0f);
        const float feedback = std::clamp (bandParams[b].feedback->load (std::memory_order_relaxed) * 0.01f, -0.99f, 0.99f);
        const float mix      = std::clamp (bandParams[b].mix->load (std::memory_order_relaxed) * 0.01f, 0.0f, 1.0f);
        const float width    = std::clamp (bandParams[b].width->load (std::memory_order_relaxed) * 0.01f, 0.0f, 2.0f);
        const bool bypassed  = bandParams[b].bypass->load (std::memory_order_relaxed) >= 0.5f;

        bandChorus[b].setRate (rate);
        bandChorus[b].setDepth (depth);
        bandChorus[b].setCentreDelay (delayMs);
        bandChorus[b].setFeedback (feedback);
        bandChorus[b].setMix (mix);

        widthSmooth[b].setTargetValue (width);
        activeSmooth[b].setTargetValue (bypassed ? 0.0f : 1.0f);
    }

    // Process in chunks bounded by preparedBlockSize so scratch buffers never reallocate
    for (int offset = 0; offset < totalSamples; offset += preparedBlockSize)
    {
        const int chunkSamples = std::min (preparedBlockSize, totalSamples - offset);

        for (int ch = 0; ch < numChannels; ++ch)
            dryBuffer.copyFrom (ch, 0, buffer, ch, offset, chunkSamples);

        // 1. Phase-coherent 3-band LR4 split (outer loop = samples so L/R share exact smoothed cutoffs)
        float* lowPtrs[2]  = { bandBuffers[0].getWritePointer (0), numChannels > 1 ? bandBuffers[0].getWritePointer (1) : nullptr };
        float* midPtrs[2]  = { bandBuffers[1].getWritePointer (0), numChannels > 1 ? bandBuffers[1].getWritePointer (1) : nullptr };
        float* highPtrs[2] = { bandBuffers[2].getWritePointer (0), numChannels > 1 ? bandBuffers[2].getWritePointer (1) : nullptr };
        const float* dryPtrs[2] = { dryBuffer.getReadPointer (0), numChannels > 1 ? dryBuffer.getReadPointer (1) : nullptr };

        for (int i = 0; i < chunkSamples; ++i)
        {
            if (lowMidFreqSmooth.isSmoothing() || midHighFreqSmooth.isSmoothing())
            {
                const float fc1 = lowMidFreqSmooth.getNextValue();
                const float fc2 = midHighFreqSmooth.getNextValue();
                updateCrossoverCutoffs (fc1, fc2);
            }

            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float inSample = dryPtrs[ch][i];
                float lowRaw = 0.0f, midHigh = 0.0f;
                float mid = 0.0f, high = 0.0f;

                split1Filter.processSample (ch, inSample, lowRaw, midHigh);
                split2Filter.processSample (ch, midHigh, mid, high);

                lowPtrs[ch][i]  = lowAllpassFilter.processSample (ch, lowRaw);
                midPtrs[ch][i]  = mid;
                highPtrs[ch][i] = high;
            }
        }

        split1Filter.snapToZero();
        split2Filter.snapToZero();
        lowAllpassFilter.snapToZero();

        // 2. Per-band chorus, Mid/Side stereo width, and click-free bypass crossfade
        for (size_t b = 0; b < numBands; ++b)
        {
            for (int ch = 0; ch < numChannels; ++ch)
                bandDryBuffer.copyFrom (ch, 0, bandBuffers[b], ch, 0, chunkSamples);

            juce::dsp::AudioBlock<float> fullBlock (bandBuffers[b]);
            auto subBlock = fullBlock.getSubBlock (0, static_cast<size_t> (chunkSamples)).getSubsetChannelBlock (0, static_cast<size_t> (numChannels));
            juce::dsp::ProcessContextReplacing<float> context (subBlock);
            bandChorus[b].process (context);

            if (numChannels == 2)
            {
                float* left  = bandBuffers[b].getWritePointer (0);
                float* right = bandBuffers[b].getWritePointer (1);
                const float* dryLeft  = bandDryBuffer.getReadPointer (0);
                const float* dryRight = bandDryBuffer.getReadPointer (1);

                for (int i = 0; i < chunkSamples; ++i)
                {
                    const float w = widthSmooth[b].getNextValue();
                    const float midSig  = 0.5f * (left[i] + right[i]);
                    const float sideSig = 0.5f * (left[i] - right[i]) * w;

                    const float wetL = midSig + sideSig;
                    const float wetR = midSig - sideSig;

                    const float active = activeSmooth[b].getNextValue();
                    const float dryMix = 1.0f - active;

                    left[i]  = dryLeft[i]  * dryMix + wetL * active;
                    right[i] = dryRight[i] * dryMix + wetR * active;
                }
            }
            else
            {
                widthSmooth[b].skip (chunkSamples);
                float* mono       = bandBuffers[b].getWritePointer (0);
                const float* dryM = bandDryBuffer.getReadPointer (0);

                for (int i = 0; i < chunkSamples; ++i)
                {
                    const float active = activeSmooth[b].getNextValue();
                    mono[i] = dryM[i] * (1.0f - active) + mono[i] * active;
                }
            }
        }

        // 3. Recombine bands, apply global Dry/Wet Mix and Output Gain
        float* outPtrs[2] = { buffer.getWritePointer (0, offset), numChannels > 1 ? buffer.getWritePointer (1, offset) : nullptr };

        for (int i = 0; i < chunkSamples; ++i)
        {
            const float gMix  = globalMixSmooth.getNextValue();
            const float gGain = outputGainSmooth.getNextValue();
            const float dryFactor = 1.0f - gMix;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float wetSum = lowPtrs[ch][i] + midPtrs[ch][i] + highPtrs[ch][i];
                const float blended = dryPtrs[ch][i] * dryFactor + wetSum * gMix;
                outPtrs[ch][i] = blended * gGain;
            }
        }
    }
}

bool MultibandChorusAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* MultibandChorusAudioProcessor::createEditor()
{
    return new MultibandChorusAudioProcessorEditor (*this);
}

void MultibandChorusAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const auto state = apvts.copyState();
    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void MultibandChorusAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (const auto xmlState = getXmlFromBinary (data, sizeInBytes))
    {
        if (xmlState->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MultibandChorusAudioProcessor();
}
