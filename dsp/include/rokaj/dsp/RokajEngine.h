#pragma once

#include "rokaj/dsp/MixerBus.h"
#include "rokaj/dsp/PatternSequencer.h"
#include "rokaj/dsp/PerformFx.h"
#include "rokaj/dsp/SamplerEngine.h"
#include "rokaj/dsp/SmoothedValue.h"
#include "rokaj/dsp/SpscQueue.h"
#include "rokaj/dsp/Types.h"

#include <atomic>
#include <cstddef>
#include <vector>

namespace rokaj::dsp
{

enum class RecordSource : int
{
    AudioInput = 0,
    ResampleMaster = 1
};

struct StereoFrame
{
    float left = 0.0f;
    float right = 0.0f;
};

struct EngineCommand
{
    enum class Type
    {
        TriggerPad,
        ReleasePad,
        StopPad,
        StopAll,
        SetPadSettings,
        SetPerformFx,
        SetSendBusParams,
        SetMasterGainDb,
        SetSequencerPlaying,
        SetSequencerRecording,
        SetBpm,
        SetSwing,
        SetQuantize,
        SetMetronome,
        SetCountIn,
        SetSongMode,
        SetActivePattern,
        SetPatternLength
    };

    Type type = Type::StopAll;
    std::size_t padIndex = 0;
    float velocity = 1.0f;
    int intValue = 0;
    bool boolValue = false;
    double doubleValue = 0.0;
    PadSettings padSettings {};
    PerformFxParams fxParams {};
    SendBusParams sendBusParams {};
};

class RokajEngine
{
public:
    RokajEngine() = default;

    void prepare(const ProcessSpec& spec);
    void reset() noexcept;

    bool enqueueCommand(const EngineCommand& cmd) noexcept;

    void setPadSample(std::size_t padIndex, SampleBufferPtr sample) noexcept;
    [[nodiscard]] SampleBufferPtr getPadSample(std::size_t padIndex) const noexcept;
    void setPadSettingsImmediate(std::size_t padIndex, const PadSettings& settings) noexcept;
    [[nodiscard]] const PadSettings& getPadSettings(std::size_t padIndex) const noexcept;

    void setPatternImmediate(std::size_t patternIndex, const Pattern& pattern);
    [[nodiscard]] const Pattern& getPattern(std::size_t patternIndex) const noexcept;
    void setSongChainImmediate(const std::vector<std::size_t>& chain);

    void startRecording(RecordSource source) noexcept;
    void stopRecording() noexcept;
    [[nodiscard]] bool isRecordingAudio() const noexcept { return recordingAudio_.load(std::memory_order_acquire); }
    [[nodiscard]] RecordSource getRecordSource() const noexcept { return static_cast<RecordSource>(recordSource_.load(std::memory_order_acquire)); }

    std::size_t drainRecordedFrames(std::vector<float>& outLeft, std::vector<float>& outRight);

    using PadTriggerCallback = void(*)(void* userData, std::size_t padIndex, float velocity, int semitoneOffset, bool isNoteOn) noexcept;

    void process(
        const float* inputL,
        const float* inputR,
        float* outputL,
        float* outputR,
        std::size_t numSamples,
        SamplerEngine::PadInsertCallback insertCallback = nullptr,
        void* insertUserData = nullptr,
        const std::array<bool, kTotalPads>* forceActivePads = nullptr,
        PadTriggerCallback seqTriggerCallback = nullptr) noexcept;

    [[nodiscard]] SampleBuffer renderPatternOffline(std::size_t patternIndex, double sampleRate, double tailSeconds = 0.0) const;
    [[nodiscard]] SampleBuffer renderSongOffline(const std::vector<std::size_t>& chain, double sampleRate, double tailSeconds = 0.0) const;

    // Telemetry (thread-safe)
    [[nodiscard]] bool isPadPlaying(std::size_t padIndex) const noexcept { return sampler_.isPadPlaying(padIndex); }
    [[nodiscard]] float getPadPlayheadNormalized(std::size_t padIndex) const noexcept { return sampler_.getPadPlayheadNormalized(padIndex); }
    [[nodiscard]] float getOutputPeakLeft() const noexcept { return peakOutL_.load(std::memory_order_relaxed); }
    [[nodiscard]] float getOutputPeakRight() const noexcept { return peakOutR_.load(std::memory_order_relaxed); }
    [[nodiscard]] float getInputPeak() const noexcept { return peakIn_.load(std::memory_order_relaxed); }
    [[nodiscard]] double getCurrentBeat() const noexcept { return currentBeatTelemetry_.load(std::memory_order_relaxed); }
    [[nodiscard]] bool isSequencerPlaying() const noexcept { return seqPlayingTelemetry_.load(std::memory_order_relaxed); }
    [[nodiscard]] bool isCountingIn() const noexcept { return countingInTelemetry_.load(std::memory_order_relaxed); }
    [[nodiscard]] int getCountInBeat() const noexcept { return countInBeatTelemetry_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::size_t getActivePatternTelemetry() const noexcept { return activePatternTelemetry_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::size_t getActiveSongStepTelemetry() const noexcept { return activeSongStepTelemetry_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::size_t getActiveVoiceCount() const noexcept { return sampler_.getActiveVoiceCount(); }

    [[nodiscard]] PatternSequencer& sequencer() noexcept { return sequencer_; }
    [[nodiscard]] const PatternSequencer& sequencer() const noexcept { return sequencer_; }
    [[nodiscard]] SamplerEngine& sampler() noexcept { return sampler_; }
    [[nodiscard]] PerformFx& performFx() noexcept { return performFx_; }
    [[nodiscard]] MixerBus& mixerBus() noexcept { return mixerBus_; }
    [[nodiscard]] const MixerBus& mixerBus() const noexcept { return mixerBus_; }

private:
    void drainCommands() noexcept;

    ProcessSpec spec_ {};
    SamplerEngine sampler_ {};
    MixerBus mixerBus_ {};
    PatternSequencer sequencer_ {};
    PerformFx performFx_ {};
    SmoothedValue<float> masterGainSmooth_ { 1.0f };

    SpscQueue<EngineCommand, 256> commandQueue_ {};
    SpscQueue<StereoFrame, 65536> recordFifo_ {};

    std::atomic<bool> recordingAudio_ { false };
    std::atomic<int> recordSource_ { static_cast<int>(RecordSource::AudioInput) };

    std::atomic<float> peakOutL_ { 0.0f };
    std::atomic<float> peakOutR_ { 0.0f };
    std::atomic<float> peakIn_ { 0.0f };
    std::atomic<double> currentBeatTelemetry_ { 0.0 };
    std::atomic<bool> seqPlayingTelemetry_ { false };
    std::atomic<bool> countingInTelemetry_ { false };
    std::atomic<int> countInBeatTelemetry_ { 0 };
    std::atomic<std::size_t> activePatternTelemetry_ { 0 };
    std::atomic<std::size_t> activeSongStepTelemetry_ { 0 };

    std::vector<SequencerTrigger> blockTriggers_ {};
};

} // namespace rokaj::dsp
