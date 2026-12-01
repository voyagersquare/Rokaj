#pragma once

#include "PluginProcessor.h"
#include "ui/ChromaticKeyboardComponent.h"
#include "ui/ExportDialogComponent.h"
#include "ui/FilePluginBrowserComponent.h"
#include "ui/MixerViewComponent.h"
#include "ui/PadGridComponent.h"
#include "ui/PerformViewComponent.h"
#include "ui/PianoRollViewComponent.h"
#include "ui/RokajLookAndFeel.h"
#include "ui/SequencerViewComponent.h"
#include "ui/WaveformEditorComponent.h"

#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class RokajAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                        public juce::DragAndDropContainer,
                                        private juce::Timer
{
public:
    explicit RokajAudioProcessorEditor(RokajAudioProcessor& processor);
    ~RokajAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void parentHierarchyChanged() override;

    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

    // Standard File Menu actions (invoked from top File menu bar or Ctrl+N/O/S shortcuts)
    void triggerNewProject();
    void openLoadProjectDialog();
    void openSaveProjectDialog();
    void showExportMenu();
    void refreshAllViews();

private:
    enum class TabMode
    {
        Sample,
        Sequence,
        PianoRoll,
        Mixer,
        Perform
    };

    void timerCallback() override;
    void setActiveTab(TabMode mode);
    void selectBank(std::size_t bank);
    void toggleRecordToPad(std::size_t padIndex, rokaj::dsp::RecordSource source);
    void openLoadSampleForSelectedPad();
    void syncRackAndMacros();

    void setupMacroKnob(juce::Slider& slider, juce::Label& label, const juce::String& title, double minVal, double maxVal, double step, juce::Colour haloCol);

    RokajAudioProcessor& processor_;
    rokaj::ui::RokajLookAndFeel lookAndFeel_;
    TabMode activeTab_ = TabMode::Sample;
    bool suppressMacroCallbacks_ = false;

    // Top Right Tab Dock (5 Structure-style beveled tabs)
    juce::TextButton sampleTabBtn_ { "SAMPLE" };
    juce::TextButton sequenceTabBtn_ { "SEQUENCE" };
    juce::TextButton pianoRollTabBtn_ { "PIANO ROLL" };
    juce::TextButton mixerTabBtn_ { "MIXER" };
    juce::TextButton performTabBtn_ { "PERFORM" };

    // Left Rack: Bank bar
    std::array<juce::TextButton, rokaj::dsp::kNumBanks> bankButtons_;
    juce::TextButton swapModeButton_ { "SWAP" };

    // Left Rack Module 1: Selected Pad Strip (Structure 2 silver patch card)
    juce::TextButton rackSoloBtn_ { "S" };
    juce::TextButton rackMuteBtn_ { "M" };
    juce::TextButton rackLoadBtn_ { "LOAD" };
    juce::Slider rackPadVolSlider_;
    juce::Slider rackPadPanSlider_;

    // Custom vector Metronome icon toggle button
    class MetronomeIconButton final : public juce::Button
    {
    public:
        MetronomeIconButton() : Button("Metronome")
        {
            setClickingTogglesState(true);
            setTooltip("Metronome (Click Track)");
        }

        void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    };

    // Left Rack Module 2: Transport & Recorder Controls (Save/Load/Export/New moved to top File menu)
    juce::TextButton playButton_ { "PLAY" };
    juce::TextButton transportLoopButton_ { "LOOP" };
    juce::TextButton seqRecButton_ { "REC SEQ" };
    MetronomeIconButton metroButton_;
    juce::Slider bpmSlider_;
    juce::ComboBox quantizeCombo_;

    juce::ComboBox recSourceCombo_;
    juce::TextButton recPadButton_ { "REC PAD" };

    // Left Rack Bottom: MIDI Keys mode toggle
    juce::TextButton chromaticToggle_ { "MIDI -> KEYS" };

    // Bottom Structure 2 Hardware Macro Knob Deck (7 Glowing Knobs)
    juce::Slider macroBassSlider_;
    juce::Slider macroTrebleSlider_;
    juce::Slider macroCutoffSlider_;
    juce::Slider macroDirtSlider_;
    juce::Slider macroAttackSlider_;
    juce::Slider macroDecaySlider_;
    juce::Slider macroMasterSlider_;

    juce::Label macroBassLabel_;
    juce::Label macroTrebleLabel_;
    juce::Label macroCutoffLabel_;
    juce::Label macroDirtLabel_;
    juce::Label macroAttackLabel_;
    juce::Label macroDecayLabel_;
    juce::Label macroMasterLabel_;

    // Central LCD Subviews + Always-visible Bottom 3-Octave Piano Keyboard + Left Rack File/Plugin Browser
    rokaj::ui::FilePluginBrowserComponent fileBrowser_;
    rokaj::ui::PadGridComponent padGrid_;
    rokaj::ui::WaveformEditorComponent waveformEditor_;
    rokaj::ui::ChromaticKeyboardComponent chromaticKeyboard_;
    rokaj::ui::SequencerViewComponent sequencerView_;
    rokaj::ui::PianoRollViewComponent pianoRollView_;
    rokaj::ui::MixerViewComponent mixerView_;
    rokaj::ui::PerformViewComponent performView_;

    // Layout geometry rectangles for Structure 2 hardware rendering
    juce::Rectangle<int> leftRackBounds_;
    juce::Rectangle<int> leftBankBarBounds_;
    juce::Rectangle<int> rackSlot1Bounds_;
    juce::Rectangle<int> rackSlot2Bounds_;
    juce::Rectangle<int> rackMeshBounds_;
    juce::Rectangle<int> rackStatusBounds_;

    juce::Rectangle<int> rightTopBarBounds_;
    juce::Rectangle<int> tabDockBounds_;
    juce::Rectangle<int> lcdBezelOuterBounds_;
    juce::Rectangle<int> lcdScreenBounds_;
    juce::Rectangle<int> lcdSlotGrooveBounds_;
    juce::Rectangle<int> knobDeckBounds_;
    juce::Rectangle<int> keyboardBounds_;

    juce::Rectangle<int> masterMeterBounds_;
    juce::Rectangle<int> inputMeterBounds_;
    float meterL_ = 0.0f;
    float meterR_ = 0.0f;
    float meterIn_ = 0.0f;
    std::size_t lastSyncedPad_ = 0;

    std::array<bool, rokaj::dsp::kPadsPerBank> heldKeyPads_ {};
    std::unique_ptr<juce::FileChooser> fileChooser_;
    juce::Component::SafePointer<juce::DialogWindow> exportDialogWindow_;
    juce::Image rokajIconImg_;
    juce::Image rokajWordmarkImg_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RokajAudioProcessorEditor)
};
