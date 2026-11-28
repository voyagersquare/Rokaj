#include "PluginEditor.h"

#include <string>

RokajAudioProcessorEditor::RokajAudioProcessorEditor(RokajAudioProcessor& processor)
    : AudioProcessorEditor(&processor)
    , processor_(processor)
{
    using namespace rokaj::dsp::params;

    configureRotarySlider(inputGainSlider_, inputGainLabel_, "Input (dB)");
    configureRotarySlider(driveSlider_, driveLabel_, "Drive");
    configureRotarySlider(mixSlider_, mixLabel_, "Mix");
    configureRotarySlider(outputGainSlider_, outputGainLabel_, "Output (dB)");

    bypassButton_.setColour(juce::ToggleButton::textColourId, juce::Colour(0xffe6edf3));
    addAndMakeVisible(bypassButton_);

    auto& apvts = processor_.getApvts();
    inputGainAttachment_ = std::make_unique<SliderAttachment>(apvts, std::string(kInputGainDb.id), inputGainSlider_);
    driveAttachment_ = std::make_unique<SliderAttachment>(apvts, std::string(kDrive.id), driveSlider_);
    mixAttachment_ = std::make_unique<SliderAttachment>(apvts, std::string(kMix.id), mixSlider_);
    outputGainAttachment_ = std::make_unique<SliderAttachment>(apvts, std::string(kOutputGainDb.id), outputGainSlider_);
    bypassAttachment_ = std::make_unique<ButtonAttachment>(apvts, std::string(kBypass.id), bypassButton_);

    setSize(520, 260);
}

void RokajAudioProcessorEditor::configureRotarySlider(
    juce::Slider& slider,
    juce::Label& label,
    const juce::String& text)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 78, 22);
    slider.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xfff97316));
    slider.setColour(juce::Slider::thumbColourId, juce::Colour(0xfffdba74));
    slider.setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffe6edf3));
    slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0xff30363d));
    addAndMakeVisible(slider);

    label.setText(text, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setColour(juce::Label::textColourId, juce::Colour(0xffc9d1d9));
    label.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    addAndMakeVisible(label);
}

void RokajAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff11161d));

    auto headerBounds = getLocalBounds().removeFromTop(52);
    g.setColour(juce::Colour(0xff161d26));
    g.fillRect(headerBounds);

    g.setColour(juce::Colour(0xff273240));
    g.drawHorizontalLine(headerBounds.getBottom() - 1, 0.0f, static_cast<float>(getWidth()));

    g.setColour(juce::Colour(0xfff97316));
    g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
    g.drawText("ROKAJ", headerBounds.reduced(20, 0), juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xff8b949e));
    g.setFont(juce::Font(juce::FontOptions(12.0f)));
    g.drawText("C++20 / JUCE 8 Template", headerBounds.reduced(20, 0), juce::Justification::centred);
}

void RokajAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop(52);
    bypassButton_.setBounds(header.removeFromRight(104).reduced(12, 12));

    area.reduce(20, 18);
    const int columnWidth = area.getWidth() / 4;

    auto layoutControl = [&](juce::Slider& slider, juce::Label& label)
    {
        auto col = area.removeFromLeft(columnWidth).reduced(6, 0);
        label.setBounds(col.removeFromTop(24));
        slider.setBounds(col);
    };

    layoutControl(inputGainSlider_, inputGainLabel_);
    layoutControl(driveSlider_, driveLabel_);
    layoutControl(mixSlider_, mixLabel_);
    layoutControl(outputGainSlider_, outputGainLabel_);
}
