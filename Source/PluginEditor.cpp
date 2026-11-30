#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace
{
    const juce::Colour kBgColor       = juce::Colour (0xff12151c);
    const juce::Colour kPanelColor    = juce::Colour (0xff1a1f29);
    const juce::Colour kBorderColor   = juce::Colour (0xff2b3344);
    const juce::Colour kTextPrimary   = juce::Colour (0xffedf2f7);
    const juce::Colour kTextMuted     = juce::Colour (0xff8c98ad);
    const juce::Colour kGlobalAccent  = juce::Colour (0xffa8b8d0);

    const std::array<juce::Colour, 3> kBandAccents {{
        juce::Colour (0xffe89b48), // Low  (Amber)
        juce::Colour (0xff4ecdc4), // Mid  (Teal)
        juce::Colour (0xff7c8cff)  // High (Periwinkle)
    }};

    constexpr std::array<const char*, 3> kBandTitles { "LOW", "MID", "HIGH" };

    juce::String formatFreqLabel (float hz)
    {
        if (hz >= 1000.0f)
            return juce::String (hz / 1000.0f, 2) + " kHz";

        return juce::String (juce::roundToInt (hz)) + " Hz";
    }
}

//==============================================================================
// StudioLookAndFeel
//==============================================================================

MultibandChorusAudioProcessorEditor::StudioLookAndFeel::StudioLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId,       kTextPrimary);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff10131a));
    setColour (juce::Slider::textBoxOutlineColourId,    kBorderColor);
    setColour (juce::Label::textColourId,               kTextMuted);
}

void MultibandChorusAudioProcessorEditor::StudioLookAndFeel::drawRotarySlider (
    juce::Graphics& g, int x, int y, int width, int height,
    float sliderPos, float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                                static_cast<float> (width), static_cast<float> (height)).reduced (4.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    if (radius <= 4.0f)
        return;

    const auto centre = bounds.getCentre();
    const float arcRadius = radius - 3.0f;
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);

    // Track arc
    juce::Path trackArc;
    trackArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                            rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (0xff273040));
    g.strokePath (trackArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Inner dial face
    g.setColour (juce::Colour (0xff151a23));
    g.fillEllipse (centre.x - arcRadius + 4.0f, centre.y - arcRadius + 4.0f,
                   (arcRadius - 4.0f) * 2.0f, (arcRadius - 4.0f) * 2.0f);

    // Value arc
    if (sliderPos > 0.001f)
    {
        juce::Path valueArc;
        valueArc.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                rotaryStartAngle, angle, true);
        g.setColour (accent);
        g.strokePath (valueArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Pointer tick
    juce::Path pointer;
    const float pointerLen = arcRadius * 0.55f;
    pointer.addRoundedRectangle (-1.4f, -arcRadius + 4.0f, 2.8f, pointerLen, 1.4f);
    pointer.applyTransform (juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    g.setColour (kTextPrimary);
    g.fillPath (pointer);
}

void MultibandChorusAudioProcessorEditor::StudioLookAndFeel::drawToggleButton (
    juce::Graphics& g, juce::ToggleButton& button,
    bool shouldDrawButtonAsHighlighted, bool)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced (1.0f);
    const bool isOn = button.getToggleState();

    const juce::Colour bg = isOn ? juce::Colour (0xff7f2d38) : juce::Colour (0xff212836);
    const juce::Colour border = isOn ? juce::Colour (0xffe05a6b)
                                     : (shouldDrawButtonAsHighlighted ? kTextMuted : kBorderColor);

    g.setColour (bg);
    g.fillRoundedRectangle (bounds, 4.0f);

    g.setColour (border);
    g.drawRoundedRectangle (bounds, 4.0f, 1.0f);

    g.setColour (isOn ? kTextPrimary : kTextMuted);
    g.setFont (juce::Font (juce::FontOptions (11.5f).withStyle ("Bold")));
    g.drawFittedText (button.getButtonText(), bounds.toNearestInt(), juce::Justification::centred, 1);
}

//==============================================================================
// CrossoverVisualizer
//==============================================================================

MultibandChorusAudioProcessorEditor::CrossoverVisualizer::CrossoverVisualizer (
    juce::AudioProcessorValueTreeState& apvts)
{
    if (auto* p = apvts.getParameter (ParamIDs::lowMidFreq))
    {
        lowMidAttachment = std::make_unique<juce::ParameterAttachment> (
            *p,
            [this] (float newValue)
            {
                lowMidHz = newValue;
                repaint();
            });
        lowMidAttachment->sendInitialUpdate();
    }

    if (auto* p = apvts.getParameter (ParamIDs::midHighFreq))
    {
        midHighAttachment = std::make_unique<juce::ParameterAttachment> (
            *p,
            [this] (float newValue)
            {
                midHighHz = newValue;
                repaint();
            });
        midHighAttachment->sendInitialUpdate();
    }

    for (size_t b = 0; b < 3; ++b)
    {
        if (auto* p = apvts.getParameter (ParamIDs::bandParamId (b, "bypass")))
        {
            bypassAttachments[b] = std::make_unique<juce::ParameterAttachment> (
                *p,
                [this, b] (float newValue)
                {
                    bandBypassed[b] = (newValue >= 0.5f);
                    repaint();
                });
            bypassAttachments[b]->sendInitialUpdate();
        }
    }
}

juce::Rectangle<float> MultibandChorusAudioProcessorEditor::CrossoverVisualizer::getPlotBounds() const
{
    return getLocalBounds().toFloat().reduced (10.0f, 8.0f);
}

float MultibandChorusAudioProcessorEditor::CrossoverVisualizer::freqToX (
    float freqHz, juce::Rectangle<float> plot) const
{
    const float clamped = std::clamp (freqHz, 20.0f, 20000.0f);
    const float norm = std::log10 (clamped / 20.0f) / 3.0f; // log10(20000/20) = 3.0
    return plot.getX() + norm * plot.getWidth();
}

float MultibandChorusAudioProcessorEditor::CrossoverVisualizer::xToFreq (
    float x, juce::Rectangle<float> plot) const
{
    const float norm = std::clamp ((x - plot.getX()) / std::max (plot.getWidth(), 1.0f), 0.0f, 1.0f);
    return 20.0f * std::pow (10.0f, norm * 3.0f);
}

MultibandChorusAudioProcessorEditor::CrossoverVisualizer::DragHandle
MultibandChorusAudioProcessorEditor::CrossoverVisualizer::hitTestHandle (juce::Point<float> pos) const
{
    const auto plot = getPlotBounds();
    if (! plot.expanded (8.0f, 4.0f).contains (pos))
        return DragHandle::none;

    const float x1 = freqToX (lowMidHz, plot);
    const float x2 = freqToX (midHighHz, plot);

    const float d1 = std::abs (pos.x - x1);
    const float d2 = std::abs (pos.x - x2);
    constexpr float hitRadius = 11.0f;

    if (d1 <= hitRadius && d1 <= d2)
        return DragHandle::lowMid;
    if (d2 <= hitRadius)
        return DragHandle::midHigh;

    return DragHandle::none;
}

void MultibandChorusAudioProcessorEditor::CrossoverVisualizer::paint (juce::Graphics& g)
{
    const auto outer = getLocalBounds().toFloat();
    g.setColour (kPanelColor);
    g.fillRoundedRectangle (outer, 8.0f);
    g.setColour (kBorderColor);
    g.drawRoundedRectangle (outer.reduced (0.5f), 8.0f, 1.0f);

    const auto plot = getPlotBounds();
    const auto freqArea = plot.withTrimmedBottom (18.0f);

    const float x1 = freqToX (lowMidHz, freqArea);
    const float x2 = freqToX (midHighHz, freqArea);

    // Band region fills
    const std::array<juce::Rectangle<float>, 3> regions {{
        juce::Rectangle<float> (freqArea.getX(), freqArea.getY(), std::max (0.0f, x1 - freqArea.getX()), freqArea.getHeight()),
        juce::Rectangle<float> (x1, freqArea.getY(), std::max (0.0f, x2 - x1), freqArea.getHeight()),
        juce::Rectangle<float> (x2, freqArea.getY(), std::max (0.0f, freqArea.getRight() - x2), freqArea.getHeight())
    }};

    for (size_t b = 0; b < 3; ++b)
    {
        const float alpha = bandBypassed[b] ? 0.05f : 0.17f;
        g.setColour (kBandAccents[b].withAlpha (alpha));
        g.fillRoundedRectangle (regions[b].reduced (1.0f, 0.0f), 4.0f);

        if (regions[b].getWidth() > 36.0f)
        {
            g.setColour (kBandAccents[b].withAlpha (bandBypassed[b] ? 0.4f : 0.9f));
            g.setFont (juce::Font (juce::FontOptions (11.5f).withStyle ("Bold")));
            const juce::String label = bandBypassed[b]
                ? juce::String (kBandTitles[b]) + " (BYP)"
                : juce::String (kBandTitles[b]);
            g.drawFittedText (label, regions[b].toNearestInt(), juce::Justification::centred, 1);
        }
    }

    // Logarithmic frequency grid
    constexpr std::array<std::pair<float, const char*>, 8> ticks {{
        {    50.0f, "50" },
        {   100.0f, "100" },
        {   250.0f, "250" },
        {   500.0f, "500" },
        {  1000.0f, "1k" },
        {  2500.0f, "2.5k" },
        {  5000.0f, "5k" },
        { 10000.0f, "10k" }
    }};

    g.setFont (juce::Font (juce::FontOptions (10.5f)));
    for (const auto& [freq, text] : ticks)
    {
        const float tx = freqToX (freq, freqArea);
        g.setColour (juce::Colour (0x26ffffff));
        g.drawVerticalLine (juce::roundToInt (tx), freqArea.getY(), freqArea.getBottom());

        g.setColour (kTextMuted);
        g.drawText (text, juce::roundToInt (tx) - 18, juce::roundToInt (freqArea.getBottom()) + 2,
                    36, 14, juce::Justification::centred, false);
    }

    // Crossover handles & readout pills
    auto drawHandle = [&] (float hx, float freqHz, juce::Colour col, bool highlighted, bool pillOnLeft)
    {
        if (highlighted)
        {
            g.setColour (col.withAlpha (0.25f));
            g.fillRect (hx - 4.0f, freqArea.getY(), 8.0f, freqArea.getHeight());
        }

        g.setColour (highlighted ? kTextPrimary : col);
        g.fillRect (hx - 1.25f, freqArea.getY(), 2.5f, freqArea.getHeight());

        const float pillW = 62.0f;
        const float pillH = 18.0f;
        float pillX = pillOnLeft ? (hx - pillW - 5.0f) : (hx + 5.0f);
        pillX = std::clamp (pillX, freqArea.getX() + 2.0f, freqArea.getRight() - pillW - 2.0f);
        const float pillY = freqArea.getY() + 4.0f;

        const juce::Rectangle<float> pillRect (pillX, pillY, pillW, pillH);
        g.setColour (juce::Colour (0xe610141c));
        g.fillRoundedRectangle (pillRect, 4.0f);
        g.setColour (col.withAlpha (0.85f));
        g.drawRoundedRectangle (pillRect, 4.0f, 1.0f);

        g.setColour (kTextPrimary);
        g.setFont (juce::Font (juce::FontOptions (10.5f).withStyle ("Bold")));
        g.drawFittedText (formatFreqLabel (freqHz), pillRect.toNearestInt(), juce::Justification::centred, 1);
    };

    drawHandle (x1, lowMidHz,  kBandAccents[0],
                activeHandle == DragHandle::lowMid || hoveredHandle == DragHandle::lowMid, false);
    drawHandle (x2, midHighHz, kBandAccents[2],
                activeHandle == DragHandle::midHigh || hoveredHandle == DragHandle::midHigh, true);
}

void MultibandChorusAudioProcessorEditor::CrossoverVisualizer::mouseMove (const juce::MouseEvent& e)
{
    const auto hit = hitTestHandle (e.position);
    if (hit != hoveredHandle)
    {
        hoveredHandle = hit;
        setMouseCursor (hit != DragHandle::none ? juce::MouseCursor::LeftRightResizeCursor
                                                : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void MultibandChorusAudioProcessorEditor::CrossoverVisualizer::mouseExit (const juce::MouseEvent&)
{
    if (hoveredHandle != DragHandle::none)
    {
        hoveredHandle = DragHandle::none;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void MultibandChorusAudioProcessorEditor::CrossoverVisualizer::mouseDown (const juce::MouseEvent& e)
{
    activeHandle = hitTestHandle (e.position);

    if (activeHandle == DragHandle::lowMid && lowMidAttachment != nullptr)
        lowMidAttachment->beginGesture();
    else if (activeHandle == DragHandle::midHigh && midHighAttachment != nullptr)
        midHighAttachment->beginGesture();

    repaint();
}

void MultibandChorusAudioProcessorEditor::CrossoverVisualizer::mouseDrag (const juce::MouseEvent& e)
{
    if (activeHandle == DragHandle::none)
        return;

    const auto plot = getPlotBounds().withTrimmedBottom (18.0f);
    const float rawFreq = xToFreq (e.position.x, plot);

    if (activeHandle == DragHandle::lowMid && lowMidAttachment != nullptr)
    {
        const float maxAllowed = std::min (1000.0f, midHighHz - 20.0f);
        const float clamped = std::clamp (rawFreq, 40.0f, std::max (40.0f, maxAllowed));
        lowMidAttachment->setValueAsPartOfGesture (clamped);
    }
    else if (activeHandle == DragHandle::midHigh && midHighAttachment != nullptr)
    {
        const float minAllowed = std::max (500.0f, lowMidHz + 20.0f);
        const float clamped = std::clamp (rawFreq, std::min (12000.0f, minAllowed), 12000.0f);
        midHighAttachment->setValueAsPartOfGesture (clamped);
    }
}

void MultibandChorusAudioProcessorEditor::CrossoverVisualizer::mouseUp (const juce::MouseEvent&)
{
    if (activeHandle == DragHandle::lowMid && lowMidAttachment != nullptr)
        lowMidAttachment->endGesture();
    else if (activeHandle == DragHandle::midHigh && midHighAttachment != nullptr)
        midHighAttachment->endGesture();

    activeHandle = DragHandle::none;
    repaint();
}

//==============================================================================
// MultibandChorusAudioProcessorEditor
//==============================================================================

MultibandChorusAudioProcessorEditor::MultibandChorusAudioProcessorEditor (MultibandChorusAudioProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      crossoverVisualizer (p.getAPVTS())
{
    setLookAndFeel (&lookAndFeel);

    auto& apvts = audioProcessor.getAPVTS();

    addAndMakeVisible (crossoverVisualizer);

    configureKnob (globalMixSlider,  globalMixLabel,  "Dry/Wet", " %",  kGlobalAccent);
    configureKnob (outputGainSlider, outputGainLabel, "Output",  " dB", kGlobalAccent);

    globalMixAttachment  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, ParamIDs::globalMix, globalMixSlider);
    outputGainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        apvts, ParamIDs::outputGain, outputGainSlider);

    for (size_t b = 0; b < MultibandChorusAudioProcessor::numBands; ++b)
    {
        auto& band = bands[b];
        const auto accent = kBandAccents[b];

        band.titleLabel.setText (kBandTitles[b], juce::dontSendNotification);
        band.titleLabel.setFont (juce::Font (juce::FontOptions (14.0f).withStyle ("Bold")));
        band.titleLabel.setColour (juce::Label::textColourId, accent);
        band.titleLabel.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (band.titleLabel);

        band.bypassButton.setClickingTogglesState (true);
        addAndMakeVisible (band.bypassButton);

        configureKnob (band.rateSlider,     band.rateLabel,     "Rate",     " Hz", accent);
        configureKnob (band.depthSlider,    band.depthLabel,    "Depth",    " %",  accent);
        configureKnob (band.delaySlider,    band.delayLabel,    "Delay",    " ms", accent);
        configureKnob (band.feedbackSlider, band.feedbackLabel, "Feedback", " %",  accent);
        configureKnob (band.widthSlider,    band.widthLabel,    "Width",    " %",  accent);
        configureKnob (band.mixSlider,      band.mixLabel,      "Mix",      " %",  accent);

        band.bypassAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            apvts, ParamIDs::bandParamId (b, "bypass"),   band.bypassButton);
        band.rateAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            apvts, ParamIDs::bandParamId (b, "rate"),     band.rateSlider);
        band.depthAttachment    = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            apvts, ParamIDs::bandParamId (b, "depth"),    band.depthSlider);
        band.delayAttachment    = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            apvts, ParamIDs::bandParamId (b, "delay"),    band.delaySlider);
        band.feedbackAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            apvts, ParamIDs::bandParamId (b, "feedback"), band.feedbackSlider);
        band.widthAttachment    = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            apvts, ParamIDs::bandParamId (b, "width"),    band.widthSlider);
        band.mixAttachment      = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            apvts, ParamIDs::bandParamId (b, "mix"),      band.mixSlider);
    }

    setResizable (true, true);
    setResizeLimits (720, 440, 1280, 820);
    setSize (860, 540);
}

MultibandChorusAudioProcessorEditor::~MultibandChorusAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

void MultibandChorusAudioProcessorEditor::configureKnob (
    juce::Slider& slider, juce::Label& label,
    const juce::String& name, const juce::String& suffix, juce::Colour accent)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 18);
    slider.setTextValueSuffix (suffix);
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    addAndMakeVisible (slider);

    label.setText (name, juce::dontSendNotification);
    label.setFont (juce::Font (juce::FontOptions (11.5f)));
    label.setColour (juce::Label::textColourId, kTextMuted);
    label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (label);
}

void MultibandChorusAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBgColor);

    // Header title
    g.setColour (kTextPrimary);
    g.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));
    g.drawText ("MULTIBAND CHORUS", 16, 10, 240, 22, juce::Justification::centredLeft);

    g.setColour (kTextMuted);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ("LR4 3-Band Stereo Modulator", 190, 12, 240, 20, juce::Justification::centredLeft);

    // Band cards
    for (size_t b = 0; b < MultibandChorusAudioProcessor::numBands; ++b)
    {
        const auto card = bandCardBounds[b].toFloat();
        if (card.isEmpty())
            continue;

        g.setColour (kPanelColor);
        g.fillRoundedRectangle (card, 8.0f);

        g.setColour (kBorderColor);
        g.drawRoundedRectangle (card.reduced (0.5f), 8.0f, 1.0f);

        // Top accent bar
        g.setColour (kBandAccents[b]);
        g.fillRoundedRectangle (card.getX() + 10.0f, card.getY() + 1.0f,
                                card.getWidth() - 20.0f, 3.0f, 1.5f);
    }
}

void MultibandChorusAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (14);
    area.removeFromTop (24); // Header title space

    // Top row: Crossover visualizer (left) + Global controls (right)
    auto topRow = area.removeFromTop (122);
    auto globalArea = topRow.removeFromRight (196);
    topRow.removeFromRight (12);
    crossoverVisualizer.setBounds (topRow);

    const int globalKnobW = globalArea.getWidth() / 2;
    auto placeKnob = [] (juce::Rectangle<int> cell, juce::Slider& slider, juce::Label& label)
    {
        label.setBounds (cell.removeFromTop (16));
        slider.setBounds (cell);
    };

    placeKnob (globalArea.removeFromLeft (globalKnobW), globalMixSlider, globalMixLabel);
    placeKnob (globalArea, outputGainSlider, outputGainLabel);

    area.removeFromTop (12);

    // Bottom row: 3 side-by-side band columns
    constexpr int gap = 12;
    const int cardW = (area.getWidth() - gap * 2) / 3;

    for (size_t b = 0; b < MultibandChorusAudioProcessor::numBands; ++b)
    {
        auto card = (b < 2) ? area.removeFromLeft (cardW) : area;
        if (b < 2)
            area.removeFromLeft (gap);

        bandCardBounds[b] = card;

        auto inner = card.reduced (10, 10);
        auto header = inner.removeFromTop (24);
        bands[b].bypassButton.setBounds (header.removeFromRight (64).reduced (0, 1));
        bands[b].titleLabel.setBounds (header);

        inner.removeFromTop (6);

        const int rowH = inner.getHeight() / 3;
        const int colW = inner.getWidth() / 2;

        auto layoutRow = [&] (juce::Rectangle<int> row,
                              juce::Slider& s1, juce::Label& l1,
                              juce::Slider& s2, juce::Label& l2)
        {
            placeKnob (row.removeFromLeft (colW).reduced (2), s1, l1);
            placeKnob (row.reduced (2), s2, l2);
        };

        layoutRow (inner.removeFromTop (rowH), bands[b].rateSlider,     bands[b].rateLabel,
                                               bands[b].depthSlider,    bands[b].depthLabel);
        layoutRow (inner.removeFromTop (rowH), bands[b].delaySlider,    bands[b].delayLabel,
                                               bands[b].feedbackSlider, bands[b].feedbackLabel);
        layoutRow (inner,                      bands[b].widthSlider,    bands[b].widthLabel,
                                               bands[b].mixSlider,      bands[b].mixLabel);
    }
}
