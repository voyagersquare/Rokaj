#include "rokaj/dsp/RokajEngine.h"

#include <algorithm>
#include <cmath>

namespace rokaj::dsp
{

void RokajEngine::prepare(const ProcessSpec& spec)
{
    spec_ = spec;
    if (spec_.sampleRate <= 0.0)
        spec_.sampleRate = 44100.0;

    sampler_.prepare(spec_);
    sequencer_.prepare(spec_.sampleRate);
    performFx_.prepare(spec_);
    masterGainSmooth_.reset(spec_.sampleRate, 0.015);
    masterGainSmooth_.setCurrentAndTargetValue(1.0f);

    blockTriggers_.reserve(64);
}

void RokajEngine::reset() noexcept
{
    sampler_.reset();
    sequencer_.reset();
    performFx_.reset();
    commandQueue_.clear();
    recordFifo_.clear();
    peakOutL_.store(0.0f, std::memory_order_relaxed);
    peakOutR_.store(0.0f, std::memory_order_relaxed);
    peakIn_.store(0.0f, std::memory_order_relaxed);
}

bool RokajEngine::enqueueCommand(const EngineCommand& cmd) noexcept
{
    return commandQueue_.push(cmd);
}

void RokajEngine::setPadSample(std::size_t padIndex, SampleBufferPtr sample) noexcept
{
    sampler_.setPadSample(padIndex, std::move(sample));
}

SampleBufferPtr RokajEngine::getPadSample(std::size_t padIndex) const noexcept
{
    return sampler_.getPadSample(padIndex);
}

void RokajEngine::setPadSettingsImmediate(std::size_t padIndex, const PadSettings& settings) noexcept
{
    sampler_.setPadSettings(padIndex, settings);
}

const PadSettings& RokajEngine::getPadSettings(std::size_t padIndex) const noexcept
{
    return sampler_.getPadSettings(padIndex);
}

void RokajEngine::setPatternImmediate(std::size_t patternIndex, const Pattern& pattern)
{
    sequencer_.setPattern(patternIndex, pattern);
}

const Pattern& RokajEngine::getPattern(std::size_t patternIndex) const noexcept
{
    return sequencer_.getPattern(patternIndex);
}

void RokajEngine::startRecording(RecordSource source) noexcept
{
    recordFifo_.clear();
    recordSource_.store(static_cast<int>(source), std::memory_order_release);
    recordingAudio_.store(true, std::memory_order_release);
}

void RokajEngine::stopRecording() noexcept
{
    recordingAudio_.store(false, std::memory_order_release);
}

std::size_t RokajEngine::drainRecordedFrames(std::vector<float>& outLeft, std::vector<float>& outRight)
{
    std::size_t drained = 0;
    StereoFrame frame {};
    while (recordFifo_.pop(frame))
    {
        outLeft.push_back(frame.left);
        outRight.push_back(frame.right);
        ++drained;
    }
    return drained;
}

void RokajEngine::drainCommands() noexcept
{
    EngineCommand cmd {};
    while (commandQueue_.pop(cmd))
    {
        switch (cmd.type)
        {
            case EngineCommand::Type::TriggerPad:
                sampler_.triggerPad(cmd.padIndex, cmd.velocity, cmd.intValue, cmd.boolValue);
                break;
            case EngineCommand::Type::ReleasePad:
                sampler_.releasePad(cmd.padIndex, cmd.intValue);
                break;
            case EngineCommand::Type::StopPad:
                sampler_.stopPad(cmd.padIndex);
                break;
            case EngineCommand::Type::StopAll:
                sampler_.stopAllVoices();
                break;
            case EngineCommand::Type::SetPadSettings:
                sampler_.setPadSettings(cmd.padIndex, cmd.padSettings);
                break;
            case EngineCommand::Type::SetPerformFx:
                performFx_.setParameters(cmd.fxParams);
                break;
            case EngineCommand::Type::SetMasterGainDb:
                masterGainSmooth_.setTargetValue(dbToGain(static_cast<float>(cmd.doubleValue)));
                break;
            case EngineCommand::Type::SetSequencerPlaying:
                sequencer_.setPlaying(cmd.boolValue);
                if (!cmd.boolValue)
                    sampler_.stopAllVoices();
                break;
            case EngineCommand::Type::SetSequencerRecording:
                sequencer_.setRecording(cmd.boolValue);
                break;
            case EngineCommand::Type::SetBpm:
            {
                sequencer_.setBpm(cmd.doubleValue);
                auto fx = performFx_.getParameters();
                fx.bpm = sequencer_.getBpm();
                performFx_.setParameters(fx);
                break;
            }
            case EngineCommand::Type::SetSwing:
                sequencer_.setSwing(static_cast<float>(cmd.doubleValue));
                break;
            case EngineCommand::Type::SetQuantize:
                sequencer_.setQuantizeDivision(cmd.intValue);
                break;
            case EngineCommand::Type::SetMetronome:
                sequencer_.setMetronomeEnabled(cmd.boolValue);
                break;
            case EngineCommand::Type::SetActivePattern:
                sequencer_.setActivePatternIndex(cmd.padIndex);
                break;
            case EngineCommand::Type::SetPatternLength:
                sequencer_.setPatternLengthBars(cmd.padIndex, cmd.intValue);
                break;
        }
    }
}

void RokajEngine::process(
    const float* inputL,
    const float* inputR,
    float* outputL,
    float* outputR,
    std::size_t numSamples) noexcept
{
    if (numSamples == 0 || outputL == nullptr || outputR == nullptr)
        return;

    // Track input peak and capture mic/line input if recording AudioInput
    float inPeak = 0.0f;
    const bool isRec = recordingAudio_.load(std::memory_order_acquire);
    const auto recSrc = static_cast<RecordSource>(recordSource_.load(std::memory_order_acquire));

    if (inputL != nullptr)
    {
        for (std::size_t i = 0; i < numSamples; ++i)
        {
            const float l = inputL[i];
            const float r = (inputR != nullptr) ? inputR[i] : l;
            inPeak = std::max(inPeak, std::max(std::abs(l), std::abs(r)));
            if (isRec && recSrc == RecordSource::AudioInput)
                (void) recordFifo_.push(StereoFrame { .left = l, .right = r });
        }
    }
    peakIn_.store(inPeak, std::memory_order_relaxed);

    // Clear output buffers before rendering sampler + metronome
    std::fill_n(outputL, numSamples, 0.0f);
    std::fill_n(outputR, numSamples, 0.0f);

    drainCommands();

    // Collect sample-accurate sequencer triggers for this block
    blockTriggers_.clear();
    sequencer_.process(numSamples, outputL, outputR, [this](const SequencerTrigger& trig) noexcept {
        if (blockTriggers_.size() < blockTriggers_.capacity())
            blockTriggers_.push_back(trig);
    });

    if (blockTriggers_.empty())
    {
        sampler_.renderBlock(outputL, outputR, numSamples);
    }
    else
    {
        std::sort(blockTriggers_.begin(), blockTriggers_.end(), [](const SequencerTrigger& a, const SequencerTrigger& b) {
            return a.sampleOffset < b.sampleOffset;
        });

        std::size_t cursor = 0;
        for (const auto& trig : blockTriggers_)
        {
            const std::size_t offset = std::min(trig.sampleOffset, numSamples);
            if (offset > cursor)
            {
                sampler_.renderBlock(outputL + cursor, outputR + cursor, offset - cursor);
                cursor = offset;
            }
            sampler_.triggerPad(trig.padIndex, trig.velocity, trig.semitoneOffset, false);
        }

        if (cursor < numSamples)
            sampler_.renderBlock(outputL + cursor, outputR + cursor, numSamples - cursor);
    }

    // Apply live Perform FX chain
    performFx_.process(outputL, outputR, numSamples);

    // Master gain, soft safety limiter, output telemetry, and Resample capture
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    for (std::size_t i = 0; i < numSamples; ++i)
    {
        const float gain = masterGainSmooth_.getNextValue();
        float l = outputL[i] * gain;
        float r = outputR[i] * gain;

        // Soft ceiling limiter above +/-0.95 to keep output clean
        if (std::abs(l) > 0.95f)
            l = std::tanh(l);
        if (std::abs(r) > 0.95f)
            r = std::tanh(r);

        outputL[i] = l;
        outputR[i] = r;

        outPeakL = std::max(outPeakL, std::abs(l));
        outPeakR = std::max(outPeakR, std::abs(r));

        if (isRec && recSrc == RecordSource::ResampleMaster)
            (void) recordFifo_.push(StereoFrame { .left = l, .right = r });
    }

    peakOutL_.store(outPeakL, std::memory_order_relaxed);
    peakOutR_.store(outPeakR, std::memory_order_relaxed);
    currentBeatTelemetry_.store(sequencer_.getCurrentBeat(), std::memory_order_relaxed);
    seqPlayingTelemetry_.store(sequencer_.isPlaying(), std::memory_order_relaxed);
}

SampleBuffer RokajEngine::renderPatternOffline(std::size_t patternIndex, double sampleRate) const
{
    SampleBuffer result {};
    result.sampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    result.name = "Pattern " + std::to_string(patternIndex + 1);

    if (patternIndex >= kNumPatterns)
        return result;

    const auto& pat = sequencer_.getPattern(patternIndex);
    const double loopBeats = pat.lengthBeats();
    const double seconds = (loopBeats / sequencer_.getBpm()) * 60.0;
    const auto totalSamples = static_cast<std::size_t>(std::max(1.0, std::round(seconds * result.sampleRate)));

    result.left.assign(totalSamples, 0.0f);
    result.right.assign(totalSamples, 0.0f);

    SamplerEngine offlineSampler;
    offlineSampler.prepare(ProcessSpec { .sampleRate = result.sampleRate, .maxBlockSize = 512, .numChannels = 2 });
    for (std::size_t i = 0; i < kTotalPads; ++i)
    {
        offlineSampler.setPadSample(i, sampler_.getPadSample(i));
        offlineSampler.setPadSettings(i, sampler_.getPadSettings(i));
    }

    PatternSequencer offlineSeq;
    offlineSeq.prepare(result.sampleRate);
    offlineSeq.setBpm(sequencer_.getBpm());
    offlineSeq.setSwing(sequencer_.getSwing());
    offlineSeq.setMetronomeEnabled(false);
    offlineSeq.setPattern(0, pat);
    offlineSeq.setActivePatternIndex(0);
    offlineSeq.setPlaying(true);

    PerformFx offlineFx;
    offlineFx.prepare(ProcessSpec { .sampleRate = result.sampleRate, .maxBlockSize = 512, .numChannels = 2 });
    offlineFx.setParameters(performFx_.getParameters());

    constexpr std::size_t kBlock = 256;
    std::vector<SequencerTrigger> triggers;
    triggers.reserve(64);

    for (std::size_t pos = 0; pos < totalSamples; pos += kBlock)
    {
        const std::size_t count = std::min(kBlock, totalSamples - pos);
        float* outL = result.left.data() + pos;
        float* outR = result.right.data() + pos;

        triggers.clear();
        offlineSeq.process(count, outL, outR, [&](const SequencerTrigger& trig) {
            triggers.push_back(trig);
        });

        if (triggers.empty())
        {
            offlineSampler.renderBlock(outL, outR, count);
        }
        else
        {
            std::sort(triggers.begin(), triggers.end(), [](const SequencerTrigger& a, const SequencerTrigger& b) {
                return a.sampleOffset < b.sampleOffset;
            });

            std::size_t cursor = 0;
            for (const auto& trig : triggers)
            {
                const std::size_t off = std::min(trig.sampleOffset, count);
                if (off > cursor)
                {
                    offlineSampler.renderBlock(outL + cursor, outR + cursor, off - cursor);
                    cursor = off;
                }
                offlineSampler.triggerPad(trig.padIndex, trig.velocity, trig.semitoneOffset, false);
            }
            if (cursor < count)
                offlineSampler.renderBlock(outL + cursor, outR + cursor, count - cursor);
        }

        offlineFx.process(outL, outR, count);
    }

    return result;
}

} // namespace rokaj::dsp
