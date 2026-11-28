#pragma once

#include "PluginProcessor.h"
#include "ui/ChromaticKeyboardComponent.h"
#include "ui/MixerViewComponent.h"
#include "ui/PadGridComponent.h"
#include "ui/PerformViewComponent.h"
#include "ui/RokajLookAndFeel.h"
#include "ui/SequencerViewComponent.h"
#include "ui/WaveformEditorComponent.h"

#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class RokajAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                        private juce::Timer
{
public:
    explicit RokajAudioProcessorEditor(RokajAudioProcessor& processor);
    ~RokajAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

private:
    enum class TabMode
    {
        Sample,
        Sequence,
        Mixer,
        Perform
    };

    void timerCallback() override;
    void setActiveTab(TabMode mode);
    void selectBank(std::size_t bank);
    void toggleRecordToPad(std::size_t padIndex, rokaj::dsp::RecordSource source);
    void showExportMenu();
    void openSaveProjectDialog();
    void openLoadProjectDialog();
    void refreshAllViews();

    RokajAudioProcessor& processor_;
    rokaj::ui::RokajLookAndFeel lookAndFeel_;
    TabMode activeTab_ = TabMode::Sample;

    // Header / 4 Mode tabs
    juce::TextButton sampleTabBtn_ { "SAMPLE" };
    juce::TextButton sequenceTabBtn_ { "SEQUENCE" };
    juce::TextButton mixerTabBtn_ { "MIXER" };
    juce::TextButton performTabBtn_ { "PERFORM" };

    // Transport controls
    juce::TextButton playButton_ { "PLAY" };
    juce::TextButton seqRecButton_ { "REC SEQ" };
    juce::TextButton metroButton_ { "METRO" };
    juce::Slider bpmSlider_;
    juce::ComboBox quantizeCombo_;
    juce::Slider masterSlider_;

    // File / Project buttons
    juce::TextButton saveButton_ { "Save" };
    juce::TextButton loadButton_ { "Load" };
    juce::TextButton exportButton_ { "Export" };
    juce::TextButton demoKitButton_ { "Demo" };

    // Sample view controls (Banks + Swap + Record + Chromatic toggle)
    std::array<juce::TextButton, rokaj::dsp::kNumBanks> bankButtons_;
    juce::TextButton swapModeButton_ { "SWAP" };
    juce::ComboBox recSourceCombo_;
    juce::TextButton recPadButton_ { "REC PAD" };
    juce::TextButton chromaticToggle_ { "KEYS" };

    // Main subviews
    rokaj::ui::PadGridComponent padGrid_;
    rokaj::ui::WaveformEditorComponent waveformEditor_;
    rokaj::ui::ChromaticKeyboardComponent chromaticKeyboard_;
    rokaj::ui::SequencerViewComponent sequencerView_;
    rokaj::ui::MixerViewComponent mixerView_;
    rokaj::ui::PerformViewComponent performView_;

    juce::Rectangle<int> masterMeterBounds_;
    juce::Rectangle<int> inputMeterBounds_;
    float meterL_ = 0.0f;
    float meterR_ = 0.0f;
    float meterIn_ = 0.0f;

    std::array<bool, rokaj::dsp::kPadsPerBank> heldKeyPads_ {};
    std::unique_ptr<juce::FileChooser> fileChooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RokajAudioProcessorEditor)
};
