#pragma once

#include "rokaj/dsp/ArpexEngine.h"
#include "rokaj/dsp/ArpexPresets.h"
#include "rokaj/dsp/SpscQueue.h"

#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>

namespace rokaj::host
{

inline constexpr const char* kArpexBuiltInId = "rokaj_builtin::arpex";
inline constexpr const char* kArpexBuiltInName = "Arpex (Arp Lead Synth)";

struct ArpexUserPresetInfo
{
    juce::String name;
    juce::File file;
};

class ArpexAudioPlugin final : public juce::AudioPluginInstance
{
public:
    explicit ArpexAudioPlugin(int initialPresetIndex = 0);
    ~ArpexAudioPlugin() override = default;

    // juce::AudioPluginInstance
    void fillInPluginDescription(juce::PluginDescription& description) const override;

    // juce::AudioProcessor
    const juce::String getName() const override { return "Arpex"; }
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Thread-safe Arpex parameter & preset API
    void setBpm(double bpm) noexcept;
    [[nodiscard]] double getBpm() const noexcept { return bpmAtomic_.load(std::memory_order_relaxed); }

    [[nodiscard]] rokaj::dsp::ArpexParams getParamsCopy() const;
    void setParams(const rokaj::dsp::ArpexParams& params);
    void loadDefaultSawtooth();
    void loadEmptyPatch();
    void loadFactoryPreset(std::size_t presetIndex);
    void applyArpPatternPreset(std::size_t patternIndex);

    // User Presets persistence (Rokaj AppData/ArpexUserPresets/*.json)
    [[nodiscard]] static juce::File getUserPresetsDirectory();
    [[nodiscard]] static std::vector<ArpexUserPresetInfo> listUserPresets();
    bool saveCurrentAsUserPreset(const juce::String& presetName);
    bool loadUserPreset(const juce::File& file);
    static bool deleteUserPreset(const juce::File& file);
    [[nodiscard]] bool isCurrentPresetUser() const noexcept { return currentIsUserPreset_; }
    [[nodiscard]] juce::File getCurrentUserPresetFile() const { return currentUserPresetFile_; }

    // Audition keyboard / Chord buttons from GUI (lock-free into audio thread)
    void enqueueUiNote(bool isNoteOn, int midiNote, float velocity = 0.9f) noexcept;
    void enqueueUiAllNotesOff() noexcept;

    // Lock-free telemetry for live playhead LED
    [[nodiscard]] int getCurrentArpStep() const noexcept { return engine_.getCurrentArpStep(); }
    [[nodiscard]] bool isArpRunning() const noexcept { return engine_.isArpRunning(); }
    [[nodiscard]] int getLastTriggeredMidiNote() const noexcept { return engine_.getLastTriggeredMidiNote(); }

    // JSON serialization helpers for .rokaj project files
    [[nodiscard]] juce::var toJsonVar() const;
    bool fromJsonVar(const juce::var& v);

private:
    struct UiMidiMsg
    {
        bool isNoteOn = true;
        int noteNumber = 60;
        float velocity = 0.9f;
    };

    rokaj::dsp::ArpexEngine engine_ {};

    mutable juce::SpinLock paramsLock_;
    rokaj::dsp::ArpexParams uiParams_ {};
    rokaj::dsp::ArpexParams pendingParams_ {};
    bool paramsDirty_ = false;
    int currentProgram_ = 0;
    bool currentIsUserPreset_ = false;
    juce::File currentUserPresetFile_;

    std::atomic<double> bpmAtomic_ { 120.0 };
    rokaj::dsp::SpscQueue<UiMidiMsg, 256> uiMidiQueue_ {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ArpexAudioPlugin)
};

} // namespace rokaj::host
