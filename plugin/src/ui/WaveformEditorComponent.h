#pragma once

#include "../PluginProcessor.h"
#include "rokaj/dsp/SampleSlicer.h"

#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace rokaj::ui
{

class WaveformEditorComponent final : public juce::Component,
                                      public juce::DragAndDropTarget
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
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

    // juce::DragAndDropTarget (per-pad 4 FX slots + sample/VSTi drop on waveform)
    bool isInterestedInDragSource(const SourceDetails& dragSourceDetails) override;
    void itemDragMove(const SourceDetails& dragSourceDetails) override;
    void itemDragExit(const SourceDetails& dragSourceDetails) override;
    void itemDropped(const SourceDetails& dragSourceDetails) override;

private:
    enum class DragHandle
    {
        None,
        Start,
        End,
        PanView
    };

    void setupKnob(juce::Slider& slider, juce::Label& label, const juce::String& title, double minVal, double maxVal, double step, const juce::String& suffix);
    void pushSettingsToProcessor();
    void setZoom(float newZoom, float anchorNormalized);
    void focusViewOnPadSlice(const rokaj::dsp::PadSettings& s);
    void runAutoChopTransient();
    void showSliceMenu();
    void showColorMenu();
    void showInstrumentSlotMenu(std::size_t padIndex, juce::Point<int> screenPos);
    void showFxSlotMenu(std::size_t padIndex, std::size_t slotIndex, juce::Point<int> screenPos);
    [[nodiscard]] int getFxSlotAtPosition(juce::Point<int> pos) const noexcept;
    [[nodiscard]] juce::Rectangle<float> getWaveformArea() const noexcept;
    [[nodiscard]] float normToScreenX(float norm, const juce::Rectangle<float>& wf) const noexcept;
    [[nodiscard]] float screenXToNorm(float x, const juce::Rectangle<float>& wf) const noexcept;

    RokajAudioProcessor& processor_;
    bool suppressCallbacks_ = false;
    std::size_t lastSyncedPad_ = static_cast<std::size_t>(-1);
    DragHandle activeHandle_ = DragHandle::None;
    float panDragStartX_ = 0.0f;
    float panDragStartView_ = 0.0f;
    float zoom_ = 1.0f;
    float viewStart_ = 0.0f;

    std::vector<rokaj::dsp::SliceRange> previewSlices_;
    juce::Rectangle<int> waveformBounds_;
    juce::Rectangle<int> fxRackBounds_;
    juce::Rectangle<int> instSlotBounds_;
    std::array<juce::Rectangle<int>, rokaj::dsp::kFxSlotsPerPad> fxSlotBounds_ {};
    int dragHoverFxSlot_ = -1;
    bool dragHoverInstSlot_ = false;
    bool dragHoverWaveform_ = false;

    juce::Label titleLabel_;
    juce::Label infoLabel_;
    juce::TextButton colorButton_ { "" };

    juce::TextButton loadButton_ { "Load" };
    juce::TextButton cropButton_ { "Crop" };
    juce::TextButton normalizeButton_ { "Norm" };
    juce::TextButton clearButton_ { "Clear" };
    juce::TextButton zoomOutButton_ { "-" };
    juce::TextButton zoomFitButton_ { "Fit" };
    juce::TextButton zoomInButton_ { "+" };

    // Auto-Chop / Slicing bar
    juce::TextButton autoChopButton_ { "Auto-Chop" };
    juce::TextButton sliceGridButton_ { "Slice..." };
    juce::TextButton applySlicesButton_ { "To Pads" };
    juce::Slider chopSensSlider_;

    // 3 Pad Knobs (Attack/Release removed because they live in the bottom Macro Deck)
    juce::Slider gainSlider_;
    juce::Slider pitchSlider_;
    juce::Slider panSlider_;

    juce::Label gainLabel_;
    juce::Label pitchLabel_;
    juce::Label panLabel_;

    juce::TextButton oneShotButton_ { "1-SHOT" };
    juce::TextButton loopButton_ { "LOOP" };
    juce::TextButton reverseButton_ { "REV" };
    juce::TextButton stretchButton_ { "STRETCH" };
    juce::ComboBox stretchModeCombo_;
    juce::ComboBox stretchBeatsCombo_;
    juce::ComboBox chokeCombo_;

    std::unique_ptr<juce::FileChooser> fileChooser_;
};

} // namespace rokaj::ui
