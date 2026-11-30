#pragma once

#include "PluginProcessor.h"

#include <array>
#include <memory>

class MultibandChorusAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit MultibandChorusAudioProcessorEditor (MultibandChorusAudioProcessor&);
    ~MultibandChorusAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class StudioLookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        StudioLookAndFeel();

        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                               float sliderPosProportional, float rotaryStartAngle,
                               float rotaryEndAngle, juce::Slider&) override;

        void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;
    };

    class CrossoverVisualizer final : public juce::Component
    {
    public:
        explicit CrossoverVisualizer (juce::AudioProcessorValueTreeState& apvts);

        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        enum class DragHandle { none, lowMid, midHigh };

        juce::Rectangle<float> getPlotBounds() const;
        float freqToX (float freqHz, juce::Rectangle<float> plot) const;
        float xToFreq (float x, juce::Rectangle<float> plot) const;
        DragHandle hitTestHandle (juce::Point<float> pos) const;

        float lowMidHz  = 250.0f;
        float midHighHz = 2500.0f;
        std::array<bool, 3> bandBypassed { false, false, false };

        DragHandle hoveredHandle = DragHandle::none;
        DragHandle activeHandle  = DragHandle::none;

        std::unique_ptr<juce::ParameterAttachment> lowMidAttachment;
        std::unique_ptr<juce::ParameterAttachment> midHighAttachment;
        std::array<std::unique_ptr<juce::ParameterAttachment>, 3> bypassAttachments;
    };

    struct BandControls
    {
        juce::Label titleLabel;
        juce::ToggleButton bypassButton { "Bypass" };

        juce::Slider rateSlider, depthSlider, delaySlider, feedbackSlider, widthSlider, mixSlider;
        juce::Label  rateLabel,  depthLabel,  delayLabel,  feedbackLabel,  widthLabel,  mixLabel;

        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> rateAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> depthAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> delayAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> feedbackAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> widthAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment;
    };

    void configureKnob (juce::Slider& slider, juce::Label& label,
                        const juce::String& name, const juce::String& suffix,
                        juce::Colour accent);

    MultibandChorusAudioProcessor& audioProcessor;
    StudioLookAndFeel lookAndFeel;

    CrossoverVisualizer crossoverVisualizer;

    juce::Slider globalMixSlider;
    juce::Label  globalMixLabel;
    juce::Slider outputGainSlider;
    juce::Label  outputGainLabel;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> globalMixAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputGainAttachment;

    std::array<BandControls, MultibandChorusAudioProcessor::numBands> bands;
    std::array<juce::Rectangle<int>, MultibandChorusAudioProcessor::numBands> bandCardBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MultibandChorusAudioProcessorEditor)
};
