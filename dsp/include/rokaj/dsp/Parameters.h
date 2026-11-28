#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string_view>

namespace rokaj::dsp
{

struct FloatParameterSpec
{
    std::string_view id;
    std::string_view name;
    float minValue;
    float maxValue;
    float defaultValue;
    float step;
    std::string_view unit;
};

struct BoolParameterSpec
{
    std::string_view id;
    std::string_view name;
    bool defaultValue;
};

namespace params
{
inline constexpr FloatParameterSpec kInputGainDb {
    .id = "inputGainDb",
    .name = "Input Gain",
    .minValue = -24.0f,
    .maxValue = 24.0f,
    .defaultValue = 0.0f,
    .step = 0.1f,
    .unit = "dB"
};

inline constexpr FloatParameterSpec kDrive {
    .id = "drive",
    .name = "Drive",
    .minValue = 0.0f,
    .maxValue = 1.0f,
    .defaultValue = 0.0f,
    .step = 0.001f,
    .unit = ""
};

inline constexpr FloatParameterSpec kMix {
    .id = "mix",
    .name = "Mix",
    .minValue = 0.0f,
    .maxValue = 1.0f,
    .defaultValue = 1.0f,
    .step = 0.001f,
    .unit = ""
};

inline constexpr FloatParameterSpec kOutputGainDb {
    .id = "outputGainDb",
    .name = "Output Gain",
    .minValue = -24.0f,
    .maxValue = 24.0f,
    .defaultValue = 0.0f,
    .step = 0.1f,
    .unit = "dB"
};

inline constexpr BoolParameterSpec kBypass {
    .id = "bypass",
    .name = "Bypass",
    .defaultValue = false
};
} // namespace params

struct ParameterValues
{
    float inputGainDb = params::kInputGainDb.defaultValue;
    float drive = params::kDrive.defaultValue;
    float mix = params::kMix.defaultValue;
    float outputGainDb = params::kOutputGainDb.defaultValue;
    bool bypass = params::kBypass.defaultValue;
};

struct ProcessSpec
{
    double sampleRate = 44100.0;
    std::size_t maxBlockSize = 512;
    std::size_t numChannels = 2;
};

[[nodiscard]] inline float dbToGain(float decibels) noexcept
{
    return std::pow(10.0f, decibels * 0.05f);
}

[[nodiscard]] inline float gainToDb(float gain, float minusInfinityDb = -100.0f) noexcept
{
    if (gain <= 0.0f)
        return minusInfinityDb;

    return std::max(minusInfinityDb, 20.0f * std::log10(gain));
}

[[nodiscard]] inline float clampToSpec(float value, const FloatParameterSpec& spec) noexcept
{
    return std::clamp(value, spec.minValue, spec.maxValue);
}

} // namespace rokaj::dsp
