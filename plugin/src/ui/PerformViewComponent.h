#pragma once

#include "../PluginProcessor.h"

#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace rokaj::ui
{

class PerformViewComponent final : public juce::Component
{
public:
    explicit PerformViewComponent(RokajAudioProcessor& processor);

    std::function<void()> onRequestResampleToggle;

    void syncFromProcessor();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

private:
    static constexpr std::size_t kNumFxStrips = 5;

    [[nodiscard]] juce::Rectangle<float> getStripBounds(std::size_t idx) const noexcept;
    [[nodiscard]] int getStripAtPosition(juce::Point<int> pos) const noexcept;
    void applyStripDrag(std::size_t idx, float yPos);
    void resetAllFx();

    RokajAudioProcessor& processor_;
    bool latchMode_ = false;
    int activeDragStrip_ = -1;
    juce::Rectangle<int> stripsArea_;

    juce::TextButton holdLatchButton_ { "MODE: HOLD" };
    juce::TextButton resetFxButton_ { "Reset FX" };
    juce::TextButton resampleButton_ { "Resample Live" };

    juce::Label resoLabel_;
    juce::Slider resoSlider_;
    std::array<juce::TextButton, rokaj::dsp::kNumPatterns> patternButtons_;
};

} // namespace rokaj::ui
