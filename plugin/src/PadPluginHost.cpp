#include "PadPluginHost.h"
#include "FavoritesManager.h"

#include <algorithm>
#include <cmath>

namespace rokaj::host
{

class PadPluginHost::PluginEditorWindow final : public juce::DocumentWindow
{
public:
    PluginEditorWindow(const juce::String& title, juce::AudioProcessorEditor* editor, std::function<void()> onClose)
        : DocumentWindow(title, juce::Colour(0xff18202a), DocumentWindow::closeButton)
        , onClose_(std::move(onClose))
    {
        setUsingNativeTitleBar(true);
        setContentOwned(editor, true);
        setResizable(editor->isResizable(), false);
        setAlwaysOnTop(true);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }

    void closeButtonPressed() override
    {
        setVisible(false);
        if (onClose_)
            onClose_();
    }

private:
    std::function<void()> onClose_;
};

PadPluginHost::PadPluginHost()
{
    juce::addDefaultFormatsToManager(formatManager_);
    loadKnownPluginsFromDisk();
    pluginScratchBuffer_.setSize(16, 2048, false, true, false);
}

PadPluginHost::~PadPluginHost()
{
    stopScan();
    closeAllPluginWindows();
    for (auto& pad : pads_)
    {
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        pad.instrument.reset();
        for (auto& slot : pad.slots)
            slot.vst.reset();
    }
    collectRetiredPlugins();
}

void PadPluginHost::prepare(double sampleRate, int maxBlockSize)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlockSize_ = std::clamp(maxBlockSize > 0 ? maxBlockSize : 512, 64, 4096);
    pluginScratchBuffer_.setSize(16, std::max(2048, maxBlockSize_), false, true, false);

    for (auto& pad : pads_)
    {
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        if (pad.instrument)
            pad.instrument->prepareToPlay(sampleRate_, maxBlockSize_);

        for (auto& slot : pad.slots)
        {
            slot.builtIn.prepare(sampleRate_);
            slot.builtIn.setBpm(bpm_);
            if (slot.vst)
                slot.vst->prepareToPlay(sampleRate_, maxBlockSize_);
        }
    }
}

void PadPluginHost::setBpm(double bpm) noexcept
{
    bpm_ = std::clamp(bpm, 40.0, 240.0);
    for (auto& pad : pads_)
    {
        if (pad.lock.tryEnter())
        {
            for (auto& slot : pad.slots)
                slot.builtIn.setBpm(bpm_);
            pad.lock.exit();
        }
    }
}

void PadPluginHost::closeAllPluginWindows()
{
    editorWindows_.clear();
}

void PadPluginHost::collectRetiredPlugins()
{
    std::vector<std::shared_ptr<juce::AudioPluginInstance>> toDestroy;
    {
        const juce::SpinLock::ScopedLockType lock(retiredLock_);
        if (!retiredPlugins_.empty())
            toDestroy.swap(retiredPlugins_);
    }
}

void PadPluginHost::loadKnownPluginsFromDisk()
{
    const auto file = rokaj::io::FavoritesManager::getAppDataDirectory().getChildFile("known_plugins.xml");
    if (!file.existsAsFile())
        return;

    if (const auto xml = juce::parseXML(file))
        knownPlugins_.recreateFromXml(*xml);
}

void PadPluginHost::saveKnownPluginsToDisk() const
{
    const auto file = rokaj::io::FavoritesManager::getAppDataDirectory().getChildFile("known_plugins.xml");
    if (const auto xml = knownPlugins_.createXml())
        (void) xml->writeTo(file);
}

void PadPluginHost::startScan(const juce::FileSearchPath& extraPaths)
{
    stopScan();
    if (formatManager_.getNumFormats() == 0)
        return;

    scanFormatIndex_ = 0;
    auto* fmt = formatManager_.getFormat(scanFormatIndex_);
    scanSearchPath_ = fmt->getDefaultLocationsToSearch();
    for (int i = 0; i < extraPaths.getNumPaths(); ++i)
        scanSearchPath_.addIfNotAlreadyThere(extraPaths[i]);

    const auto deadMansPedal = rokaj::io::FavoritesManager::getAppDataDirectory().getChildFile("scan_crash_guard.txt");
    scanner_ = std::make_unique<juce::PluginDirectoryScanner>(
        knownPlugins_,
        *fmt,
        scanSearchPath_,
        true,
        deadMansPedal,
        true);

    scanStatus_ = "Scanning VST3 plugins...";
    startTimer(15);
}

void PadPluginHost::stopScan()
{
    stopTimer();
    scanner_.reset();
    scanStatus_.clear();
}

void PadPluginHost::timerCallback()
{
    if (!scanner_)
    {
        stopTimer();
        return;
    }

    juce::String pluginBeingScanned;
    if (scanner_->scanNextFile(true, pluginBeingScanned))
    {
        scanStatus_ = "Scanning: " + pluginBeingScanned;
        if (onPluginListChanged)
            onPluginListChanged();
        return;
    }

    // Finished this format; move to next if any
    ++scanFormatIndex_;
    if (scanFormatIndex_ < formatManager_.getNumFormats())
    {
        auto* fmt = formatManager_.getFormat(scanFormatIndex_);
        auto path = fmt->getDefaultLocationsToSearch();
        for (int i = 0; i < scanSearchPath_.getNumPaths(); ++i)
            path.addIfNotAlreadyThere(scanSearchPath_[i]);

        const auto deadMansPedal = rokaj::io::FavoritesManager::getAppDataDirectory().getChildFile("scan_crash_guard.txt");
        scanner_ = std::make_unique<juce::PluginDirectoryScanner>(
            knownPlugins_,
            *fmt,
            path,
            true,
            deadMansPedal,
            true);
        return;
    }

    // Scan complete
    saveKnownPluginsToDisk();
    stopScan();
    scanStatus_ = "Found " + juce::String(knownPlugins_.getNumTypes()) + " VST3 plugins";
    if (onPluginListChanged)
        onPluginListChanged();
}

juce::Array<juce::PluginDescription> PadPluginHost::getKnownPlugins() const
{
    return knownPlugins_.getTypes();
}

std::optional<juce::PluginDescription> PadPluginHost::findPluginByIdentifier(const juce::String& id) const
{
    for (const auto& desc : knownPlugins_.getTypes())
    {
        if (desc.createIdentifierString() == id)
            return desc;
    }
    return std::nullopt;
}

void PadPluginHost::refreshPadActiveFlag(std::size_t padIndex)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    auto& pad = pads_[padIndex];
    bool active = (pad.instrument != nullptr);
    if (!active)
    {
        for (const auto& slot : pad.slots)
        {
            if (slot.kind != FxSlotKind::Empty && !slot.bypassed)
            {
                active = true;
                break;
            }
        }
    }
    pad.hasActiveProcessing.store(active, std::memory_order_release);
}

void PadPluginHost::closeEditorWindowForKey(const juce::String& key)
{
    editorWindows_.erase(
        std::remove_if(editorWindows_.begin(), editorWindows_.end(), [&](const EditorWindowEntry& e) {
            return e.key == key;
        }),
        editorWindows_.end());
}

void PadPluginHost::openEditorWindowForInstance(
    const juce::String& key,
    const juce::String& title,
    const std::shared_ptr<juce::AudioPluginInstance>& instance)
{
    if (!instance)
        return;

    for (auto& entry : editorWindows_)
    {
        if (entry.key == key && entry.window)
        {
            entry.window->setVisible(true);
            entry.window->toFront(true);
            return;
        }
    }

    juce::AudioProcessorEditor* ed = instance->createEditorIfNeeded();
    if (ed == nullptr)
        ed = new juce::GenericAudioProcessorEditor(*instance);

    auto win = std::make_unique<PluginEditorWindow>(title, ed, [this, key] {
        juce::MessageManager::callAsync([this, key] { closeEditorWindowForKey(key); });
    });
    editorWindows_.push_back(EditorWindowEntry { .key = key, .window = std::move(win) });
}

bool PadPluginHost::loadBuiltInFxToSlot(std::size_t padIndex, std::size_t slotIndex, rokaj::dsp::BuiltInFxType type, float mix)
{
    if (padIndex >= rokaj::dsp::kTotalPads || slotIndex >= rokaj::dsp::kFxSlotsPerPad)
        return false;

    const juce::String winKey = "fx_" + juce::String(static_cast<int>(padIndex)) + "_" + juce::String(static_cast<int>(slotIndex));
    closeEditorWindowForKey(winKey);

    std::shared_ptr<juce::AudioPluginInstance> oldVst;
    {
        auto& pad = pads_[padIndex];
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        auto& slot = pad.slots[slotIndex];
        oldVst = std::move(slot.vst);
        slot.kind = (type == rokaj::dsp::BuiltInFxType::None) ? FxSlotKind::Empty : FxSlotKind::BuiltIn;
        slot.name = juce::String(std::string(rokaj::dsp::getBuiltInFxName(type)));
        slot.pluginId = juce::String(static_cast<int>(type));
        slot.bypassed = false;
        slot.builtIn.prepare(sampleRate_);
        slot.builtIn.setBpm(bpm_);
        slot.builtIn.setType(type);
        slot.builtIn.setMix(mix);
        refreshPadActiveFlag(padIndex);
    }

    if (oldVst)
    {
        const juce::SpinLock::ScopedLockType lock(retiredLock_);
        retiredPlugins_.push_back(std::move(oldVst));
    }
    return true;
}

bool PadPluginHost::loadVst3FxToSlot(
    std::size_t padIndex,
    std::size_t slotIndex,
    const juce::PluginDescription& desc,
    juce::String& outError)
{
    if (padIndex >= rokaj::dsp::kTotalPads || slotIndex >= rokaj::dsp::kFxSlotsPerPad)
        return false;

    auto rawInstance = formatManager_.createPluginInstance(desc, sampleRate_, maxBlockSize_, outError);
    if (!rawInstance)
        return false;

    rawInstance->enableAllBuses();
    rawInstance->prepareToPlay(sampleRate_, maxBlockSize_);
    std::shared_ptr<juce::AudioPluginInstance> instance(rawInstance.release());

    const juce::String winKey = "fx_" + juce::String(static_cast<int>(padIndex)) + "_" + juce::String(static_cast<int>(slotIndex));
    closeEditorWindowForKey(winKey);

    std::shared_ptr<juce::AudioPluginInstance> oldVst;
    {
        auto& pad = pads_[padIndex];
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        auto& slot = pad.slots[slotIndex];
        oldVst = std::move(slot.vst);
        slot.kind = FxSlotKind::Vst3;
        slot.name = desc.name;
        slot.pluginId = desc.createIdentifierString();
        slot.bypassed = false;
        slot.builtIn.setType(rokaj::dsp::BuiltInFxType::None);
        slot.vst = std::move(instance);
        refreshPadActiveFlag(padIndex);
    }

    if (oldVst)
    {
        const juce::SpinLock::ScopedLockType lock(retiredLock_);
        retiredPlugins_.push_back(std::move(oldVst));
    }
    return true;
}

void PadPluginHost::setSlotBypassed(std::size_t padIndex, std::size_t slotIndex, bool bypassed)
{
    if (padIndex >= rokaj::dsp::kTotalPads || slotIndex >= rokaj::dsp::kFxSlotsPerPad)
        return;

    auto& pad = pads_[padIndex];
    const juce::SpinLock::ScopedLockType lock(pad.lock);
    pad.slots[slotIndex].bypassed = bypassed;
    pad.slots[slotIndex].builtIn.setBypassed(bypassed);
    refreshPadActiveFlag(padIndex);
}

void PadPluginHost::setBuiltInSlotMix(std::size_t padIndex, std::size_t slotIndex, float mix)
{
    if (padIndex >= rokaj::dsp::kTotalPads || slotIndex >= rokaj::dsp::kFxSlotsPerPad)
        return;

    auto& pad = pads_[padIndex];
    const juce::SpinLock::ScopedLockType lock(pad.lock);
    pad.slots[slotIndex].builtIn.setMix(mix);
}

void PadPluginHost::clearFxSlot(std::size_t padIndex, std::size_t slotIndex)
{
    (void) loadBuiltInFxToSlot(padIndex, slotIndex, rokaj::dsp::BuiltInFxType::None, 0.0f);
}

void PadPluginHost::openFxSlotEditor(std::size_t padIndex, std::size_t slotIndex)
{
    if (padIndex >= rokaj::dsp::kTotalPads || slotIndex >= rokaj::dsp::kFxSlotsPerPad)
        return;

    std::shared_ptr<juce::AudioPluginInstance> instance;
    juce::String name;
    {
        auto& pad = pads_[padIndex];
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        instance = pad.slots[slotIndex].vst;
        name = pad.slots[slotIndex].name;
    }

    if (instance)
    {
        const char bankChar = static_cast<char>('A' + (padIndex / rokaj::dsp::kPadsPerBank));
        const int local = static_cast<int>((padIndex % rokaj::dsp::kPadsPerBank) + 1);
        const juce::String key = "fx_" + juce::String(static_cast<int>(padIndex)) + "_" + juce::String(static_cast<int>(slotIndex));
        const juce::String title = juce::String::charToString(static_cast<juce::juce_wchar>(bankChar))
            + juce::String(local) + " · FX " + juce::String(static_cast<int>(slotIndex + 1)) + ": " + name;
        openEditorWindowForInstance(key, title, instance);
    }
}

FxSlotInfo PadPluginHost::getFxSlotInfo(std::size_t padIndex, std::size_t slotIndex) const
{
    FxSlotInfo info {};
    if (padIndex >= rokaj::dsp::kTotalPads || slotIndex >= rokaj::dsp::kFxSlotsPerPad)
        return info;

    auto& pad = const_cast<PadRackRuntime&>(pads_[padIndex]);
    const juce::SpinLock::ScopedLockType lock(pad.lock);
    const auto& slot = pad.slots[slotIndex];
    info.kind = slot.kind;
    info.name = slot.name;
    info.builtInType = slot.builtIn.getType();
    info.builtInMix = slot.builtIn.getMix();
    info.bypassed = slot.bypassed;
    info.pluginId = slot.pluginId;
    return info;
}

int PadPluginHost::findFirstEmptyFxSlot(std::size_t padIndex) const
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return -1;

    for (std::size_t s = 0; s < rokaj::dsp::kFxSlotsPerPad; ++s)
    {
        if (getFxSlotInfo(padIndex, s).kind == FxSlotKind::Empty)
            return static_cast<int>(s);
    }
    return 0;
}

bool PadPluginHost::loadVst3InstrumentToPad(
    std::size_t padIndex,
    const juce::PluginDescription& desc,
    juce::String& outError)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return false;

    auto rawInstance = formatManager_.createPluginInstance(desc, sampleRate_, maxBlockSize_, outError);
    if (!rawInstance)
        return false;

    rawInstance->enableAllBuses();
    rawInstance->prepareToPlay(sampleRate_, maxBlockSize_);
    std::shared_ptr<juce::AudioPluginInstance> instance(rawInstance.release());

    const juce::String winKey = "inst_" + juce::String(static_cast<int>(padIndex));
    closeEditorWindowForKey(winKey);

    std::shared_ptr<juce::AudioPluginInstance> oldInst;
    {
        auto& pad = pads_[padIndex];
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        oldInst = std::move(pad.instrument);
        pad.instrument = std::move(instance);
        pad.instrumentName = desc.name;
        pad.instrumentId = desc.createIdentifierString();
        pad.midiQueue.clear();
        refreshPadActiveFlag(padIndex);
    }

    if (oldInst)
    {
        const juce::SpinLock::ScopedLockType lock(retiredLock_);
        retiredPlugins_.push_back(std::move(oldInst));
    }
    return true;
}

void PadPluginHost::clearPadInstrument(std::size_t padIndex)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    closeEditorWindowForKey("inst_" + juce::String(static_cast<int>(padIndex)));

    std::shared_ptr<juce::AudioPluginInstance> oldInst;
    {
        auto& pad = pads_[padIndex];
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        oldInst = std::move(pad.instrument);
        pad.instrumentName.clear();
        pad.instrumentId.clear();
        pad.midiQueue.clear();
        refreshPadActiveFlag(padIndex);
    }

    if (oldInst)
    {
        const juce::SpinLock::ScopedLockType lock(retiredLock_);
        retiredPlugins_.push_back(std::move(oldInst));
    }
}

void PadPluginHost::openPadInstrumentEditor(std::size_t padIndex)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    std::shared_ptr<juce::AudioPluginInstance> instance;
    juce::String name;
    {
        auto& pad = pads_[padIndex];
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        instance = pad.instrument;
        name = pad.instrumentName;
    }

    if (instance)
    {
        const char bankChar = static_cast<char>('A' + (padIndex / rokaj::dsp::kPadsPerBank));
        const int local = static_cast<int>((padIndex % rokaj::dsp::kPadsPerBank) + 1);
        const juce::String key = "inst_" + juce::String(static_cast<int>(padIndex));
        const juce::String title = juce::String::charToString(static_cast<juce::juce_wchar>(bankChar))
            + juce::String(local) + " · VSTi: " + name;
        openEditorWindowForInstance(key, title, instance);
    }
}

PadInstrumentInfo PadPluginHost::getPadInstrumentInfo(std::size_t padIndex) const
{
    PadInstrumentInfo info {};
    if (padIndex >= rokaj::dsp::kTotalPads)
        return info;

    auto& pad = const_cast<PadRackRuntime&>(pads_[padIndex]);
    const juce::SpinLock::ScopedLockType lock(pad.lock);
    info.loaded = (pad.instrument != nullptr);
    info.name = pad.instrumentName;
    info.pluginId = pad.instrumentId;
    return info;
}

void PadPluginHost::swapPads(std::size_t padA, std::size_t padB)
{
    if (padA >= rokaj::dsp::kTotalPads || padB >= rokaj::dsp::kTotalPads || padA == padB)
        return;

    closeAllPluginWindows();

    const std::size_t lo = std::min(padA, padB);
    const std::size_t hi = std::max(padA, padB);
    const juce::SpinLock::ScopedLockType lockLo(pads_[lo].lock);
    const juce::SpinLock::ScopedLockType lockHi(pads_[hi].lock);

    std::swap(pads_[padA].slots, pads_[padB].slots);
    std::swap(pads_[padA].instrument, pads_[padB].instrument);
    std::swap(pads_[padA].instrumentName, pads_[padB].instrumentName);
    std::swap(pads_[padA].instrumentId, pads_[padB].instrumentId);
    pads_[padA].midiQueue.clear();
    pads_[padB].midiQueue.clear();

    refreshPadActiveFlag(padA);
    refreshPadActiveFlag(padB);
}

void PadPluginHost::enqueuePadMidiNote(std::size_t padIndex, bool isNoteOn, int midiNote, float velocity) noexcept
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    if (!pads_[padIndex].hasActiveProcessing.load(std::memory_order_acquire))
        return;

    (void) pads_[padIndex].midiQueue.push(PadMidiMsg {
        .isNoteOn = isNoteOn,
        .noteNumber = std::clamp(midiNote, 0, 127),
        .velocity = std::clamp(velocity, 0.05f, 1.0f)
    });
}

void PadPluginHost::startPreviewSample(rokaj::dsp::SampleBufferPtr sample)
{
    const juce::SpinLock::ScopedLockType lock(previewLock_);
    previewSample_ = std::move(sample);
    previewPos_ = 0.0;
    previewActive_.store(previewSample_ != nullptr && !previewSample_->empty(), std::memory_order_release);
}

void PadPluginHost::stopPreviewSample() noexcept
{
    previewActive_.store(false, std::memory_order_release);
}

void PadPluginHost::renderPreviewIntoOutput(float* outL, float* outR, std::size_t numSamples) noexcept
{
    if (!previewActive_.load(std::memory_order_acquire) || outL == nullptr || outR == nullptr || numSamples == 0)
        return;

    if (!previewLock_.tryEnter())
        return;

    if (previewSample_ && !previewSample_->empty())
    {
        const double step = (previewSample_->sampleRate > 0.0 ? previewSample_->sampleRate : sampleRate_) / std::max(1.0, sampleRate_);
        const std::size_t total = previewSample_->numSamples();
        const std::size_t maxIdx = total - 1;
        for (std::size_t i = 0; i < numSamples; ++i)
        {
            if (previewPos_ >= static_cast<double>(total))
            {
                previewActive_.store(false, std::memory_order_release);
                break;
            }
            const auto i0 = std::min(maxIdx, static_cast<std::size_t>(previewPos_));
            const auto i1 = std::min(maxIdx, i0 + 1);
            const float frac = static_cast<float>(previewPos_ - static_cast<double>(i0));
            const float sL = previewSample_->left[i0] + (previewSample_->left[i1] - previewSample_->left[i0]) * frac;
            const float sR = previewSample_->right[i0] + (previewSample_->right[i1] - previewSample_->right[i0]) * frac;
            outL[i] += sL * 0.72f;
            outR[i] += sR * 0.72f;
            previewPos_ += step;
        }
    }

    previewLock_.exit();
}

void PadPluginHost::buildForceActiveMask(std::array<bool, rokaj::dsp::kTotalPads>& outMask) const noexcept
{
    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
        outMask[i] = pads_[i].hasActiveProcessing.load(std::memory_order_acquire);
}

void PadPluginHost::processPadInsertsAndInstrument(
    std::size_t padIndex,
    float* left,
    float* right,
    std::size_t numSamples) noexcept
{
    if (padIndex >= rokaj::dsp::kTotalPads || left == nullptr || right == nullptr || numSamples == 0)
        return;

    auto& pad = pads_[padIndex];
    if (!pad.hasActiveProcessing.load(std::memory_order_acquire))
        return;

    if (!pad.lock.tryEnter())
        return;

    const int n = static_cast<int>(std::min<std::size_t>(numSamples, static_cast<std::size_t>(pluginScratchBuffer_.getNumSamples())));

    // 1. Hosted VST3 Instrument on this pad (renders into scratch & adds to pad buffer)
    if (pad.instrument)
    {
        pluginScratchMidi_.clear();
        PadMidiMsg msg {};
        while (pad.midiQueue.pop(msg))
        {
            if (msg.isNoteOn)
            {
                if (pad.lastAutoOffNote >= 0)
                    pluginScratchMidi_.addEvent(juce::MidiMessage::noteOff(1, pad.lastAutoOffNote), 0);
                pluginScratchMidi_.addEvent(juce::MidiMessage::noteOn(1, msg.noteNumber, msg.velocity), 0);
                pad.lastAutoOffNote = msg.noteNumber;
                pad.activeAutoOffCountdown = static_cast<int>(sampleRate_ * 0.35);
            }
            else
            {
                pluginScratchMidi_.addEvent(juce::MidiMessage::noteOff(1, msg.noteNumber), 0);
                if (pad.lastAutoOffNote == msg.noteNumber)
                {
                    pad.lastAutoOffNote = -1;
                    pad.activeAutoOffCountdown = 0;
                }
            }
        }

        if (pad.activeAutoOffCountdown > 0)
        {
            pad.activeAutoOffCountdown -= n;
            if (pad.activeAutoOffCountdown <= 0 && pad.lastAutoOffNote >= 0)
            {
                pluginScratchMidi_.addEvent(juce::MidiMessage::noteOff(1, pad.lastAutoOffNote), std::max(0, n - 1));
                pad.lastAutoOffNote = -1;
                pad.activeAutoOffCountdown = 0;
            }
        }

        const int reqCh = std::clamp(
            std::max({ 2, pad.instrument->getTotalNumInputChannels(), pad.instrument->getTotalNumOutputChannels() }),
            2,
            pluginScratchBuffer_.getNumChannels());

        juce::AudioBuffer<float> instView(pluginScratchBuffer_.getArrayOfWritePointers(), reqCh, n);
        instView.clear();
        pad.instrument->processBlock(instView, pluginScratchMidi_);

        const float* iL = instView.getReadPointer(0);
        const float* iR = reqCh > 1 ? instView.getReadPointer(1) : iL;
        for (int i = 0; i < n; ++i)
        {
            left[i] += iL[i];
            right[i] += iR[i];
        }
    }

    // 2. Per-pad 4 FX Insert Slots (Slot 1 -> Slot 2 -> Slot 3 -> Slot 4)
    for (auto& slot : pad.slots)
    {
        if (slot.kind == FxSlotKind::Empty || slot.bypassed)
            continue;

        if (slot.kind == FxSlotKind::BuiltIn)
        {
            slot.builtIn.process(left, right, static_cast<std::size_t>(n));
        }
        else if (slot.kind == FxSlotKind::Vst3 && slot.vst)
        {
            const int reqCh = std::clamp(
                std::max({ 2, slot.vst->getTotalNumInputChannels(), slot.vst->getTotalNumOutputChannels() }),
                2,
                pluginScratchBuffer_.getNumChannels());

            juce::AudioBuffer<float> fxView(pluginScratchBuffer_.getArrayOfWritePointers(), reqCh, n);
            fxView.clear();
            std::copy_n(left, static_cast<std::size_t>(n), fxView.getWritePointer(0));
            std::copy_n(right, static_cast<std::size_t>(n), fxView.getWritePointer(1));

            pluginScratchMidi_.clear();
            slot.vst->processBlock(fxView, pluginScratchMidi_);

            std::copy_n(fxView.getReadPointer(0), static_cast<std::size_t>(n), left);
            std::copy_n(fxView.getReadPointer(1), static_cast<std::size_t>(n), right);
        }
    }

    pad.lock.exit();
}

} // namespace rokaj::host
