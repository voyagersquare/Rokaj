#include "rokaj/dsp/ProcessorDsp.h"

#include <cmath>

namespace rokaj::dsp
{

void ProcessorDsp::prepare(const ProcessSpec& spec, double smoothingSeconds) noexcept
{
    spec_ = spec;
    if (spec_.sampleRate <= 0.0)
        spec_.sampleRate = 44100.0;

    smoothingSeconds_ = smoothingSeconds >= 0.0 ? smoothingSeconds : 0.0;

    inputGainSmooth_.reset(spec_.sampleRate, smoothingSeconds_);
    driveSmooth_.reset(spec_.sampleRate, smoothingSeconds_);
    mixSmooth_.reset(spec_.sampleRate, smoothingSeconds_);
    outputGainSmooth_.reset(spec_.sampleRate, smoothingSeconds_);

    snapParameters(parameters_);
}

void ProcessorDsp::reset() noexcept
{
    inputGainSmooth_.setCurrentAndTargetValue(dbToGain(parameters_.inputGainDb));
    driveSmooth_.setCurrentAndTargetValue(parameters_.drive);
    mixSmooth_.setCurrentAndTargetValue(parameters_.mix);
    outputGainSmooth_.setCurrentAndTargetValue(dbToGain(parameters_.outputGainDb));
}

void ProcessorDsp::setParameters(const ParameterValues& params) noexcept
{
    parameters_ = sanitizeParameters(params);

    inputGainSmooth_.setTargetValue(dbToGain(parameters_.inputGainDb));
    driveSmooth_.setTargetValue(parameters_.drive);
    mixSmooth_.setTargetValue(parameters_.mix);
    outputGainSmooth_.setTargetValue(dbToGain(parameters_.outputGainDb));
}

void ProcessorDsp::snapParameters(const ParameterValues& params) noexcept
{
    parameters_ = sanitizeParameters(params);

    inputGainSmooth_.setCurrentAndTargetValue(dbToGain(parameters_.inputGainDb));
    driveSmooth_.setCurrentAndTargetValue(parameters_.drive);
    mixSmooth_.setCurrentAndTargetValue(parameters_.mix);
    outputGainSmooth_.setCurrentAndTargetValue(dbToGain(parameters_.outputGainDb));
}

float ProcessorDsp::processSample(
    float sample,
    float inputGain,
    float drive,
    float mix,
    float outputGain) noexcept
{
    const float dry = sample * inputGain;
    const float shaped = (drive <= 0.0f)
        ? dry
        : (1.0f - drive) * dry + drive * std::tanh(dry * (1.0f + drive * 9.0f));
    const float mixed = dry + (shaped - dry) * mix;
    return mixed * outputGain;
}

void ProcessorDsp::process(std::span<float* const> channels, std::size_t numSamples) noexcept
{
    if (numSamples == 0 || channels.empty())
        return;

    if (parameters_.bypass)
    {
        inputGainSmooth_.skip(numSamples);
        driveSmooth_.skip(numSamples);
        mixSmooth_.skip(numSamples);
        outputGainSmooth_.skip(numSamples);
        return;
    }

    for (std::size_t sampleIdx = 0; sampleIdx < numSamples; ++sampleIdx)
    {
        const float inputGain = inputGainSmooth_.getNextValue();
        const float drive = driveSmooth_.getNextValue();
        const float mix = mixSmooth_.getNextValue();
        const float outputGain = outputGainSmooth_.getNextValue();

        for (float* channelData : channels)
        {
            if (channelData == nullptr)
                continue;

            channelData[sampleIdx] = processSample(
                channelData[sampleIdx],
                inputGain,
                drive,
                mix,
                outputGain);
        }
    }
}

ParameterValues ProcessorDsp::sanitizeParameters(const ParameterValues& params) noexcept
{
    return ParameterValues {
        .inputGainDb = clampToSpec(params.inputGainDb, params::kInputGainDb),
        .drive = clampToSpec(params.drive, params::kDrive),
        .mix = clampToSpec(params.mix, params::kMix),
        .outputGainDb = clampToSpec(params.outputGainDb, params::kOutputGainDb),
        .bypass = params.bypass
    };
}

} // namespace rokaj::dsp
