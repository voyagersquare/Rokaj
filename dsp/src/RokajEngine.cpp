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
    mixerBus_.prepare(spec_);
    sequencer_.prepare(spec_.sampleRate);
    performFx_.prepare(spec_);
    masterGainSmooth_.reset(spec_.sampleRate, 0.015);
    masterGainSmooth_.setCurrentAndTargetValue(1.0f);

    blockTriggers_.reserve(64);
}

void RokajEngine::reset() noexcept
{
    sampler_.reset();
    mixerBus_.reset();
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

void RokajEngine::setSongChainImmediate(const std::vector<std::size_t>& chain)
{
    sequencer_.setSongChain(chain);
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
            case EngineCommand::Type::SetSendBusParams:
                mixerBus_.setSendBusParams(cmd.sendBusParams);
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
                const double syncedBpm = sequencer_.getBpm();
                sampler_.setBpm(syncedBpm);
                auto fx = performFx_.getParameters();
                fx.bpm = syncedBpm;
                performFx_.setParameters(fx);
                auto sends = mixerBus_.getSendBusParams();
                sends.bpm = syncedBpm;
                mixerBus_.setSendBusParams(sends);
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
            case EngineCommand::Type::SetCountIn:
                sequencer_.setCountInEnabled(cmd.boolValue);
                break;
            case EngineCommand::Type::SetSongMode:
                sequencer_.setSongModeEnabled(cmd.boolValue);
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
    std::size_t numSamples,
    SamplerEngine::PadInsertCallback insertCallback,
    void* insertUserData,
    const std::array<bool, kTotalPads>* forceActivePads,
    PadTriggerCallback seqTriggerCallback) noexcept
{
    if (numSamples == 0 || outputL == nullptr || outputR == nullptr)
        return;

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

    std::fill_n(outputL, numSamples, 0.0f);
    std::fill_n(outputR, numSamples, 0.0f);

    drainCommands();

    blockTriggers_.clear();
    sequencer_.process(numSamples, outputL, outputR, [this](const SequencerTrigger& trig) noexcept {
        if (blockTriggers_.size() < blockTriggers_.capacity())
            blockTriggers_.push_back(trig);
    });

    mixerBus_.clearSendAccumulators(numSamples);

    if (blockTriggers_.empty())
    {
        sampler_.renderBlockWithMixer(mixerBus_, outputL, outputR, numSamples, insertCallback, insertUserData, forceActivePads);
    }
    else
    {
        std::sort(blockTriggers_.begin(), blockTriggers_.end(), [](const SequencerTrigger& a, const SequencerTrigger& b) {
            if (a.sampleOffset != b.sampleOffset)
                return a.sampleOffset < b.sampleOffset;
            return a.isNoteOff && !b.isNoteOff; // Process Note-Off before Note-On on the same sample!
        });

        std::size_t cursor = 0;
        for (const auto& trig : blockTriggers_)
        {
            const std::size_t offset = std::min(trig.sampleOffset, numSamples);
            if (offset > cursor)
            {
                sampler_.renderBlockWithMixer(mixerBus_, outputL + cursor, outputR + cursor, offset - cursor, insertCallback, insertUserData, forceActivePads);
                cursor = offset;
            }
            if (trig.isNoteOff)
            {
                sampler_.releasePad(trig.padIndex, trig.semitoneOffset);
                if (seqTriggerCallback != nullptr)
                    seqTriggerCallback(insertUserData, trig.padIndex, 0.0f, trig.semitoneOffset, false);
            }
            else
            {
                sampler_.triggerPad(trig.padIndex, trig.velocity, trig.semitoneOffset, trig.useGate);
                if (seqTriggerCallback != nullptr)
                    seqTriggerCallback(insertUserData, trig.padIndex, trig.velocity, trig.semitoneOffset, true);
            }
        }

        if (cursor < numSamples)
            sampler_.renderBlockWithMixer(mixerBus_, outputL + cursor, outputR + cursor, numSamples - cursor, insertCallback, insertUserData, forceActivePads);
    }

    mixerBus_.processSendReturns(outputL, outputR, numSamples);
    performFx_.process(outputL, outputR, numSamples);

    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    for (std::size_t i = 0; i < numSamples; ++i)
    {
        const float gain = masterGainSmooth_.getNextValue();
        float l = outputL[i] * gain;
        float r = outputR[i] * gain;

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
    countingInTelemetry_.store(sequencer_.isCountingIn(), std::memory_order_relaxed);
    countInBeatTelemetry_.store(sequencer_.getCountInBeat(), std::memory_order_relaxed);
    activePatternTelemetry_.store(sequencer_.getActivePatternIndex(), std::memory_order_relaxed);
    activeSongStepTelemetry_.store(sequencer_.getCurrentSongStep(), std::memory_order_relaxed);
}

SampleBuffer RokajEngine::renderPatternOffline(std::size_t patternIndex, double sampleRate, double tailSeconds) const
{
    if (patternIndex >= kNumPatterns)
        return {};
    return renderSongOffline({ patternIndex }, sampleRate, tailSeconds);
}

SampleBuffer RokajEngine::renderSongOffline(const std::vector<std::size_t>& chain, double sampleRate, double tailSeconds) const
{
    SampleBuffer result {};
    result.sampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    result.name = chain.size() == 1 ? ("Pattern " + std::to_string(chain[0] + 1)) : "Rokaj Song";

    if (chain.empty())
        return result;

    double totalBeats = 0.0;
    for (std::size_t p : chain)
    {
        if (p < kNumPatterns)
            totalBeats += sequencer_.getPattern(p).lengthBeats();
    }

    const double bpm = sequencer_.getBpm();
    const double seconds = (totalBeats / bpm) * 60.0;
    const auto mainSamples = static_cast<std::size_t>(std::max(1.0, std::round(seconds * result.sampleRate)));
    const auto tailSamples = static_cast<std::size_t>(std::max(0.0, std::round(std::clamp(tailSeconds, 0.0, 12.0) * result.sampleRate)));
    const std::size_t totalSamples = mainSamples + tailSamples;

    result.left.assign(totalSamples, 0.0f);
    result.right.assign(totalSamples, 0.0f);

    const ProcessSpec spec { .sampleRate = result.sampleRate, .maxBlockSize = 512, .numChannels = 2 };

    auto offlineSampler = std::make_unique<SamplerEngine>();
    offlineSampler->prepare(spec);
    offlineSampler->setBpm(bpm);
    for (std::size_t i = 0; i < kTotalPads; ++i)
    {
        offlineSampler->setPadSample(i, sampler_.getPadSample(i));
        offlineSampler->setPadSettings(i, sampler_.getPadSettings(i));
    }

    MixerBus offlineMixer;
    offlineMixer.prepare(spec);
    auto sends = mixerBus_.getSendBusParams();
    sends.bpm = bpm;
    offlineMixer.setSendBusParams(sends);

    PatternSequencer offlineSeq;
    offlineSeq.prepare(result.sampleRate);
    offlineSeq.setBpm(bpm);
    offlineSeq.setSwing(sequencer_.getSwing());
    offlineSeq.setMetronomeEnabled(false);
    for (std::size_t p = 0; p < kNumPatterns; ++p)
        offlineSeq.setPattern(p, sequencer_.getPattern(p));

    offlineSeq.setSongChain(chain);
    offlineSeq.setSongModeEnabled(chain.size() > 1);
    offlineSeq.setActivePatternIndex(std::min(chain[0], kNumPatterns - 1));
    offlineSeq.setPlaying(true);

    PerformFx offlineFx;
    offlineFx.prepare(spec);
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
        if (pos < mainSamples)
        {
            const std::size_t seqCount = std::min(count, mainSamples - pos);
            offlineSeq.process(seqCount, outL, outR, [&](const SequencerTrigger& trig) {
                triggers.push_back(trig);
            });
            if (pos + count >= mainSamples)
                offlineSeq.setPlaying(false);
        }

        offlineMixer.clearSendAccumulators(count);
        if (triggers.empty())
        {
            offlineSampler->renderBlockWithMixer(offlineMixer, outL, outR, count);
        }
        else
        {
            std::sort(triggers.begin(), triggers.end(), [](const SequencerTrigger& a, const SequencerTrigger& b) {
                if (a.sampleOffset != b.sampleOffset)
                    return a.sampleOffset < b.sampleOffset;
                return a.isNoteOff && !b.isNoteOff;
            });

            std::size_t cursor = 0;
            for (const auto& trig : triggers)
            {
                const std::size_t off = std::min(trig.sampleOffset, count);
                if (off > cursor)
                {
                    offlineSampler->renderBlockWithMixer(offlineMixer, outL + cursor, outR + cursor, off - cursor);
                    cursor = off;
                }
                if (trig.isNoteOff)
                    offlineSampler->releasePad(trig.padIndex, trig.semitoneOffset);
                else
                    offlineSampler->triggerPad(trig.padIndex, trig.velocity, trig.semitoneOffset, trig.useGate);
            }
            if (cursor < count)
                offlineSampler->renderBlockWithMixer(offlineMixer, outL + cursor, outR + cursor, count - cursor);
        }

        offlineMixer.processSendReturns(outL, outR, count);
        offlineFx.process(outL, outR, count);
    }

    return result;
}

} // namespace rokaj::dsp
