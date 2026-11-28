#pragma once

#include "rokaj/dsp/Types.h"

#include <array>
#include <cstddef>
#include <functional>
#include <vector>

namespace rokaj::dsp
{

struct SeqEvent
{
    double beatPosition = 0.0; // [0.0, lengthBars * 4.0)
    std::size_t padIndex = 0;
    float velocity = 1.0f;
    int semitoneOffset = 0;
};

struct Pattern
{
    int lengthBars = 2; // 1, 2, 4, or 8 bars (4/4 time => 4..32 beats)
    std::vector<SeqEvent> events;

    [[nodiscard]] double lengthBeats() const noexcept
    {
        return static_cast<double>(std::clamp(lengthBars, 1, 8)) * 4.0;
    }
};

struct SequencerTrigger
{
    std::size_t sampleOffset = 0;
    std::size_t padIndex = 0;
    float velocity = 1.0f;
    int semitoneOffset = 0;
};

class PatternSequencer
{
public:
    PatternSequencer() = default;

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    void setPlaying(bool shouldPlay) noexcept;
    void setRecording(bool shouldRecord) noexcept;
    void setBpm(double bpm) noexcept;
    void setSwing(float swingAmount) noexcept;         // [0.0, 0.5]
    void setQuantizeDivision(int division) noexcept;   // 0=off, 4, 8, 16, 32
    void setMetronomeEnabled(bool enabled) noexcept;
    void setActivePatternIndex(std::size_t patternIndex) noexcept;
    void setPatternLengthBars(std::size_t patternIndex, int bars) noexcept;

    [[nodiscard]] bool isPlaying() const noexcept { return playing_; }
    [[nodiscard]] bool isRecording() const noexcept { return recording_; }
    [[nodiscard]] double getBpm() const noexcept { return bpm_; }
    [[nodiscard]] float getSwing() const noexcept { return swing_; }
    [[nodiscard]] int getQuantizeDivision() const noexcept { return quantizeDivision_; }
    [[nodiscard]] bool isMetronomeEnabled() const noexcept { return metronomeEnabled_; }
    [[nodiscard]] std::size_t getActivePatternIndex() const noexcept { return activePattern_; }
    [[nodiscard]] double getCurrentBeat() const noexcept { return currentBeat_; }

    // Pattern editing (call from message thread when syncing or via snapshot)
    void setPattern(std::size_t patternIndex, const Pattern& pattern);
    [[nodiscard]] const Pattern& getPattern(std::size_t patternIndex) const noexcept;
    void clearPattern(std::size_t patternIndex);
    void copyPattern(std::size_t srcIndex, std::size_t dstIndex);

    // Record/toggle events
    void recordLiveHit(std::size_t padIndex, float velocity = 1.0f, int semitoneOffset = 0);
    void toggleStepEvent(std::size_t patternIndex, double beatPos, std::size_t padIndex, float velocity = 0.9f, int semitoneOffset = 0);

    [[nodiscard]] static double quantizeBeat(double beat, int division, double loopLengthBeats) noexcept;

    // Advance playhead for numSamples; invokes triggerCallback for each scheduled hit and adds metronome click to outL/outR.
    template <typename TriggerFn>
    void process(std::size_t numSamples, float* outL, float* outR, TriggerFn&& onTrigger) noexcept;

private:
    [[nodiscard]] double applySwing(double beat) const noexcept;
    void triggerMetronomeClick(bool accent) noexcept;
    void renderMetronomeSample(float& sampleL, float& sampleR) noexcept;

    double sampleRate_ = 44100.0;
    bool playing_ = false;
    bool recording_ = false;
    double bpm_ = 120.0;
    float swing_ = 0.0f;
    int quantizeDivision_ = 16;
    bool metronomeEnabled_ = false;
    std::size_t activePattern_ = 0;
    double currentBeat_ = 0.0;
    int lastMetronomeBeat_ = -1;

    std::array<Pattern, kNumPatterns> patterns_ {};

    // Simple click synthesizer state
    double clickPhase_ = 0.0;
    double clickPhaseInc_ = 0.0;
    float clickEnv_ = 0.0f;
    float clickDecay_ = 0.995f;
};

template <typename TriggerFn>
void PatternSequencer::process(std::size_t numSamples, float* outL, float* outR, TriggerFn&& onTrigger) noexcept
{
    if (numSamples == 0 || !playing_ || sampleRate_ <= 0.0)
        return;

    const auto& pat = patterns_[activePattern_];
    const double loopLen = pat.lengthBeats();
    const double beatsPerSample = (bpm_ / 60.0) / sampleRate_;
    const double blockStartBeat = currentBeat_;
    const double blockEndBeat = blockStartBeat + beatsPerSample * static_cast<double>(numSamples);

    const bool wrapped = blockEndBeat >= loopLen;
    const double wrappedEndBeat = wrapped ? (blockEndBeat - loopLen) : blockEndBeat;

    for (const auto& ev : pat.events)
    {
        double evBeat = applySwing(ev.beatPosition);
        if (evBeat >= loopLen)
            evBeat -= loopLen;

        bool hitInBlock = false;
        double deltaBeats = 0.0;

        if (!wrapped)
        {
            if (evBeat >= blockStartBeat && evBeat < blockEndBeat)
            {
                hitInBlock = true;
                deltaBeats = evBeat - blockStartBeat;
            }
        }
        else
        {
            if (evBeat >= blockStartBeat && evBeat < loopLen)
            {
                hitInBlock = true;
                deltaBeats = evBeat - blockStartBeat;
            }
            else if (evBeat >= 0.0 && evBeat < wrappedEndBeat)
            {
                hitInBlock = true;
                deltaBeats = (loopLen - blockStartBeat) + evBeat;
            }
        }

        if (hitInBlock)
        {
            const auto offset = static_cast<std::size_t>(
                std::clamp(deltaBeats / beatsPerSample, 0.0, static_cast<double>(numSamples - 1)));
            onTrigger(SequencerTrigger {
                .sampleOffset = offset,
                .padIndex = ev.padIndex,
                .velocity = ev.velocity,
                .semitoneOffset = ev.semitoneOffset
            });
        }
    }

    // Metronome rendering sample-by-sample when active
    if (metronomeEnabled_ && outL != nullptr && outR != nullptr)
    {
        double beatCursor = blockStartBeat;
        for (std::size_t i = 0; i < numSamples; ++i)
        {
            const int wholeBeat = static_cast<int>(std::floor(beatCursor));
            if (wholeBeat != lastMetronomeBeat_)
            {
                lastMetronomeBeat_ = wholeBeat;
                triggerMetronomeClick((wholeBeat % 4) == 0);
            }

            float clickL = 0.0f;
            float clickR = 0.0f;
            renderMetronomeSample(clickL, clickR);
            outL[i] += clickL;
            outR[i] += clickR;

            beatCursor += beatsPerSample;
            if (beatCursor >= loopLen)
                beatCursor -= loopLen;
        }
    }
    else
    {
        lastMetronomeBeat_ = -1;
    }

    currentBeat_ = wrapped ? std::fmod(blockEndBeat, loopLen) : blockEndBeat;
}

} // namespace rokaj::dsp
