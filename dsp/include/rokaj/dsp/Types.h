#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rokaj::dsp
{

inline constexpr std::size_t kNumBanks = 4;
inline constexpr std::size_t kPadsPerBank = 16;
inline constexpr std::size_t kTotalPads = kNumBanks * kPadsPerBank; // 64 pads (A, B, C, D)
inline constexpr std::size_t kMaxVoices = 32;
inline constexpr std::size_t kNumPatterns = 8;
inline constexpr int kMaxChokeGroups = 4;
inline constexpr std::size_t kMaxSongSteps = 32;

inline constexpr std::array<std::uint32_t, 16> kDefaultPadPalette = {
    0xffe11d48U, 0xfff97316U, 0xfff59e0bU, 0xffeab308U,
    0xff84cc16U, 0xff10b981U, 0xff06b6d4U, 0xff0ea5e9U,
    0xff3b82f6U, 0xff6366f1U, 0xff8b5cf6U, 0xffa855f7U,
    0xffd946efU, 0xffec4899U, 0xfff43f5eU, 0xff14b8a6U
};

struct ProcessSpec
{
    double sampleRate = 44100.0;
    std::size_t maxBlockSize = 512;
    std::size_t numChannels = 2;
};

struct SampleBuffer
{
    std::vector<float> left;
    std::vector<float> right;
    double sampleRate = 44100.0;
    std::string name;

    [[nodiscard]] std::size_t numSamples() const noexcept
    {
        return std::min(left.size(), right.size());
    }

    [[nodiscard]] bool empty() const noexcept
    {
        return numSamples() == 0;
    }
};

using SampleBufferPtr = std::shared_ptr<const SampleBuffer>;

enum class StretchMode : int
{
    Beats = 0,   // Ableton-style transient-preserving drum & percussion stretch
    Melodic = 1  // Phase-coherent WSOLA harmonic/melodic stretch
};

struct PadSettings
{
    float startNormalized = 0.0f;  // [0.0, 1.0]
    float endNormalized = 1.0f;    // [0.0, 1.0]
    float gainDb = 0.0f;           // [-48.0, +12.0]
    float pan = 0.0f;              // [-1.0, +1.0]
    float pitchSemitones = 0.0f;   // [-24.0, +24.0]
    float attackMs = 2.0f;         // [0.0, 2000.0]
    float releaseMs = 15.0f;       // [1.0, 5000.0]
    bool reverse = false;
    bool loop = false;
    bool oneShot = true;           // true = one-shot, false = hold/gate
    int chokeGroup = 0;            // 0 = none, 1..4 = choke group
    std::uint32_t colourArgb = 0xfff97316U;

    // Time-Stretch / BPM Sync
    bool stretchEnabled = false;
    int stretchBeats = 4;          // 1, 2, 4, 8, 16, 32 beats
    StretchMode stretchMode = StretchMode::Beats;

    // Mixer & Per-Pad FX
    float eqLowDb = 0.0f;          // [-12.0, +12.0] (Bass)
    float eqMidDb = 0.0f;          // [-12.0, +12.0]
    float eqHighDb = 0.0f;         // [-12.0, +12.0] (Treble)
    float filterCutoff = 0.0f;     // [-1.0, +1.0] (LPF <-> Neutral <-> HPF per pad)
    float dirtAmount = 0.0f;       // [0.0, 1.0] (Lo-Fi bitcrush + warm overdrive per pad)
    float compAmount = 0.0f;       // [0.0, 1.0]
    float delaySend = 0.0f;        // [0.0, 1.0]
    float reverbSend = 0.0f;       // [0.0, 1.0]
    bool mute = false;
    bool solo = false;

    void sanitize() noexcept
    {
        startNormalized = std::clamp(startNormalized, 0.0f, 0.999f);
        endNormalized = std::clamp(endNormalized, startNormalized + 0.001f, 1.0f);
        gainDb = std::clamp(gainDb, -48.0f, 12.0f);
        pan = std::clamp(pan, -1.0f, 1.0f);
        pitchSemitones = std::clamp(pitchSemitones, -24.0f, 24.0f);
        attackMs = std::clamp(attackMs, 0.0f, 2000.0f);
        releaseMs = std::clamp(releaseMs, 1.0f, 5000.0f);
        chokeGroup = std::clamp(chokeGroup, 0, kMaxChokeGroups);
        stretchBeats = std::clamp(stretchBeats, 1, 32);
        if (stretchMode != StretchMode::Beats && stretchMode != StretchMode::Melodic)
            stretchMode = StretchMode::Beats;
        eqLowDb = std::clamp(eqLowDb, -12.0f, 12.0f);
        eqMidDb = std::clamp(eqMidDb, -12.0f, 12.0f);
        eqHighDb = std::clamp(eqHighDb, -12.0f, 12.0f);
        filterCutoff = std::clamp(filterCutoff, -1.0f, 1.0f);
        dirtAmount = std::clamp(dirtAmount, 0.0f, 1.0f);
        compAmount = std::clamp(compAmount, 0.0f, 1.0f);
        delaySend = std::clamp(delaySend, 0.0f, 1.0f);
        reverbSend = std::clamp(reverbSend, 0.0f, 1.0f);
    }
};

struct SendBusParams
{
    float delayReturn = 0.65f;     // [0.0, 1.0]
    float delayFeedback = 0.42f;   // [0.0, 0.88]
    int delayDivision = 8;         // 4 = 1/4, 6 = 1/8 dotted, 8 = 1/8, 16 = 1/16
    float reverbReturn = 0.60f;    // [0.0, 1.0]
    float reverbDecay = 0.78f;     // [0.2, 0.95]
    double bpm = 120.0;

    void sanitize() noexcept
    {
        delayReturn = std::clamp(delayReturn, 0.0f, 1.0f);
        delayFeedback = std::clamp(delayFeedback, 0.0f, 0.88f);
        if (delayDivision != 4 && delayDivision != 6 && delayDivision != 8 && delayDivision != 16)
            delayDivision = 8;
        reverbReturn = std::clamp(reverbReturn, 0.0f, 1.0f);
        reverbDecay = std::clamp(reverbDecay, 0.2f, 0.95f);
        bpm = std::clamp(bpm, 40.0, 240.0);
    }
};

[[nodiscard]] inline float dbToGain(float decibels) noexcept
{
    if (decibels <= -96.0f)
        return 0.0f;
    return std::pow(10.0f, decibels * 0.05f);
}

[[nodiscard]] inline float gainToDb(float gain, float minusInfinityDb = -96.0f) noexcept
{
    if (gain <= 0.0f)
        return minusInfinityDb;
    return std::max(minusInfinityDb, 20.0f * std::log10(gain));
}

[[nodiscard]] inline double semitonesToRatio(double semitones) noexcept
{
    return std::pow(2.0, semitones / 12.0);
}

} // namespace rokaj::dsp
