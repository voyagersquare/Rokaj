#pragma once

#include "rokaj/dsp/SmoothedValue.h"
#include "rokaj/dsp/Types.h"

#include <array>
#include <cstddef>
#include <vector>

namespace rokaj::dsp
{

struct PerformFxParams
{
    // DJ Filter: -1.0 = deep LPF, 0.0 = neutral bypass, +1.0 = high HPF
    float filterAmount = 0.0f;
    float filterResonance = 0.25f; // [0.0, 0.9]

    // Beat Repeat / Stutter: 0.0 = off, (0.0..1.0] = active (controls division 1/4 .. 1/32)
    float stutterAmount = 0.0f;
    double bpm = 120.0;

    // Lo-Fi / Bitcrush: 0.0 = clean, 1.0 = heavy crush + sample-rate reduction
    float crushAmount = 0.0f;

    // Stereo Reverb: 0.0 = dry, 1.0 = lush wet space
    float reverbAmount = 0.0f;

    // Tape Stop: 0.0 = normal speed (1x), 1.0 = brake engaged (decelerating to stop)
    float tapeStopAmount = 0.0f;
};

class PerformFx
{
public:
    PerformFx() = default;

    void prepare(const ProcessSpec& spec) noexcept;
    void reset() noexcept;

    void setParameters(const PerformFxParams& params) noexcept;
    [[nodiscard]] const PerformFxParams& getParameters() const noexcept { return params_; }

    void process(float* left, float* right, std::size_t numSamples) noexcept;

private:
    struct CombFilter
    {
        std::vector<float> buffer;
        std::size_t index = 0;
        float filterStore = 0.0f;

        void resize(std::size_t size)
        {
            buffer.assign(size > 0 ? size : 1U, 0.0f);
            index = 0;
            filterStore = 0.0f;
        }

        void clear() noexcept
        {
            std::fill(buffer.begin(), buffer.end(), 0.0f);
            index = 0;
            filterStore = 0.0f;
        }

        [[nodiscard]] float process(float input, float feedback, float damp1, float damp2) noexcept
        {
            const float output = buffer[index];
            filterStore = (output * damp2) + (filterStore * damp1);
            buffer[index] = input + (filterStore * feedback);
            if (++index >= buffer.size())
                index = 0;
            return output;
        }
    };

    struct AllpassFilter
    {
        std::vector<float> buffer;
        std::size_t index = 0;

        void resize(std::size_t size)
        {
            buffer.assign(size > 0 ? size : 1U, 0.0f);
            index = 0;
        }

        void clear() noexcept
        {
            std::fill(buffer.begin(), buffer.end(), 0.0f);
            index = 0;
        }

        [[nodiscard]] float process(float input) noexcept
        {
            const float bufOut = buffer[index];
            const float output = -input + bufOut;
            buffer[index] = input + (bufOut * 0.5f);
            if (++index >= buffer.size())
                index = 0;
            return output;
        }
    };

    struct SvfChannel
    {
        float ic1eq = 0.0f;
        float ic2eq = 0.0f;
        void reset() noexcept { ic1eq = 0.0f; ic2eq = 0.0f; }
    };

    void processFilter(float& l, float& r, float amount) noexcept;
    void processCrush(float& l, float& r, float amount) noexcept;
    void processStutter(float& l, float& r, float amount) noexcept;
    void processReverb(float& l, float& r, float amount) noexcept;
    void processTapeStop(float& l, float& r, float amount) noexcept;

    ProcessSpec spec_ {};
    PerformFxParams params_ {};

    SmoothedValue<float> filterSmooth_ { 0.0f };
    SmoothedValue<float> crushSmooth_ { 0.0f };
    SmoothedValue<float> reverbSmooth_ { 0.0f };

    // SVF state
    SvfChannel svfL_ {};
    SvfChannel svfR_ {};

    // Bitcrush state
    float crushHoldL_ = 0.0f;
    float crushHoldR_ = 0.0f;
    float crushPhase_ = 0.0f;

    // Stutter circular buffer (up to 2 seconds)
    std::vector<float> stutterBufL_;
    std::vector<float> stutterBufR_;
    std::size_t stutterWritePos_ = 0;
    std::size_t stutterSliceStart_ = 0;
    std::size_t stutterReadOffset_ = 0;
    std::size_t stutterSliceLen_ = 4096;
    bool stutterActive_ = false;

    // Freeverb-style stereo reverb
    static constexpr std::size_t kNumCombs = 4;
    static constexpr std::size_t kNumAllpasses = 2;
    std::array<CombFilter, kNumCombs> combL_ {};
    std::array<CombFilter, kNumCombs> combR_ {};
    std::array<AllpassFilter, kNumAllpasses> allpassL_ {};
    std::array<AllpassFilter, kNumAllpasses> allpassR_ {};

    // Tape stop ring buffer (up to 2 seconds)
    std::vector<float> tapeBufL_;
    std::vector<float> tapeBufR_;
    std::size_t tapeWritePos_ = 0;
    double tapeReadPos_ = 0.0;
    double tapeSpeed_ = 1.0;
    bool tapeBraking_ = false;
};

} // namespace rokaj::dsp
