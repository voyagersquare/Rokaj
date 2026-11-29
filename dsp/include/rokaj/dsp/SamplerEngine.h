#pragma once

#include "rokaj/dsp/MixerBus.h"
#include "rokaj/dsp/Types.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rokaj::dsp
{

class SamplerEngine
{
public:
    SamplerEngine() noexcept;

    void prepare(const ProcessSpec& spec);
    void reset() noexcept;

    void setBpm(double bpm) noexcept;
    [[nodiscard]] double getBpm() const noexcept { return bpm_; }

    // Must be called from audio thread or while engine is stopped
    void setPadSample(std::size_t padIndex, SampleBufferPtr sample) noexcept;
    void setPadSettings(std::size_t padIndex, const PadSettings& settings) noexcept;

    [[nodiscard]] SampleBufferPtr getPadSample(std::size_t padIndex) const noexcept;
    [[nodiscard]] const PadSettings& getPadSettings(std::size_t padIndex) const noexcept;

    void triggerPad(std::size_t padIndex, float velocity = 1.0f, int semitoneOffset = 0, bool forceGate = false) noexcept;
    void releasePad(std::size_t padIndex, int semitoneOffset = 0) noexcept;
    void stopPad(std::size_t padIndex) noexcept;
    void stopAllVoices() noexcept;

    using PadInsertCallback = void(*)(void* userData, std::size_t padIndex, float* left, float* right, std::size_t numSamples) noexcept;

    // Direct additive stereo mix (no per-pad mixer FX)
    void renderBlock(float* outputL, float* outputR, std::size_t numSamples) noexcept;

    // Render active voices grouped per pad through optional insert FX callback + MixerBus
    void renderBlockWithMixer(
        MixerBus& mixer,
        float* masterL,
        float* masterR,
        std::size_t numSamples,
        PadInsertCallback insertCallback = nullptr,
        void* insertUserData = nullptr,
        const std::array<bool, kTotalPads>* forceActivePads = nullptr) noexcept;

    // Thread-safe telemetry for UI rendering
    [[nodiscard]] bool isPadPlaying(std::size_t padIndex) const noexcept;
    [[nodiscard]] float getPadPlayheadNormalized(std::size_t padIndex) const noexcept;
    [[nodiscard]] std::size_t getActiveVoiceCount() const noexcept;

private:
    enum class EnvStage : std::uint8_t
    {
        Idle,
        Attack,
        Sustain,
        Release
    };

    static constexpr std::size_t kMaxTransients = 512;

    struct PadTransientMap
    {
        std::array<double, kMaxTransients> positions {};
        std::size_t count = 0;
    };

    struct Voice
    {
        bool active = false;
        std::size_t padIndex = 0;
        int semitoneOffset = 0;
        bool gateMode = false;
        int chokeGroup = 0;
        std::uint64_t age = 0;

        SampleBufferPtr sample;
        double readPos = 0.0;
        double startSample = 0.0;
        double endSample = 0.0;
        double stepRate = 1.0;       // Pitch playback rate
        double timeStepRate = 1.0;   // Time-stretch progression rate (when stretchEnabled)
        bool stretchEnabled = false;
        int stretchBeats = 4;
        StretchMode stretchMode = StretchMode::Beats;

        // Melodic WSOLA dual-grain phase-coherent state
        double grainSizeSamples = 2800.0;
        double grainPhase = 0.0;     // [0, 1)
        double grainOriginA = 0.0;
        double grainOriginB = 0.0;

        // Beats transient-preserving slice state (Ableton Live Beats style)
        int beatsSliceIndex = -1;
        double beatsSliceStart = 0.0;
        double beatsSliceEnd = 0.0;
        double beatsCursor = 0.0;
        double beatsTailLoopStart = 0.0;
        bool beatsInTailReverse = false;
        float beatsTailDecay = 1.0f;
        double beatsXfadePos = 0.0;
        float beatsXfadeGain = 0.0f;
        float beatsXfadeDec = 0.01f;

        bool reverse = false;
        bool loop = false;

        float velocity = 1.0f;
        float gainL = 1.0f;
        float gainR = 1.0f;

        EnvStage stage = EnvStage::Idle;
        float envGain = 0.0f;
        float attackIncrement = 1.0f;
        float releaseDecrement = 0.01f;
    };

    static void analyzeTransients(const SampleBuffer& sample, PadTransientMap& outMap) noexcept;
    void findBeatsSlice(const Voice& voice, double pos, int& outSliceIdx, double& outStart, double& outEnd) const noexcept;
    void chokeVoicesInGroup(int chokeGroup) noexcept;
    Voice* allocateVoice() noexcept;
    void renderVoice(Voice& voice, float* outL, float* outR, std::size_t numSamples) noexcept;
    void updateTelemetry() noexcept;

    ProcessSpec spec_ {};
    double bpm_ = 120.0;
    std::array<SampleBufferPtr, kTotalPads> padSamples_ {};
    std::array<PadTransientMap, kTotalPads> padTransients_ {};
    std::array<PadSettings, kTotalPads> padSettings_ {};
    std::array<Voice, kMaxVoices> voices_ {};
    std::uint64_t voiceCounter_ = 0;

    std::vector<float> padScratchL_;
    std::vector<float> padScratchR_;

    std::array<std::atomic<bool>, kTotalPads> padPlayingTelemetry_ {};
    std::array<std::atomic<float>, kTotalPads> padPlayheadTelemetry_ {};
    std::atomic<std::size_t> activeVoiceCount_ { 0 };
};

} // namespace rokaj::dsp
