#pragma once

#include "../PluginProcessor.h"

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace rokaj::ui
{

class WaveformEditorComponent final : public juce::Component
{
public:
    explicit WaveformEditorComponent(RokajAudioProcessor& processor);

    std::function<void()> onPadModified;

    void syncFromSelectedPad();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

private:
    enum class DragHandle
    {
        None,
        Start,
        End
    };

    void setupKnob(juce::Slider& slider, juce::Label& label, const juce::String& title, double minVal, double maxVal, double step, const juce::String& suffix);
    void pushSettingsToProcessor();
    [[nodiscard]] juce::Rectangle<float> getWaveformArea() const noexcept;

    RokajAudioProcessor& processor_;
    bool suppressCallbacks_ = false;
    DragHandle activeHandle_ = DragHandle::None;
    juce::Rectangle<int> waveformBounds_;

    juce::Label titleLabel_;
    juce::Label infoLabel_;

    juce::TextButton loadButton_ { "Load..." };
    juce::TextButton cropButton_ { "Crop" };
    juce::TextButton normalizeButton_ { "Norm" };
    juce::TextButton clearButton_ { "Clear" };

    juce::Slider gainSlider_;
    juce::Slider pitchSlider_;
    juce::Slider panSlider_;
    juce::Slider attackSlider_;
    juce::Slider releaseSlider_;

    juce::Label gainLabel_;
    juce::Label pitchLabel_;
    juce::Label panLabel_;
    juce::Label attackLabel_;
    juce::Label releaseLabel_;

    juce::TextButton oneShotButton_ { "1-SHOT" };
    juce::TextButton loopButton_ { "LOOP" };
    juce::TextButton reverseButton_ { "REV" };
    juce::Label chokeLabel_;
    juce::ComboBox chokeCombo_;

    std::unique_ptr<juce::FileChooser> fileChooser_;
};

} // namespace rokaj::ui
