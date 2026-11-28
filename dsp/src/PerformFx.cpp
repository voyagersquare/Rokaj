#include "rokaj/dsp/PerformFx.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rokaj::dsp
{

void PerformFx::prepare(const ProcessSpec& spec) noexcept
{
    spec_ = spec;
    if (spec_.sampleRate <= 0.0)
        spec_.sampleRate = 44100.0;

    filterSmooth_.reset(spec_.sampleRate, 0.015);
    crushSmooth_.reset(spec_.sampleRate, 0.015);
    reverbSmooth_.reset(spec_.sampleRate, 0.02);

    const auto twoSeconds = static_cast<std::size_t>(std::max(4096.0, spec_.sampleRate * 2.0));
    stutterBufL_.assign(twoSeconds, 0.0f);
    stutterBufR_.assign(twoSeconds, 0.0f);
    tapeBufL_.assign(twoSeconds, 0.0f);
    tapeBufR_.assign(twoSeconds, 0.0f);

    const double scale = spec_.sampleRate / 44100.0;
    constexpr std::array<std::size_t, kNumCombs> kCombBaseL { 1116, 1188, 1277, 1356 };
    constexpr std::array<std::size_t, kNumCombs> kCombBaseR { 1139, 1211, 1300, 1379 };
    constexpr std::array<std::size_t, kNumAllpasses> kApBaseL { 556, 441 };
    constexpr std::array<std::size_t, kNumAllpasses> kApBaseR { 579, 464 };

    for (std::size_t i = 0; i < kNumCombs; ++i)
    {
        combL_[i].resize(static_cast<std::size_t>(std::max(16.0, static_cast<double>(kCombBaseL[i]) * scale)));
        combR_[i].resize(static_cast<std::size_t>(std::max(16.0, static_cast<double>(kCombBaseR[i]) * scale)));
    }
    for (std::size_t i = 0; i < kNumAllpasses; ++i)
    {
        allpassL_[i].resize(static_cast<std::size_t>(std::max(16.0, static_cast<double>(kApBaseL[i]) * scale)));
        allpassR_[i].resize(static_cast<std::size_t>(std::max(16.0, static_cast<double>(kApBaseR[i]) * scale)));
    }

    reset();
}

void PerformFx::reset() noexcept
{
    svfL_.reset();
    svfR_.reset();

    crushHoldL_ = 0.0f;
    crushHoldR_ = 0.0f;
    crushPhase_ = 0.0f;

    std::fill(stutterBufL_.begin(), stutterBufL_.end(), 0.0f);
    std::fill(stutterBufR_.begin(), stutterBufR_.end(), 0.0f);
    stutterWritePos_ = 0;
    stutterSliceStart_ = 0;
    stutterReadOffset_ = 0;
    stutterActive_ = false;

    for (auto& c : combL_)
        c.clear();
    for (auto& c : combR_)
        c.clear();
    for (auto& a : allpassL_)
        a.clear();
    for (auto& a : allpassR_)
        a.clear();

    std::fill(tapeBufL_.begin(), tapeBufL_.end(), 0.0f);
    std::fill(tapeBufR_.begin(), tapeBufR_.end(), 0.0f);
    tapeWritePos_ = 0;
    tapeReadPos_ = 0.0;
    tapeSpeed_ = 1.0;
    tapeBraking_ = false;

    filterSmooth_.setCurrentAndTargetValue(params_.filterAmount);
    crushSmooth_.setCurrentAndTargetValue(params_.crushAmount);
    reverbSmooth_.setCurrentAndTargetValue(params_.reverbAmount);
}

void PerformFx::setParameters(const PerformFxParams& params) noexcept
{
    params_.filterAmount = std::clamp(params.filterAmount, -1.0f, 1.0f);
    params_.filterResonance = std::clamp(params.filterResonance, 0.0f, 0.9f);
    params_.stutterAmount = std::clamp(params.stutterAmount, 0.0f, 1.0f);
    params_.bpm = std::clamp(params.bpm, 40.0, 240.0);
    params_.crushAmount = std::clamp(params.crushAmount, 0.0f, 1.0f);
    params_.reverbAmount = std::clamp(params.reverbAmount, 0.0f, 1.0f);
    params_.tapeStopAmount = std::clamp(params.tapeStopAmount, 0.0f, 1.0f);

    filterSmooth_.setTargetValue(params_.filterAmount);
    crushSmooth_.setTargetValue(params_.crushAmount);
    reverbSmooth_.setTargetValue(params_.reverbAmount);
}

void PerformFx::processFilter(float& l, float& r, float amount) noexcept
{
    if (std::abs(amount) < 0.01f)
        return;

    const bool isLowPass = amount < 0.0f;
    const float mag = std::abs(amount);

    // Map mag in [0, 1] exponentially to cutoff frequency
    const double cutoff = isLowPass
        ? 18000.0 * std::pow(180.0 / 18000.0, static_cast<double>(mag))
        : 30.0 * std::pow(9000.0 / 30.0, static_cast<double>(mag));

    const double clampedCutoff = std::clamp(cutoff, 25.0, spec_.sampleRate * 0.45);
    const float g = static_cast<float>(std::tan(std::numbers::pi * clampedCutoff / spec_.sampleRate));
    const float k = 2.0f - 1.85f * params_.filterResonance;
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;

    auto stepSvf = [&](float input, SvfChannel& st) noexcept -> float
    {
        const float v3 = input - st.ic2eq;
        const float v1 = a1 * st.ic1eq + a2 * v3;
        const float v2 = st.ic2eq + a2 * st.ic1eq + a3 * v3;
        st.ic1eq = 2.0f * v1 - st.ic1eq;
        st.ic2eq = 2.0f * v2 - st.ic2eq;
        return isLowPass ? v2 : (input - k * v1 - v2);
    };

    const float wetL = stepSvf(l, svfL_);
    const float wetR = stepSvf(r, svfR_);

    // Smooth crossfade near 0 so engaging/disengaging is click-free
    const float blend = std::clamp((mag - 0.01f) / 0.08f, 0.0f, 1.0f);
    l = l + (wetL - l) * blend;
    r = r + (wetR - r) * blend;
}

void PerformFx::processCrush(float& l, float& r, float amount) noexcept
{
    if (amount < 0.005f)
        return;

    // Sample-rate reduction factor: 1.0 -> 20.0
    const float rateDiv = 1.0f + amount * amount * 19.0f;
    crushPhase_ += 1.0f;
    if (crushPhase_ >= rateDiv)
    {
        crushPhase_ -= rateDiv;
        crushHoldL_ = l;
        crushHoldR_ = r;
    }

    // Bit depth: 16 -> 4 bits
    const float bits = 16.0f - amount * 12.0f;
    const float levels = std::pow(2.0f, bits) * 0.5f;
    const float qL = std::round(crushHoldL_ * levels) / levels;
    const float qR = std::round(crushHoldR_ * levels) / levels;

    const float warmL = std::tanh(qL * (1.0f + amount * 0.6f));
    const float warmR = std::tanh(qR * (1.0f + amount * 0.6f));

    l = l + (warmL - l) * amount;
    r = r + (warmR - r) * amount;
}

void PerformFx::processStutter(float& l, float& r, float amount) noexcept
{
    if (stutterBufL_.empty())
        return;

    const std::size_t bufSize = stutterBufL_.size();
    const bool wantActive = amount > 0.02f;

    if (!wantActive)
    {
        stutterBufL_[stutterWritePos_] = l;
        stutterBufR_[stutterWritePos_] = r;
        stutterWritePos_ = (stutterWritePos_ + 1) % bufSize;
        stutterActive_ = false;
        return;
    }

    // Choose musical division from amount: 1/4, 1/8, 1/16, 1/32
    double divisionBeats = 1.0;
    if (amount < 0.25f)
        divisionBeats = 1.0;       // 1/4 note
    else if (amount < 0.5f)
        divisionBeats = 0.5;       // 1/8 note
    else if (amount < 0.75f)
        divisionBeats = 0.25;      // 1/16 note
    else
        divisionBeats = 0.125;     // 1/32 note

    const double samplesPerBeat = (60.0 / params_.bpm) * spec_.sampleRate;
    const auto desiredLen = static_cast<std::size_t>(
        std::clamp(samplesPerBeat * divisionBeats, 256.0, static_cast<double>(bufSize - 1)));

    if (!stutterActive_)
    {
        stutterActive_ = true;
        stutterSliceLen_ = desiredLen;
        stutterSliceStart_ = (stutterWritePos_ + bufSize - stutterSliceLen_) % bufSize;
        stutterReadOffset_ = 0;
    }
    else if (desiredLen != stutterSliceLen_)
    {
        stutterSliceLen_ = desiredLen;
        stutterReadOffset_ %= stutterSliceLen_;
    }

    const std::size_t readIdx = (stutterSliceStart_ + stutterReadOffset_) % bufSize;
    float outL = stutterBufL_[readIdx];
    float outR = stutterBufR_[readIdx];

    // Gentle 32-sample edge fade to avoid loop clicks
    constexpr std::size_t kFade = 32;
    float env = 1.0f;
    if (stutterReadOffset_ < kFade)
        env = static_cast<float>(stutterReadOffset_) / static_cast<float>(kFade);
    else if (stutterReadOffset_ + kFade >= stutterSliceLen_)
        env = static_cast<float>(stutterSliceLen_ - stutterReadOffset_) / static_cast<float>(kFade);

    l = outL * env;
    r = outR * env;

    stutterReadOffset_ = (stutterReadOffset_ + 1) % stutterSliceLen_;
}

void PerformFx::processReverb(float& l, float& r, float amount) noexcept
{
    if (amount < 0.005f)
        return;

    const float monoIn = (l + r) * 0.25f;
    const float feedback = 0.65f + amount * 0.26f;
    const float damp1 = 0.35f;
    const float damp2 = 1.0f - damp1;

    float wetL = 0.0f;
    float wetR = 0.0f;
    for (std::size_t i = 0; i < kNumCombs; ++i)
    {
        wetL += combL_[i].process(monoIn, feedback, damp1, damp2);
        wetR += combR_[i].process(monoIn, feedback, damp1, damp2);
    }

    for (std::size_t i = 0; i < kNumAllpasses; ++i)
    {
        wetL = allpassL_[i].process(wetL);
        wetR = allpassR_[i].process(wetR);
    }

    const float dryMix = 1.0f - amount * 0.45f;
    const float wetMix = amount * 0.55f;
    l = l * dryMix + wetL * wetMix;
    r = r * dryMix + wetR * wetMix;
}

void PerformFx::processTapeStop(float& l, float& r, float amount) noexcept
{
    if (tapeBufL_.empty())
        return;

    const std::size_t bufSize = tapeBufL_.size();
    tapeBufL_[tapeWritePos_] = l;
    tapeBufR_[tapeWritePos_] = r;

    const bool braking = amount > 0.05f;
    if (braking && !tapeBraking_)
    {
        tapeBraking_ = true;
        tapeReadPos_ = static_cast<double>(tapeWritePos_);
    }

    if (braking)
    {
        // Deceleration time from ~0.6s (low amount) to ~0.12s (full amount)
        const double brakeTimeSec = 0.65 - static_cast<double>(amount) * 0.52;
        const double decelPerSample = 1.0 / std::max(1.0, brakeTimeSec * spec_.sampleRate);
        tapeSpeed_ = std::max(0.0, tapeSpeed_ - decelPerSample);
    }
    else if (tapeBraking_)
    {
        // Spin back up smoothly
        const double accelPerSample = 1.0 / std::max(1.0, 0.12 * spec_.sampleRate);
        tapeSpeed_ = std::min(1.0, tapeSpeed_ + accelPerSample);
        if (tapeSpeed_ >= 0.999)
        {
            tapeSpeed_ = 1.0;
            tapeBraking_ = false;
        }
    }

    if (tapeBraking_)
    {
        if (tapeSpeed_ <= 0.001)
        {
            l = 0.0f;
            r = 0.0f;
        }
        else
        {
            const double wrapped = std::fmod(tapeReadPos_, static_cast<double>(bufSize));
            const double pos = wrapped < 0.0 ? wrapped + static_cast<double>(bufSize) : wrapped;
            const auto i0 = static_cast<std::size_t>(pos) % bufSize;
            const auto i1 = (i0 + 1) % bufSize;
            const float frac = static_cast<float>(pos - std::floor(pos));

            const float fadeOut = static_cast<float>(std::min(1.0, tapeSpeed_ * 12.0));
            l = (tapeBufL_[i0] + (tapeBufL_[i1] - tapeBufL_[i0]) * frac) * fadeOut;
            r = (tapeBufR_[i0] + (tapeBufR_[i1] - tapeBufR_[i0]) * frac) * fadeOut;

            tapeReadPos_ = std::fmod(pos + tapeSpeed_, static_cast<double>(bufSize));
        }
    }

    tapeWritePos_ = (tapeWritePos_ + 1) % bufSize;
}

void PerformFx::process(float* left, float* right, std::size_t numSamples) noexcept
{
    if (numSamples == 0 || left == nullptr || right == nullptr)
        return;

    for (std::size_t i = 0; i < numSamples; ++i)
    {
        float l = left[i];
        float r = right[i];

        const float filterVal = filterSmooth_.getNextValue();
        const float crushVal = crushSmooth_.getNextValue();
        const float reverbVal = reverbSmooth_.getNextValue();

        processCrush(l, r, crushVal);
        processFilter(l, r, filterVal);
        processStutter(l, r, params_.stutterAmount);
        processReverb(l, r, reverbVal);
        processTapeStop(l, r, params_.tapeStopAmount);

        left[i] = l;
        right[i] = r;
    }
}

} // namespace rokaj::dsp
