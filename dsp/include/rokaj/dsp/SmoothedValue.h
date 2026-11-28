#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>

namespace rokaj::dsp
{

template <typename T>
    requires std::is_floating_point_v<T>
class SmoothedValue
{
public:
    constexpr SmoothedValue() noexcept = default;

    explicit constexpr SmoothedValue(T initialValue) noexcept
        : currentValue_(initialValue)
        , targetValue_(initialValue)
    {
    }

    void reset(double sampleRate, double rampLengthSeconds) noexcept
    {
        if (sampleRate <= 0.0 || rampLengthSeconds <= 0.0)
        {
            stepsToTarget_ = 0;
            setCurrentAndTargetValue(targetValue_);
            return;
        }

        const auto steps = std::llround(sampleRate * rampLengthSeconds);
        stepsToTarget_ = steps > 0 ? static_cast<std::size_t>(steps) : 0;
        setCurrentAndTargetValue(targetValue_);
    }

    void setCurrentAndTargetValue(T newValue) noexcept
    {
        currentValue_ = newValue;
        targetValue_ = newValue;
        stepSize_ = T { 0 };
        countdown_ = 0;
    }

    void setTargetValue(T newTarget) noexcept
    {
        if (newTarget == targetValue_)
            return;

        targetValue_ = newTarget;

        if (stepsToTarget_ == 0)
        {
            setCurrentAndTargetValue(newTarget);
            return;
        }

        countdown_ = stepsToTarget_;
        stepSize_ = (targetValue_ - currentValue_) / static_cast<T>(countdown_);
    }

    [[nodiscard]] T getNextValue() noexcept
    {
        if (countdown_ == 0)
            return targetValue_;

        --countdown_;
        if (countdown_ == 0)
            currentValue_ = targetValue_;
        else
            currentValue_ += stepSize_;

        return currentValue_;
    }

    void skip(std::size_t numSamples) noexcept
    {
        if (countdown_ == 0 || numSamples == 0)
            return;

        if (numSamples >= countdown_)
        {
            currentValue_ = targetValue_;
            countdown_ = 0;
            return;
        }

        currentValue_ += stepSize_ * static_cast<T>(numSamples);
        countdown_ -= numSamples;
    }

    [[nodiscard]] constexpr T getCurrentValue() const noexcept { return currentValue_; }
    [[nodiscard]] constexpr T getTargetValue() const noexcept { return targetValue_; }
    [[nodiscard]] constexpr bool isSmoothing() const noexcept { return countdown_ > 0; }

private:
    T currentValue_ { 0 };
    T targetValue_ { 0 };
    T stepSize_ { 0 };
    std::size_t stepsToTarget_ { 0 };
    std::size_t countdown_ { 0 };
};

} // namespace rokaj::dsp
