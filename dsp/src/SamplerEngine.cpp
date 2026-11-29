#include "rokaj/dsp/SamplerEngine.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rokaj::dsp
{

namespace
{
[[nodiscard]] inline float sampleCubic(const std::vector<float>& data, double pos, std::size_t maxIdx) noexcept
{
    if (maxIdx == 0)
        return data[0];

    const double clamped = std::clamp(pos, 0.0, static_cast<double>(maxIdx));
    const auto i1 = static_cast<std::size_t>(clamped);
    const std::size_t i0 = (i1 > 0) ? (i1 - 1) : 0;
    const std::size_t i2 = std::min(i1 + 1, maxIdx);
    const std::size_t i3 = std::min(i1 + 2, maxIdx);
    const float t = static_cast<float>(clamped - static_cast<double>(i1));

    const float y0 = data[i0];
    const float y1 = data[i1];
    const float y2 = data[i2];
    const float y3 = data[i3];

    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

[[nodiscard]] inline double wrapOrClampPos(double pos, double startSample, double endSample, bool loop) noexcept
{
    const double loopLen = std::max(1.0, endSample - startSample);
    if (pos >= startSample && pos < endSample)
        return pos;

    if (loop)
    {
        double wrapped = std::fmod(pos - startSample, loopLen);
        if (wrapped < 0.0)
            wrapped += loopLen;
        return startSample + wrapped;
    }
    return std::clamp(pos, startSample, std::max(startSample, endSample - 1.0));
}

// Melodic WSOLA phase alignment: searches [-searchRadius, +searchRadius] around targetPos
// to find the waveform offset with maximum normalized cross-correlation against refPos
// (the outgoing grain's natural continuation), preventing phase cancellation & metallic flanging.
[[nodiscard]] double findBestWsolaOrigin(
    const std::vector<float>& left,
    const std::vector<float>& right,
    std::size_t maxIdx,
    double targetPos,
    double refPos,
    double startSample,
    double endSample,
    double dir,
    double sampleRate,
    bool loop) noexcept
{
    const double regionLen = endSample - startSample;
    if (regionLen < 512.0)
        return wrapOrClampPos(targetPos, startSample, endSample, loop);

    const int searchRadius = static_cast<int>(std::clamp(sampleRate * 0.011, 128.0, std::min(640.0, regionLen * 0.2)));
    constexpr int kComparePoints = 40;
    constexpr int kCompareStride = 4;
    constexpr int kCoarseStep = 8;

    auto scoreCandidate = [&](double candOrigin) noexcept -> float {
        float dot = 0.0f;
        float eRef = 1e-9f;
        float eCand = 1e-9f;

        for (int k = 0; k < kComparePoints; ++k)
        {
            const double off = dir * static_cast<double>(k * kCompareStride);
            const auto rIdx = static_cast<std::size_t>(std::clamp(wrapOrClampPos(refPos + off, startSample, endSample, loop), 0.0, static_cast<double>(maxIdx)));
            const auto cIdx = static_cast<std::size_t>(std::clamp(wrapOrClampPos(candOrigin + off, startSample, endSample, loop), 0.0, static_cast<double>(maxIdx)));

            const float rv = 0.5f * (left[rIdx] + right[rIdx]);
            const float cv = 0.5f * (left[cIdx] + right[cIdx]);
            dot += rv * cv;
            eRef += rv * rv;
            eCand += cv * cv;
        }
        return dot / std::sqrt(eRef * eCand);
    };

    int bestOffset = 0;
    float bestScore = -2.0f;

    // Coarse search
    for (int off = -searchRadius; off <= searchRadius; off += kCoarseStep)
    {
        const double cand = wrapOrClampPos(targetPos + static_cast<double>(off), startSample, endSample, loop);
        const float score = scoreCandidate(cand);
        if (score > bestScore)
        {
            bestScore = score;
            bestOffset = off;
        }
    }

    // Fine sample-exact refinement around best coarse lag
    const int fineMin = std::max(-searchRadius, bestOffset - kCoarseStep);
    const int fineMax = std::min(searchRadius, bestOffset + kCoarseStep);
    for (int off = fineMin; off <= fineMax; ++off)
    {
        const double cand = wrapOrClampPos(targetPos + static_cast<double>(off), startSample, endSample, loop);
        const float score = scoreCandidate(cand);
        if (score > bestScore)
        {
            bestScore = score;
            bestOffset = off;
        }
    }

    return wrapOrClampPos(targetPos + static_cast<double>(bestOffset), startSample, endSample, loop);
}
} // namespace

SamplerEngine::SamplerEngine()
    : padTransients_(kTotalPads)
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

void SamplerEngine::analyzeTransients(const SampleBuffer& sample, PadTransientMap& outMap) noexcept
{
    outMap.count = 0;
    const std::size_t total = sample.numSamples();
    if (total < 512)
        return;

    const double sr = sample.sampleRate > 0.0 ? sample.sampleRate : 44100.0;
    const std::size_t hop = std::max<std::size_t>(64, static_cast<std::size_t>(sr * 0.005)); // 5 ms analysis frames
    const std::size_t minSpacing = std::max<std::size_t>(hop * 2, static_cast<std::size_t>(sr * 0.045)); // 45 ms min hit spacing

    // Always place initial marker at 0
    outMap.positions[outMap.count++] = 0.0;

    float slowEnv = 0.0f;
    float prevFast = 0.0f;
    std::size_t lastMarker = 0;

    for (std::size_t pos = 0; pos + hop <= total && outMap.count < kMaxTransients; pos += hop)
    {
        float sumSq = 0.0f;
        for (std::size_t k = 0; k < hop; ++k)
        {
            const float mono = 0.5f * (sample.left[pos + k] + sample.right[pos + k]);
            sumSq += mono * mono;
        }
        const float fastRms = std::sqrt(sumSq / static_cast<float>(hop));

        if (pos == 0)
        {
            slowEnv = fastRms;
            prevFast = fastRms;
            continue;
        }

        const float flux = fastRms - prevFast;
        const bool strongOnset = (fastRms > 0.035f)
            && (flux > 0.02f)
            && (fastRms > slowEnv * 1.65f + 0.015f);

        if (strongOnset && (pos - lastMarker) >= minSpacing)
        {
            // Backtrack slightly (~3 ms) so the transient attack leading edge is never clipped
            const double lead = std::max(0.0, static_cast<double>(pos) - sr * 0.003);
            outMap.positions[outMap.count++] = lead;
            lastMarker = pos;
        }

        slowEnv = slowEnv * 0.88f + fastRms * 0.12f;
        prevFast = fastRms;
    }
}

void SamplerEngine::findBeatsSlice(const Voice& voice, double pos, int& outSliceIdx, double& outStart, double& outEnd) const noexcept
{
    const double regionStart = voice.startSample;
    const double regionEnd = voice.endSample;
    const double regionLen = std::max(1.0, regionEnd - regionStart);

    // Check if the pad has detected rhythmic transients within [regionStart, regionEnd]
    if (voice.padIndex < kTotalPads)
    {
        const auto& tmap = padTransients_[voice.padIndex];
        if (tmap.count >= 2)
        {
            // Find transient slice bracketing pos
            int foundIdx = 0;
            double sStart = regionStart;
            double sEnd = regionEnd;

            for (std::size_t i = 0; i < tmap.count; ++i)
            {
                const double m = tmap.positions[i];
                if (m <= regionStart)
                {
                    sStart = regionStart;
                    foundIdx = static_cast<int>(i);
                    continue;
                }
                if (m >= regionEnd)
                {
                    sEnd = regionEnd;
                    break;
                }
                if (m <= pos)
                {
                    sStart = m;
                    foundIdx = static_cast<int>(i);
                }
                else
                {
                    sEnd = m;
                    break;
                }
            }

            if (sEnd > sStart + 32.0)
            {
                outSliceIdx = foundIdx;
                outStart = sStart;
                outEnd = sEnd;
                return;
            }
        }
    }

    // Fallback when sample has no clear transients (e.g. steady tone): clean 1/16th beat subdivisions of the full sample
    const double fullLen = (voice.sample && !voice.sample->empty())
        ? static_cast<double>(voice.sample->numSamples())
        : regionLen;
    const int numSubdivisions = std::max(1, voice.stretchBeats * 4);
    const double sliceLen = std::max(32.0, fullLen / static_cast<double>(numSubdivisions));
    const int idx = std::clamp(
        static_cast<int>(pos / sliceLen),
        0,
        numSubdivisions - 1);
    outSliceIdx = idx;
    outStart = std::max(regionStart, static_cast<double>(idx) * sliceLen);
    outEnd = std::min(regionEnd, static_cast<double>(idx + 1) * sliceLen);
    if (outEnd <= outStart + 1.0)
    {
        outStart = regionStart;
        outEnd = regionEnd;
    }
}

void SamplerEngine::setPadSample(std::size_t padIndex, SampleBufferPtr sample) noexcept
{
    if (padIndex >= kTotalPads)
        return;

    stopPad(padIndex);
    padSamples_[padIndex] = std::move(sample);
    if (padSamples_[padIndex] && !padSamples_[padIndex]->empty())
        analyzeTransients(*padSamples_[padIndex], padTransients_[padIndex]);
    else
        padTransients_[padIndex].count = 0;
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

    // Prevent stacking duplicate out-of-sync copies of the same looping pad when re-triggered
    if (settings.loop)
    {
        const float fastRelease = static_cast<float>(1.0 / std::max(1.0, spec_.sampleRate * 0.005));
        for (auto& existing : voices_)
        {
            if (existing.active && existing.padIndex == padIndex && existing.semitoneOffset == semitoneOffset && existing.loop)
            {
                existing.stage = EnvStage::Release;
                existing.releaseDecrement = std::max(existing.releaseDecrement, fastRelease);
            }
        }
    }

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

    // Calculate BPM-synced time progression rate based on the FULL sample's beat length (Ableton Live Warp behavior):
    // moving Start (S) or End (E) trim markers changes playback bounds ONLY and never alters warp speed/tempo!
    double timeRate = pitchRate;
    bool useStretch = settings.stretchEnabled && totalSamples >= 256.0;
    if (useStretch)
    {
        const double targetSeconds = (static_cast<double>(settings.stretchBeats) / bpm_) * 60.0;
        const double targetOutSamples = std::max(1.0, targetSeconds * spec_.sampleRate);
        timeRate = std::clamp(totalSamples / targetOutSamples, 0.05, 8.0);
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
    voice->stretchBeats = settings.stretchBeats;
    voice->stretchMode = settings.stretchMode;

    // Melodic WSOLA grain window (~64 ms preserves low melodic fundamentals cleanly)
    voice->grainSizeSamples = std::clamp(spec_.sampleRate * 0.064, 256.0, std::max(256.0, regionLen * 0.45));
    voice->grainPhase = 0.0;
    voice->grainOriginA = voice->readPos;
    voice->grainOriginB = voice->readPos;

    // Beats transient slice state
    voice->beatsSliceIndex = -1;
    voice->beatsSliceStart = startSamp;
    voice->beatsSliceEnd = endSamp;
    voice->beatsCursor = voice->readPos;
    voice->beatsTailLoopStart = startSamp;
    voice->beatsInTailReverse = false;
    voice->beatsTailDecay = 1.0f;
    voice->beatsXfadePos = voice->readPos;
    voice->beatsXfadeGain = 0.0f;
    voice->beatsXfadeDec = static_cast<float>(1.0 / std::max(16.0, spec_.sampleRate * 0.0035)); // 3.5 ms click-free splice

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
    const double totalSamples = static_cast<double>(voice.sample->numSamples());
    const std::size_t maxIdx = voice.sample->numSamples() - 1;
    const double dir = voice.reverse ? -1.0 : 1.0;

    // Live S/E trim markers, Loop, BPM, and StretchMode tracking (Ableton Live Clip Warp behavior):
    // moving S/E markers trims playback live while keeping warp tempo 100% locked to full sample beats!
    if (voice.padIndex < kTotalPads)
    {
        const auto& liveSettings = padSettings_[voice.padIndex];
        voice.startSample = std::clamp(
            static_cast<double>(liveSettings.startNormalized) * totalSamples,
            0.0,
            std::max(0.0, totalSamples - 1.0));
        voice.endSample = std::clamp(
            static_cast<double>(liveSettings.endNormalized) * totalSamples,
            voice.startSample + 1.0,
            totalSamples);
        voice.loop = liveSettings.loop;

        const bool wantStretch = liveSettings.stretchEnabled && totalSamples >= 256.0;
        if (wantStretch != voice.stretchEnabled)
        {
            voice.stretchEnabled = wantStretch;
            voice.grainOriginA = voice.readPos;
            voice.grainOriginB = voice.readPos;
            voice.grainPhase = 0.0;
            voice.beatsSliceIndex = -1;
            voice.beatsCursor = voice.readPos;
        }

        if (voice.stretchEnabled)
        {
            voice.stretchBeats = liveSettings.stretchBeats;
            voice.stretchMode = liveSettings.stretchMode;
            const double targetSeconds = (static_cast<double>(voice.stretchBeats) / bpm_) * 60.0;
            const double targetOutSamples = std::max(1.0, targetSeconds * spec_.sampleRate);
            voice.timeStepRate = std::clamp(totalSamples / targetOutSamples, 0.05, 8.0);
        }
    }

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

        float sL = 0.0f;
        float sR = 0.0f;

        if (!voice.stretchEnabled)
        {
            sL = sampleCubic(leftData, voice.readPos, maxIdx);
            sR = sampleCubic(rightData, voice.readPos, maxIdx);
            voice.readPos += dir * voice.stepRate;
        }
        else if (voice.stretchMode == StretchMode::Beats)
        {
            // =========================================================================
            // Algorithm 1: BEATS (Ableton Live Beats Warp style for Drums & Percussion)
            // Preserves transient attacks 1:1 at native pitch rate; cleanly truncates
            // tails when sped up, and smoothly sustains the tail when slowed down.
            // =========================================================================
            int sliceIdx = 0;
            double sStart = voice.startSample;
            double sEnd = voice.endSample;
            findBeatsSlice(voice, voice.readPos, sliceIdx, sStart, sEnd);

            if (sliceIdx != voice.beatsSliceIndex)
            {
                if (voice.beatsSliceIndex >= 0)
                {
                    voice.beatsXfadePos = voice.beatsCursor;
                    voice.beatsXfadeGain = 1.0f;
                }
                voice.beatsSliceIndex = sliceIdx;
                voice.beatsSliceStart = sStart;
                voice.beatsSliceEnd = sEnd;
                voice.beatsCursor = voice.reverse ? std::max(sStart, sEnd - 1.0) : sStart;
                const double sLen = std::max(32.0, sEnd - sStart);
                voice.beatsTailLoopStart = voice.reverse
                    ? (sStart + sLen * 0.35)
                    : (sStart + sLen * 0.62);
                voice.beatsInTailReverse = false;
                voice.beatsTailDecay = 1.0f;
            }

            float curL = sampleCubic(leftData, voice.beatsCursor, maxIdx) * voice.beatsTailDecay;
            float curR = sampleCubic(rightData, voice.beatsCursor, maxIdx) * voice.beatsTailDecay;

            if (voice.beatsXfadeGain > 0.0f)
            {
                const float oldL = sampleCubic(leftData, voice.beatsXfadePos, maxIdx);
                const float oldR = sampleCubic(rightData, voice.beatsXfadePos, maxIdx);
                const float gOld = voice.beatsXfadeGain;
                const float gNew = 1.0f - gOld;
                curL = curL * gNew + oldL * gOld;
                curR = curR * gNew + oldR * gOld;
                voice.beatsXfadePos = wrapOrClampPos(voice.beatsXfadePos + dir * voice.stepRate, voice.startSample, voice.endSample, voice.loop);
                voice.beatsXfadeGain = std::max(0.0f, voice.beatsXfadeGain - voice.beatsXfadeDec);
            }

            sL = curL;
            sR = curR;

            // Advance Beats slice cursor at 1:1 original pitchRate to preserve transient snap
            const double sliceDir = voice.beatsInTailReverse ? -dir : dir;
            voice.beatsCursor += sliceDir * voice.stepRate;

            if (!voice.reverse)
            {
                if (!voice.beatsInTailReverse && voice.beatsCursor >= voice.beatsSliceEnd - 1.0)
                {
                    // Reached end of hit before next beat: smoothly crossfade into Ableton <-> tail sustain
                    voice.beatsXfadePos = voice.beatsCursor;
                    voice.beatsXfadeGain = 1.0f;
                    voice.beatsCursor = std::max(voice.beatsSliceStart, voice.beatsSliceEnd - 1.0);
                    voice.beatsInTailReverse = true;
                }
                else if (voice.beatsInTailReverse && voice.beatsCursor <= voice.beatsTailLoopStart)
                {
                    voice.beatsXfadePos = voice.beatsCursor;
                    voice.beatsXfadeGain = 1.0f;
                    voice.beatsCursor = voice.beatsTailLoopStart;
                    voice.beatsInTailReverse = false;
                }

                if (voice.beatsInTailReverse || voice.beatsCursor > voice.beatsTailLoopStart)
                {
                    if (voice.timeStepRate < voice.stepRate * 0.96)
                        voice.beatsTailDecay = std::max(0.0f, voice.beatsTailDecay * 0.99975f);
                }
            }
            else
            {
                if (!voice.beatsInTailReverse && voice.beatsCursor <= voice.beatsSliceStart)
                {
                    voice.beatsXfadePos = voice.beatsCursor;
                    voice.beatsXfadeGain = 1.0f;
                    voice.beatsCursor = voice.beatsSliceStart;
                    voice.beatsInTailReverse = true;
                }
                else if (voice.beatsInTailReverse && voice.beatsCursor >= voice.beatsTailLoopStart)
                {
                    voice.beatsXfadePos = voice.beatsCursor;
                    voice.beatsXfadeGain = 1.0f;
                    voice.beatsCursor = voice.beatsTailLoopStart;
                    voice.beatsInTailReverse = false;
                }
            }

            voice.readPos += dir * voice.timeStepRate;
        }
        else
        {
            // =========================================================================
            // Algorithm 2: MELODIC (Ableton Tones/Complex-inspired Phase-Locked WSOLA)
            // 64 ms Hann dual-grain overlap-add with normalized cross-correlation phase
            // alignment & cubic Hermite interpolation for chords, vocals, bass & synths.
            // =========================================================================
            const double phaseInc = 1.0 / std::max(128.0, voice.grainSizeSamples);
            const double prevPhase = voice.grainPhase;
            const double phaseA = prevPhase;
            const double phaseB = std::fmod(prevPhase + 0.5, 1.0);

            const double offsetA = phaseA * voice.grainSizeSamples * voice.stepRate;
            const double offsetB = phaseB * voice.grainSizeSamples * voice.stepRate;

            const double posA = wrapOrClampPos(voice.grainOriginA + dir * offsetA, voice.startSample, voice.endSample, voice.loop);
            const double posB = wrapOrClampPos(voice.grainOriginB + dir * offsetB, voice.startSample, voice.endSample, voice.loop);

            // Exact constant-sum Hann windows: sin^2(pi*p) + sin^2(pi*(p+0.5)) == 1.0
            const double sinA = std::sin(std::numbers::pi * phaseA);
            const double sinB = std::sin(std::numbers::pi * phaseB);
            const float winA = static_cast<float>(sinA * sinA);
            const float winB = static_cast<float>(sinB * sinB);

            sL = sampleCubic(leftData, posA, maxIdx) * winA + sampleCubic(leftData, posB, maxIdx) * winB;
            sR = sampleCubic(rightData, posA, maxIdx) * winA + sampleCubic(rightData, posB, maxIdx) * winB;

            voice.readPos += dir * voice.timeStepRate;
            voice.grainPhase += phaseInc;

            // Phase-lock each newly launched grain against the currently sounding grain's continuation
            if (prevPhase < 0.5 && voice.grainPhase >= 0.5)
            {
                const double refPosA = wrapOrClampPos(
                    voice.grainOriginA + dir * (0.5 * voice.grainSizeSamples * voice.stepRate),
                    voice.startSample,
                    voice.endSample,
                    voice.loop);
                voice.grainOriginB = findBestWsolaOrigin(
                    leftData, rightData, maxIdx,
                    voice.readPos, refPosA,
                    voice.startSample, voice.endSample,
                    dir, spec_.sampleRate, voice.loop);
            }
            if (voice.grainPhase >= 1.0)
            {
                voice.grainPhase -= 1.0;
                const double refPosB = wrapOrClampPos(
                    voice.grainOriginB + dir * (0.5 * voice.grainSizeSamples * voice.stepRate),
                    voice.startSample,
                    voice.endSample,
                    voice.loop);
                voice.grainOriginA = findBestWsolaOrigin(
                    leftData, rightData, maxIdx,
                    voice.readPos, refPosB,
                    voice.startSample, voice.endSample,
                    dir, spec_.sampleRate, voice.loop);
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
                    voice.beatsSliceIndex = -1;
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
                    voice.beatsSliceIndex = -1;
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
