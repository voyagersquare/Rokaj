#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

RokajAudioProcessor::RokajAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
        uiPadSettings_[i].colourArgb = rokaj::dsp::kDefaultPadPalette[i % rokaj::dsp::kDefaultPadPalette.size()];

    retiredSamples_.reserve(32);
    loadDemoKit();
}

const juce::String RokajAudioProcessor::getName() const { return JucePlugin_Name; }
bool RokajAudioProcessor::acceptsMidi() const { return true; }
bool RokajAudioProcessor::producesMidi() const { return false; }
bool RokajAudioProcessor::isMidiEffect() const { return false; }
double RokajAudioProcessor::getTailLengthSeconds() const { return 1.5; }

int RokajAudioProcessor::getNumPrograms() { return 1; }
int RokajAudioProcessor::getCurrentProgram() { return 0; }
void RokajAudioProcessor::setCurrentProgram(int) {}
const juce::String RokajAudioProcessor::getProgramName(int) { return {}; }
void RokajAudioProcessor::changeProgramName(int, const juce::String&) {}

void RokajAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    engine_.prepare(rokaj::dsp::ProcessSpec {
        .sampleRate = currentSampleRate_,
        .maxBlockSize = samplesPerBlock > 0 ? static_cast<std::size_t>(samplesPerBlock) : 512U,
        .numChannels = 2
    });

    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        engine_.setPadSettingsImmediate(i, uiPadSettings_[i]);
        engine_.setPadSample(i, uiPadSamples_[i]);
    }
    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
        engine_.setPatternImmediate(p, uiPatterns_[p]);

    engine_.sequencer().setBpm(uiBpm_);
    engine_.sequencer().setSwing(uiSwing_);
    engine_.sequencer().setQuantizeDivision(uiQuantize_);
    engine_.sequencer().setMetronomeEnabled(uiMetronome_);
    engine_.sequencer().setActivePatternIndex(uiActivePattern_);
    uiFxParams_.bpm = uiBpm_;
    engine_.performFx().setParameters(uiFxParams_);
}

void RokajAudioProcessor::releaseResources()
{
    engine_.reset();
}

bool RokajAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    const auto& in = layouts.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void RokajAudioProcessor::flushPendingSwapsOnAudioThread() noexcept
{
    if (!stagingLock_.tryEnter())
        return;

    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        if (pendingSamples_[i].pending)
        {
            auto oldSample = engine_.getPadSample(i);
            if (oldSample && retiredSamples_.size() < retiredSamples_.capacity())
                retiredSamples_.push_back(std::move(oldSample));
            engine_.setPadSample(i, std::move(pendingSamples_[i].sample));
            pendingSamples_[i].pending = false;
        }
    }

    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
    {
        if (pendingPatterns_[p].pending)
        {
            engine_.setPatternImmediate(p, pendingPatterns_[p].pattern);
            pendingPatterns_[p].pending = false;
        }
    }

    stagingLock_.exit();
}

void RokajAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    flushPendingSwapsOnAudioThread();

    const std::size_t bank = activeBank_.load(std::memory_order_relaxed);
    const std::size_t selPad = selectedPad_.load(std::memory_order_relaxed);
    const bool chromatic = chromaticMode_.load(std::memory_order_relaxed);

    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            const int note = msg.getNoteNumber();
            const float vel = std::clamp(msg.getFloatVelocity(), 0.05f, 1.0f);
            if (chromatic)
            {
                const int semi = std::clamp(note - 60, -24, 24);
                engine_.sampler().triggerPad(selPad, vel, semi, true);
                if (engine_.sequencer().isPlaying() && engine_.sequencer().isRecording())
                {
                    (void) midiRecordQueue_.push(RecordedMidiHit {
                        .padIndex = selPad,
                        .velocity = vel,
                        .semitoneOffset = semi,
                        .beatPosition = engine_.sequencer().getCurrentBeat()
                    });
                }
            }
            else if (note >= 36 && note < 36 + static_cast<int>(rokaj::dsp::kTotalPads))
            {
                const std::size_t padIndex = (note < 52)
                    ? (bank * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(note - 36))
                    : static_cast<std::size_t>(note - 36);
                if (padIndex < rokaj::dsp::kTotalPads)
                {
                    engine_.sampler().triggerPad(padIndex, vel, 0, false);
                    if (engine_.sequencer().isPlaying() && engine_.sequencer().isRecording())
                    {
                        (void) midiRecordQueue_.push(RecordedMidiHit {
                            .padIndex = padIndex,
                            .velocity = vel,
                            .semitoneOffset = 0,
                            .beatPosition = engine_.sequencer().getCurrentBeat()
                        });
                    }
                }
            }
        }
        else if (msg.isNoteOff())
        {
            const int note = msg.getNoteNumber();
            if (chromatic)
            {
                const int semi = std::clamp(note - 60, -24, 24);
                engine_.sampler().releasePad(selPad, semi);
            }
            else if (note >= 36 && note < 36 + static_cast<int>(rokaj::dsp::kTotalPads))
            {
                const std::size_t padIndex = (note < 52)
                    ? (bank * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(note - 36))
                    : static_cast<std::size_t>(note - 36);
                if (padIndex < rokaj::dsp::kTotalPads)
                    engine_.sampler().releasePad(padIndex, 0);
            }
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            engine_.sampler().stopAllVoices();
        }
    }

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() == 0)
        return;

    // Copy input before overwriting buffer with sampler output
    const int numIn = getTotalNumInputChannels();
    std::array<float, 2048> stackInL {};
    std::array<float, 2048> stackInR {};
    const float* inL = nullptr;
    const float* inR = nullptr;

    if (numIn > 0 && numSamples <= static_cast<int>(stackInL.size()))
    {
        std::copy_n(buffer.getReadPointer(0), static_cast<std::size_t>(numSamples), stackInL.data());
        inL = stackInL.data();
        if (numIn > 1 && buffer.getNumChannels() > 1)
        {
            std::copy_n(buffer.getReadPointer(1), static_cast<std::size_t>(numSamples), stackInR.data());
            inR = stackInR.data();
        }
        else
        {
            inR = inL;
        }
    }

    float* outL = buffer.getWritePointer(0);
    std::array<float, 2048> monoScratchR {};
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : monoScratchR.data();

    if (buffer.getNumChannels() == 1 && numSamples > static_cast<int>(monoScratchR.size()))
    {
        // Safety fallback for unusually large mono buffers
        buffer.clear();
        return;
    }

    engine_.process(inL, inR, outL, outR, static_cast<std::size_t>(numSamples));

    if (buffer.getNumChannels() == 1)
    {
        for (int i = 0; i < numSamples; ++i)
            outL[i] = 0.5f * (outL[i] + outR[i]);
    }
    else
    {
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
            buffer.clear(ch, 0, numSamples);
    }
}

bool RokajAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* RokajAudioProcessor::createEditor()
{
    return new RokajAudioProcessorEditor(*this);
}

void RokajAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty("bpm", uiBpm_);
    obj->setProperty("swing", static_cast<double>(uiSwing_));
    obj->setProperty("quantize", uiQuantize_);
    obj->setProperty("masterGainDb", static_cast<double>(uiMasterGainDb_));
    obj->setProperty("activeBank", static_cast<int>(getActiveBank()));
    obj->setProperty("activePattern", static_cast<int>(uiActivePattern_));
    const juce::String json = juce::JSON::toString(juce::var(obj.release()));
    destData.replaceAll(json.toRawUTF8(), json.getNumBytesAsUTF8());
}

void RokajAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    const juce::String text = juce::String::fromUTF8(static_cast<const char*>(data), sizeInBytes);
    const juce::var parsed = juce::JSON::parse(text);
    if (auto* obj = parsed.getDynamicObject())
    {
        if (obj->hasProperty("bpm"))
            setBpm(static_cast<double>(obj->getProperty("bpm")));
        if (obj->hasProperty("swing"))
            setSwing(static_cast<float>(static_cast<double>(obj->getProperty("swing"))));
        if (obj->hasProperty("quantize"))
            setQuantizeDivision(static_cast<int>(obj->getProperty("quantize")));
        if (obj->hasProperty("masterGainDb"))
            setMasterGainDb(static_cast<float>(static_cast<double>(obj->getProperty("masterGainDb"))));
        if (obj->hasProperty("activeBank"))
            setActiveBank(static_cast<std::size_t>(std::max(0, static_cast<int>(obj->getProperty("activeBank")))));
        if (obj->hasProperty("activePattern"))
            setActivePattern(static_cast<std::size_t>(std::max(0, static_cast<int>(obj->getProperty("activePattern")))));
    }
}

void RokajAudioProcessor::syncSampleToEngine(std::size_t padIndex)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    const juce::SpinLock::ScopedLockType lock(stagingLock_);
    pendingSamples_[padIndex].sample = uiPadSamples_[padIndex];
    pendingSamples_[padIndex].pending = true;
}

void RokajAudioProcessor::syncPatternToEngine(std::size_t patternIndex)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns)
        return;

    const juce::SpinLock::ScopedLockType lock(stagingLock_);
    pendingPatterns_[patternIndex].pattern = uiPatterns_[patternIndex];
    pendingPatterns_[patternIndex].pending = true;
}

void RokajAudioProcessor::collectRetiredSamples()
{
    std::vector<rokaj::dsp::SampleBufferPtr> toDestroy;
    {
        const juce::SpinLock::ScopedLockType lock(stagingLock_);
        if (!retiredSamples_.empty())
            toDestroy.swap(retiredSamples_);
    }

    // Drain any MIDI hits recorded during sequencer overdub
    RecordedMidiHit hit {};
    bool patternDirty = false;
    while (midiRecordQueue_.pop(hit))
    {
        auto& pat = uiPatterns_[uiActivePattern_];
        const double beat = rokaj::dsp::PatternSequencer::quantizeBeat(hit.beatPosition, uiQuantize_, pat.lengthBeats());
        pat.events.push_back(rokaj::dsp::SeqEvent {
            .beatPosition = beat,
            .padIndex = hit.padIndex,
            .velocity = hit.velocity,
            .semitoneOffset = hit.semitoneOffset
        });
        patternDirty = true;
    }
    if (patternDirty)
        syncPatternToEngine(uiActivePattern_);
}

void RokajAudioProcessor::triggerPadFromUi(std::size_t padIndex, float velocity, int semitoneOffset, bool forceGate)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::TriggerPad,
        .padIndex = padIndex,
        .velocity = velocity,
        .intValue = semitoneOffset,
        .boolValue = forceGate
    });

    if (engine_.isSequencerPlaying() && uiSeqRecording_)
    {
        auto& pat = uiPatterns_[uiActivePattern_];
        const double beat = rokaj::dsp::PatternSequencer::quantizeBeat(
            engine_.getCurrentBeat(),
            uiQuantize_,
            pat.lengthBeats());

        constexpr double kEps = 1e-4;
        bool updated = false;
        for (auto& existing : pat.events)
        {
            if (existing.padIndex == padIndex
                && existing.semitoneOffset == semitoneOffset
                && std::abs(existing.beatPosition - beat) < kEps)
            {
                existing.velocity = std::clamp(velocity, 0.05f, 1.0f);
                updated = true;
                break;
            }
        }
        if (!updated)
        {
            pat.events.push_back(rokaj::dsp::SeqEvent {
                .beatPosition = beat,
                .padIndex = padIndex,
                .velocity = std::clamp(velocity, 0.05f, 1.0f),
                .semitoneOffset = semitoneOffset
            });
        }
        syncPatternToEngine(uiActivePattern_);
    }
}

void RokajAudioProcessor::releasePadFromUi(std::size_t padIndex, int semitoneOffset)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::ReleasePad,
        .padIndex = padIndex,
        .intValue = semitoneOffset
    });
}

void RokajAudioProcessor::stopAllVoices()
{
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::StopAll
    });
}

bool RokajAudioProcessor::loadAudioFileToPad(std::size_t padIndex, const juce::File& file)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return false;

    auto sample = fileIO_.loadAudioFile(file);
    if (!sample)
        return false;

    setPadSampleBuffer(padIndex, std::move(sample));
    return true;
}

void RokajAudioProcessor::setPadSampleBuffer(std::size_t padIndex, rokaj::dsp::SampleBufferPtr sample)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    uiPadSamples_[padIndex] = std::move(sample);
    uiPadSettings_[padIndex].startNormalized = 0.0f;
    uiPadSettings_[padIndex].endNormalized = 1.0f;
    updatePadSettings(padIndex, uiPadSettings_[padIndex]);
    syncSampleToEngine(padIndex);
}

void RokajAudioProcessor::clearPad(std::size_t padIndex)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    uiPadSamples_[padIndex].reset();
    syncSampleToEngine(padIndex);
}

void RokajAudioProcessor::normalizePad(std::size_t padIndex)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    const auto& src = uiPadSamples_[padIndex];
    if (!src || src->empty())
        return;

    float peak = 0.0f;
    for (std::size_t i = 0; i < src->numSamples(); ++i)
        peak = std::max(peak, std::max(std::abs(src->left[i]), std::abs(src->right[i])));

    if (peak < 1e-6f)
        return;

    const float scale = 0.96f / peak;
    auto normalized = std::make_shared<rokaj::dsp::SampleBuffer>(*src);
    for (std::size_t i = 0; i < normalized->numSamples(); ++i)
    {
        normalized->left[i] *= scale;
        normalized->right[i] *= scale;
    }

    uiPadSamples_[padIndex] = std::move(normalized);
    syncSampleToEngine(padIndex);
}

void RokajAudioProcessor::cropPadToTrim(std::size_t padIndex)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    const auto& src = uiPadSamples_[padIndex];
    if (!src || src->empty())
        return;

    const auto& s = uiPadSettings_[padIndex];
    const std::size_t total = src->numSamples();
    const auto startIdx = static_cast<std::size_t>(std::clamp(static_cast<double>(s.startNormalized) * static_cast<double>(total), 0.0, static_cast<double>(total - 1)));
    const auto endIdx = static_cast<std::size_t>(std::clamp(static_cast<double>(s.endNormalized) * static_cast<double>(total), static_cast<double>(startIdx + 1), static_cast<double>(total)));

    auto cropped = std::make_shared<rokaj::dsp::SampleBuffer>();
    cropped->sampleRate = src->sampleRate;
    cropped->name = src->name;
    cropped->left.assign(src->left.begin() + static_cast<std::ptrdiff_t>(startIdx), src->left.begin() + static_cast<std::ptrdiff_t>(endIdx));
    cropped->right.assign(src->right.begin() + static_cast<std::ptrdiff_t>(startIdx), src->right.begin() + static_cast<std::ptrdiff_t>(endIdx));

    setPadSampleBuffer(padIndex, std::move(cropped));
}

void RokajAudioProcessor::duplicatePad(std::size_t srcPad, std::size_t dstPad)
{
    if (srcPad >= rokaj::dsp::kTotalPads || dstPad >= rokaj::dsp::kTotalPads || srcPad == dstPad)
        return;

    uiPadSamples_[dstPad] = uiPadSamples_[srcPad];
    uiPadSettings_[dstPad] = uiPadSettings_[srcPad];
    updatePadSettings(dstPad, uiPadSettings_[dstPad]);
    syncSampleToEngine(dstPad);
}

void RokajAudioProcessor::updatePadSettings(std::size_t padIndex, const rokaj::dsp::PadSettings& settings)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    rokaj::dsp::PadSettings clean = settings;
    clean.sanitize();
    uiPadSettings_[padIndex] = clean;

    rokaj::dsp::EngineCommand cmd {};
    cmd.type = rokaj::dsp::EngineCommand::Type::SetPadSettings;
    cmd.padIndex = padIndex;
    cmd.padSettings = clean;
    (void) engine_.enqueueCommand(cmd);
}

rokaj::dsp::PadSettings RokajAudioProcessor::getPadSettingsCopy(std::size_t padIndex) const
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return {};
    return uiPadSettings_[padIndex];
}

rokaj::dsp::SampleBufferPtr RokajAudioProcessor::getPadSampleCopy(std::size_t padIndex) const
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return nullptr;
    return uiPadSamples_[padIndex];
}

void RokajAudioProcessor::setActiveBank(std::size_t bank)
{
    const std::size_t clamped = std::min(bank, rokaj::dsp::kNumBanks - 1);
    activeBank_.store(clamped, std::memory_order_relaxed);
    const std::size_t localPad = selectedPad_.load(std::memory_order_relaxed) % rokaj::dsp::kPadsPerBank;
    selectedPad_.store(clamped * rokaj::dsp::kPadsPerBank + localPad, std::memory_order_relaxed);
}

void RokajAudioProcessor::setSelectedPad(std::size_t padIndex)
{
    if (padIndex < rokaj::dsp::kTotalPads)
        selectedPad_.store(padIndex, std::memory_order_relaxed);
}

void RokajAudioProcessor::startRecordingToPad(std::size_t padIndex, rokaj::dsp::RecordSource source)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    recordAccumL_.clear();
    recordAccumR_.clear();
    recordAccumL_.reserve(static_cast<std::size_t>(currentSampleRate_ * 10.0));
    recordAccumR_.reserve(static_cast<std::size_t>(currentSampleRate_ * 10.0));
    recordingTargetPad_.store(static_cast<int>(padIndex), std::memory_order_relaxed);
    engine_.startRecording(source);
}

void RokajAudioProcessor::pollRecordingBuffer()
{
    if (recordingTargetPad_.load(std::memory_order_relaxed) < 0)
        return;

    // Limit max recording length to 120 seconds
    const auto maxFrames = static_cast<std::size_t>(currentSampleRate_ * 120.0);
    if (recordAccumL_.size() < maxFrames)
        (void) engine_.drainRecordedFrames(recordAccumL_, recordAccumR_);
    else
        stopRecordingAndCommit();
}

void RokajAudioProcessor::stopRecordingAndCommit()
{
    const int target = recordingTargetPad_.exchange(-1, std::memory_order_relaxed);
    if (target < 0)
        return;

    const auto src = engine_.getRecordSource();
    engine_.stopRecording();
    (void) engine_.drainRecordedFrames(recordAccumL_, recordAccumR_);

    if (recordAccumL_.size() > 64)
    {
        auto recorded = std::make_shared<rokaj::dsp::SampleBuffer>();
        recorded->sampleRate = currentSampleRate_;
        recorded->name = (src == rokaj::dsp::RecordSource::ResampleMaster ? "Resample " : "Rec ")
            + std::to_string(target + 1);
        recorded->left = std::move(recordAccumL_);
        recorded->right = std::move(recordAccumR_);
        setPadSampleBuffer(static_cast<std::size_t>(target), std::move(recorded));
    }

    recordAccumL_.clear();
    recordAccumR_.clear();
}

double RokajAudioProcessor::getRecordedSeconds() const noexcept
{
    if (currentSampleRate_ <= 0.0)
        return 0.0;
    return static_cast<double>(recordAccumL_.size()) / currentSampleRate_;
}

void RokajAudioProcessor::setSequencerPlaying(bool playing)
{
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetSequencerPlaying,
        .boolValue = playing
    });
}

void RokajAudioProcessor::setSequencerRecording(bool recording)
{
    uiSeqRecording_ = recording;
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetSequencerRecording,
        .boolValue = recording
    });
}

void RokajAudioProcessor::setBpm(double bpm)
{
    uiBpm_ = std::clamp(bpm, 40.0, 240.0);
    uiFxParams_.bpm = uiBpm_;
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetBpm,
        .doubleValue = uiBpm_
    });
}

void RokajAudioProcessor::setSwing(float swing)
{
    uiSwing_ = std::clamp(swing, 0.0f, 0.5f);
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetSwing,
        .doubleValue = static_cast<double>(uiSwing_)
    });
}

void RokajAudioProcessor::setQuantizeDivision(int division)
{
    uiQuantize_ = division;
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetQuantize,
        .intValue = division
    });
}

void RokajAudioProcessor::setMetronomeEnabled(bool enabled)
{
    uiMetronome_ = enabled;
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetMetronome,
        .boolValue = enabled
    });
}

void RokajAudioProcessor::setActivePattern(std::size_t patternIndex)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns)
        return;
    uiActivePattern_ = patternIndex;
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetActivePattern,
        .padIndex = patternIndex
    });
}

void RokajAudioProcessor::setPatternLengthBars(std::size_t patternIndex, int bars)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns)
        return;
    uiPatterns_[patternIndex].lengthBars = std::clamp(bars, 1, 8);
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetPatternLength,
        .padIndex = patternIndex,
        .intValue = uiPatterns_[patternIndex].lengthBars
    });
}

void RokajAudioProcessor::togglePatternStep(std::size_t patternIndex, double beatPos, std::size_t padIndex)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns || padIndex >= rokaj::dsp::kTotalPads)
        return;

    auto& pat = uiPatterns_[patternIndex];
    const double loopLen = pat.lengthBeats();
    double pos = std::fmod(beatPos, loopLen);
    if (pos < 0.0)
        pos += loopLen;

    constexpr double kEps = 1e-3;
    const auto it = std::find_if(pat.events.begin(), pat.events.end(), [&](const rokaj::dsp::SeqEvent& ev) {
        return ev.padIndex == padIndex && std::abs(ev.beatPosition - pos) < kEps;
    });

    if (it != pat.events.end())
        pat.events.erase(it);
    else
        pat.events.push_back(rokaj::dsp::SeqEvent { .beatPosition = pos, .padIndex = padIndex, .velocity = 0.9f, .semitoneOffset = 0 });

    syncPatternToEngine(patternIndex);
}

void RokajAudioProcessor::clearPattern(std::size_t patternIndex)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns)
        return;
    uiPatterns_[patternIndex].events.clear();
    syncPatternToEngine(patternIndex);
}

void RokajAudioProcessor::copyPattern(std::size_t srcIndex, std::size_t dstIndex)
{
    if (srcIndex >= rokaj::dsp::kNumPatterns || dstIndex >= rokaj::dsp::kNumPatterns || srcIndex == dstIndex)
        return;
    uiPatterns_[dstIndex] = uiPatterns_[srcIndex];
    syncPatternToEngine(dstIndex);
}

void RokajAudioProcessor::bounceActivePatternToPad(std::size_t targetPad)
{
    if (targetPad >= rokaj::dsp::kTotalPads)
        return;

    // Render offline using UI-side snapshot so it's 100% thread-safe
    rokaj::dsp::RokajEngine offline;
    offline.prepare(rokaj::dsp::ProcessSpec { .sampleRate = currentSampleRate_, .maxBlockSize = 512, .numChannels = 2 });
    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        offline.setPadSample(i, uiPadSamples_[i]);
        offline.setPadSettingsImmediate(i, uiPadSettings_[i]);
    }
    offline.setPatternImmediate(uiActivePattern_, uiPatterns_[uiActivePattern_]);
    offline.sequencer().setBpm(uiBpm_);
    offline.sequencer().setSwing(uiSwing_);
    offline.performFx().setParameters(uiFxParams_);

    auto rendered = std::make_shared<rokaj::dsp::SampleBuffer>(offline.renderPatternOffline(uiActivePattern_, currentSampleRate_));
    rendered->name = "Bounce P" + std::to_string(uiActivePattern_ + 1);
    setPadSampleBuffer(targetPad, std::move(rendered));
}

rokaj::dsp::Pattern RokajAudioProcessor::getPatternCopy(std::size_t patternIndex) const
{
    if (patternIndex >= rokaj::dsp::kNumPatterns)
        return {};
    return uiPatterns_[patternIndex];
}

void RokajAudioProcessor::setPerformFx(const rokaj::dsp::PerformFxParams& params)
{
    uiFxParams_ = params;
    uiFxParams_.bpm = uiBpm_;
    rokaj::dsp::EngineCommand cmd {};
    cmd.type = rokaj::dsp::EngineCommand::Type::SetPerformFx;
    cmd.fxParams = uiFxParams_;
    (void) engine_.enqueueCommand(cmd);
}

void RokajAudioProcessor::setMasterGainDb(float gainDb)
{
    uiMasterGainDb_ = std::clamp(gainDb, -36.0f, 6.0f);
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetMasterGainDb,
        .doubleValue = static_cast<double>(uiMasterGainDb_)
    });
}

bool RokajAudioProcessor::saveProject(const juce::File& file) const
{
    rokaj::io::ProjectSnapshot snap {};
    snap.bpm = uiBpm_;
    snap.swing = uiSwing_;
    snap.quantizeDivision = uiQuantize_;
    snap.masterGainDb = uiMasterGainDb_;
    snap.activeBank = getActiveBank();
    snap.activePattern = uiActivePattern_;
    snap.padSamples = uiPadSamples_;
    snap.padSettings = uiPadSettings_;
    snap.patterns = uiPatterns_;
    snap.fxParams = uiFxParams_;
    return rokaj::io::AudioFileIO::saveProjectFile(file, snap);
}

bool RokajAudioProcessor::loadProject(const juce::File& file)
{
    rokaj::io::ProjectSnapshot snap {};
    if (!rokaj::io::AudioFileIO::loadProjectFile(file, snap))
        return false;

    stopAllVoices();
    setSequencerPlaying(false);

    uiPadSamples_ = std::move(snap.padSamples);
    uiPadSettings_ = snap.padSettings;
    uiPatterns_ = std::move(snap.patterns);

    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        updatePadSettings(i, uiPadSettings_[i]);
        syncSampleToEngine(i);
    }
    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
        syncPatternToEngine(p);

    setBpm(snap.bpm);
    setSwing(snap.swing);
    setQuantizeDivision(snap.quantizeDivision);
    setMasterGainDb(snap.masterGainDb);
    setActiveBank(snap.activeBank);
    setActivePattern(snap.activePattern);
    return true;
}

bool RokajAudioProcessor::exportActivePatternWav(const juce::File& file) const
{
    rokaj::dsp::RokajEngine offline;
    offline.prepare(rokaj::dsp::ProcessSpec { .sampleRate = currentSampleRate_, .maxBlockSize = 512, .numChannels = 2 });
    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        offline.setPadSample(i, uiPadSamples_[i]);
        offline.setPadSettingsImmediate(i, uiPadSettings_[i]);
    }
    offline.setPatternImmediate(uiActivePattern_, uiPatterns_[uiActivePattern_]);
    offline.sequencer().setBpm(uiBpm_);
    offline.sequencer().setSwing(uiSwing_);
    offline.performFx().setParameters(uiFxParams_);

    const auto rendered = offline.renderPatternOffline(uiActivePattern_, currentSampleRate_);
    return rokaj::io::AudioFileIO::exportWavFile(file, rendered);
}

bool RokajAudioProcessor::exportSelectedPadWav(const juce::File& file) const
{
    const std::size_t pad = getSelectedPad();
    const auto& src = uiPadSamples_[pad];
    if (!src || src->empty())
        return false;

    const auto& s = uiPadSettings_[pad];
    const std::size_t total = src->numSamples();
    const auto startIdx = static_cast<std::size_t>(std::clamp(static_cast<double>(s.startNormalized) * static_cast<double>(total), 0.0, static_cast<double>(total - 1)));
    const auto endIdx = static_cast<std::size_t>(std::clamp(static_cast<double>(s.endNormalized) * static_cast<double>(total), static_cast<double>(startIdx + 1), static_cast<double>(total)));

    rokaj::dsp::SampleBuffer trimmed {};
    trimmed.sampleRate = src->sampleRate;
    trimmed.name = src->name;
    trimmed.left.assign(src->left.begin() + static_cast<std::ptrdiff_t>(startIdx), src->left.begin() + static_cast<std::ptrdiff_t>(endIdx));
    trimmed.right.assign(src->right.begin() + static_cast<std::ptrdiff_t>(startIdx), src->right.begin() + static_cast<std::ptrdiff_t>(endIdx));

    if (s.reverse)
    {
        std::reverse(trimmed.left.begin(), trimmed.left.end());
        std::reverse(trimmed.right.begin(), trimmed.right.end());
    }

    const float gain = rokaj::dsp::dbToGain(s.gainDb);
    for (std::size_t i = 0; i < trimmed.numSamples(); ++i)
    {
        trimmed.left[i] *= gain;
        trimmed.right[i] *= gain;
    }

    return rokaj::io::AudioFileIO::exportWavFile(file, trimmed);
}

void RokajAudioProcessor::loadDemoKit()
{
    auto kit = rokaj::io::AudioFileIO::createDemoKit(currentSampleRate_);
    for (std::size_t i = 0; i < kit.size(); ++i)
    {
        uiPadSamples_[i] = kit[i];
        uiPadSettings_[i].startNormalized = 0.0f;
        uiPadSettings_[i].endNormalized = 1.0f;
        uiPadSettings_[i].oneShot = true;
        uiPadSettings_[i].chokeGroup = (i == 2 || i == 3) ? 1 : 0; // Closed/Open hat share choke group 1!
        updatePadSettings(i, uiPadSettings_[i]);
        syncSampleToEngine(i);
    }

    // Seed Pattern 1 with a catchy 1-bar boom-bap groove so Play works right away
    rokaj::dsp::Pattern demoPat {};
    demoPat.lengthBars = 1;
    // Kick on 0.0, 1.5, 2.5
    demoPat.events.push_back({ 0.0, 0, 1.0f, 0 });
    demoPat.events.push_back({ 1.5, 0, 0.9f, 0 });
    demoPat.events.push_back({ 2.5, 0, 0.95f, 0 });
    // Snare on 1.0, 3.0
    demoPat.events.push_back({ 1.0, 1, 0.95f, 0 });
    demoPat.events.push_back({ 3.0, 1, 0.95f, 0 });
    // Hats on 8th notes, open hat on 3.5
    for (int step = 0; step < 7; ++step)
        demoPat.events.push_back({ static_cast<double>(step) * 0.5, 2, (step % 2 == 0) ? 0.75f : 0.5f, 0 });
    demoPat.events.push_back({ 3.5, 3, 0.7f, 0 });
    // Chord stab on 0.0 and 2.75
    demoPat.events.push_back({ 0.0, 7, 0.65f, 0 });
    demoPat.events.push_back({ 2.75, 7, 0.55f, 0 });

    uiPatterns_[0] = std::move(demoPat);
    syncPatternToEngine(0);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RokajAudioProcessor();
}
