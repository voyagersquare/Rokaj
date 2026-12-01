#pragma once

#include "../ArpexAudioPlugin.h"
#include "RokajLookAndFeel.h"

#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace rokaj::ui
{

class ArpexEditorComponent final : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit ArpexEditorComponent(rokaj::host::ArpexAudioPlugin& plugin);
    ~ArpexEditorComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class ArpStepGrid;
    class MiniAuditionKeyboard;
    class FloppySaveButton;

    struct KnobControl
    {
        juce::Slider slider;
        juce::Label label;
    };

    void timerCallback() override;

    void setupRotaryKnob(
        KnobControl& ctrl,
        const juce::String& name,
        double minVal,
        double maxVal,
        double step,
        double skew,
        const juce::String& suffix,
        juce::Colour accentCol,
        std::function<void(double)> onChange);

    void showPresetPopupMenu();
    void updatePresetDisplayText();
    void openSavePresetOverlay();
    void closeSavePresetOverlay();
    void commitSaveUserPreset();
    void syncUiFromPlugin();
    void pushParamsToPlugin();
    void randomizeArpSteps();
    void resetArpSteps();
    void triggerAuditionChord(const std::initializer_list<int>& notes);

    rokaj::host::ArpexAudioPlugin& plugin_;
    RokajLookAndFeel lookAndFeel_;
    rokaj::dsp::ArpexParams params_ {};
    bool suppressCallbacks_ = false;
    int arpPage_ = 0;        // 0 = steps 1..16, 1 = steps 17..32
    int lastPlayheadStep_ = -1;
    bool saveOverlayVisible_ = false;

    // Header bar
    juce::TextButton initSawBtn_    { "INIT" };
    juce::TextButton prevPresetBtn_ { "<" };
    juce::TextButton presetMenuBtn_ { "Default Sawtooth" };
    juce::TextButton nextPresetBtn_ { ">" };
    std::unique_ptr<FloppySaveButton> savePresetBtn_;
    juce::TextButton arpPowerBtn_   { "ARP ON" };
    juce::TextButton latchBtn_      { "LATCH" };
    juce::TextButton panicBtn_      { "PANIC" };

    // Inline Save User Preset overlay controls (non-blocking, Windows AlwaysOnTop-safe)
    juce::TextEditor saveNameEditor_;
    juce::TextButton saveConfirmBtn_ { "Save" };
    juce::TextButton saveCancelBtn_  { "Cancel" };

    // Panel 1: Oscillators & Voicing
    juce::ComboBox osc1WaveCombo_;
    KnobControl osc1Unison_, osc1Detune_, osc1Spread_, osc1Semi_, osc1Level_, osc1Fm_;

    juce::TextButton osc2EnableBtn_ { "OSC 2" };
    juce::ComboBox osc2WaveCombo_;
    KnobControl osc2Unison_, osc2Detune_, osc2Semi_, osc2Level_;
    KnobControl subLevel_, noiseLevel_, glideMs_;
    juce::TextButton monoBtn_ { "MONO" };

    // Panel 2: Filter & Envelopes
    juce::ComboBox filterTypeCombo_;
    KnobControl fltCutoff_, fltRes_, fltEnvAmt_, fltDrive_, fltKeyTrack_;
    KnobControl ampA_, ampD_, ampS_, ampR_;
    KnobControl fltA_, fltD_, fltS_, fltR_;

    // Panel 3: Master FX & Tone
    KnobControl chorusMix_, chorusDepth_;
    KnobControl delayMix_, delayFb_;
    juce::ComboBox delayDivCombo_;
    KnobControl reverbMix_, reverbDecay_;
    KnobControl bassEq_, airEq_, masterGain_;

    // Arpeggiator Toolbar
    juce::ComboBox arpModeCombo_;
    juce::ComboBox arpRateCombo_;
    juce::ComboBox arpLenCombo_;
    juce::ComboBox arpOctCombo_;
    juce::ComboBox arpPatternCombo_;
    juce::Slider arpSwingSlider_;
    juce::Slider arpGateSlider_;
    juce::Slider arpSlideSlider_;
    juce::Label arpSwingLabel_, arpGateLabel_, arpSlideLabel_;
    juce::TextButton arpRetrigBtn_ { "RETRIG" };
    juce::TextButton arpPageBtn_   { "1-16" };
    juce::TextButton arpRandBtn_   { "RAND" };
    juce::TextButton arpResetBtn_  { "INIT" };

    // Interactive Step Grid & Mini Audition Strip
    std::unique_ptr<ArpStepGrid> stepGrid_;
    juce::TextButton chordAmBtn_   { "Am" };
    juce::TextButton chordCmBtn_   { "Cm" };
    juce::TextButton chordFmBtn_   { "Fm" };
    juce::TextButton chordCMajBtn_ { "C Maj" };
    juce::TextButton chordG5Btn_   { "G5" };
    juce::TextButton chordStopBtn_ { "STOP" };
    std::unique_ptr<MiniAuditionKeyboard> miniKeyboard_;

    // Panel layout rectangles (for crisp metallic/LCD painting)
    juce::Rectangle<int> headerRect_;
    juce::Rectangle<int> oscPanelRect_;
    juce::Rectangle<int> fltPanelRect_;
    juce::Rectangle<int> fxPanelRect_;
    juce::Rectangle<int> arpPanelRect_;
    juce::Rectangle<int> footerRect_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ArpexEditorComponent)
};

} // namespace rokaj::ui
