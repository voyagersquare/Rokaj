#include "rokaj/dsp/PadInsertFx.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rokaj::dsp
{

void PadInsertFx::prepare(double sampleRate)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    const auto cap = static_cast<std::size_t>(std::max(4096.0, sampleRate_ * 1.5));
    bufL_.assign(cap, 0.0f);
    bufR_.assign(cap, 0.0f);
    reset();
}

void PadInsertFx::reset() noexcept
{
    std::fill(bufL_.begin(), bufL_.end(), 0.0f);
    std::fill(bufR_.begin(), bufR_.end(), 0.0f);
    writePos_ = 0;
    lfoPhase_ = 0.0;
    lpL_ = 0.0f;
    lpR_ = 0.0f;
}

void PadInsertFx::setType(BuiltInFxType type) noexcept
{
    if (type_ != type)
    {
        type_ = type;
        reset();
    }
}

void PadInsertFx::setMix(float mix) noexcept
{
    mix_ = std::clamp(mix, 0.0f, 1.0f);
}

void PadInsertFx::setBpm(double bpm) noexcept
{
    bpm_ = std::clamp(bpm, 40.0, 240.0);
}

void PadInsertFx::process(float* left, float* right, std::size_t numSamples) noexcept
{
    if (bypassed_ || type_ == BuiltInFxType::None || left == nullptr || right == nullptr || numSamples == 0)
        return;

    const std::size_t bufSize = bufL_.size();
    const float wet = mix_;
    const float dry = 1.0f - wet * 0.5f;

    auto readDelayLinear = [&](const std::vector<float>& buf, double delaySamp) noexcept -> float {
        const double clamped = std::clamp(delaySamp, 1.0, static_cast<double>(bufSize - 2));
        double readPos = static_cast<double>(writePos_) - clamped;
        while (readPos < 0.0)
            readPos += static_cast<double>(bufSize);
        const auto i0 = static_cast<std::size_t>(readPos) % bufSize;
        const auto i1 = (i0 + 1) % bufSize;
        const float frac = static_cast<float>(readPos - std::floor(readPos));
        return buf[i0] + (buf[i1] - buf[i0]) * frac;
    };

    switch (type_)
    {
        case BuiltInFxType::Chorus:
        {
            if (bufSize < 2048) return;
            const double lfoInc = (2.0 * std::numbers::pi * 0.85) / sampleRate_;
            const double baseMs = 14.0;
            const double depthMs = 5.5;
            for (std::size_t i = 0; i < numSamples; ++i)
            {
                const float inL = left[i];
                const float inR = right[i];
                bufL_[writePos_] = inL;
                bufR_[writePos_] = inR;

                const double modL = (baseMs + depthMs * std::sin(lfoPhase_)) * 0.001 * sampleRate_;
                const double modR = (baseMs + depthMs * std::cos(lfoPhase_)) * 0.001 * sampleRate_;
                const float dL = readDelayLinear(bufL_, modL);
                const float dR = readDelayLinear(bufR_, modR);

                left[i] = inL * dry + dL * wet;
                right[i] = inR * dry + dR * wet;

                lfoPhase_ += lfoInc;
                if (lfoPhase_ > 2.0 * std::numbers::pi) lfoPhase_ -= 2.0 * std::numbers::pi;
                writePos_ = (writePos_ + 1) % bufSize;
            }
            break;
        }
        case BuiltInFxType::Flanger:
        {
            if (bufSize < 1024) return;
            const double lfoInc = (2.0 * std::numbers::pi * 0.45) / sampleRate_;
            for (std::size_t i = 0; i < numSamples; ++i)
            {
                const float inL = left[i];
                const float inR = right[i];
                const double dMs = 2.8 + 2.2 * std::sin(lfoPhase_);
                const double dSamp = dMs * 0.001 * sampleRate_;
                const float tapL = readDelayLinear(bufL_, dSamp);
                const float tapR = readDelayLinear(bufR_, dSamp * 1.07);

                bufL_[writePos_] = std::clamp(inL + tapL * 0.55f, -2.0f, 2.0f);
                bufR_[writePos_] = std::clamp(inR + tapR * 0.55f, -2.0f, 2.0f);

                left[i] = inL * (1.0f - wet * 0.4f) + tapL * wet * 0.85f;
                right[i] = inR * (1.0f - wet * 0.4f) + tapR * wet * 0.85f;

                lfoPhase_ += lfoInc;
                if (lfoPhase_ > 2.0 * std::numbers::pi) lfoPhase_ -= 2.0 * std::numbers::pi;
                writePos_ = (writePos_ + 1) % bufSize;
            }
            break;
        }
        case BuiltInFxType::TapeDrive:
        {
            const float drive = 1.0f + wet * 6.5f;
            const float comp = 1.0f / std::tanh(drive);
            for (std::size_t i = 0; i < numSamples; ++i)
            {
                const float sL = std::tanh(left[i] * drive) * comp;
                const float sR = std::tanh(right[i] * drive) * comp;
                lpL_ = sL * 0.72f + lpL_ * 0.28f;
                lpR_ = sR * 0.72f + lpR_ * 0.28f;
                left[i] = left[i] * (1.0f - wet) + lpL_ * wet;
                right[i] = right[i] * (1.0f - wet) + lpR_ * wet;
            }
            break;
        }
        case BuiltInFxType::StereoDelay:
        {
            if (bufSize < 2048) return;
            const double eighthSamp = (60.0 / bpm_) * 0.5 * sampleRate_;
            const double delL = std::clamp(eighthSamp, 64.0, static_cast<double>(bufSize - 2));
            const double delR = std::clamp(eighthSamp * 1.5, 64.0, static_cast<double>(bufSize - 2));
            for (std::size_t i = 0; i < numSamples; ++i)
            {
                const float inL = left[i];
                const float inR = right[i];
                const float tapL = readDelayLinear(bufL_, delL);
                const float tapR = readDelayLinear(bufR_, delR);

                lpL_ = tapL * 0.6f + lpL_ * 0.4f;
                lpR_ = tapR * 0.6f + lpR_ * 0.4f;
                bufL_[writePos_] = inL + lpR_ * 0.42f;
                bufR_[writePos_] = inR + lpL_ * 0.42f;

                left[i] = inL + tapL * wet * 0.75f;
                right[i] = inR + tapR * wet * 0.75f;
                writePos_ = (writePos_ + 1) % bufSize;
            }
            break;
        }
        case BuiltInFxType::RoomReverb:
        {
            if (bufSize < 4096) return;
            const double scale = sampleRate_ / 44100.0;
            const double d1 = 797.0 * scale;
            const double d2 = 1153.0 * scale;
            const double d3 = 1487.0 * scale;
            for (std::size_t i = 0; i < numSamples; ++i)
            {
                const float inL = left[i];
                const float inR = right[i];
                const float tapL = 0.45f * readDelayLinear(bufL_, d1) + 0.35f * readDelayLinear(bufL_, d2) + 0.25f * readDelayLinear(bufR_, d3);
                const float tapR = 0.45f * readDelayLinear(bufR_, d1 * 1.04) + 0.35f * readDelayLinear(bufR_, d2 * 1.03) + 0.25f * readDelayLinear(bufL_, d3 * 0.97);

                lpL_ = tapL * 0.58f + lpL_ * 0.42f;
                lpR_ = tapR * 0.58f + lpR_ * 0.42f;
                bufL_[writePos_] = inL * 0.6f + lpL_ * 0.62f;
                bufR_[writePos_] = inR * 0.6f + lpR_ * 0.62f;

                left[i] = inL * (1.0f - wet * 0.35f) + tapL * wet * 0.75f;
                right[i] = inR * (1.0f - wet * 0.35f) + tapR * wet * 0.75f;
                writePos_ = (writePos_ + 1) % bufSize;
            }
            break;
        }
        case BuiltInFxType::AutoPan:
        {
            const double rateHz = (bpm_ / 60.0) * 0.5; // Half-note stereo pan sweep synced to BPM
            const double lfoInc = (2.0 * std::numbers::pi * rateHz) / sampleRate_;
            for (std::size_t i = 0; i < numSamples; ++i)
            {
                const float pan = static_cast<float>(std::sin(lfoPhase_)) * wet;
                const float gL = std::clamp(1.0f - std::max(0.0f, pan), 0.0f, 1.0f);
                const float gR = std::clamp(1.0f + std::min(0.0f, pan), 0.0f, 1.0f);
                left[i] *= gL;
                right[i] *= gR;
                lfoPhase_ += lfoInc;
                if (lfoPhase_ > 2.0 * std::numbers::pi) lfoPhase_ -= 2.0 * std::numbers::pi;
            }
            break;
        }
        case BuiltInFxType::None:
        default:
            break;
    }
}

} // namespace rokaj::dsp
