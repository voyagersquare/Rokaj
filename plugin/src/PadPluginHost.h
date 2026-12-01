#pragma once

#include "rokaj/dsp/PadInsertFx.h"
#include "rokaj/dsp/SpscQueue.h"
#include "rokaj/dsp/Types.h"

#include <array>
#include <atomic>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace rokaj::host
{

enum class FxSlotKind : int
{
    Empty = 0,
    BuiltIn = 1,
    Vst3 = 2
};

struct FxSlotInfo
{
    FxSlotKind kind = FxSlotKind::Empty;
    juce::String name;
    rokaj::dsp::BuiltInFxType builtInType = rokaj::dsp::BuiltInFxType::None;
    float builtInMix = 0.6f;
    bool bypassed = false;
    juce::String pluginId;
};

struct PadInstrumentInfo
{
    bool loaded = false;
    bool bypassed = false;
    bool isBuiltIn = false;
    juce::String name;
    juce::String pluginId;
};

class PadPluginHost final
{
public:
    PadPluginHost();
    ~PadPluginHost();

    void prepare(double sampleRate, int maxBlockSize);
    void setBpm(double bpm) noexcept;
    void closeAllPluginWindows();
    void collectRetiredPlugins();

    // Crash-proof out-of-process Plugin Discovery & Scanning (Windows VST3 + custom folders)
    void loadKnownPluginsFromDisk();
    void saveKnownPluginsToDisk() const;
    void loadBlacklistFromDisk();
    void saveBlacklistToDisk() const;
    void clearPluginCacheAndBlacklist();
    void startScan(const juce::FileSearchPath& customPaths = {}, bool clearExisting = false);
    void stopScan();
    [[nodiscard]] bool isScanning() const noexcept { return scanning_.load(std::memory_order_acquire); }
    [[nodiscard]] juce::String getScanStatusText() const;
    [[nodiscard]] juce::Array<juce::PluginDescription> getKnownPlugins() const;
    [[nodiscard]] std::optional<juce::PluginDescription> findPluginByIdentifier(const juce::String& id) const;

    std::function<void()> onPluginListChanged;
    std::function<void(std::size_t localPadIndex, bool isKeyDown)> onPluginWindowPadKey;
    std::function<bool(unsigned int vkCode, bool isKeyUp, bool wasDown)> onPluginWindowTypingKey;
    std::function<void()> onPluginWindowPlayToggle;
    bool handlePluginWindowVirtualKey(unsigned int vkCode, bool isKeyUp, bool wasDown);

    // Per-Pad 7 FX Insert Slots API (message thread)
    bool loadBuiltInFxToSlot(std::size_t padIndex, std::size_t slotIndex, rokaj::dsp::BuiltInFxType type, float mix = 0.6f);
    bool loadVst3FxToSlot(std::size_t padIndex, std::size_t slotIndex, const juce::PluginDescription& desc, juce::String& outError);
    void setSlotBypassed(std::size_t padIndex, std::size_t slotIndex, bool bypassed);
    void setBuiltInSlotMix(std::size_t padIndex, std::size_t slotIndex, float mix);
    void clearFxSlot(std::size_t padIndex, std::size_t slotIndex);
    void openFxSlotEditor(std::size_t padIndex, std::size_t slotIndex);
    [[nodiscard]] FxSlotInfo getFxSlotInfo(std::size_t padIndex, std::size_t slotIndex) const;
    [[nodiscard]] int findFirstEmptyFxSlot(std::size_t padIndex) const;

    // Per-Pad Instrument Slot (Slot 1: Built-In Arpex Synth or VST3 Instrument) API (message thread)
    bool loadBuiltInArpexToPad(std::size_t padIndex, int initialPresetIndex = 0);
    bool loadVst3InstrumentToPad(std::size_t padIndex, const juce::PluginDescription& desc, juce::String& outError);
    void setPadInstrumentBypassed(std::size_t padIndex, bool bypassed);
    void clearPadInstrument(std::size_t padIndex);
    void openPadInstrumentEditor(std::size_t padIndex);
    [[nodiscard]] PadInstrumentInfo getPadInstrumentInfo(std::size_t padIndex) const;
    [[nodiscard]] juce::var exportPadArpexState(std::size_t padIndex) const;
    bool restorePadArpexState(std::size_t padIndex, const juce::var& state);

    // Swap all FX slots & instrument when two pads are swapped
    void swapPads(std::size_t padA, std::size_t padB);

    // Send real-time MIDI NoteOn/NoteOff to a pad's hosted VST3 Instrument (lock-free)
    void enqueuePadMidiNote(std::size_t padIndex, bool isNoteOn, int midiNote, float velocity) noexcept;
    void sendAllNotesOffToInstruments() noexcept;

    // Sample Browser Audition Preview
    void startPreviewSample(rokaj::dsp::SampleBufferPtr sample);
    void stopPreviewSample() noexcept;
    void renderPreviewIntoOutput(float* outL, float* outR, std::size_t numSamples) noexcept;

    // Audio-thread processing (real-time safe, uses tryEnter on per-pad spinlock)
    void buildForceActiveMask(std::array<bool, rokaj::dsp::kTotalPads>& outMask) const noexcept;
    void processPadInsertsAndInstrument(std::size_t padIndex, float* left, float* right, std::size_t numSamples) noexcept;

private:
    struct PadMidiMsg
    {
        bool isNoteOn = true;
        int noteNumber = 60;
        float velocity = 0.9f;
    };

    struct FxSlotRuntime
    {
        FxSlotKind kind = FxSlotKind::Empty;
        juce::String name;
        juce::String pluginId;
        bool bypassed = false;
        rokaj::dsp::PadInsertFx builtIn;
        std::shared_ptr<juce::AudioPluginInstance> vst;
    };

    struct PadRackRuntime
    {
        juce::SpinLock lock;
        std::array<FxSlotRuntime, rokaj::dsp::kFxSlotsPerPad> slots {};
        std::shared_ptr<juce::AudioPluginInstance> instrument;
        juce::String instrumentName;
        juce::String instrumentId;
        bool instrumentBypassed = false;
        rokaj::dsp::SpscQueue<PadMidiMsg, 64> midiQueue {};
        int activeAutoOffCountdown = 0;
        int lastAutoOffNote = -1;
        std::atomic<bool> hasActiveProcessing { false };
    };

    class PluginEditorWindow;
    class ScanWorkerThread;

    void notifyPluginListChangedAsync();
    void refreshPadActiveFlag(std::size_t padIndex);
    void closeEditorWindowForKey(const juce::String& key);
    void openEditorWindowForInstance(const juce::String& key, const juce::String& title, const std::shared_ptr<juce::AudioPluginInstance>& instance);
    void installKeyboardHookIfNeeded();
    void uninstallKeyboardHook();

    double sampleRate_ = 48000.0;
    int maxBlockSize_ = 512;
    double bpm_ = 120.0;

    std::shared_ptr<bool> aliveToken_ { std::make_shared<bool>(true) };
    void* keyboardHookHandle_ = nullptr;
    std::array<bool, rokaj::dsp::kPadsPerBank> pluginWindowHeldKeys_ {};

    juce::AudioPluginFormatManager formatManager_;
    mutable juce::CriticalSection knownPluginsLock_;
    juce::KnownPluginList knownPlugins_;
    juce::StringArray blacklistedFiles_;
    juce::String scanStatus_;
    std::atomic<bool> scanning_ { false };
    std::unique_ptr<ScanWorkerThread> scanThread_;

    std::array<PadRackRuntime, rokaj::dsp::kTotalPads> pads_ {};
    juce::AudioBuffer<float> pluginScratchBuffer_;
    juce::MidiBuffer pluginScratchMidi_;

    juce::SpinLock retiredLock_;
    std::vector<std::shared_ptr<juce::AudioPluginInstance>> retiredPlugins_;

    struct EditorWindowEntry
    {
        juce::String key;
        std::unique_ptr<PluginEditorWindow> window;
    };
    std::vector<EditorWindowEntry> editorWindows_;

    // Sample preview player state
    juce::SpinLock previewLock_;
    rokaj::dsp::SampleBufferPtr previewSample_;
    double previewPos_ = 0.0;
    std::atomic<bool> previewActive_ { false };
};

} // namespace rokaj::host
