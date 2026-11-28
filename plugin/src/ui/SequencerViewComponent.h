#pragma once

#include "../PluginProcessor.h"

#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace rokaj::ui
{

class SequencerViewComponent final : public juce::Component
{
public:
    explicit SequencerViewComponent(RokajAudioProcessor& processor);

    std::function<void()> onPatternModified;

    void syncFromProcessor();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    static constexpr int kStepsPerBar = 16;

    [[nodiscard]] juce::Rectangle<int> getGridArea() const noexcept { return gridBounds_; }

    RokajAudioProcessor& processor_;
    int visibleBarPage_ = 0;
    juce::Rectangle<int> gridBounds_;

    std::array<juce::TextButton, rokaj::dsp::kNumPatterns> patternButtons_;
    juce::Label barsLabel_;
    juce::ComboBox barsCombo_;
    juce::Label pageLabel_;
    juce::TextButton prevBarButton_ { "<" };
    juce::TextButton nextBarButton_ { ">" };

    juce::Label swingLabel_;
    juce::Slider swingSlider_;

    juce::TextButton clearPatternButton_ { "Clear" };
    juce::TextButton copyNextButton_ { "Copy -> Next" };
    juce::TextButton bounceButton_ { "Bounce to Pad" };
};

} // namespace rokaj::ui
