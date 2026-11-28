#pragma once

#include "AudioFileIO.h"
#include "rokaj/dsp/RokajEngine.h"

#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

class RokajAudioProcessor final : public juce::AudioProcessor
{
public:
    RokajAudioProcessor();
    ~RokajAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // UI thread API
    void triggerPadFromUi(std::size_t padIndex, float velocity = 1.0f, int semitoneOffset = 0, bool forceGate = false);
    void releasePadFromUi(std::size_t padIndex, int semitoneOffset = 0);
    void stopAllVoices();

    bool loadAudioFileToPad(std::size_t padIndex, const juce::File& file);
    void setPadSampleBuffer(std::size_t padIndex, rokaj::dsp::SampleBufferPtr sample);
    void clearPad(std::size_t padIndex);
    void normalizePad(std::size_t padIndex);
    void cropPadToTrim(std::size_t padIndex);
    void duplicatePad(std::size_t srcPad, std::size_t dstPad);

    void updatePadSettings(std::size_t padIndex, const rokaj::dsp::PadSettings& settings);
    [[nodiscard]] rokaj::dsp::PadSettings getPadSettingsCopy(std::size_t padIndex) const;
    [[nodiscard]] rokaj::dsp::SampleBufferPtr getPadSampleCopy(std::size_t padIndex) const;

    // Banks, selection, chromatic mode
    void setActiveBank(std::size_t bank);
    [[nodiscard]] std::size_t getActiveBank() const noexcept { return activeBank_.load(std::memory_order_relaxed); }
    void setSelectedPad(std::size_t padIndex);
    [[nodiscard]] std::size_t getSelectedPad() const noexcept { return selectedPad_.load(std::memory_order_relaxed); }
    void setChromaticMode(bool enabled) noexcept { chromaticMode_.store(enabled, std::memory_order_relaxed); }
    [[nodiscard]] bool isChromaticMode() const noexcept { return chromaticMode_.load(std::memory_order_relaxed); }

    // Recording & resampling
    void startRecordingToPad(std::size_t padIndex, rokaj::dsp::RecordSource source);
    void stopRecordingAndCommit();
    void pollRecordingBuffer();
    [[nodiscard]] bool isRecordingToPad() const noexcept { return recordingTargetPad_.load(std::memory_order_relaxed) >= 0; }
    [[nodiscard]] int getRecordingTargetPad() const noexcept { return recordingTargetPad_.load(std::memory_order_relaxed); }
    [[nodiscard]] double getRecordedSeconds() const noexcept;

    // Sequencer controls
    void setSequencerPlaying(bool playing);
    void setSequencerRecording(bool recording);
    void setBpm(double bpm);
    void setSwing(float swing);
    void setQuantizeDivision(int division);
    void setMetronomeEnabled(bool enabled);
    void setActivePattern(std::size_t patternIndex);
    void setPatternLengthBars(std::size_t patternIndex, int bars);
    void togglePatternStep(std::size_t patternIndex, double beatPos, std::size_t padIndex);
    void clearPattern(std::size_t patternIndex);
    void copyPattern(std::size_t srcIndex, std::size_t dstIndex);
    void bounceActivePatternToPad(std::size_t targetPad);

    [[nodiscard]] rokaj::dsp::Pattern getPatternCopy(std::size_t patternIndex) const;
    [[nodiscard]] double getBpm() const noexcept { return uiBpm_; }
    [[nodiscard]] float getSwing() const noexcept { return uiSwing_; }
    [[nodiscard]] int getQuantizeDivision() const noexcept { return uiQuantize_; }
    [[nodiscard]] bool isMetronomeEnabled() const noexcept { return uiMetronome_; }
    [[nodiscard]] bool isSequencerRecording() const noexcept { return uiSeqRecording_; }
    [[nodiscard]] std::size_t getActivePattern() const noexcept { return uiActivePattern_; }

    // Perform FX & Master
    void setPerformFx(const rokaj::dsp::PerformFxParams& params);
    [[nodiscard]] rokaj::dsp::PerformFxParams getPerformFxCopy() const noexcept { return uiFxParams_; }
    void setMasterGainDb(float gainDb);
    [[nodiscard]] float getMasterGainDb() const noexcept { return uiMasterGainDb_; }

    // Project save/load, export WAV, demo kit
    bool saveProject(const juce::File& file) const;
    bool loadProject(const juce::File& file);
    bool exportActivePatternWav(const juce::File& file) const;
    bool exportSelectedPadWav(const juce::File& file) const;
    void loadDemoKit();

    [[nodiscard]] rokaj::io::AudioFileIO& getFileIO() noexcept { return fileIO_; }
    [[nodiscard]] const rokaj::dsp::RokajEngine& getEngine() const noexcept { return engine_; }
    void collectRetiredSamples();

private:
    struct PendingSampleSwap
    {
        bool pending = false;
        rokaj::dsp::SampleBufferPtr sample;
    };

    struct PendingPatternSwap
    {
        bool pending = false;
        rokaj::dsp::Pattern pattern;
    };

    void flushPendingSwapsOnAudioThread() noexcept;
    void syncPatternToEngine(std::size_t patternIndex);
    void syncSampleToEngine(std::size_t padIndex);

    rokaj::dsp::RokajEngine engine_ {};
    rokaj::io::AudioFileIO fileIO_ {};

    double currentSampleRate_ = 48000.0;

    // UI-side authoritative state mirrors (safe to read/write on message thread)
    std::array<rokaj::dsp::SampleBufferPtr, rokaj::dsp::kTotalPads> uiPadSamples_ {};
    std::array<rokaj::dsp::PadSettings, rokaj::dsp::kTotalPads> uiPadSettings_ {};
    std::array<rokaj::dsp::Pattern, rokaj::dsp::kNumPatterns> uiPatterns_ {};
    rokaj::dsp::PerformFxParams uiFxParams_ {};

    double uiBpm_ = 120.0;
    float uiSwing_ = 0.0f;
    int uiQuantize_ = 16;
    bool uiMetronome_ = false;
    bool uiSeqRecording_ = false;
    std::size_t uiActivePattern_ = 0;
    float uiMasterGainDb_ = 0.0f;

    std::atomic<std::size_t> activeBank_ { 0 };
    std::atomic<std::size_t> selectedPad_ { 0 };
    std::atomic<bool> chromaticMode_ { false };

    // Lock-free / tryLock handoff for samples and patterns between message and audio threads
    juce::SpinLock stagingLock_;
    std::array<PendingSampleSwap, rokaj::dsp::kTotalPads> pendingSamples_ {};
    std::array<PendingPatternSwap, rokaj::dsp::kNumPatterns> pendingPatterns_ {};
    std::vector<rokaj::dsp::SampleBufferPtr> retiredSamples_;

    // Recording accumulator on message thread
    std::atomic<int> recordingTargetPad_ { -1 };
    std::vector<float> recordAccumL_;
    std::vector<float> recordAccumR_;

    // Live MIDI note recordings queued from audio thread -> UI thread
    struct RecordedMidiHit
    {
        std::size_t padIndex = 0;
        float velocity = 1.0f;
        int semitoneOffset = 0;
        double beatPosition = 0.0;
    };
    rokaj::dsp::SpscQueue<RecordedMidiHit, 128> midiRecordQueue_ {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RokajAudioProcessor)
};
