#pragma once

#include "rokaj/dsp/Types.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

namespace rokaj::dsp
{

class SamplerEngine
{
public:
    SamplerEngine() noexcept;

    void prepare(const ProcessSpec& spec) noexcept;
    void reset() noexcept;

    // Must be called from audio thread or while engine is stopped
    void setPadSample(std::size_t padIndex, SampleBufferPtr sample) noexcept;
    void setPadSettings(std::size_t padIndex, const PadSettings& settings) noexcept;

    [[nodiscard]] SampleBufferPtr getPadSample(std::size_t padIndex) const noexcept;
    [[nodiscard]] const PadSettings& getPadSettings(std::size_t padIndex) const noexcept;

    void triggerPad(std::size_t padIndex, float velocity = 1.0f, int semitoneOffset = 0, bool forceGate = false) noexcept;
    void releasePad(std::size_t padIndex, int semitoneOffset = 0) noexcept;
    void stopPad(std::size_t padIndex) noexcept;
    void stopAllVoices() noexcept;

    // Mixes active voices into outputL / outputR (additive).
    void renderBlock(float* outputL, float* outputR, std::size_t numSamples) noexcept;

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
        double stepRate = 1.0;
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

    void chokeVoicesInGroup(int chokeGroup) noexcept;
    Voice* allocateVoice() noexcept;
    void updateTelemetry() noexcept;

    ProcessSpec spec_ {};
    std::array<SampleBufferPtr, kTotalPads> padSamples_ {};
    std::array<PadSettings, kTotalPads> padSettings_ {};
    std::array<Voice, kMaxVoices> voices_ {};
    std::uint64_t voiceCounter_ = 0;

    std::array<std::atomic<bool>, kTotalPads> padPlayingTelemetry_ {};
    std::array<std::atomic<float>, kTotalPads> padPlayheadTelemetry_ {};
    std::atomic<std::size_t> activeVoiceCount_ { 0 };
};

} // namespace rokaj::dsp
