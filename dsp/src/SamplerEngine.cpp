#include "rokaj/dsp/SamplerEngine.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rokaj::dsp
{

SamplerEngine::SamplerEngine() noexcept
{
    for (std::size_t i = 0; i < kTotalPads; ++i)
        padSettings_[i].colourArgb = kDefaultPadPalette[i % kDefaultPadPalette.size()];
}

void SamplerEngine::prepare(const ProcessSpec& spec) noexcept
{
    spec_ = spec;
    if (spec_.sampleRate <= 0.0)
        spec_.sampleRate = 44100.0;

    reset();
}

void SamplerEngine::reset() noexcept
{
    stopAllVoices();
}

void SamplerEngine::setPadSample(std::size_t padIndex, SampleBufferPtr sample) noexcept
{
    if (padIndex >= kTotalPads)
        return;

    stopPad(padIndex);
    padSamples_[padIndex] = std::move(sample);
}

void SamplerEngine::setPadSettings(std::size_t padIndex, const PadSettings& settings) noexcept
{
    if (padIndex >= kTotalPads)
        return;

    PadSettings clean = settings;
    clean.sanitize();
    padSettings_[padIndex] = clean;
}

SampleBufferPtr SamplerEngine::getPadSample(std::size_t padIndex) const noexcept
{
    if (padIndex >= kTotalPads)
        return nullptr;
    return padSamples_[padIndex];
}

const PadSettings& SamplerEngine::getPadSettings(std::size_t padIndex) const noexcept
{
    static const PadSettings kDefaultSettings {};
    if (padIndex >= kTotalPads)
        return kDefaultSettings;
    return padSettings_[padIndex];
}

void SamplerEngine::chokeVoicesInGroup(int chokeGroup) noexcept
{
    if (chokeGroup <= 0)
        return;

    const float fastRelease = static_cast<float>(1.0 / std::max(1.0, spec_.sampleRate * 0.005));
    for (auto& voice : voices_)
    {
        if (voice.active && voice.chokeGroup == chokeGroup)
        {
            voice.stage = EnvStage::Release;
            voice.releaseDecrement = std::max(voice.releaseDecrement, fastRelease);
        }
    }
}

SamplerEngine::Voice* SamplerEngine::allocateVoice() noexcept
{
    for (auto& voice : voices_)
    {
        if (!voice.active)
            return &voice;
    }

    // Steal oldest releasing voice first, otherwise oldest active voice
    Voice* oldest = &voices_[0];
    for (auto& voice : voices_)
    {
        const bool currentReleasing = (voice.stage == EnvStage::Release);
        const bool oldestReleasing = (oldest->stage == EnvStage::Release);
        if (currentReleasing && !oldestReleasing)
        {
            oldest = &voice;
        }
        else if (currentReleasing == oldestReleasing && voice.age < oldest->age)
        {
            oldest = &voice;
        }
    }
    return oldest;
}

void SamplerEngine::triggerPad(std::size_t padIndex, float velocity, int semitoneOffset, bool forceGate) noexcept
{
    if (padIndex >= kTotalPads)
        return;

    const auto& sample = padSamples_[padIndex];
    if (!sample || sample->empty())
        return;

    const auto& settings = padSettings_[padIndex];

    if (settings.chokeGroup > 0)
        chokeVoicesInGroup(settings.chokeGroup);

    Voice* voice = allocateVoice();
    if (voice == nullptr)
        return;

    const double totalSamples = static_cast<double>(sample->numSamples());
    const double startSamp = std::clamp(
        static_cast<double>(settings.startNormalized) * totalSamples,
        0.0,
        std::max(0.0, totalSamples - 1.0));
    const double endSamp = std::clamp(
        static_cast<double>(settings.endNormalized) * totalSamples,
        startSamp + 1.0,
        totalSamples);

    const double totalPitch = static_cast<double>(settings.pitchSemitones) + static_cast<double>(semitoneOffset);
    const double sampleRateRatio = (sample->sampleRate > 0.0 ? sample->sampleRate : spec_.sampleRate) / spec_.sampleRate;
    const double rate = std::max(0.01, sampleRateRatio * semitonesToRatio(totalPitch));

    const float padGain = dbToGain(settings.gainDb) * std::clamp(velocity, 0.0f, 1.0f);
    const float panAngle = (settings.pan + 1.0f) * 0.25f * std::numbers::pi_v<float>;
    const float gainL = padGain * std::cos(panAngle) * std::numbers::sqrt2_v<float>;
    const float gainR = padGain * std::sin(panAngle) * std::numbers::sqrt2_v<float>;

    const double attackSamples = std::max(1.0, (static_cast<double>(settings.attackMs) * 0.001) * spec_.sampleRate);
    const double releaseSamples = std::max(1.0, (static_cast<double>(settings.releaseMs) * 0.001) * spec_.sampleRate);

    voice->active = true;
    voice->padIndex = padIndex;
    voice->semitoneOffset = semitoneOffset;
    voice->gateMode = forceGate || !settings.oneShot;
    voice->chokeGroup = settings.chokeGroup;
    voice->age = ++voiceCounter_;
    voice->sample = sample;
    voice->startSample = startSamp;
    voice->endSample = endSamp;
    voice->readPos = settings.reverse ? std::max(startSamp, endSamp - 1.0) : startSamp;
    voice->stepRate = rate;
    voice->reverse = settings.reverse;
    voice->loop = settings.loop;
    voice->velocity = std::clamp(velocity, 0.0f, 1.0f);
    voice->gainL = gainL;
    voice->gainR = gainR;
    voice->attackIncrement = static_cast<float>(1.0 / attackSamples);
    voice->releaseDecrement = static_cast<float>(1.0 / releaseSamples);

    if (settings.attackMs <= 0.1f)
    {
        voice->stage = EnvStage::Sustain;
        voice->envGain = 1.0f;
    }
    else
    {
        voice->stage = EnvStage::Attack;
        voice->envGain = 0.0f;
    }
}

void SamplerEngine::releasePad(std::size_t padIndex, int semitoneOffset) noexcept
{
    for (auto& voice : voices_)
    {
        if (voice.active && voice.padIndex == padIndex && voice.semitoneOffset == semitoneOffset && voice.gateMode)
        {
            voice.stage = EnvStage::Release;
        }
    }
}

void SamplerEngine::stopPad(std::size_t padIndex) noexcept
{
    for (auto& voice : voices_)
    {
        if (voice.active && voice.padIndex == padIndex)
        {
            voice.active = false;
            voice.stage = EnvStage::Idle;
            voice.sample.reset();
        }
    }
    updateTelemetry();
}

void SamplerEngine::stopAllVoices() noexcept
{
    for (auto& voice : voices_)
    {
        voice.active = false;
        voice.stage = EnvStage::Idle;
        voice.sample.reset();
    }
    updateTelemetry();
}

void SamplerEngine::renderBlock(float* outputL, float* outputR, std::size_t numSamples) noexcept
{
    if (numSamples == 0 || outputL == nullptr || outputR == nullptr)
        return;

    for (auto& voice : voices_)
    {
        if (!voice.active || !voice.sample || voice.sample->empty())
            continue;

        const auto& leftData = voice.sample->left;
        const auto& rightData = voice.sample->right;
        const std::size_t maxIdx = voice.sample->numSamples() - 1;
        const double loopLen = std::max(1.0, voice.endSample - voice.startSample);

        for (std::size_t i = 0; i < numSamples; ++i)
        {
            if (voice.stage == EnvStage::Attack)
            {
                voice.envGain += voice.attackIncrement;
                if (voice.envGain >= 1.0f)
                {
                    voice.envGain = 1.0f;
                    voice.stage = EnvStage::Sustain;
                }
            }
            else if (voice.stage == EnvStage::Release)
            {
                voice.envGain -= voice.releaseDecrement;
                if (voice.envGain <= 0.0f)
                {
                    voice.envGain = 0.0f;
                    voice.active = false;
                    voice.stage = EnvStage::Idle;
                    voice.sample.reset();
                    break;
                }
            }

            const double clampedPos = std::clamp(voice.readPos, 0.0, static_cast<double>(maxIdx));
            const auto idx0 = static_cast<std::size_t>(clampedPos);
            const auto idx1 = std::min(idx0 + 1, maxIdx);
            const float frac = static_cast<float>(clampedPos - static_cast<double>(idx0));

            const float sL = leftData[idx0] + (leftData[idx1] - leftData[idx0]) * frac;
            const float sR = rightData[idx0] + (rightData[idx1] - rightData[idx0]) * frac;

            outputL[i] += sL * voice.gainL * voice.envGain;
            outputR[i] += sR * voice.gainR * voice.envGain;

            if (!voice.reverse)
            {
                voice.readPos += voice.stepRate;
                if (voice.readPos >= voice.endSample)
                {
                    if (voice.loop)
                    {
                        voice.readPos = voice.startSample + std::fmod(voice.readPos - voice.startSample, loopLen);
                    }
                    else
                    {
                        voice.active = false;
                        voice.stage = EnvStage::Idle;
                        voice.sample.reset();
                        break;
                    }
                }
            }
            else
            {
                voice.readPos -= voice.stepRate;
                if (voice.readPos < voice.startSample)
                {
                    if (voice.loop)
                    {
                        voice.readPos = voice.endSample - 1.0 - std::fmod(voice.startSample - voice.readPos, loopLen);
                        if (voice.readPos < voice.startSample)
                            voice.readPos = voice.startSample;
                    }
                    else
                    {
                        voice.active = false;
                        voice.stage = EnvStage::Idle;
                        voice.sample.reset();
                        break;
                    }
                }
            }
        }
    }

    updateTelemetry();
}

void SamplerEngine::updateTelemetry() noexcept
{
    std::array<bool, kTotalPads> playing {};
    std::array<float, kTotalPads> playhead {};
    std::array<std::uint64_t, kTotalPads> newestAge {};
    std::size_t activeCount = 0;

    for (const auto& voice : voices_)
    {
        if (!voice.active || !voice.sample || voice.sample->empty())
            continue;

        ++activeCount;
        const std::size_t pad = voice.padIndex;
        if (pad < kTotalPads && voice.age >= newestAge[pad])
        {
            playing[pad] = true;
            newestAge[pad] = voice.age;
            const double norm = voice.readPos / static_cast<double>(voice.sample->numSamples());
            playhead[pad] = static_cast<float>(std::clamp(norm, 0.0, 1.0));
        }
    }

    for (std::size_t i = 0; i < kTotalPads; ++i)
    {
        padPlayingTelemetry_[i].store(playing[i], std::memory_order_relaxed);
        padPlayheadTelemetry_[i].store(playhead[i], std::memory_order_relaxed);
    }
    activeVoiceCount_.store(activeCount, std::memory_order_relaxed);
}

bool SamplerEngine::isPadPlaying(std::size_t padIndex) const noexcept
{
    if (padIndex >= kTotalPads)
        return false;
    return padPlayingTelemetry_[padIndex].load(std::memory_order_relaxed);
}

float SamplerEngine::getPadPlayheadNormalized(std::size_t padIndex) const noexcept
{
    if (padIndex >= kTotalPads)
        return 0.0f;
    return padPlayheadTelemetry_[padIndex].load(std::memory_order_relaxed);
}

std::size_t SamplerEngine::getActiveVoiceCount() const noexcept
{
    return activeVoiceCount_.load(std::memory_order_relaxed);
}

} // namespace rokaj::dsp
