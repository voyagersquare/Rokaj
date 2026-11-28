#pragma once

#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class RokajAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit RokajAudioProcessorEditor(RokajAudioProcessor& processor);
    ~RokajAudioProcessorEditor() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void configureRotarySlider(juce::Slider& slider, juce::Label& label, const juce::String& text);

    RokajAudioProcessor& processor_;

    juce::Slider inputGainSlider_;
    juce::Slider driveSlider_;
    juce::Slider mixSlider_;
    juce::Slider outputGainSlider_;

    juce::Label inputGainLabel_;
    juce::Label driveLabel_;
    juce::Label mixLabel_;
    juce::Label outputGainLabel_;

    juce::ToggleButton bypassButton_ { "Bypass" };

    std::unique_ptr<SliderAttachment> inputGainAttachment_;
    std::unique_ptr<SliderAttachment> driveAttachment_;
    std::unique_ptr<SliderAttachment> mixAttachment_;
    std::unique_ptr<SliderAttachment> outputGainAttachment_;
    std::unique_ptr<ButtonAttachment> bypassAttachment_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RokajAudioProcessorEditor)
};
