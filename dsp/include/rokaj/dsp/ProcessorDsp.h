#pragma once

#include "rokaj/dsp/Parameters.h"
#include "rokaj/dsp/SmoothedValue.h"

#include <cstddef>
#include <span>

namespace rokaj::dsp
{

class ProcessorDsp
{
public:
    static constexpr double kDefaultSmoothingSeconds = 0.02;

    ProcessorDsp() noexcept = default;

    void prepare(const ProcessSpec& spec, double smoothingSeconds = kDefaultSmoothingSeconds) noexcept;
    void reset() noexcept;

    void setParameters(const ParameterValues& params) noexcept;
    void snapParameters(const ParameterValues& params) noexcept;

    void process(std::span<float* const> channels, std::size_t numSamples) noexcept;

    [[nodiscard]] static float processSample(
        float sample,
        float inputGain,
        float drive,
        float mix,
        float outputGain) noexcept;

    [[nodiscard]] const ProcessSpec& getSpec() const noexcept { return spec_; }
    [[nodiscard]] const ParameterValues& getParameters() const noexcept { return parameters_; }

private:
    static ParameterValues sanitizeParameters(const ParameterValues& params) noexcept;

    ProcessSpec spec_ {};
    double smoothingSeconds_ = kDefaultSmoothingSeconds;
    ParameterValues parameters_ {};

    SmoothedValue<float> inputGainSmooth_ { 1.0f };
    SmoothedValue<float> driveSmooth_ { 0.0f };
    SmoothedValue<float> mixSmooth_ { 1.0f };
    SmoothedValue<float> outputGainSmooth_ { 1.0f };
};

} // namespace rokaj::dsp
