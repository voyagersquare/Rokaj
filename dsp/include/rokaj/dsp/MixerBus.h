#pragma once

#include "rokaj/dsp/Types.h"

#include <array>
#include <cstddef>
#include <vector>

namespace rokaj::dsp
{

class MixerBus
{
public:
    MixerBus() = default;

    void prepare(const ProcessSpec& spec);
    void reset() noexcept;

    void setSendBusParams(const SendBusParams& params) noexcept;
    [[nodiscard]] const SendBusParams& getSendBusParams() const noexcept { return sendParams_; }

    void clearSendAccumulators(std::size_t numSamples) noexcept;

    // Process one pad's stereo audio through its 3-band EQ + Compressor + Mute/Solo,
    // mix into masterL/masterR, and feed Delay & Reverb send buses.
    void processPadStrip(
        std::size_t padIndex,
        const PadSettings& settings,
        bool anyPadSoloed,
        float* padL,
        float* padR,
        float* masterL,
        float* masterR,
        std::size_t numSamples) noexcept;

    // Render BPM-synced stereo Ping-Pong Delay and Send Reverb returns into masterL/masterR.
    void processSendReturns(float* masterL, float* masterR, std::size_t numSamples) noexcept;

private:
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
        float a1 = 0.0f, a2 = 0.0f;
        float z1L = 0.0f, z2L = 0.0f;
        float z1R = 0.0f, z2R = 0.0f;

        void reset() noexcept
        {
            z1L = z2L = z1R = z2R = 0.0f;
        }

        void process(float& l, float& r) noexcept
        {
            const float outL = b0 * l + z1L;
            z1L = b1 * l - a1 * outL + z2L;
            z2L = b2 * l - a2 * outL;
            l = outL;

            const float outR = b0 * r + z1R;
            z1R = b1 * r - a1 * outR + z2R;
            z2R = b2 * r - a2 * outR;
            r = outR;
        }
    };

    struct SvfChannel
    {
        float ic1eq = 0.0f;
        float ic2eq = 0.0f;
        void reset() noexcept { ic1eq = 0.0f; ic2eq = 0.0f; }
    };

    struct PadStripState
    {
        Biquad lowShelf {};
        Biquad midPeak {};
        Biquad highShelf {};
        float cachedLowDb = 0.0f;
        float cachedMidDb = 0.0f;
        float cachedHighDb = 0.0f;
        bool coeffsDirty = true;
        float compEnv = 0.0f;

        // Per-pad Cutoff filter & Dirt state
        SvfChannel svfL {};
        SvfChannel svfR {};
        float dirtHoldL = 0.0f;
        float dirtHoldR = 0.0f;
        float dirtPhase = 0.0f;

        void reset() noexcept
        {
            lowShelf.reset();
            midPeak.reset();
            highShelf.reset();
            compEnv = 0.0f;
            svfL.reset();
            svfR.reset();
            dirtHoldL = 0.0f;
            dirtHoldR = 0.0f;
            dirtPhase = 0.0f;
        }
    };

    struct Comb
    {
        std::vector<float> buf;
        std::size_t idx = 0;
        float lp = 0.0f;
        void resize(std::size_t n) { buf.assign(n > 0 ? n : 1U, 0.0f); idx = 0; lp = 0.0f; }
        void clear() noexcept { std::fill(buf.begin(), buf.end(), 0.0f); idx = 0; lp = 0.0f; }
        [[nodiscard]] float process(float in, float fb) noexcept
        {
            const float out = buf[idx];
            lp = out * 0.68f + lp * 0.32f;
            buf[idx] = in + lp * fb;
            if (++idx >= buf.size()) idx = 0;
            return out;
        }
    };

    struct Allpass
    {
        std::vector<float> buf;
        std::size_t idx = 0;
        void resize(std::size_t n) { buf.assign(n > 0 ? n : 1U, 0.0f); idx = 0; }
        void clear() noexcept { std::fill(buf.begin(), buf.end(), 0.0f); idx = 0; }
        [[nodiscard]] float process(float in) noexcept
        {
            const float out = buf[idx];
            const float y = -in + out;
            buf[idx] = in + out * 0.5f;
            if (++idx >= buf.size()) idx = 0;
            return y;
        }
    };

    void updateStripEq(PadStripState& strip, const PadSettings& settings) noexcept;
    static void computeLowShelf(Biquad& bq, double sr, double freq, float gainDb) noexcept;
    static void computePeak(Biquad& bq, double sr, double freq, double q, float gainDb) noexcept;
    static void computeHighShelf(Biquad& bq, double sr, double freq, float gainDb) noexcept;

    ProcessSpec spec_ {};
    SendBusParams sendParams_ {};
    float compAtkCoeff_ = 0.99f;
    float compRelCoeff_ = 0.999f;

    std::array<PadStripState, kTotalPads> strips_ {};

    // Per-block send accumulators
    std::vector<float> delaySendL_;
    std::vector<float> delaySendR_;
    std::vector<float> reverbSendL_;
    std::vector<float> reverbSendR_;

    // Ping-Pong Stereo Delay state
    std::vector<float> delayLineL_;
    std::vector<float> delayLineR_;
    std::size_t delayWritePos_ = 0;
    float delayLpL_ = 0.0f;
    float delayLpR_ = 0.0f;

    // Dedicated Send Reverb state
    std::array<Comb, 4> revCombL_ {};
    std::array<Comb, 4> revCombR_ {};
    std::array<Allpass, 2> revApL_ {};
    std::array<Allpass, 2> revApR_ {};
};

} // namespace rokaj::dsp
