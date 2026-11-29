#include "rokaj/dsp/PatternSequencer.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rokaj::dsp
{

void PatternSequencer::prepare(double sampleRate) noexcept
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    clickDecay_ = static_cast<float>(std::exp(-1.0 / (sampleRate_ * 0.015)));
    reset();
}

void PatternSequencer::reset() noexcept
{
    currentBeat_ = 0.0;
    countingIn_ = false;
    countInProgress_ = 0.0;
    countInBeat_ = 0;
    songStepIndex_ = 0;
    lastMetronomeBeat_ = -1;
    clickEnv_ = 0.0f;
    clickPhase_ = 0.0;
}

void PatternSequencer::setPlaying(bool shouldPlay) noexcept
{
    if (!shouldPlay)
    {
        playing_ = false;
        countingIn_ = false;
        countInProgress_ = 0.0;
        countInBeat_ = 0;
        currentBeat_ = 0.0;
        lastMetronomeBeat_ = -1;
    }
    else if (!playing_)
    {
        playing_ = true;
        currentBeat_ = 0.0;
        lastMetronomeBeat_ = -1;

        if (songMode_ && !songChain_.empty())
        {
            songStepIndex_ = 0;
            activePattern_ = std::min(songChain_[0], kNumPatterns - 1);
        }

        if (recording_ && countInEnabled_)
        {
            countingIn_ = true;
            countInProgress_ = 0.0;
            countInBeat_ = 1;
        }
        else
        {
            countingIn_ = false;
            countInBeat_ = 0;
        }
    }
}

void PatternSequencer::setRecording(bool shouldRecord) noexcept
{
    recording_ = shouldRecord;
}

void PatternSequencer::setBpm(double bpm) noexcept
{
    bpm_ = std::clamp(bpm, 40.0, 240.0);
}

void PatternSequencer::setSwing(float swingAmount) noexcept
{
    swing_ = std::clamp(swingAmount, 0.0f, 0.5f);
}

void PatternSequencer::setQuantizeDivision(int division) noexcept
{
    if (division == 0 || division == 4 || division == 8 || division == 16 || division == 32)
        quantizeDivision_ = division;
}

void PatternSequencer::setMetronomeEnabled(bool enabled) noexcept
{
    metronomeEnabled_ = enabled;
}

void PatternSequencer::setCountInEnabled(bool enabled) noexcept
{
    countInEnabled_ = enabled;
}

void PatternSequencer::setSongModeEnabled(bool enabled) noexcept
{
    songMode_ = enabled;
    if (songMode_ && !songChain_.empty())
    {
        songStepIndex_ = std::min(songStepIndex_, songChain_.size() - 1);
        activePattern_ = std::min(songChain_[songStepIndex_], kNumPatterns - 1);
    }
}

void PatternSequencer::setSongChain(const std::vector<std::size_t>& chain)
{
    songChain_.clear();
    songChain_.reserve(std::min(chain.size(), kMaxSongSteps));
    for (std::size_t i = 0; i < chain.size() && i < kMaxSongSteps; ++i)
        songChain_.push_back(std::min(chain[i], kNumPatterns - 1));

    if (songStepIndex_ >= songChain_.size())
        songStepIndex_ = 0;
}

void PatternSequencer::setActivePatternIndex(std::size_t patternIndex) noexcept
{
    if (patternIndex >= kNumPatterns)
        return;

    activePattern_ = patternIndex;
    const double len = patterns_[activePattern_].lengthBeats();
    if (currentBeat_ >= len)
        currentBeat_ = std::fmod(currentBeat_, len);
}

void PatternSequencer::setPatternLengthBars(std::size_t patternIndex, int bars) noexcept
{
    if (patternIndex >= kNumPatterns)
        return;

    patterns_[patternIndex].lengthBars = std::clamp(bars, 1, 8);
    const double len = patterns_[patternIndex].lengthBeats();
    if (patternIndex == activePattern_ && currentBeat_ >= len)
        currentBeat_ = std::fmod(currentBeat_, len);
}

void PatternSequencer::setPattern(std::size_t patternIndex, const Pattern& pattern)
{
    if (patternIndex >= kNumPatterns)
        return;
    patterns_[patternIndex] = pattern;
    patterns_[patternIndex].lengthBars = std::clamp(patterns_[patternIndex].lengthBars, 1, 8);
}

const Pattern& PatternSequencer::getPattern(std::size_t patternIndex) const noexcept
{
    static const Pattern kEmptyPattern {};
    if (patternIndex >= kNumPatterns)
        return kEmptyPattern;
    return patterns_[patternIndex];
}

void PatternSequencer::clearPattern(std::size_t patternIndex)
{
    if (patternIndex >= kNumPatterns)
        return;
    patterns_[patternIndex].events.clear();
}

void PatternSequencer::copyPattern(std::size_t srcIndex, std::size_t dstIndex)
{
    if (srcIndex >= kNumPatterns || dstIndex >= kNumPatterns || srcIndex == dstIndex)
        return;
    patterns_[dstIndex] = patterns_[srcIndex];
}

double PatternSequencer::quantizeBeat(double beat, int division, double loopLengthBeats) noexcept
{
    if (loopLengthBeats <= 0.0)
        return 0.0;

    double normalized = std::fmod(beat, loopLengthBeats);
    if (normalized < 0.0)
        normalized += loopLengthBeats;

    if (division <= 0)
        return normalized;

    const double stepBeats = 4.0 / static_cast<double>(division);
    double snapped = std::round(normalized / stepBeats) * stepBeats;
    if (snapped >= loopLengthBeats - 1e-9)
        snapped = 0.0;
    return snapped;
}

void PatternSequencer::recordLiveHit(std::size_t padIndex, float velocity, int semitoneOffset)
{
    if (!playing_ || !recording_ || countingIn_ || padIndex >= kTotalPads)
        return;

    auto& pat = patterns_[activePattern_];
    const double loopLen = pat.lengthBeats();
    const double beat = quantizeBeat(currentBeat_, quantizeDivision_, loopLen);

    constexpr double kEpsilon = 1e-4;
    for (auto& existing : pat.events)
    {
        if (existing.padIndex == padIndex
            && existing.semitoneOffset == semitoneOffset
            && std::abs(existing.beatPosition - beat) < kEpsilon)
        {
            existing.velocity = std::clamp(velocity, 0.05f, 1.0f);
            return;
        }
    }

    pat.events.push_back(SeqEvent {
        .beatPosition = beat,
        .padIndex = padIndex,
        .velocity = std::clamp(velocity, 0.05f, 1.0f),
        .semitoneOffset = semitoneOffset
    });
}

void PatternSequencer::toggleStepEvent(
    std::size_t patternIndex,
    double beatPos,
    std::size_t padIndex,
    float velocity,
    int semitoneOffset)
{
    if (patternIndex >= kNumPatterns || padIndex >= kTotalPads)
        return;

    auto& pat = patterns_[patternIndex];
    const double loopLen = pat.lengthBeats();
    double pos = std::fmod(beatPos, loopLen);
    if (pos < 0.0)
        pos += loopLen;

    constexpr double kEpsilon = 1e-3;
    const auto it = std::find_if(pat.events.begin(), pat.events.end(), [&](const SeqEvent& ev) {
        return ev.padIndex == padIndex
            && ev.semitoneOffset == semitoneOffset
            && std::abs(ev.beatPosition - pos) < kEpsilon;
    });

    if (it != pat.events.end())
    {
        pat.events.erase(it);
    }
    else
    {
        pat.events.push_back(SeqEvent {
            .beatPosition = pos,
            .padIndex = padIndex,
            .velocity = std::clamp(velocity, 0.05f, 1.0f),
            .semitoneOffset = semitoneOffset
        });
    }
}

void PatternSequencer::setStepVelocity(
    std::size_t patternIndex,
    double beatPos,
    std::size_t padIndex,
    float velocity)
{
    if (patternIndex >= kNumPatterns || padIndex >= kTotalPads)
        return;

    auto& pat = patterns_[patternIndex];
    const double loopLen = pat.lengthBeats();
    double pos = std::fmod(beatPos, loopLen);
    if (pos < 0.0)
        pos += loopLen;

    constexpr double kEpsilon = 1e-3;
    for (auto& ev : pat.events)
    {
        if (ev.padIndex == padIndex && std::abs(ev.beatPosition - pos) < kEpsilon)
        {
            ev.velocity = std::clamp(velocity, 0.05f, 1.0f);
            return;
        }
    }

    pat.events.push_back(SeqEvent {
        .beatPosition = pos,
        .padIndex = padIndex,
        .velocity = std::clamp(velocity, 0.05f, 1.0f),
        .semitoneOffset = 0
    });
}

std::size_t PatternSequencer::removeStepEvents(
    std::size_t patternIndex,
    const std::vector<std::pair<std::size_t, double>>& padAndBeats)
{
    if (patternIndex >= kNumPatterns || padAndBeats.empty())
        return 0;

    auto& events = patterns_[patternIndex].events;
    const std::size_t before = events.size();
    constexpr double kEpsilon = 0.08;

    events.erase(
        std::remove_if(events.begin(), events.end(), [&](const SeqEvent& ev) {
            for (const auto& [padIdx, beatPos] : padAndBeats)
            {
                if (ev.padIndex == padIdx && std::abs(ev.beatPosition - beatPos) < kEpsilon)
                    return true;
            }
            return false;
        }),
        events.end());

    return before - events.size();
}

double PatternSequencer::applySwing(double beat) const noexcept
{
    if (swing_ <= 0.0001f)
        return beat;

    const double sixteenthIndex = beat * 4.0;
    const double nearest = std::round(sixteenthIndex);
    if (std::abs(sixteenthIndex - nearest) < 0.05 && (static_cast<long long>(nearest) % 2) != 0)
        return beat + static_cast<double>(swing_) * 0.125;

    return beat;
}

void PatternSequencer::triggerMetronomeClick(bool accent) noexcept
{
    const double freq = accent ? 1600.0 : 1000.0;
    clickPhase_ = 0.0;
    clickPhaseInc_ = (2.0 * std::numbers::pi * freq) / sampleRate_;
    clickEnv_ = accent ? 0.35f : 0.2f;
}

void PatternSequencer::renderMetronomeSample(float& sampleL, float& sampleR) noexcept
{
    if (clickEnv_ < 1e-5f)
    {
        clickEnv_ = 0.0f;
        sampleL = 0.0f;
        sampleR = 0.0f;
        return;
    }

    const float val = static_cast<float>(std::sin(clickPhase_)) * clickEnv_;
    clickPhase_ += clickPhaseInc_;
    clickEnv_ *= clickDecay_;
    sampleL = val;
    sampleR = val;
}

} // namespace rokaj::dsp
