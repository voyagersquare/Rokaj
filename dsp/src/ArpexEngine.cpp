#include "rokaj/dsp/ArpexEngine.h"
#include "rokaj/dsp/ArpexPresets.h"
#include "rokaj/dsp/Types.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rokaj::dsp
{

namespace
{

constexpr std::array<float, kArpexMaxUnison> kUnisonDetuneOffsets {
    0.0f, -0.34f, 0.34f, -0.68f, 0.68f, -1.0f, 1.0f
};

constexpr std::array<float, kArpexMaxUnison> kUnisonPanOffsets {
    0.0f, -0.45f, 0.45f, -0.78f, 0.78f, -1.0f, 1.0f
};

constexpr std::array<int, 4> kRevCombBaseSamples { 1116, 1188, 1277, 1356 };
constexpr std::array<int, 2> kRevApBaseSamples { 556, 441 };
constexpr int kStereoSpreadSamples = 23;

[[nodiscard]] inline double midiToHz(double midiNote) noexcept
{
    return 440.0 * std::pow(2.0, (midiNote - 69.0) / 12.0);
}

[[nodiscard]] inline float flushDenormal(float x) noexcept
{
    return (std::abs(x) < 1.0e-20f) ? 0.0f : x;
}

[[nodiscard]] inline float softLimit(float x) noexcept
{
    if (std::abs(x) <= 0.88f)
        return x;
    return std::tanh(x);
}

inline void processSvf(
    float input,
    float g,
    float k,
    ArpexFilterType type,
    float& ic1eq,
    float& ic2eq,
    float& out) noexcept
{
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;

    const float v3 = input - ic2eq;
    const float v1 = a1 * ic1eq + a2 * v3;
    const float v2 = ic2eq + a2 * ic1eq + a3 * v3;

    ic1eq = flushDenormal(2.0f * v1 - ic1eq);
    ic2eq = flushDenormal(2.0f * v2 - ic2eq);

    switch (type)
    {
        case ArpexFilterType::LowPass24:
        case ArpexFilterType::LowPass12:
            out = v2;
            break;
        case ArpexFilterType::BandPass12:
            out = v1;
            break;
        case ArpexFilterType::HighPass12:
            out = input - k * v1 - v2;
            break;
    }
}

} // namespace

float ArpexEngine::AdsrState::next(const ArpexAdsr& cfg, double sampleRate) noexcept
{
    const double sr = std::max(8000.0, sampleRate);
    switch (stage)
    {
        case EnvStage::Idle:
            level = 0.0f;
            return 0.0f;

        case EnvStage::Attack:
        {
            const float attSamples = std::max(1.0f, static_cast<float>(cfg.attackMs * 0.001 * sr));
            level += 1.0f / attSamples;
            if (level >= 1.0f)
            {
                level = 1.0f;
                stage = EnvStage::Decay;
            }
            return level;
        }

        case EnvStage::Decay:
        {
            const float decSamples = std::max(1.0f, static_cast<float>(cfg.decayMs * 0.001 * sr));
            const float coeff = std::exp(-4.6f / decSamples);
            level = cfg.sustain + (level - cfg.sustain) * coeff;
            if (std::abs(level - cfg.sustain) < 1.0e-4f)
            {
                level = cfg.sustain;
                stage = EnvStage::Sustain;
            }
            return level;
        }

        case EnvStage::Sustain:
            level = cfg.sustain;
            return level;

        case EnvStage::Release:
        {
            const float relSamples = std::max(1.0f, static_cast<float>(cfg.releaseMs * 0.001 * sr));
            const float coeff = std::exp(-5.0f / relSamples);
            level *= coeff;
            if (level < 1.0e-4f)
            {
                level = 0.0f;
                stage = EnvStage::Idle;
            }
            return level;
        }
    }
    return 0.0f;
}

ArpexEngine::ArpexEngine()
{
    params_ = getArpexDefaultSawtoothPreset();
    prepare(48000.0, 512);
}

void ArpexEngine::prepare(double sampleRate, std::size_t /*maxBlockSize*/)
{
    sampleRate_ = sampleRate > 8000.0 ? sampleRate : 48000.0;

    // Pre-allocate stereo chorus ring buffer (~60ms)
    const auto chorusCap = static_cast<std::size_t>(std::max(2048.0, sampleRate_ * 0.08));
    chorusBufL_.assign(chorusCap, 0.0f);
    chorusBufR_.assign(chorusCap, 0.0f);

    // Pre-allocate BPM ping-pong delay ring buffer (~2.2 seconds)
    const auto delayCap = static_cast<std::size_t>(std::max(16384.0, sampleRate_ * 2.2));
    delayBufL_.assign(delayCap, 0.0f);
    delayBufR_.assign(delayCap, 0.0f);

    // Pre-allocate stereo Freeverb comb & allpass buffers scaled to sample rate
    const double srScale = sampleRate_ / 44100.0;
    for (std::size_t i = 0; i < kNumCombs; ++i)
    {
        const auto lenL = static_cast<std::size_t>(std::max(64.0, std::round(static_cast<double>(kRevCombBaseSamples[i]) * srScale)));
        const auto lenR = static_cast<std::size_t>(std::max(64.0, std::round(static_cast<double>(kRevCombBaseSamples[i] + kStereoSpreadSamples) * srScale)));
        revCombL_[i].assign(lenL, 0.0f);
        revCombR_[i].assign(lenR, 0.0f);
    }

    for (std::size_t i = 0; i < kNumAllpasses; ++i)
    {
        const auto lenL = static_cast<std::size_t>(std::max(32.0, std::round(static_cast<double>(kRevApBaseSamples[i]) * srScale)));
        const auto lenR = static_cast<std::size_t>(std::max(32.0, std::round(static_cast<double>(kRevApBaseSamples[i] + kStereoSpreadSamples) * srScale)));
        revApL_[i].assign(lenL, 0.0f);
        revApR_[i].assign(lenR, 0.0f);
    }

    reset();
}

void ArpexEngine::reset() noexcept
{
    for (auto& v : voices_)
    {
        v = Voice {};
    }

    heldCount_ = 0;
    latchedCount_ = 0;
    latchNewChordReady_ = false;
    arpStepIndex_ = 0;
    arpNoteCursor_ = 0;
    arpSamplesUntilNextStep_ = 0.0;
    arpSamplesUntilGateOff_ = -1.0;
    arpGateOpen_ = false;
    arpPrevStepTied_ = false;
    arpHasLastNote_ = false;
    hasLastNotePlayed_ = false;

    currentArpStepAtomic_.store(-1, std::memory_order_relaxed);
    arpRunningAtomic_.store(false, std::memory_order_relaxed);

    std::fill(chorusBufL_.begin(), chorusBufL_.end(), 0.0f);
    std::fill(chorusBufR_.begin(), chorusBufR_.end(), 0.0f);
    chorusWrite_ = 0;
    chorusLfoPhase_ = 0.0;

    std::fill(delayBufL_.begin(), delayBufL_.end(), 0.0f);
    std::fill(delayBufR_.begin(), delayBufR_.end(), 0.0f);
    delayWrite_ = 0;
    delayDampL_ = 0.0f;
    delayDampR_ = 0.0f;

    for (std::size_t i = 0; i < kNumCombs; ++i)
    {
        std::fill(revCombL_[i].begin(), revCombL_[i].end(), 0.0f);
        std::fill(revCombR_[i].begin(), revCombR_[i].end(), 0.0f);
        revCombPosL_[i] = 0;
        revCombPosR_[i] = 0;
        revCombStoreL_[i] = 0.0f;
        revCombStoreR_[i] = 0.0f;
    }

    for (std::size_t i = 0; i < kNumAllpasses; ++i)
    {
        std::fill(revApL_[i].begin(), revApL_[i].end(), 0.0f);
        std::fill(revApR_[i].begin(), revApR_[i].end(), 0.0f);
        revApPosL_[i] = 0;
        revApPosR_[i] = 0;
    }

    lowShelfL_ = 0.0f;
    lowShelfR_ = 0.0f;
    highShelfL_ = 0.0f;
    highShelfR_ = 0.0f;
}

void ArpexEngine::setBpm(double bpm) noexcept
{
    bpm_ = std::clamp(bpm, 40.0, 240.0);
}

void ArpexEngine::setParams(const ArpexParams& params) noexcept
{
    const bool wasLatch = params_.arp.latch;
    const bool wasArpEnabled = params_.arp.enabled;

    params_ = params;
    params_.sanitize();

    if (!params_.presetLoaded)
    {
        allNotesOff();
        return;
    }

    if (wasLatch && !params_.arp.latch)
    {
        latchedCount_ = 0;
        latchNewChordReady_ = false;
        if (heldCount_ == 0)
        {
            releaseAllArpVoices();
            arpGateOpen_ = false;
            arpPrevStepTied_ = false;
            currentArpStepAtomic_.store(-1, std::memory_order_relaxed);
            arpRunningAtomic_.store(false, std::memory_order_relaxed);
        }
    }

    if (wasArpEnabled && !params_.arp.enabled)
    {
        releaseAllArpVoices();
        arpGateOpen_ = false;
        arpPrevStepTied_ = false;
        currentArpStepAtomic_.store(-1, std::memory_order_relaxed);
        arpRunningAtomic_.store(false, std::memory_order_relaxed);
    }
}

std::uint32_t ArpexEngine::nextRandU32() noexcept
{
    std::uint32_t x = rngState_;
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    rngState_ = x;
    return x;
}

float ArpexEngine::nextRandFloat() noexcept
{
    return static_cast<float>(nextRandU32() & 0x00FFFFFFU) / static_cast<float>(0x01000000U);
}

float ArpexEngine::nextRandBipolar() noexcept
{
    return nextRandFloat() * 2.0f - 1.0f;
}

int ArpexEngine::getActiveVoiceCount() const noexcept
{
    int count = 0;
    for (const auto& v : voices_)
    {
        if (v.active)
            ++count;
    }
    return count;
}

void ArpexEngine::noteOn(int midiNote, float velocity) noexcept
{
    if (!params_.presetLoaded)
        return;
    const int clampedNote = std::clamp(midiNote, 0, 127);
    const float clampedVel = std::clamp(velocity, 0.05f, 1.0f);

    const bool wasEmptyBefore = (heldCount_ == 0);

    // Update held notes list (preserving order)
    bool foundHeld = false;
    for (std::size_t i = 0; i < heldCount_; ++i)
    {
        if (heldNotes_[i].midiNote == clampedNote)
        {
            heldNotes_[i].velocity = clampedVel;
            foundHeld = true;
            break;
        }
    }
    if (!foundHeld && heldCount_ < heldNotes_.size())
    {
        heldNotes_[heldCount_++] = HeldNote { .midiNote = clampedNote, .velocity = clampedVel };
    }

    if (params_.arp.enabled)
    {
        if (params_.arp.latch)
        {
            if (wasEmptyBefore && latchNewChordReady_)
            {
                latchedCount_ = 0;
                latchNewChordReady_ = false;
            }

            bool foundLatched = false;
            for (std::size_t i = 0; i < latchedCount_; ++i)
            {
                if (latchedNotes_[i].midiNote == clampedNote)
                {
                    latchedNotes_[i].velocity = clampedVel;
                    foundLatched = true;
                    break;
                }
            }
            if (!foundLatched && latchedCount_ < latchedNotes_.size())
            {
                latchedNotes_[latchedCount_++] = HeldNote { .midiNote = clampedNote, .velocity = clampedVel };
            }
        }

        const bool shouldStartImmediately = wasEmptyBefore && (!params_.arp.latch || !arpRunningAtomic_.load(std::memory_order_relaxed) || params_.arp.retrigger);
        if (shouldStartImmediately)
        {
            if (params_.arp.retrigger || !arpRunningAtomic_.load(std::memory_order_relaxed))
            {
                arpStepIndex_ = 0;
                arpNoteCursor_ = 0;
                arpPrevStepTied_ = false;
                arpSamplesUntilNextStep_ = 0.0;
            }
        }
        return;
    }

    // Direct synth playback when Arp is bypassed
    const bool legato = params_.monoMode && !wasEmptyBefore;
    triggerSynthNote(clampedNote, clampedVel, false, legato, params_.glideMs);
}

void ArpexEngine::noteOff(int midiNote) noexcept
{
    const int clampedNote = std::clamp(midiNote, 0, 127);

    for (std::size_t i = 0; i < heldCount_; ++i)
    {
        if (heldNotes_[i].midiNote == clampedNote)
        {
            for (std::size_t j = i + 1; j < heldCount_; ++j)
                heldNotes_[j - 1] = heldNotes_[j];
            --heldCount_;
            break;
        }
    }

    if (params_.arp.enabled)
    {
        if (heldCount_ == 0)
        {
            if (params_.arp.latch && latchedCount_ > 0)
            {
                latchNewChordReady_ = true;
            }
            else
            {
                releaseAllArpVoices();
                arpGateOpen_ = false;
                arpPrevStepTied_ = false;
                arpSamplesUntilGateOff_ = -1.0;
                currentArpStepAtomic_.store(-1, std::memory_order_relaxed);
                arpRunningAtomic_.store(false, std::memory_order_relaxed);
            }
        }
        return;
    }

    // Direct synth note release
    if (params_.monoMode && heldCount_ > 0)
    {
        // Mono last-note priority: glide back to last remaining held note
        const auto& prev = heldNotes_[heldCount_ - 1];
        triggerSynthNote(prev.midiNote, prev.velocity, false, true, params_.glideMs);
    }
    else
    {
        releaseSynthNote(clampedNote, false);
    }
}

void ArpexEngine::allNotesOff() noexcept
{
    heldCount_ = 0;
    latchedCount_ = 0;
    latchNewChordReady_ = false;
    arpGateOpen_ = false;
    arpPrevStepTied_ = false;
    arpSamplesUntilGateOff_ = -1.0;
    currentArpStepAtomic_.store(-1, std::memory_order_relaxed);
    arpRunningAtomic_.store(false, std::memory_order_relaxed);

    for (auto& v : voices_)
    {
        v.held = false;
        v.ampEnv.release();
        v.filterEnv.release();
    }
}

std::size_t ArpexEngine::allocateVoice(int midiNote, bool mono) noexcept
{
    if (mono)
        return 0;

    // 1. Reuse existing inactive voice
    for (std::size_t i = 0; i < voices_.size(); ++i)
    {
        if (!voices_[i].active)
            return i;
    }

    // 2. Reuse releasing voice with same note
    for (std::size_t i = 0; i < voices_.size(); ++i)
    {
        if (voices_[i].midiNote == midiNote)
            return i;
    }

    // 3. Steal oldest releasing voice first, else oldest voice overall
    std::size_t bestIdx = 0;
    std::uint64_t bestAge = voices_[0].age;
    bool bestIsReleasing = (voices_[0].ampEnv.stage == EnvStage::Release);

    for (std::size_t i = 1; i < voices_.size(); ++i)
    {
        const bool isRel = (voices_[i].ampEnv.stage == EnvStage::Release);
        if (isRel && !bestIsReleasing)
        {
            bestIdx = i;
            bestAge = voices_[i].age;
            bestIsReleasing = true;
        }
        else if (isRel == bestIsReleasing && voices_[i].age < bestAge)
        {
            bestIdx = i;
            bestAge = voices_[i].age;
        }
    }
    return bestIdx;
}

void ArpexEngine::triggerSynthNote(
    int midiNote,
    float velocity,
    bool fromArp,
    bool legatoNoRetrig,
    float slideMs) noexcept
{
    const int clampedNote = std::clamp(midiNote, 0, 127);
    const std::size_t idx = allocateVoice(clampedNote, params_.monoMode);
    auto& v = voices_[idx];

    const bool canGlideFromPrev = (slideMs > 1.0f) && (hasLastNotePlayed_ || v.active);
    const float startPitch = canGlideFromPrev
        ? (v.active ? v.currentMidiPitch : static_cast<float>(lastNotePlayed_))
        : static_cast<float>(clampedNote);

    const float glideSamples = std::max(1.0f, static_cast<float>(slideMs * 0.001 * sampleRate_));
    const float glideCoeff = (slideMs > 1.0f) ? (1.0f - std::exp(-5.0f / glideSamples)) : 1.0f;

    v.targetMidiPitch = static_cast<float>(clampedNote);
    v.glideCoeff = glideCoeff;
    v.midiNote = clampedNote;
    v.velocity = std::clamp(velocity, 0.05f, 1.0f);
    v.held = true;
    v.fromArp = fromArp;
    v.age = ++voiceAgeCounter_;

    if (legatoNoRetrig && v.active && v.ampEnv.isActive())
    {
        // Smooth legato tie: keep oscillators & envelopes running without retrigger click!
        if (slideMs <= 1.0f)
            v.currentMidiPitch = v.targetMidiPitch;
    }
    else
    {
        v.active = true;
        v.currentMidiPitch = startPitch;
        v.fmDecayEnv = 1.0f;

        // Randomized initial phases for lush, click-free unison spread
        for (std::size_t u = 0; u < kArpexMaxUnison; ++u)
        {
            v.osc1Phase[u] = (u == 0) ? 0.0 : static_cast<double>(nextRandFloat());
            v.osc1ModPhase[u] = 0.0;
            v.osc2Phase[u] = static_cast<double>(nextRandFloat());
            v.osc2ModPhase[u] = 0.0;
        }
        v.subPhase = 0.0;
        v.svf1L.reset();
        v.svf1R.reset();
        v.svf2L.reset();
        v.svf2R.reset();
        v.ampEnv.trigger();
        v.filterEnv.trigger();
    }

    lastNotePlayed_ = clampedNote;
    hasLastNotePlayed_ = true;
    lastTriggeredMidiAtomic_.store(clampedNote, std::memory_order_relaxed);
}

void ArpexEngine::releaseSynthNote(int midiNote, bool fromArp) noexcept
{
    for (auto& v : voices_)
    {
        if (v.active && v.held && v.midiNote == midiNote && v.fromArp == fromArp)
        {
            v.held = false;
            v.ampEnv.release();
            v.filterEnv.release();
        }
    }
}

void ArpexEngine::releaseAllArpVoices() noexcept
{
    for (auto& v : voices_)
    {
        if (v.active && v.fromArp && v.held)
        {
            v.held = false;
            v.ampEnv.release();
            v.filterEnv.release();
        }
    }
}

void ArpexEngine::glideActiveArpVoices(int newMidiNote, float newVelocity, float slideMs) noexcept
{
    const int clampedNote = std::clamp(newMidiNote, 0, 127);
    const float glideSamples = std::max(1.0f, static_cast<float>(std::max(5.0f, slideMs) * 0.001 * sampleRate_));
    const float glideCoeff = (slideMs > 1.0f) ? (1.0f - std::exp(-5.0f / glideSamples)) : 1.0f;

    bool foundActiveArp = false;
    for (auto& v : voices_)
    {
        if (v.active && v.fromArp && v.held)
        {
            v.midiNote = clampedNote;
            v.targetMidiPitch = static_cast<float>(clampedNote);
            v.glideCoeff = glideCoeff;
            if (slideMs <= 1.0f)
                v.currentMidiPitch = v.targetMidiPitch;
            v.velocity = std::clamp(newVelocity, 0.05f, 1.0f);
            foundActiveArp = true;
        }
    }

    if (!foundActiveArp)
    {
        triggerSynthNote(clampedNote, newVelocity, true, false, slideMs);
    }
    else
    {
        lastNotePlayed_ = clampedNote;
        hasLastNotePlayed_ = true;
        lastTriggeredMidiAtomic_.store(clampedNote, std::memory_order_relaxed);
    }
}

const std::array<ArpexEngine::HeldNote, 16>& ArpexEngine::activeArpSourceNotes(std::size_t& outCount) const noexcept
{
    if (params_.arp.latch && latchedCount_ > 0)
    {
        outCount = latchedCount_;
        return latchedNotes_;
    }
    outCount = heldCount_;
    return heldNotes_;
}

void ArpexEngine::buildArpNotePool(std::array<HeldNote, 64>& outPool, std::size_t& outCount) const noexcept
{
    outCount = 0;
    std::size_t srcCount = 0;
    const auto& src = activeArpSourceNotes(srcCount);
    if (srcCount == 0)
        return;

    std::array<HeldNote, 16> ordered {};
    for (std::size_t i = 0; i < srcCount; ++i)
        ordered[i] = src[i];

    if (params_.arp.mode != ArpexArpMode::Order)
    {
        std::sort(ordered.begin(), ordered.begin() + static_cast<std::ptrdiff_t>(srcCount),
            [](const HeldNote& a, const HeldNote& b) { return a.midiNote < b.midiNote; });
    }

    const int octaves = std::clamp(params_.arp.octaves, 1, 4);

    auto appendAsc = [&]() noexcept {
        for (int oct = 0; oct < octaves; ++oct)
        {
            for (std::size_t i = 0; i < srcCount && outCount < outPool.size(); ++i)
            {
                outPool[outCount++] = HeldNote {
                    .midiNote = std::clamp(ordered[i].midiNote + oct * 12, 0, 127),
                    .velocity = ordered[i].velocity
                };
            }
        }
    };

    auto appendDesc = [&]() noexcept {
        for (int oct = octaves - 1; oct >= 0; --oct)
        {
            for (std::size_t ri = srcCount; ri > 0 && outCount < outPool.size(); --ri)
            {
                const std::size_t i = ri - 1;
                outPool[outCount++] = HeldNote {
                    .midiNote = std::clamp(ordered[i].midiNote + oct * 12, 0, 127),
                    .velocity = ordered[i].velocity
                };
            }
        }
    };

    switch (params_.arp.mode)
    {
        case ArpexArpMode::Up:
        case ArpexArpMode::Order:
        case ArpexArpMode::Random:
        case ArpexArpMode::Chord:
            appendAsc();
            break;

        case ArpexArpMode::Down:
            appendDesc();
            break;

        case ArpexArpMode::UpDown:
        {
            appendAsc();
            const std::size_t ascLen = outCount;
            if (ascLen > 2)
            {
                for (std::size_t i = ascLen - 2; i >= 1 && outCount < outPool.size(); --i)
                    outPool[outCount++] = outPool[i];
            }
            break;
        }

        case ArpexArpMode::DownUp:
        {
            appendDesc();
            const std::size_t descLen = outCount;
            if (descLen > 2)
            {
                for (std::size_t i = descLen - 2; i >= 1 && outCount < outPool.size(); --i)
                    outPool[outCount++] = outPool[i];
            }
            break;
        }
    }
}

double ArpexEngine::computeStepDurationSamples(int stepIdx) const noexcept
{
    const double beatsPerStep = getArpexRateBeats(params_.arp.rate);
    const double baseSec = beatsPerStep * (60.0 / std::max(40.0, bpm_));
    const double swingFactor = static_cast<double>(params_.arp.swing) * 0.66;
    const bool isEven = (stepIdx % 2) == 0;
    const double scaledSec = baseSec * (isEven ? (1.0 + swingFactor) : (1.0 - swingFactor));
    return std::max(64.0, scaledSec * sampleRate_);
}

void ArpexEngine::fireArpStep(int stepIdx) noexcept
{
    std::size_t srcCount = 0;
    const auto& srcNotes = activeArpSourceNotes(srcCount);
    if (srcCount == 0)
    {
        arpRunningAtomic_.store(false, std::memory_order_relaxed);
        currentArpStepAtomic_.store(-1, std::memory_order_relaxed);
        return;
    }

    const int safeLen = std::clamp(params_.arp.length, 1, static_cast<int>(kArpexMaxSteps));
    const int wrappedStep = ((stepIdx % safeLen) + safeLen) % safeLen;
    const auto& step = params_.arp.steps[static_cast<std::size_t>(wrappedStep)];
    const double stepDurSamples = computeStepDurationSamples(wrappedStep);

    currentArpStepAtomic_.store(wrappedStep, std::memory_order_relaxed);
    arpRunningAtomic_.store(true, std::memory_order_relaxed);

    if (!step.active)
    {
        // Rest step: release any tied or open arp notes cleanly
        if (arpGateOpen_ || arpPrevStepTied_)
            releaseAllArpVoices();
        arpGateOpen_ = false;
        arpPrevStepTied_ = false;
        arpSamplesUntilGateOff_ = -1.0;
        arpSamplesUntilNextStep_ = stepDurSamples;
        return;
    }

    const int stepShift = step.octaveOffset * 12 + step.semitoneOffset;
    const float effectiveSlideMs = step.slide ? params_.arp.slideMs : (params_.monoMode ? params_.glideMs : 0.0f);

    if (params_.arp.mode == ArpexArpMode::Chord)
    {
        if (!arpPrevStepTied_)
            releaseAllArpVoices();

        const int octaves = std::clamp(params_.arp.octaves, 1, 2);
        const bool isTied = arpPrevStepTied_;
        for (int oct = 0; oct < octaves; ++oct)
        {
            for (std::size_t i = 0; i < srcCount; ++i)
            {
                const int targetNote = std::clamp(srcNotes[i].midiNote + oct * 12 + stepShift, 0, 127);
                const float vel = std::clamp(srcNotes[i].velocity * step.velocity, 0.05f, 1.0f);
                triggerSynthNote(targetNote, vel, true, isTied, effectiveSlideMs);
            }
        }
    }
    else
    {
        std::array<HeldNote, 64> pool {};
        std::size_t poolCount = 0;
        buildArpNotePool(pool, poolCount);
        if (poolCount == 0)
        {
            arpSamplesUntilNextStep_ = stepDurSamples;
            return;
        }

        std::size_t pickIdx = 0;
        if (params_.arp.mode == ArpexArpMode::Random)
        {
            pickIdx = static_cast<std::size_t>(nextRandU32() % static_cast<std::uint32_t>(poolCount));
        }
        else
        {
            pickIdx = static_cast<std::size_t>(arpNoteCursor_ % static_cast<int>(poolCount));
            ++arpNoteCursor_;
        }

        const HeldNote chosen = pool[pickIdx];
        const int targetNote = std::clamp(chosen.midiNote + stepShift, 0, 127);
        const float vel = std::clamp(chosen.velocity * step.velocity, 0.05f, 1.0f);

        if (arpPrevStepTied_)
        {
            // Legato tie from previous step: seamlessly hold/glide without retriggering envelopes
            const float tieGlideMs = step.slide ? params_.arp.slideMs : 12.0f;
            glideActiveArpVoices(targetNote, vel, tieGlideMs);
        }
        else
        {
            // Release any lingering held arp voice before triggering new step
            if (arpGateOpen_)
                releaseAllArpVoices();

            if (step.slide && arpHasLastNote_)
            {
                // Ensure voice starts gliding from previous arp pitch
                lastNotePlayed_ = arpLastNote_;
                hasLastNotePlayed_ = true;
            }
            triggerSynthNote(targetNote, vel, true, false, effectiveSlideMs);
        }

        arpLastNote_ = targetNote;
        arpHasLastNote_ = true;
    }

    arpGateOpen_ = true;
    arpPrevStepTied_ = step.tie;
    arpSamplesUntilNextStep_ = stepDurSamples;

    if (step.tie)
    {
        // Hold through the entire step cleanly into the next step!
        arpSamplesUntilGateOff_ = -1.0;
    }
    else
    {
        const double gateFrac = std::clamp(static_cast<double>(step.gate * params_.arp.globalGate), 0.06, 0.98);
        arpSamplesUntilGateOff_ = std::max(16.0, stepDurSamples * gateFrac);
    }
}

void ArpexEngine::advanceArpSample() noexcept
{
    if (!params_.arp.enabled)
        return;

    std::size_t srcCount = 0;
    (void) activeArpSourceNotes(srcCount);
    if (srcCount == 0)
    {
        arpRunningAtomic_.store(false, std::memory_order_relaxed);
        currentArpStepAtomic_.store(-1, std::memory_order_relaxed);
        return;
    }

    if (arpSamplesUntilGateOff_ >= 0.0)
    {
        arpSamplesUntilGateOff_ -= 1.0;
        if (arpSamplesUntilGateOff_ <= 0.0)
        {
            arpSamplesUntilGateOff_ = -1.0;
            if (arpGateOpen_ && !arpPrevStepTied_)
            {
                releaseAllArpVoices();
                arpGateOpen_ = false;
            }
        }
    }

    if (arpSamplesUntilNextStep_ <= 0.0)
    {
        const int safeLen = std::clamp(params_.arp.length, 1, static_cast<int>(kArpexMaxSteps));
        fireArpStep(arpStepIndex_);
        arpStepIndex_ = (arpStepIndex_ + 1) % safeLen;
    }
    else
    {
        arpSamplesUntilNextStep_ -= 1.0;
    }
}

float ArpexEngine::polyBlep(double t, double dt) noexcept
{
    if (dt <= 0.0)
        return 0.0f;

    if (t < dt)
    {
        const double x = t / dt;
        return static_cast<float>(x + x - x * x - 1.0);
    }
    if (t > 1.0 - dt)
    {
        const double x = (t - 1.0) / dt;
        return static_cast<float>(x * x + x + x + 1.0);
    }
    return 0.0f;
}

float ArpexEngine::renderOscWave(
    ArpexOscWave wave,
    double phase,
    double dt,
    double modPhase,
    float fmAmount,
    float fmEnv) noexcept
{
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    const double fmOffset = (fmAmount > 0.001f)
        ? (static_cast<double>(fmAmount * fmEnv) * 0.42 * std::sin(kTwoPi * modPhase))
        : 0.0;

    double p = phase + fmOffset;
    p -= std::floor(p);

    switch (wave)
    {
        case ArpexOscWave::Saw:
        {
            float s = static_cast<float>(2.0 * p - 1.0);
            s -= polyBlep(p, dt);
            return s;
        }

        case ArpexOscWave::SuperSaw:
        {
            float s = static_cast<float>(2.0 * p - 1.0);
            s -= polyBlep(p, dt);
            // Subtle high-sheen octave harmonic gives that glossy Nexus supersaw presence
            const double p2 = (p * 2.0) - std::floor(p * 2.0);
            const float sheen = static_cast<float>(2.0 * p2 - 1.0) - polyBlep(p2, std::min(0.45, dt * 2.0));
            return s * 0.88f + sheen * 0.14f;
        }

        case ArpexOscWave::Square:
        {
            float s = (p < 0.5) ? 1.0f : -1.0f;
            s += polyBlep(p, dt);
            const double pShift = p >= 0.5 ? (p - 0.5) : (p + 0.5);
            s -= polyBlep(pShift, dt);
            return s * 0.85f;
        }

        case ArpexOscWave::Pulse:
        {
            constexpr double pw = 0.25;
            float s = (p < pw) ? 1.0f : -1.0f;
            s += polyBlep(p, dt);
            const double pShift = p >= pw ? (p - pw) : (p + (1.0 - pw));
            s -= polyBlep(pShift, dt);
            return s * 0.85f;
        }

        case ArpexOscWave::Triangle:
        {
            const double tri = 1.0 - 4.0 * std::abs(std::round(p - 0.25) - (p - 0.25));
            return static_cast<float>(tri);
        }

        case ArpexOscWave::Sine:
            return static_cast<float>(std::sin(kTwoPi * p));

        case ArpexOscWave::FmBell:
        {
            const double idx = 0.35 + static_cast<double>(fmAmount) * 3.8 * static_cast<double>(fmEnv);
            const double bell = std::sin(kTwoPi * phase + idx * std::sin(kTwoPi * modPhase));
            const double shimmer = 0.22 * std::sin(kTwoPi * phase * 2.0) * static_cast<double>(fmEnv);
            return static_cast<float>((bell + shimmer) * 0.85);
        }

        case ArpexOscWave::PluckWave:
        {
            float saw = static_cast<float>(2.0 * p - 1.0) - polyBlep(p, dt);
            const float sine2 = static_cast<float>(std::sin(kTwoPi * p * 2.0));
            const float transient = static_cast<float>(std::sin(kTwoPi * p * 3.0)) * fmEnv * 0.35f;
            return saw * 0.68f + sine2 * 0.24f + transient;
        }

        case ArpexOscWave::AcidSaw:
        {
            float saw = static_cast<float>(2.0 * p - 1.0) - polyBlep(p, dt);
            // Warm asymmetric 303 parabolic curve
            const float shaped = std::tanh(saw * 1.45f + 0.22f * saw * saw);
            return shaped;
        }
    }
    return 0.0f;
}

void ArpexEngine::renderVoiceSample(Voice& v, float& outL, float& outR) noexcept
{
    const float amp = v.ampEnv.next(params_.ampEnv, sampleRate_);
    const float fEnv = v.filterEnv.next(params_.filterEnv, sampleRate_);

    if (!v.ampEnv.isActive())
    {
        v.active = false;
        v.held = false;
        return;
    }

    // Smooth portamento / slide pitch tracking
    v.currentMidiPitch += (v.targetMidiPitch - v.currentMidiPitch) * v.glideCoeff;

    // Fast FM brightness decay (gives realistic bell & pluck transient attack!)
    v.fmDecayEnv = flushDenormal(v.fmDecayEnv * std::exp(-1.0f / static_cast<float>(std::max(100.0, sampleRate_ * 0.22))));

    float sumL = 0.0f;
    float sumR = 0.0f;

    auto renderLayer = [&](
        const ArpexOscLayer& layer,
        std::array<double, kArpexMaxUnison>& phases,
        std::array<double, kArpexMaxUnison>& modPhases) noexcept {
        if (!layer.enabled || layer.level <= 0.001f)
            return;

        const int nVoices = std::clamp(layer.unisonVoices, 1, static_cast<int>(kArpexMaxUnison));
        const float norm = layer.level / std::sqrt(static_cast<float>(nVoices));
        const double baseMidi = static_cast<double>(v.currentMidiPitch)
            + static_cast<double>(layer.semitone)
            + static_cast<double>(layer.fineCents) * 0.01;

        for (int u = 0; u < nVoices; ++u)
        {
            const float detOffset = (nVoices == 1) ? 0.0f : kUnisonDetuneOffsets[static_cast<std::size_t>(u)];
            const float panOffset = (nVoices == 1) ? 0.0f : (kUnisonPanOffsets[static_cast<std::size_t>(u)] * layer.stereoSpread);
            const double detSemis = static_cast<double>(detOffset * layer.detune * 0.42f); // up to +-42 cents
            const double freq = std::clamp(midiToHz(baseMidi + detSemis), 18.0, sampleRate_ * 0.44);
            const double dt = freq / sampleRate_;
            const double modDt = std::clamp(freq * static_cast<double>(layer.fmRatio) / sampleRate_, 0.0, 0.48);

            const float sample = renderOscWave(
                layer.wave,
                phases[static_cast<std::size_t>(u)],
                dt,
                modPhases[static_cast<std::size_t>(u)],
                layer.fmAmount,
                v.fmDecayEnv);

            phases[static_cast<std::size_t>(u)] += dt;
            if (phases[static_cast<std::size_t>(u)] >= 1.0)
                phases[static_cast<std::size_t>(u)] -= 1.0;

            modPhases[static_cast<std::size_t>(u)] += modDt;
            if (modPhases[static_cast<std::size_t>(u)] >= 1.0)
                modPhases[static_cast<std::size_t>(u)] -= 1.0;

            const float panL = std::sqrt(0.5f * (1.0f - panOffset));
            const float panR = std::sqrt(0.5f * (1.0f + panOffset));
            sumL += sample * norm * panL;
            sumR += sample * norm * panR;
        }
    };

    renderLayer(params_.osc1, v.osc1Phase, v.osc1ModPhase);
    renderLayer(params_.osc2, v.osc2Phase, v.osc2ModPhase);

    // Sub oscillator (pure sine + subtle 2nd harmonic warmth)
    if (params_.subLevel > 0.001f)
    {
        const double subMidi = static_cast<double>(v.currentMidiPitch) + static_cast<double>(params_.subOctave * 12);
        const double subDt = std::clamp(midiToHz(subMidi) / sampleRate_, 0.0, 0.44);
        const float sub = static_cast<float>(std::sin(2.0 * std::numbers::pi * v.subPhase)) * params_.subLevel * 0.7f;
        v.subPhase += subDt;
        if (v.subPhase >= 1.0)
            v.subPhase -= 1.0;
        sumL += sub;
        sumR += sub;
    }

    // Crisp transient noise burst / breath layer
    if (params_.noiseLevel > 0.001f)
    {
        const float nAmt = params_.noiseLevel * (0.35f + 0.65f * v.fmDecayEnv);
        sumL += nextRandBipolar() * nAmt;
        sumR += nextRandBipolar() * nAmt;
    }

    // Pre-filter analog saturation drive
    if (params_.filterDrive > 0.01f)
    {
        const float drv = 1.0f + params_.filterDrive * 4.2f;
        const float invComp = 1.0f / (1.0f + params_.filterDrive * 0.55f);
        sumL = std::tanh(sumL * drv) * invComp;
        sumR = std::tanh(sumR * drv) * invComp;
    }

    // Compute modulated filter cutoff (base + key track + bipolar envelope + velocity accent)
    const double keyOct = (static_cast<double>(v.currentMidiPitch) - 60.0) / 12.0 * static_cast<double>(params_.filterKeyTrack);
    const double velBoost = 0.72 + 0.28 * static_cast<double>(v.velocity);
    const double envOct = static_cast<double>(fEnv * params_.filterEnvAmount) * 5.2 * velBoost;
    const double cutoffHz = std::clamp(
        static_cast<double>(params_.filterCutoffHz) * std::pow(2.0, keyOct + envOct),
        45.0,
        sampleRate_ * 0.43);

    const float g = std::tan(static_cast<float>(std::numbers::pi * cutoffHz / sampleRate_));
    // k = damping (2.0 = no resonance, 0.14 = strong resonant squelch)
    const float k = std::clamp(2.0f - params_.filterResonance * 1.88f, 0.12f, 2.0f);

    float fltL = 0.0f;
    float fltR = 0.0f;
    processSvf(sumL, g, k, params_.filterType, v.svf1L.ic1eq, v.svf1L.ic2eq, fltL);
    processSvf(sumR, g, k, params_.filterType, v.svf1R.ic1eq, v.svf1R.ic2eq, fltR);

    if (params_.filterType == ArpexFilterType::LowPass24)
    {
        const float k2 = std::clamp(2.0f - params_.filterResonance * 1.40f, 0.45f, 2.0f);
        float stage2L = 0.0f;
        float stage2R = 0.0f;
        processSvf(fltL, g, k2, ArpexFilterType::LowPass12, v.svf2L.ic1eq, v.svf2L.ic2eq, stage2L);
        processSvf(fltR, g, k2, ArpexFilterType::LowPass12, v.svf2R.ic1eq, v.svf2R.ic2eq, stage2R);
        fltL = stage2L;
        fltR = stage2R;
    }

    const float voiceGain = amp * (0.28f + 0.72f * v.velocity) * 0.44f;
    outL += fltL * voiceGain;
    outR += fltR * voiceGain;
}

void ArpexEngine::processFxSample(float& l, float& r) noexcept
{
    // 1. Stereo Chorus / Ensemble
    if (params_.chorusMix > 0.005f && chorusBufL_.size() >= 1024)
    {
        const std::size_t cSize = chorusBufL_.size();
        chorusBufL_[chorusWrite_] = l;
        chorusBufR_[chorusWrite_] = r;

        const double depthMs = 1.5 + static_cast<double>(params_.chorusDepth) * 6.5;
        const double modL = (11.0 + depthMs * std::sin(chorusLfoPhase_)) * 0.001 * sampleRate_;
        const double modR = (13.0 + depthMs * std::cos(chorusLfoPhase_)) * 0.001 * sampleRate_;

        auto readLinear = [&](const std::vector<float>& buf, double delaySamp) noexcept -> float {
            const double clamped = std::clamp(delaySamp, 1.0, static_cast<double>(cSize - 2));
            double rp = static_cast<double>(chorusWrite_) - clamped;
            while (rp < 0.0)
                rp += static_cast<double>(cSize);
            const auto i0 = static_cast<std::size_t>(rp) % cSize;
            const auto i1 = (i0 + 1) % cSize;
            const float frac = static_cast<float>(rp - std::floor(rp));
            return buf[i0] + (buf[i1] - buf[i0]) * frac;
        };

        const float wL = readLinear(chorusBufL_, modL);
        const float wR = readLinear(chorusBufR_, modR);
        const float mix = params_.chorusMix * 0.65f;
        l = l * (1.0f - mix * 0.35f) + wL * mix;
        r = r * (1.0f - mix * 0.35f) + wR * mix;

        chorusWrite_ = (chorusWrite_ + 1) % cSize;
        chorusLfoPhase_ += (2.0 * std::numbers::pi * 0.75) / sampleRate_;
        if (chorusLfoPhase_ >= 2.0 * std::numbers::pi)
            chorusLfoPhase_ -= 2.0 * std::numbers::pi;
    }

    // 2. BPM-Synced Stereo Ping-Pong Delay
    if (params_.delayMix > 0.005f && delayBufL_.size() >= 4096)
    {
        const std::size_t dSize = delayBufL_.size();
        double beats = 0.75; // default dotted 1/8 (6)
        switch (params_.delayDivision)
        {
            case 4:  beats = 1.0; break;
            case 6:  beats = 0.75; break;
            case 8:  beats = 0.5; break;
            case 16: beats = 0.25; break;
            default: beats = 0.75; break;
        }
        const auto delaySamplesL = std::clamp(
            static_cast<std::size_t>(beats * (60.0 / std::max(40.0, bpm_)) * sampleRate_),
            static_cast<std::size_t>(64),
            dSize - 2);
        const auto delaySamplesR = std::clamp(
            static_cast<std::size_t>(static_cast<double>(delaySamplesL) * 0.75),
            static_cast<std::size_t>(64),
            dSize - 2);

        const std::size_t rPosL = (delayWrite_ + dSize - delaySamplesL) % dSize;
        const std::size_t rPosR = (delayWrite_ + dSize - delaySamplesR) % dSize;

        const float tapL = delayBufL_[rPosL];
        const float tapR = delayBufR_[rPosR];

        // Gentle high-cut damping in feedback path so repeats sit behind the lead
        delayDampL_ = flushDenormal(delayDampL_ + 0.32f * (tapL - delayDampL_));
        delayDampR_ = flushDenormal(delayDampR_ + 0.32f * (tapR - delayDampR_));

        const float fb = params_.delayFeedback;
        delayBufL_[delayWrite_] = std::clamp(l + delayDampR_ * fb, -2.5f, 2.5f);
        delayBufR_[delayWrite_] = std::clamp(r + delayDampL_ * fb, -2.5f, 2.5f);
        delayWrite_ = (delayWrite_ + 1) % dSize;

        const float mix = params_.delayMix * 0.70f;
        l += tapL * mix;
        r += tapR * mix;
    }

    // 3. Lush Stereo Hall Reverb (4-Comb + 2-Allpass)
    if (params_.reverbMix > 0.005f && !revCombL_[0].empty())
    {
        const float revIn = (l + r) * 0.28f;
        const float fb = 0.62f + params_.reverbDecay * 0.31f;
        constexpr float damp = 0.28f;

        float accL = 0.0f;
        float accR = 0.0f;
        for (std::size_t c = 0; c < kNumCombs; ++c)
        {
            auto& bufL = revCombL_[c];
            auto& bufR = revCombR_[c];
            const std::size_t pL = revCombPosL_[c];
            const std::size_t pR = revCombPosR_[c];

            const float outL = bufL[pL];
            const float outR = bufR[pR];

            revCombStoreL_[c] = flushDenormal(outL * (1.0f - damp) + revCombStoreL_[c] * damp);
            revCombStoreR_[c] = flushDenormal(outR * (1.0f - damp) + revCombStoreR_[c] * damp);

            bufL[pL] = revIn + revCombStoreL_[c] * fb;
            bufR[pR] = revIn + revCombStoreR_[c] * fb;

            revCombPosL_[c] = (pL + 1) % bufL.size();
            revCombPosR_[c] = (pR + 1) % bufR.size();

            accL += outL;
            accR += outR;
        }

        for (std::size_t a = 0; a < kNumAllpasses; ++a)
        {
            auto& apL = revApL_[a];
            auto& apR = revApR_[a];
            const std::size_t pL = revApPosL_[a];
            const std::size_t pR = revApPosR_[a];

            const float bL = apL[pL];
            const float bR = apR[pR];
            const float nL = -accL + bL;
            const float nR = -accR + bR;
            apL[pL] = flushDenormal(accL + bL * 0.5f);
            apR[pR] = flushDenormal(accR + bR * 0.5f);
            accL = nL;
            accR = nR;

            revApPosL_[a] = (pL + 1) % apL.size();
            revApPosR_[a] = (pR + 1) % apR.size();
        }

        const float mix = params_.reverbMix * 0.62f;
        l = l * (1.0f - mix * 0.25f) + accL * mix;
        r = r * (1.0f - mix * 0.25f) + accR * mix;
    }

    // 4. Bass & Air Tone Shelf EQ
    const float lowAlpha = static_cast<float>(1.0 - std::exp(-2.0 * std::numbers::pi * 165.0 / sampleRate_));
    const float highAlpha = static_cast<float>(1.0 - std::exp(-2.0 * std::numbers::pi * 4800.0 / sampleRate_));

    lowShelfL_ = flushDenormal(lowShelfL_ + lowAlpha * (l - lowShelfL_));
    lowShelfR_ = flushDenormal(lowShelfR_ + lowAlpha * (r - lowShelfR_));
    highShelfL_ = flushDenormal(highShelfL_ + highAlpha * (l - highShelfL_));
    highShelfR_ = flushDenormal(highShelfR_ + highAlpha * (r - highShelfR_));

    const float bassGain = dbToGain(params_.bassBoostDb) - 1.0f;
    const float airGain = dbToGain(params_.airBoostDb) - 1.0f;

    l += lowShelfL_ * bassGain + (l - highShelfL_) * airGain;
    r += lowShelfR_ * bassGain + (r - highShelfR_) * airGain;

    // 5. Master Gain & Soft Safety Limiter
    const float masterGain = dbToGain(params_.masterGainDb);
    l = softLimit(l * masterGain);
    r = softLimit(r * masterGain);
}

void ArpexEngine::process(float* outL, float* outR, std::size_t numSamples) noexcept
{
    if (outL == nullptr || outR == nullptr || numSamples == 0)
        return;

    if (!params_.presetLoaded)
    {
        std::fill_n(outL, numSamples, 0.0f);
        std::fill_n(outR, numSamples, 0.0f);
        currentArpStepAtomic_.store(-1, std::memory_order_relaxed);
        arpRunningAtomic_.store(false, std::memory_order_relaxed);
        return;
    }

    for (std::size_t i = 0; i < numSamples; ++i)
    {
        advanceArpSample();

        float l = 0.0f;
        float r = 0.0f;
        for (auto& v : voices_)
        {
            if (v.active)
                renderVoiceSample(v, l, r);
        }

        processFxSample(l, r);

        outL[i] = l;
        outR[i] = r;
    }
}

} // namespace rokaj::dsp
