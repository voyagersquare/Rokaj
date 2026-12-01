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

    pluginHost_.onPluginWindowPadKey = [this](std::size_t localPadIndex, bool isKeyDown) {
        const std::size_t padIdx = getActiveBank() * rokaj::dsp::kPadsPerBank + localPadIndex;
        if (isKeyDown)
        {
            setSelectedPad(padIdx);
            triggerPadFromUi(padIdx, 0.95f, 0, false);
        }
        else
        {
            releasePadFromUi(padIdx, 0);
        }
    };

    pluginHost_.onPluginWindowPlayToggle = [this] {
        toggleTransportPlay();
    };
}

const juce::String RokajAudioProcessor::getName() const { return JucePlugin_Name; }
bool RokajAudioProcessor::acceptsMidi() const { return true; }
bool RokajAudioProcessor::producesMidi() const { return false; }
bool RokajAudioProcessor::isMidiEffect() const { return false; }
double RokajAudioProcessor::getTailLengthSeconds() const { return 2.0; }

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

    engine_.sampler().setBpm(uiBpm_);
    engine_.sequencer().setBpm(uiBpm_);
    engine_.sequencer().setSwing(uiSwing_);
    engine_.sequencer().setQuantizeDivision(uiQuantize_);
    engine_.sequencer().setMetronomeEnabled(uiMetronome_);
    engine_.sequencer().setCountInEnabled(uiCountIn_);
    engine_.sequencer().setSongChain(uiSongChain_);
    engine_.sequencer().setSongModeEnabled(uiSongMode_);
    engine_.sequencer().setActivePatternIndex(uiActivePattern_);

    uiFxParams_.bpm = uiBpm_;
    engine_.performFx().setParameters(uiFxParams_);
    uiSendBusParams_.bpm = uiBpm_;
    engine_.mixerBus().setSendBusParams(uiSendBusParams_);

    pluginHost_.prepare(currentSampleRate_, samplesPerBlock > 0 ? samplesPerBlock : 512);
    pluginHost_.setBpm(uiBpm_);
}

void RokajAudioProcessor::padInsertTrampoline(
    void* userData,
    std::size_t padIndex,
    float* left,
    float* right,
    std::size_t numSamples) noexcept
{
    if (auto* self = static_cast<RokajAudioProcessor*>(userData))
        self->pluginHost_.processPadInsertsAndInstrument(padIndex, left, right, numSamples);
}

void RokajAudioProcessor::seqTriggerTrampoline(
    void* userData,
    std::size_t padIndex,
    float velocity,
    int semitoneOffset,
    bool isNoteOn) noexcept
{
    if (auto* self = static_cast<RokajAudioProcessor*>(userData))
        self->pluginHost_.enqueuePadMidiNote(padIndex, isNoteOn, 60 + semitoneOffset, velocity);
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

    if (pendingSongChainSwap_)
    {
        engine_.setSongChainImmediate(pendingSongChain_);
        pendingSongChainSwap_ = false;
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
                const int semi = std::clamp(note - 60, -36, 36);
                engine_.sampler().triggerPad(selPad, vel, semi, true);
                pluginHost_.enqueuePadMidiNote(selPad, true, note, vel);
                if (engine_.sequencer().isPlaying() && engine_.sequencer().isRecording() && !engine_.sequencer().isCountingIn())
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
                    pluginHost_.enqueuePadMidiNote(padIndex, true, 60, vel);
                    if (engine_.sequencer().isPlaying() && engine_.sequencer().isRecording() && !engine_.sequencer().isCountingIn())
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
                const int semi = std::clamp(note - 60, -36, 36);
                engine_.sampler().releasePad(selPad, semi);
                pluginHost_.enqueuePadMidiNote(selPad, false, note, 0.0f);
            }
            else if (note >= 36 && note < 36 + static_cast<int>(rokaj::dsp::kTotalPads))
            {
                const std::size_t padIndex = (note < 52)
                    ? (bank * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(note - 36))
                    : static_cast<std::size_t>(note - 36);
                if (padIndex < rokaj::dsp::kTotalPads)
                {
                    engine_.sampler().releasePad(padIndex, 0);
                    pluginHost_.enqueuePadMidiNote(padIndex, false, 60, 0.0f);
                }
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
        buffer.clear();
        return;
    }

    std::array<bool, rokaj::dsp::kTotalPads> forceActive {};
    pluginHost_.buildForceActiveMask(forceActive);

    engine_.process(
        inL,
        inR,
        outL,
        outR,
        static_cast<std::size_t>(numSamples),
        &RokajAudioProcessor::padInsertTrampoline,
        this,
        &forceActive,
        &RokajAudioProcessor::seqTriggerTrampoline);

    pluginHost_.renderPreviewIntoOutput(outL, outR, static_cast<std::size_t>(numSamples));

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
    obj->setProperty("countIn", uiCountIn_);
    obj->setProperty("songMode", uiSongMode_);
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
        if (obj->hasProperty("bpm")) setBpm(static_cast<double>(obj->getProperty("bpm")));
        if (obj->hasProperty("swing")) setSwing(static_cast<float>(static_cast<double>(obj->getProperty("swing"))));
        if (obj->hasProperty("quantize")) setQuantizeDivision(static_cast<int>(obj->getProperty("quantize")));
        if (obj->hasProperty("masterGainDb")) setMasterGainDb(static_cast<float>(static_cast<double>(obj->getProperty("masterGainDb"))));
        if (obj->hasProperty("activeBank")) setActiveBank(static_cast<std::size_t>(std::max(0, static_cast<int>(obj->getProperty("activeBank")))));
        if (obj->hasProperty("activePattern")) setActivePattern(static_cast<std::size_t>(std::max(0, static_cast<int>(obj->getProperty("activePattern")))));
        if (obj->hasProperty("countIn")) setCountInEnabled(static_cast<bool>(obj->getProperty("countIn")));
        if (obj->hasProperty("songMode")) setSongModeEnabled(static_cast<bool>(obj->getProperty("songMode")));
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

void RokajAudioProcessor::syncSongChainToEngine()
{
    const juce::SpinLock::ScopedLockType lock(stagingLock_);
    pendingSongChain_ = uiSongChain_;
    pendingSongChainSwap_ = true;
}

void RokajAudioProcessor::collectRetiredSamples()
{
    pluginHost_.collectRetiredPlugins();

    std::vector<rokaj::dsp::SampleBufferPtr> toDestroy;
    {
        const juce::SpinLock::ScopedLockType lock(stagingLock_);
        if (!retiredSamples_.empty())
            toDestroy.swap(retiredSamples_);
    }

    RecordedMidiHit hit {};
    bool patternDirty = false;
    while (midiRecordQueue_.pop(hit))
    {
        if (!patternDirty)
            pushSequencerUndoState();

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
    pluginHost_.enqueuePadMidiNote(padIndex, true, 60 + semitoneOffset, velocity);

    if (engine_.isSequencerPlaying() && uiSeqRecording_ && !engine_.isCountingIn())
    {
        pushSequencerUndoState();
        const std::size_t targetPat = uiSongMode_ ? engine_.getActivePatternTelemetry() : uiActivePattern_;
        auto& pat = uiPatterns_[std::min(targetPat, rokaj::dsp::kNumPatterns - 1)];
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
        syncPatternToEngine(std::min(targetPat, rokaj::dsp::kNumPatterns - 1));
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
    pluginHost_.enqueuePadMidiNote(padIndex, false, 60 + semitoneOffset, 0.0f);
}

void RokajAudioProcessor::stopAllVoices()
{
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::StopAll
    });
    pluginHost_.stopPreviewSample();
    pluginHost_.sendAllNotesOffToInstruments();
}

bool RokajAudioProcessor::previewAudioFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    auto sample = fileIO_.loadAudioFile(file);
    if (!sample || sample->empty())
        return false;

    pluginHost_.startPreviewSample(std::move(sample));
    return true;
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

void RokajAudioProcessor::clearPadsCompletely(const std::vector<std::size_t>& padIndices)
{
    for (const std::size_t padIndex : padIndices)
    {
        if (padIndex >= rokaj::dsp::kTotalPads)
            continue;

        uiPadSamples_[padIndex].reset();
        uiPadSettings_[padIndex] = rokaj::dsp::PadSettings {};
        uiPadSettings_[padIndex].colourArgb = rokaj::dsp::kDefaultPadPalette[padIndex % rokaj::dsp::kDefaultPadPalette.size()];
        updatePadSettings(padIndex, uiPadSettings_[padIndex]);
        syncSampleToEngine(padIndex);

        pluginHost_.clearPadInstrument(padIndex);
        for (std::size_t s = 0; s < rokaj::dsp::kFxSlotsPerPad; ++s)
            pluginHost_.clearFxSlot(padIndex, s);
    }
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

void RokajAudioProcessor::swapPads(std::size_t padA, std::size_t padB)
{
    if (padA >= rokaj::dsp::kTotalPads || padB >= rokaj::dsp::kTotalPads || padA == padB)
        return;

    std::swap(uiPadSamples_[padA], uiPadSamples_[padB]);
    std::swap(uiPadSettings_[padA], uiPadSettings_[padB]);

    updatePadSettings(padA, uiPadSettings_[padA]);
    updatePadSettings(padB, uiPadSettings_[padB]);
    syncSampleToEngine(padA);
    syncSampleToEngine(padB);
    pluginHost_.swapPads(padA, padB);
}

void RokajAudioProcessor::applySlicesToPads(
    std::size_t sourcePad,
    const std::vector<rokaj::dsp::SliceRange>& slices,
    bool assignChokeGroup)
{
    if (sourcePad >= rokaj::dsp::kTotalPads || slices.empty())
        return;

    const auto srcSample = uiPadSamples_[sourcePad];
    if (!srcSample || srcSample->empty())
        return;

    const auto baseSettings = uiPadSettings_[sourcePad];
    const std::size_t bankStart = (sourcePad / rokaj::dsp::kPadsPerBank) * rokaj::dsp::kPadsPerBank;
    const std::size_t bankEnd = std::min(rokaj::dsp::kTotalPads, bankStart + rokaj::dsp::kPadsPerBank);

    for (std::size_t i = 0; i < slices.size(); ++i)
    {
        const std::size_t dst = sourcePad + i;
        if (dst >= bankEnd)
            break;

        auto sliceBuf = std::make_shared<rokaj::dsp::SampleBuffer>(*srcSample);
        sliceBuf->name = srcSample->name + " [" + std::to_string(i + 1) + "]";

        auto s = baseSettings;
        s.startNormalized = slices[i].startNormalized;
        s.endNormalized = slices[i].endNormalized;
        s.stretchEnabled = false;
        if (assignChokeGroup)
            s.chokeGroup = 2;
        s.colourArgb = rokaj::dsp::kDefaultPadPalette[dst % rokaj::dsp::kDefaultPadPalette.size()];

        uiPadSamples_[dst] = std::move(sliceBuf);
        updatePadSettings(dst, s);
        syncSampleToEngine(dst);
    }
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

void RokajAudioProcessor::clearAllMutesAndSolos()
{
    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        if (uiPadSettings_[i].mute || uiPadSettings_[i].solo)
        {
            uiPadSettings_[i].mute = false;
            uiPadSettings_[i].solo = false;
            updatePadSettings(i, uiPadSettings_[i]);
        }
    }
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

void RokajAudioProcessor::pushSequencerUndoState()
{
    undoStack_.push_back(uiPatterns_);
    if (undoStack_.size() > kMaxUndoDepth)
        undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
}

void RokajAudioProcessor::undoPatternEdit()
{
    if (undoStack_.empty())
        return;

    redoStack_.push_back(uiPatterns_);
    uiPatterns_ = std::move(undoStack_.back());
    undoStack_.pop_back();

    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
        syncPatternToEngine(p);
}

void RokajAudioProcessor::redoPatternEdit()
{
    if (redoStack_.empty())
        return;

    undoStack_.push_back(uiPatterns_);
    uiPatterns_ = std::move(redoStack_.back());
    redoStack_.pop_back();

    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
        syncPatternToEngine(p);
}

void RokajAudioProcessor::toggleTransportPlay()
{
    if (engine_.isSequencerPlaying())
    {
        setSequencerPlaying(false);
        stopAllVoices();
        return;
    }

    setSequencerPlaying(true);

    if (uiSeqRecording_)
        return;

    // Only auto-audition audio sample pads (never synth/VSTi pads) when pressing Play on an empty pattern,
    // so instruments remain completely silent until notes are entered in the Piano Roll / Sequencer or played live.
    auto padHasSample = [this](std::size_t padIdx) {
        const auto s = getPadSampleCopy(padIdx);
        return (s && !s->empty());
    };

    const std::size_t activePat = std::min(uiActivePattern_, rokaj::dsp::kNumPatterns - 1);
    const bool patternEmpty = uiSongMode_
        ? std::all_of(uiSongChain_.begin(), uiSongChain_.end(), [this](std::size_t idx) {
              return idx >= rokaj::dsp::kNumPatterns || uiPatterns_[idx].events.empty();
          })
        : uiPatterns_[activePat].events.empty();

    const std::size_t selectedPad = getSelectedPad();
    const bool selectedPadLoops = (selectedPad < rokaj::dsp::kTotalPads) && uiPadSettings_[selectedPad].loop;

    // 1. If the selected pad has LOOP enabled in the Sample view, play/loop it independently
    //    of whether the step sequencer has notes entered or not!
    if (selectedPadLoops && padHasSample(selectedPad))
    {
        const auto& evs = uiPatterns_[activePat].events;
        const bool alreadyHasStepInPattern = !patternEmpty && std::any_of(evs.begin(), evs.end(), [selectedPad](const rokaj::dsp::SeqEvent& e) {
            return e.padIndex == selectedPad;
        });
        if (!alreadyHasStepInPattern)
            triggerPadFromUi(selectedPad, 0.95f, 0, false);
        return;
    }

    // 2. If the active pattern/song has no programmed notes yet, immediately audition the selected (or first loaded) sample pad.
    if (!patternEmpty)
        return;

    std::size_t targetPad = selectedPad;
    if (!padHasSample(targetPad))
    {
        bool found = false;
        const std::size_t bankStart = getActiveBank() * rokaj::dsp::kPadsPerBank;
        for (std::size_t i = 0; i < rokaj::dsp::kPadsPerBank; ++i)
        {
            if (padHasSample(bankStart + i))
            {
                targetPad = bankStart + i;
                found = true;
                break;
            }
        }
        if (!found)
        {
            for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
            {
                if (padHasSample(i))
                {
                    targetPad = i;
                    found = true;
                    break;
                }
            }
        }
        if (!found)
            return;
        setSelectedPad(targetPad);
    }

    triggerPadFromUi(targetPad, 0.95f, 0, false);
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
    uiSendBusParams_.bpm = uiBpm_;
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetBpm,
        .doubleValue = uiBpm_
    });
    pluginHost_.setBpm(uiBpm_);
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

void RokajAudioProcessor::setCountInEnabled(bool enabled)
{
    uiCountIn_ = enabled;
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetCountIn,
        .boolValue = enabled
    });
}

void RokajAudioProcessor::setSongModeEnabled(bool enabled)
{
    uiSongMode_ = enabled;
    (void) engine_.enqueueCommand(rokaj::dsp::EngineCommand {
        .type = rokaj::dsp::EngineCommand::Type::SetSongMode,
        .boolValue = enabled
    });
}

void RokajAudioProcessor::addPatternToSongChain(std::size_t patternIndex)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns || uiSongChain_.size() >= rokaj::dsp::kMaxSongSteps)
        return;
    uiSongChain_.push_back(patternIndex);
    syncSongChainToEngine();
}

void RokajAudioProcessor::removeSongChainStep(std::size_t stepIndex)
{
    if (stepIndex >= uiSongChain_.size())
        return;
    uiSongChain_.erase(uiSongChain_.begin() + static_cast<std::ptrdiff_t>(stepIndex));
    syncSongChainToEngine();
}

void RokajAudioProcessor::clearSongChain()
{
    uiSongChain_.clear();
    syncSongChainToEngine();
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
    pushSequencerUndoState();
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

    pushSequencerUndoState();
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

void RokajAudioProcessor::setPatternStepVelocity(
    std::size_t patternIndex,
    double beatPos,
    std::size_t padIndex,
    float velocity,
    bool recordUndo)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns || padIndex >= rokaj::dsp::kTotalPads)
        return;

    if (recordUndo)
        pushSequencerUndoState();

    auto& pat = uiPatterns_[patternIndex];
    const double loopLen = pat.lengthBeats();
    double pos = std::fmod(beatPos, loopLen);
    if (pos < 0.0)
        pos += loopLen;

    constexpr double kEps = 1e-3;
    const float clampedVel = std::clamp(velocity, 0.1f, 1.0f);
    for (auto& ev : pat.events)
    {
        if (ev.padIndex == padIndex && std::abs(ev.beatPosition - pos) < kEps)
        {
            ev.velocity = clampedVel;
            syncPatternToEngine(patternIndex);
            return;
        }
    }

    pat.events.push_back(rokaj::dsp::SeqEvent { .beatPosition = pos, .padIndex = padIndex, .velocity = clampedVel, .semitoneOffset = 0 });
    syncPatternToEngine(patternIndex);
}

void RokajAudioProcessor::deletePatternSteps(
    std::size_t patternIndex,
    const std::vector<std::pair<std::size_t, double>>& stepsToDelete)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns || stepsToDelete.empty())
        return;

    auto& events = uiPatterns_[patternIndex].events;
    constexpr double kEps = 0.08;

    const bool anyMatches = std::any_of(events.begin(), events.end(), [&](const rokaj::dsp::SeqEvent& ev) {
        for (const auto& [padIdx, beatPos] : stepsToDelete)
        {
            if (ev.padIndex == padIdx && std::abs(ev.beatPosition - beatPos) < kEps)
                return true;
        }
        return false;
    });

    if (!anyMatches)
        return;

    pushSequencerUndoState();
    events.erase(
        std::remove_if(events.begin(), events.end(), [&](const rokaj::dsp::SeqEvent& ev) {
            for (const auto& [padIdx, beatPos] : stepsToDelete)
            {
                if (ev.padIndex == padIdx && std::abs(ev.beatPosition - beatPos) < kEps)
                    return true;
            }
            return false;
        }),
        events.end());

    syncPatternToEngine(patternIndex);
}

void RokajAudioProcessor::replacePatternEventsForPad(
    std::size_t patternIndex,
    std::size_t padIndex,
    const std::vector<rokaj::dsp::SeqEvent>& padEvents,
    bool recordUndo)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns || padIndex >= rokaj::dsp::kTotalPads)
        return;

    if (recordUndo)
        pushSequencerUndoState();

    auto& pat = uiPatterns_[patternIndex];
    const double loopLen = pat.lengthBeats();
    pat.events.erase(
        std::remove_if(pat.events.begin(), pat.events.end(), [padIndex](const rokaj::dsp::SeqEvent& ev) {
            return ev.padIndex == padIndex;
        }),
        pat.events.end());

    for (auto ev : padEvents)
    {
        ev.padIndex = padIndex;
        ev.beatPosition = std::clamp(ev.beatPosition, 0.0, std::max(0.0, loopLen - 0.01));
        ev.velocity = std::clamp(ev.velocity, 0.05f, 1.0f);
        ev.semitoneOffset = std::clamp(ev.semitoneOffset, -36, 48);
        if (ev.durationBeats > 0.0)
            ev.durationBeats = std::clamp(ev.durationBeats, 0.0625, loopLen);
        pat.events.push_back(ev);
    }

    syncPatternToEngine(patternIndex);
}

void RokajAudioProcessor::clearPattern(std::size_t patternIndex)
{
    if (patternIndex >= rokaj::dsp::kNumPatterns)
        return;
    pushSequencerUndoState();
    uiPatterns_[patternIndex].events.clear();
    syncPatternToEngine(patternIndex);
}

void RokajAudioProcessor::copyPattern(std::size_t srcIndex, std::size_t dstIndex)
{
    if (srcIndex >= rokaj::dsp::kNumPatterns || dstIndex >= rokaj::dsp::kNumPatterns || srcIndex == dstIndex)
        return;
    pushSequencerUndoState();
    uiPatterns_[dstIndex] = uiPatterns_[srcIndex];
    syncPatternToEngine(dstIndex);
}

void RokajAudioProcessor::bounceActivePatternToPad(std::size_t targetPad)
{
    if (targetPad >= rokaj::dsp::kTotalPads)
        return;

    auto offline = std::make_unique<rokaj::dsp::RokajEngine>();
    offline->prepare(rokaj::dsp::ProcessSpec { .sampleRate = currentSampleRate_, .maxBlockSize = 512, .numChannels = 2 });
    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        offline->setPadSample(i, uiPadSamples_[i]);
        offline->setPadSettingsImmediate(i, uiPadSettings_[i]);
    }
    offline->setPatternImmediate(uiActivePattern_, uiPatterns_[uiActivePattern_]);
    offline->sequencer().setBpm(uiBpm_);
    offline->sequencer().setSwing(uiSwing_);
    offline->performFx().setParameters(uiFxParams_);
    offline->mixerBus().setSendBusParams(uiSendBusParams_);

    auto rendered = std::make_shared<rokaj::dsp::SampleBuffer>(offline->renderPatternOffline(uiActivePattern_, currentSampleRate_));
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

void RokajAudioProcessor::setSendBusParams(const rokaj::dsp::SendBusParams& params)
{
    uiSendBusParams_ = params;
    uiSendBusParams_.bpm = uiBpm_;
    uiSendBusParams_.sanitize();
    rokaj::dsp::EngineCommand cmd {};
    cmd.type = rokaj::dsp::EngineCommand::Type::SetSendBusParams;
    cmd.sendBusParams = uiSendBusParams_;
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
    snap.countInEnabled = uiCountIn_;
    snap.songMode = uiSongMode_;
    snap.songChain = uiSongChain_;
    snap.padSamples = uiPadSamples_;
    snap.padSettings = uiPadSettings_;
    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
        snap.padArpexStates[i] = pluginHost_.exportPadArpexState(i);
    snap.patterns = uiPatterns_;
    snap.fxParams = uiFxParams_;
    snap.sendBusParams = uiSendBusParams_;
    return rokaj::io::AudioFileIO::saveProjectFile(file, snap);
}

bool RokajAudioProcessor::loadProject(const juce::File& file)
{
    rokaj::io::ProjectSnapshot snap {};
    if (!rokaj::io::AudioFileIO::loadProjectFile(file, snap))
        return false;

    stopAllVoices();
    setSequencerPlaying(false);
    undoStack_.clear();
    redoStack_.clear();

    uiPadSamples_ = std::move(snap.padSamples);
    uiPadSettings_ = snap.padSettings;
    uiPatterns_ = std::move(snap.patterns);
    uiSongChain_ = std::move(snap.songChain);

    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        updatePadSettings(i, uiPadSettings_[i]);
        syncSampleToEngine(i);
        if (!snap.padArpexStates[i].isVoid() && !snap.padArpexStates[i].isUndefined())
            (void) pluginHost_.restorePadArpexState(i, snap.padArpexStates[i]);
        else if (pluginHost_.getPadInstrumentInfo(i).isBuiltIn)
            pluginHost_.clearPadInstrument(i);
    }
    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
        syncPatternToEngine(p);
    syncSongChainToEngine();

    setBpm(snap.bpm);
    setSwing(snap.swing);
    setQuantizeDivision(snap.quantizeDivision);
    setMasterGainDb(snap.masterGainDb);
    setSendBusParams(snap.sendBusParams);
    setCountInEnabled(snap.countInEnabled);
    setSongModeEnabled(snap.songMode);
    setActiveBank(snap.activeBank);
    setActivePattern(snap.activePattern);
    return true;
}

bool RokajAudioProcessor::exportAudio(
    const juce::File& file,
    const rokaj::io::ExportOptions& options,
    juce::String& outError) const
{
    double renderSr = options.sampleRate > 0.0 ? options.sampleRate : currentSampleRate_;
    if (options.format == rokaj::io::ExportFormat::Mp3)
        renderSr = (std::abs(renderSr - 44100.0) < 500.0) ? 44100.0 : 48000.0;

    rokaj::dsp::SampleBuffer rendered {};

    if (options.source == rokaj::io::ExportSource::SelectedPad)
    {
        const std::size_t pad = getSelectedPad();
        const auto& src = uiPadSamples_[pad];
        if (!src || src->empty())
        {
            outError = "Selected pad has no audio sample to export.";
            return false;
        }

        const auto& s = uiPadSettings_[pad];
        const std::size_t total = src->numSamples();
        const auto startIdx = static_cast<std::size_t>(std::clamp(static_cast<double>(s.startNormalized) * static_cast<double>(total), 0.0, static_cast<double>(total - 1)));
        const auto endIdx = static_cast<std::size_t>(std::clamp(static_cast<double>(s.endNormalized) * static_cast<double>(total), static_cast<double>(startIdx + 1), static_cast<double>(total)));

        rendered.sampleRate = src->sampleRate;
        rendered.name = src->name;
        rendered.left.assign(src->left.begin() + static_cast<std::ptrdiff_t>(startIdx), src->left.begin() + static_cast<std::ptrdiff_t>(endIdx));
        rendered.right.assign(src->right.begin() + static_cast<std::ptrdiff_t>(startIdx), src->right.begin() + static_cast<std::ptrdiff_t>(endIdx));

        if (s.reverse)
        {
            std::reverse(rendered.left.begin(), rendered.left.end());
            std::reverse(rendered.right.begin(), rendered.right.end());
        }

        const float gain = rokaj::dsp::dbToGain(s.gainDb);
        for (std::size_t i = 0; i < rendered.numSamples(); ++i)
        {
            rendered.left[i] *= gain;
            rendered.right[i] *= gain;
        }
    }
    else
    {
        auto offline = std::make_unique<rokaj::dsp::RokajEngine>();
        offline->prepare(rokaj::dsp::ProcessSpec { .sampleRate = renderSr, .maxBlockSize = 512, .numChannels = 2 });
        for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
        {
            offline->setPadSample(i, uiPadSamples_[i]);
            offline->setPadSettingsImmediate(i, uiPadSettings_[i]);
        }
        for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
            offline->setPatternImmediate(p, uiPatterns_[p]);
        offline->sequencer().setBpm(uiBpm_);
        offline->sequencer().setSwing(uiSwing_);
        offline->performFx().setParameters(uiFxParams_);
        offline->mixerBus().setSendBusParams(uiSendBusParams_);

        if (options.source == rokaj::io::ExportSource::FullSong)
        {
            const auto chain = uiSongChain_.empty() ? std::vector<std::size_t> { uiActivePattern_ } : uiSongChain_;
            rendered = offline->renderSongOffline(chain, renderSr, options.tailSeconds);
        }
        else
        {
            rendered = offline->renderPatternOffline(uiActivePattern_, renderSr, options.tailSeconds);
        }

        const float masterGain = rokaj::dsp::dbToGain(uiMasterGainDb_);
        if (std::abs(masterGain - 1.0f) > 1e-4f)
        {
            for (std::size_t i = 0; i < rendered.numSamples(); ++i)
            {
                rendered.left[i] *= masterGain;
                rendered.right[i] *= masterGain;
            }
        }
    }

    return rokaj::io::AudioFileIO::exportAudioFile(file, rendered, options, outError);
}

bool RokajAudioProcessor::exportActivePatternWav(const juce::File& file) const
{
    rokaj::io::ExportOptions opts {};
    opts.source = rokaj::io::ExportSource::ActivePattern;
    opts.format = rokaj::io::ExportFormat::Wav;
    opts.sampleRate = currentSampleRate_;
    opts.wavBitDepth = 24;
    juce::String err;
    return exportAudio(file, opts, err);
}

bool RokajAudioProcessor::exportSongWav(const juce::File& file) const
{
    rokaj::io::ExportOptions opts {};
    opts.source = rokaj::io::ExportSource::FullSong;
    opts.format = rokaj::io::ExportFormat::Wav;
    opts.sampleRate = currentSampleRate_;
    opts.wavBitDepth = 24;
    juce::String err;
    return exportAudio(file, opts, err);
}

bool RokajAudioProcessor::exportSelectedPadWav(const juce::File& file) const
{
    rokaj::io::ExportOptions opts {};
    opts.source = rokaj::io::ExportSource::SelectedPad;
    opts.format = rokaj::io::ExportFormat::Wav;
    opts.sampleRate = currentSampleRate_;
    opts.wavBitDepth = 24;
    juce::String err;
    return exportAudio(file, opts, err);
}

void RokajAudioProcessor::resetNewProject()
{
    setSequencerPlaying(false);
    setSequencerRecording(false);
    stopAllVoices();
    pluginHost_.closeAllPluginWindows();

    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        uiPadSamples_[i].reset();
        uiPadSettings_[i] = rokaj::dsp::PadSettings {};
        uiPadSettings_[i].colourArgb = rokaj::dsp::kDefaultPadPalette[i % rokaj::dsp::kDefaultPadPalette.size()];
        updatePadSettings(i, uiPadSettings_[i]);
        syncSampleToEngine(i);

        pluginHost_.clearPadInstrument(i);
        for (std::size_t s = 0; s < rokaj::dsp::kFxSlotsPerPad; ++s)
            pluginHost_.clearFxSlot(i, s);
    }

    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
    {
        uiPatterns_[p] = rokaj::dsp::Pattern {};
        syncPatternToEngine(p);
    }

    undoStack_.clear();
    redoStack_.clear();
    uiSongChain_ = { 0 };
    syncSongChainToEngine();
    setSongModeEnabled(false);
    setActivePattern(0);
    setActiveBank(0);
    setSelectedPad(0);
    setBpm(120.0);
    setSwing(0.0f);
    setMasterGainDb(0.0f);
    setPerformFx(rokaj::dsp::PerformFxParams { .bpm = 120.0 });
    setSendBusParams(rokaj::dsp::SendBusParams { .bpm = 120.0 });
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
        uiPadSettings_[i].chokeGroup = (i == 2 || i == 3) ? 1 : 0;
        uiPadSettings_[i].reverbSend = (i == 1 || i == 4 || i == 7) ? 0.25f : 0.0f;
        uiPadSettings_[i].delaySend = (i == 7) ? 0.28f : 0.0f;
        updatePadSettings(i, uiPadSettings_[i]);
        syncSampleToEngine(i);
    }

    // Pattern 1: Groove A
    rokaj::dsp::Pattern demoPat {};
    demoPat.lengthBars = 1;
    demoPat.events.push_back({ 0.0, 0, 1.0f, 0 });
    demoPat.events.push_back({ 1.5, 0, 0.85f, 0 });
    demoPat.events.push_back({ 2.5, 0, 0.95f, 0 });
    demoPat.events.push_back({ 1.0, 1, 0.95f, 0 });
    demoPat.events.push_back({ 3.0, 1, 0.95f, 0 });
    for (int step = 0; step < 7; ++step)
        demoPat.events.push_back({ static_cast<double>(step) * 0.5, 2, (step % 2 == 0) ? 0.78f : 0.45f, 0 });
    demoPat.events.push_back({ 3.5, 3, 0.72f, 0 });
    demoPat.events.push_back({ 0.0, 7, 0.65f, 0 });
    demoPat.events.push_back({ 2.75, 7, 0.55f, 0 });
    uiPatterns_[0] = std::move(demoPat);
    syncPatternToEngine(0);

    // Pattern 2: Variation B (for Song Mode P1 -> P1 -> P2)
    rokaj::dsp::Pattern varPat {};
    varPat.lengthBars = 1;
    varPat.events.push_back({ 0.0, 0, 1.0f, 0 });
    varPat.events.push_back({ 0.75, 0, 0.7f, 0 });
    varPat.events.push_back({ 2.0, 0, 0.95f, 0 });
    varPat.events.push_back({ 2.5, 0, 0.85f, 0 });
    varPat.events.push_back({ 1.0, 1, 0.95f, 0 });
    varPat.events.push_back({ 3.0, 4, 0.9f, 0 });
    varPat.events.push_back({ 3.75, 5, 0.8f, 0 });
    for (int step = 0; step < 8; ++step)
        varPat.events.push_back({ static_cast<double>(step) * 0.5, 2, (step % 2 == 0) ? 0.8f : 0.5f, 0 });
    varPat.events.push_back({ 0.0, 6, 0.85f, 0 });
    varPat.events.push_back({ 2.0, 6, 0.8f, 0 });
    uiPatterns_[1] = std::move(varPat);
    syncPatternToEngine(1);

    uiSongChain_ = { 0, 0, 1 };
    syncSongChainToEngine();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RokajAudioProcessor();
}
