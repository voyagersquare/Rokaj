#pragma once

#include "rokaj/dsp/Types.h"

#include <array>
#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

namespace rokaj::dsp
{

struct SeqEvent
{
    double beatPosition = 0.0; // [0.0, lengthBars * 4.0)
    std::size_t padIndex = 0;
    float velocity = 1.0f;
    int semitoneOffset = 0;
    double durationBeats = 0.0; // 0.0 = step one-shot; > 0.0 = Piano Roll gated note length in beats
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
    bool isNoteOff = false;
    bool useGate = false;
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
    void setCountInEnabled(bool enabled) noexcept;
    void setActivePatternIndex(std::size_t patternIndex) noexcept;
    void setPatternLengthBars(std::size_t patternIndex, int bars) noexcept;

    // Song Mode (Pattern Chaining)
    void setSongModeEnabled(bool enabled) noexcept;
    void setSongChain(const std::vector<std::size_t>& chain);
    [[nodiscard]] bool isSongModeEnabled() const noexcept { return songMode_; }
    [[nodiscard]] const std::vector<std::size_t>& getSongChain() const noexcept { return songChain_; }
    [[nodiscard]] std::size_t getCurrentSongStep() const noexcept { return songStepIndex_; }

    [[nodiscard]] bool isPlaying() const noexcept { return playing_; }
    [[nodiscard]] bool isRecording() const noexcept { return recording_; }
    [[nodiscard]] bool isCountingIn() const noexcept { return countingIn_; }
    [[nodiscard]] int getCountInBeat() const noexcept { return countInBeat_; }
    [[nodiscard]] bool isCountInEnabled() const noexcept { return countInEnabled_; }
    [[nodiscard]] double getBpm() const noexcept { return bpm_; }
    [[nodiscard]] float getSwing() const noexcept { return swing_; }
    [[nodiscard]] int getQuantizeDivision() const noexcept { return quantizeDivision_; }
    [[nodiscard]] bool isMetronomeEnabled() const noexcept { return metronomeEnabled_; }
    [[nodiscard]] std::size_t getActivePatternIndex() const noexcept { return activePattern_; }
    [[nodiscard]] double getCurrentBeat() const noexcept { return currentBeat_; }

    void setPattern(std::size_t patternIndex, const Pattern& pattern);
    [[nodiscard]] const Pattern& getPattern(std::size_t patternIndex) const noexcept;
    void clearPattern(std::size_t patternIndex);
    void copyPattern(std::size_t srcIndex, std::size_t dstIndex);

    void recordLiveHit(std::size_t padIndex, float velocity = 1.0f, int semitoneOffset = 0);
    void toggleStepEvent(std::size_t patternIndex, double beatPos, std::size_t padIndex, float velocity = 0.9f, int semitoneOffset = 0);
    void setStepVelocity(std::size_t patternIndex, double beatPos, std::size_t padIndex, float velocity);
    std::size_t removeStepEvents(std::size_t patternIndex, const std::vector<std::pair<std::size_t, double>>& padAndBeats);

    [[nodiscard]] static double quantizeBeat(double beat, int division, double loopLengthBeats) noexcept;

    template <typename TriggerFn>
    void process(std::size_t numSamples, float* outL, float* outR, TriggerFn&& onTrigger) noexcept;

private:
    [[nodiscard]] double applySwing(double beat) const noexcept;
    void triggerMetronomeClick(bool accent) noexcept;
    void renderMetronomeSample(float& sampleL, float& sampleR) noexcept;

    double sampleRate_ = 44100.0;
    bool playing_ = false;
    bool recording_ = false;
    bool countInEnabled_ = false;
    bool countingIn_ = false;
    double countInProgress_ = 0.0; // [0.0, 4.0) beats
    int countInBeat_ = 0;          // 1..4 while counting in

    bool songMode_ = false;
    std::vector<std::size_t> songChain_ {};
    std::size_t songStepIndex_ = 0;

    double bpm_ = 120.0;
    float swing_ = 0.0f;
    int quantizeDivision_ = 16;
    bool metronomeEnabled_ = false;
    std::size_t activePattern_ = 0;
    double currentBeat_ = 0.0;
    int lastMetronomeBeat_ = -1;

    std::array<Pattern, kNumPatterns> patterns_ {};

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

    const double beatsPerSample = (bpm_ / 60.0) / sampleRate_;
    std::size_t startSample = 0;

    // Handle 4-beat automatic Count-In before pattern recording starts
    if (countingIn_)
    {
        for (std::size_t i = 0; i < numSamples; ++i)
        {
            const int wholeBeat = static_cast<int>(std::floor(countInProgress_));
            if (wholeBeat != lastMetronomeBeat_)
            {
                lastMetronomeBeat_ = wholeBeat;
                countInBeat_ = wholeBeat + 1;
                triggerMetronomeClick(wholeBeat == 0);
            }

            if (outL != nullptr && outR != nullptr)
            {
                float cL = 0.0f;
                float cR = 0.0f;
                renderMetronomeSample(cL, cR);
                outL[i] += cL;
                outR[i] += cR;
            }

            countInProgress_ += beatsPerSample;
            if (countInProgress_ >= 4.0)
            {
                countingIn_ = false;
                countInBeat_ = 0;
                currentBeat_ = 0.0;
                lastMetronomeBeat_ = -1;
                startSample = i + 1;
                break;
            }
        }

        if (countingIn_ || startSample >= numSamples)
            return;
    }

    const std::size_t remaining = numSamples - startSample;
    const auto& pat = patterns_[activePattern_];
    const double loopLen = pat.lengthBeats();
    const double blockStartBeat = currentBeat_;
    const double blockEndBeat = blockStartBeat + beatsPerSample * static_cast<double>(remaining);

    const bool wrapped = blockEndBeat >= loopLen;
    const double wrappedEndBeat = wrapped ? (blockEndBeat - loopLen) : blockEndBeat;

    // Determine pattern for second half if wrapping in Song Mode
    std::size_t nextPattern = activePattern_;
    if (wrapped && songMode_ && !songChain_.empty())
    {
        const std::size_t nextStep = (songStepIndex_ + 1) % songChain_.size();
        nextPattern = std::min(songChain_[nextStep], kNumPatterns - 1);
    }

    auto emitPatternEvents = [&](const Pattern& targetPat, double patLen, double winStart, double winEnd, double baseOffsetBeats) {
        for (const auto& ev : targetPat.events)
        {
            double evBeat = applySwing(ev.beatPosition);
            if (evBeat >= patLen)
                evBeat -= patLen;

            // Note-On
            if (evBeat >= winStart && evBeat < winEnd)
            {
                const double deltaBeats = baseOffsetBeats + (evBeat - winStart);
                const auto offset = startSample + static_cast<std::size_t>(
                    std::clamp(deltaBeats / beatsPerSample, 0.0, static_cast<double>(remaining - 1)));
                onTrigger(SequencerTrigger {
                    .sampleOffset = offset,
                    .padIndex = ev.padIndex,
                    .velocity = ev.velocity,
                    .semitoneOffset = ev.semitoneOffset,
                    .isNoteOff = false,
                    .useGate = (ev.durationBeats > 1e-4)
                });
            }

            // Timed Note-Off for Piano Roll notes (durationBeats > 0)
            if (ev.durationBeats > 1e-4)
            {
                const double dur = std::min(ev.durationBeats, std::max(0.01, patLen - 0.01));
                double offBeat = evBeat + dur;
                while (offBeat >= patLen)
                    offBeat -= patLen;

                if (offBeat >= winStart && offBeat < winEnd)
                {
                    const double deltaBeats = baseOffsetBeats + (offBeat - winStart);
                    const auto offset = startSample + static_cast<std::size_t>(
                        std::clamp(deltaBeats / beatsPerSample, 0.0, static_cast<double>(remaining - 1)));
                    onTrigger(SequencerTrigger {
                        .sampleOffset = offset,
                        .padIndex = ev.padIndex,
                        .velocity = 0.0f,
                        .semitoneOffset = ev.semitoneOffset,
                        .isNoteOff = true,
                        .useGate = true
                    });
                }
            }
        }
    };

    // Events in current pattern before wrap (or entire block if no wrap)
    if (!wrapped)
    {
        emitPatternEvents(pat, loopLen, blockStartBeat, blockEndBeat, 0.0);
    }
    else
    {
        emitPatternEvents(pat, loopLen, blockStartBeat, loopLen, 0.0);
        const auto& nextPat = patterns_[nextPattern];
        emitPatternEvents(nextPat, nextPat.lengthBeats(), 0.0, wrappedEndBeat, loopLen - blockStartBeat);
    }

    // Metronome rendering
    if (metronomeEnabled_ && outL != nullptr && outR != nullptr)
    {
        double beatCursor = blockStartBeat;
        for (std::size_t i = startSample; i < numSamples; ++i)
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

    if (wrapped)
    {
        if (songMode_ && !songChain_.empty())
        {
            songStepIndex_ = (songStepIndex_ + 1) % songChain_.size();
            activePattern_ = std::min(songChain_[songStepIndex_], kNumPatterns - 1);
        }
        const double newLen = patterns_[activePattern_].lengthBeats();
        currentBeat_ = std::fmod(wrappedEndBeat, newLen);
    }
    else
    {
        currentBeat_ = blockEndBeat;
    }
}

} // namespace rokaj::dsp
