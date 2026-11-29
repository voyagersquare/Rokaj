#include "rokaj/dsp/SamplerEngine.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rokaj::dsp
{

namespace
{
[[nodiscard]] inline float sampleLinear(const std::vector<float>& data, double pos, std::size_t maxIdx) noexcept
{
    const double clamped = std::clamp(pos, 0.0, static_cast<double>(maxIdx));
    const auto i0 = static_cast<std::size_t>(clamped);
    const auto i1 = std::min(i0 + 1, maxIdx);
    const float frac = static_cast<float>(clamped - static_cast<double>(i0));
    return data[i0] + (data[i1] - data[i0]) * frac;
}
} // namespace

SamplerEngine::SamplerEngine() noexcept
{
    for (std::size_t i = 0; i < kTotalPads; ++i)
        padSettings_[i].colourArgb = kDefaultPadPalette[i % kDefaultPadPalette.size()];
}

void SamplerEngine::prepare(const ProcessSpec& spec)
{
    spec_ = spec;
    if (spec_.sampleRate <= 0.0)
        spec_.sampleRate = 44100.0;

    const std::size_t scratchCap = std::max<std::size_t>(spec_.maxBlockSize, 2048);
    padScratchL_.assign(scratchCap, 0.0f);
    padScratchR_.assign(scratchCap, 0.0f);

    reset();
}

void SamplerEngine::reset() noexcept
{
    stopAllVoices();
}

void SamplerEngine::setBpm(double bpm) noexcept
{
    bpm_ = std::clamp(bpm, 40.0, 240.0);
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

    Voice* oldest = &voices_[0];
    for (auto& voice : voices_)
    {
        const bool currentReleasing = (voice.stage == EnvStage::Release);
        const bool oldestReleasing = (oldest->stage == EnvStage::Release);
        if (currentReleasing && !oldestReleasing)
            oldest = &voice;
        else if (currentReleasing == oldestReleasing && voice.age < oldest->age)
            oldest = &voice;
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
    const double regionLen = std::max(1.0, endSamp - startSamp);

    const double totalPitch = static_cast<double>(settings.pitchSemitones) + static_cast<double>(semitoneOffset);
    const double sampleRateRatio = (sample->sampleRate > 0.0 ? sample->sampleRate : spec_.sampleRate) / spec_.sampleRate;
    const double pitchRate = std::max(0.01, sampleRateRatio * semitonesToRatio(totalPitch));

    // Calculate BPM-synced time progression rate when Time-Stretch is enabled
    double timeRate = pitchRate;
    bool useStretch = settings.stretchEnabled && regionLen >= 256.0;
    if (useStretch)
    {
        const double targetSeconds = (static_cast<double>(settings.stretchBeats) / bpm_) * 60.0;
        const double targetOutSamples = std::max(1.0, targetSeconds * spec_.sampleRate);
        timeRate = std::clamp(regionLen / targetOutSamples, 0.05, 8.0);
    }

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
    voice->stepRate = pitchRate;
    voice->timeStepRate = timeRate;
    voice->stretchEnabled = useStretch;
    voice->grainSizeSamples = std::clamp(spec_.sampleRate * 0.042, 128.0, std::max(128.0, regionLen * 0.45));
    voice->grainPhase = 0.0;
    voice->grainOriginA = voice->readPos;
    voice->grainOriginB = voice->readPos;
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
            voice.stage = EnvStage::Release;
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

void SamplerEngine::renderVoice(Voice& voice, float* outL, float* outR, std::size_t numSamples) noexcept
{
    if (!voice.active || !voice.sample || voice.sample->empty())
        return;

    const auto& leftData = voice.sample->left;
    const auto& rightData = voice.sample->right;
    const std::size_t maxIdx = voice.sample->numSamples() - 1;
    const double loopLen = std::max(1.0, voice.endSample - voice.startSample);
    const double dir = voice.reverse ? -1.0 : 1.0;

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

        float sL = 0.0f;
        float sR = 0.0f;

        if (!voice.stretchEnabled)
        {
            sL = sampleLinear(leftData, voice.readPos, maxIdx);
            sR = sampleLinear(rightData, voice.readPos, maxIdx);
            voice.readPos += dir * voice.stepRate;
        }
        else
        {
            // Dual-Grain Hann-Windowed Overlap-Add (constant-sum sin^2(pi*p) + sin^2(pi*(p+0.5)) == 1.0)
            const double phaseInc = 1.0 / std::max(64.0, voice.grainSizeSamples);
            const double prevPhase = voice.grainPhase;
            const double phaseA = prevPhase;
            const double phaseB = std::fmod(prevPhase + 0.5, 1.0);

            const double offsetA = phaseA * voice.grainSizeSamples * voice.stepRate;
            const double offsetB = phaseB * voice.grainSizeSamples * voice.stepRate;

            auto wrapRegion = [&](double pos) noexcept -> double {
                if (pos >= voice.startSample && pos < voice.endSample)
                    return pos;
                if (voice.loop)
                {
                    double wrapped = std::fmod(pos - voice.startSample, loopLen);
                    if (wrapped < 0.0)
                        wrapped += loopLen;
                    return voice.startSample + wrapped;
                }
                return std::clamp(pos, voice.startSample, std::max(voice.startSample, voice.endSample - 1.0));
            };

            const double posA = wrapRegion(voice.grainOriginA + dir * offsetA);
            const double posB = wrapRegion(voice.grainOriginB + dir * offsetB);

            const double sinA = std::sin(std::numbers::pi * phaseA);
            const double sinB = std::sin(std::numbers::pi * phaseB);
            const float winA = static_cast<float>(sinA * sinA);
            const float winB = static_cast<float>(sinB * sinB);

            sL = sampleLinear(leftData, posA, maxIdx) * winA + sampleLinear(leftData, posB, maxIdx) * winB;
            sR = sampleLinear(rightData, posA, maxIdx) * winA + sampleLinear(rightData, posB, maxIdx) * winB;

            // Advance main playhead at BPM-synced time rate
            voice.readPos += dir * voice.timeStepRate;
            voice.grainPhase += phaseInc;

            // Relaunch grain A when phase wraps 1.0 -> 0.0; relaunch grain B when crossing 0.5
            if (prevPhase < 0.5 && voice.grainPhase >= 0.5)
                voice.grainOriginB = voice.readPos;
            if (voice.grainPhase >= 1.0)
            {
                voice.grainPhase -= 1.0;
                voice.grainOriginA = voice.readPos;
            }
        }

        outL[i] += sL * voice.gainL * voice.envGain;
        outR[i] += sR * voice.gainR * voice.envGain;

        if (!voice.reverse)
        {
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

void SamplerEngine::renderBlock(float* outputL, float* outputR, std::size_t numSamples) noexcept
{
    if (numSamples == 0 || outputL == nullptr || outputR == nullptr)
        return;

    for (auto& voice : voices_)
        renderVoice(voice, outputL, outputR, numSamples);

    updateTelemetry();
}

void SamplerEngine::renderBlockWithMixer(
    MixerBus& mixer,
    float* masterL,
    float* masterR,
    std::size_t numSamples,
    PadInsertCallback insertCallback,
    void* insertUserData,
    const std::array<bool, kTotalPads>* forceActivePads) noexcept
{
    if (numSamples == 0 || masterL == nullptr || masterR == nullptr)
        return;

    const std::size_t chunkLimit = padScratchL_.size();
    if (chunkLimit == 0)
    {
        renderBlock(masterL, masterR, numSamples);
        return;
    }

    bool anySolo = false;
    for (std::size_t p = 0; p < kTotalPads; ++p)
    {
        if (padSettings_[p].solo)
        {
            anySolo = true;
            break;
        }
    }

    std::array<bool, kTotalPads> activePads {};
    if (forceActivePads != nullptr)
        activePads = *forceActivePads;

    for (const auto& voice : voices_)
    {
        if (voice.active && voice.padIndex < kTotalPads)
            activePads[voice.padIndex] = true;
    }

    std::size_t offset = 0;
    while (offset < numSamples)
    {
        const std::size_t n = std::min(chunkLimit, numSamples - offset);

        for (std::size_t p = 0; p < kTotalPads; ++p)
        {
            if (!activePads[p])
                continue;

            std::fill_n(padScratchL_.data(), n, 0.0f);
            std::fill_n(padScratchR_.data(), n, 0.0f);

            for (auto& voice : voices_)
            {
                if (voice.active && voice.padIndex == p)
                    renderVoice(voice, padScratchL_.data(), padScratchR_.data(), n);
            }

            if (insertCallback != nullptr)
                insertCallback(insertUserData, p, padScratchL_.data(), padScratchR_.data(), n);

            mixer.processPadStrip(
                p,
                padSettings_[p],
                anySolo,
                padScratchL_.data(),
                padScratchR_.data(),
                masterL + offset,
                masterR + offset,
                n);
        }

        offset += n;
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
