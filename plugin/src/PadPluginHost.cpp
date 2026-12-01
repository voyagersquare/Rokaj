#include "PadPluginHost.h"
#include "ArpexAudioPlugin.h"
#include "FavoritesManager.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace rokaj::host
{

namespace
{
constexpr std::array<unsigned int, 16> kPadVirtualKeys {
    '1', '2', '3', '4',
    'Q', 'W', 'E', 'R',
    'A', 'S', 'D', 'F',
    'Z', 'X', 'C', 'V'
};

#if JUCE_WINDOWS
PadPluginHost* gActiveKeyboardHookHost = nullptr;
HHOOK gActiveKeyboardHook = nullptr;

LRESULT CALLBACK rokajPluginWindowKeyboardHookProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HC_ACTION && gActiveKeyboardHookHost != nullptr)
    {
        const auto flags = static_cast<std::uintptr_t>(lParam);
        const bool isKeyUp = (flags & (std::uintptr_t { 1 } << 31)) != 0;
        const bool wasDown = (flags & (std::uintptr_t { 1 } << 30)) != 0;

        if (gActiveKeyboardHookHost->handlePluginWindowVirtualKey(static_cast<unsigned int>(wParam), isKeyUp, wasDown))
            return 1;
    }
    return CallNextHookEx(gActiveKeyboardHook, nCode, wParam, lParam);
}
#endif

void collectVst3Candidates(
    const juce::File& root,
    juce::StringArray& outPaths,
    const juce::Thread& worker,
    int depth = 0)
{
    if (worker.threadShouldExit() || depth > 10 || !root.exists())
        return;

    if (root.getFileExtension().equalsIgnoreCase(".vst3"))
    {
        outPaths.addIfNotAlreadyThere(root.getFullPathName());
        return;
    }

    if (!root.isDirectory())
        return;

    for (const auto& entry : juce::RangedDirectoryIterator(root, false, "*", juce::File::findFilesAndDirectories))
    {
        if (worker.threadShouldExit())
            return;

        const auto child = entry.getFile();
        if (child.getFileName().startsWithChar('.'))
            continue;

        if (child.getFileExtension().equalsIgnoreCase(".vst3"))
        {
            outPaths.addIfNotAlreadyThere(child.getFullPathName());
        }
        else if (child.isDirectory() && !child.isSymbolicLink())
        {
            collectVst3Candidates(child, outPaths, worker, depth + 1);
        }
    }
}
} // namespace

class PadPluginHost::PluginEditorWindow final : public juce::DocumentWindow
{
public:
    PluginEditorWindow(
        const juce::String& title,
        std::shared_ptr<juce::AudioPluginInstance> instance,
        juce::AudioProcessorEditor* editor,
        std::function<void()> onClose)
        : DocumentWindow(title, juce::Colour(0xff18202a), DocumentWindow::closeButton)
        , instance_(std::move(instance))
        , onClose_(std::move(onClose))
    {
        setUsingNativeTitleBar(true);
        setContentOwned(editor, true);
        setResizable(editor->isResizable(), false);
        setAlwaysOnTop(true);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }

    ~PluginEditorWindow() override
    {
        if (auto* ed = dynamic_cast<juce::AudioProcessorEditor*>(getContentComponent()))
        {
            if (instance_)
                instance_->editorBeingDeleted(ed);
        }
        clearContentComponent();
    }

    void closeButtonPressed() override
    {
        setVisible(false);
        if (onClose_)
            onClose_();
    }

private:
    std::shared_ptr<juce::AudioPluginInstance> instance_;
    std::function<void()> onClose_;
};

class PadPluginHost::ScanWorkerThread final : public juce::Thread
{
public:
    ScanWorkerThread(PadPluginHost& owner, juce::FileSearchPath searchPaths)
        : Thread("RokajVst3Scanner")
        , owner_(owner)
        , searchPaths_(std::move(searchPaths))
    {
    }

    void run() override
    {
        const auto appDir = rokaj::io::FavoritesManager::getAppDataDirectory();
        const auto jobFile = appDir.getChildFile("scan_job.txt");
        const auto outXmlFile = appDir.getChildFile("scan_result.xml");

        const auto exeFile = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
#if JUCE_WINDOWS
        const auto scannerExe = exeFile.getSiblingFile("RokajScanner.exe");
#else
        const auto scannerExe = exeFile.getSiblingFile("RokajScanner");
#endif

        if (!scannerExe.existsAsFile())
        {
            {
                const juce::ScopedLock lock(owner_.knownPluginsLock_);
                owner_.scanStatus_ = "RokajScanner.exe not found next to Rokaj.exe";
            }
            owner_.scanning_.store(false, std::memory_order_release);
            owner_.notifyPluginListChangedAsync();
            return;
        }

        // Step 1: Pure filesystem discovery of .vst3 files/bundles (never loads any DLL in-process)
        {
            const juce::ScopedLock lock(owner_.knownPluginsLock_);
            owner_.scanStatus_ = "Searching VST3 folders...";
        }
        owner_.notifyPluginListChangedAsync();

        juce::StringArray allCandidates;
        for (int i = 0; i < searchPaths_.getNumPaths() && !threadShouldExit(); ++i)
            collectVst3Candidates(searchPaths_[i], allCandidates, *this, 0);

        // Filter out already-known and previously crashed/blacklisted files
        juce::StringArray pending;
        {
            const juce::ScopedLock lock(owner_.knownPluginsLock_);
            const auto existingTypes = owner_.knownPlugins_.getTypes();
            for (const auto& path : allCandidates)
            {
                if (owner_.blacklistedFiles_.contains(path, true))
                    continue;

                bool alreadyKnown = false;
                for (const auto& desc : existingTypes)
                {
                    if (desc.fileOrIdentifier.equalsIgnoreCase(path))
                    {
                        alreadyKnown = true;
                        break;
                    }
                }
                if (!alreadyKnown)
                    pending.add(path);
            }
        }

        if (pending.isEmpty())
        {
            const int totalKnown = owner_.getKnownPlugins().size();
            {
                const juce::ScopedLock lock(owner_.knownPluginsLock_);
                owner_.scanStatus_ = allCandidates.isEmpty()
                    ? "No .vst3 files found in selected folders"
                    : ("Up to date (" + juce::String(totalKnown) + " VST3 plugins)");
            }
            owner_.scanning_.store(false, std::memory_order_release);
            owner_.notifyPluginListChangedAsync();
            return;
        }

        int addedCount = 0;
        int skippedCount = 0;
        const int totalPending = pending.size();

        // Step 2: Probe each .vst3 plugin inside isolated child process RokajScanner.exe
        for (int i = 0; i < totalPending && !threadShouldExit(); ++i)
        {
            const juce::String& pluginPath = pending[i];
            const juce::String shortName = juce::File(pluginPath).getFileName();

            {
                const juce::ScopedLock lock(owner_.knownPluginsLock_);
                owner_.scanStatus_ = "Scanning " + juce::String(i + 1) + "/" + juce::String(totalPending) + ": " + shortName;
            }
            owner_.notifyPluginListChangedAsync();

            (void) outXmlFile.deleteFile();
            (void) jobFile.replaceWithText(pluginPath + "\n" + outXmlFile.getFullPathName() + "\n");

            juce::ChildProcess child;
            const juce::StringArray cmd { scannerExe.getFullPathName(), jobFile.getFullPathName() };
            bool launched = child.start(cmd, 0);
            bool succeeded = false;

            if (launched)
            {
                constexpr int kTimeoutMs = 12000;
                constexpr int kSliceMs = 40;
                int waitedMs = 0;

                while (child.isRunning() && waitedMs < kTimeoutMs)
                {
                    if (threadShouldExit())
                    {
                        child.kill();
                        break;
                    }
                    juce::Thread::sleep(kSliceMs);
                    waitedMs += kSliceMs;
                }

                if (threadShouldExit())
                    break;

                if (child.isRunning())
                {
                    // Plugin hung / timed out — kill ONLY the child worker and blacklist it
                    child.kill();
                    succeeded = false;
                }
                else if (child.getExitCode() == 0 && outXmlFile.existsAsFile())
                {
                    if (const auto xml = juce::parseXML(outXmlFile))
                    {
                        int foundInThisFile = 0;
                        {
                            const juce::ScopedLock lock(owner_.knownPluginsLock_);
                            for (const auto* childXml : xml->getChildIterator())
                            {
                                juce::PluginDescription desc;
                                if (desc.loadFromXml(*childXml))
                                {
                                    owner_.knownPlugins_.addType(desc);
                                    ++foundInThisFile;
                                    ++addedCount;
                                }
                            }
                        }

                        if (foundInThisFile > 0)
                        {
                            owner_.saveKnownPluginsToDisk();
                            owner_.notifyPluginListChangedAsync();
                        }
                        succeeded = true;
                    }
                }
            }

            if (!succeeded && !threadShouldExit())
            {
                ++skippedCount;
                {
                    const juce::ScopedLock lock(owner_.knownPluginsLock_);
                    owner_.blacklistedFiles_.addIfNotAlreadyThere(pluginPath);
                }
                owner_.saveBlacklistToDisk();
            }
        }

        (void) jobFile.deleteFile();
        (void) outXmlFile.deleteFile();
        owner_.saveKnownPluginsToDisk();

        const int totalKnown = owner_.getKnownPlugins().size();
        {
            const juce::ScopedLock lock(owner_.knownPluginsLock_);
            if (threadShouldExit())
            {
                owner_.scanStatus_ = "Scan stopped (" + juce::String(totalKnown) + " VST3 ready)";
            }
            else if (skippedCount > 0)
            {
                owner_.scanStatus_ = "Found " + juce::String(totalKnown) + " VST3 (" + juce::String(skippedCount) + " skipped)";
            }
            else
            {
                owner_.scanStatus_ = "Found " + juce::String(totalKnown) + " VST3 plugins";
            }
        }

        owner_.scanning_.store(false, std::memory_order_release);
        owner_.notifyPluginListChangedAsync();
    }

private:
    PadPluginHost& owner_;
    juce::FileSearchPath searchPaths_;
};

PadPluginHost::PadPluginHost()
{
    juce::addDefaultFormatsToManager(formatManager_);
    loadKnownPluginsFromDisk();
    loadBlacklistFromDisk();
    pluginScratchBuffer_.setSize(16, 2048, false, true, false);
}

PadPluginHost::~PadPluginHost()
{
    *aliveToken_ = false;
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

void PadPluginHost::notifyPluginListChangedAsync()
{
    std::weak_ptr<bool> weakAlive = aliveToken_;
    juce::MessageManager::callAsync([this, weakAlive] {
        if (auto token = weakAlive.lock())
        {
            if (*token && onPluginListChanged)
                onPluginListChanged();
        }
    });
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
        {
            if (auto* arpex = dynamic_cast<ArpexAudioPlugin*>(pad.instrument.get()))
                arpex->setBpm(bpm_);
            pad.instrument->prepareToPlay(sampleRate_, maxBlockSize_);
        }

        for (auto& slot : pad.slots)
        {
            if (slot.kind == FxSlotKind::BuiltIn)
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
            if (auto* arpex = dynamic_cast<ArpexAudioPlugin*>(pad.instrument.get()))
                arpex->setBpm(bpm_);
            for (auto& slot : pad.slots)
                slot.builtIn.setBpm(bpm_);
            pad.lock.exit();
        }
    }
}

void PadPluginHost::closeAllPluginWindows()
{
    editorWindows_.clear();
    uninstallKeyboardHook();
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
    {
        const juce::ScopedLock lock(knownPluginsLock_);
        knownPlugins_.recreateFromXml(*xml);
    }
}

void PadPluginHost::saveKnownPluginsToDisk() const
{
    std::unique_ptr<juce::XmlElement> xml;
    {
        const juce::ScopedLock lock(knownPluginsLock_);
        xml = knownPlugins_.createXml();
    }

    if (xml)
    {
        const auto file = rokaj::io::FavoritesManager::getAppDataDirectory().getChildFile("known_plugins.xml");
        (void) xml->writeTo(file);
    }
}

void PadPluginHost::loadBlacklistFromDisk()
{
    const auto file = rokaj::io::FavoritesManager::getAppDataDirectory().getChildFile("plugin_blacklist.txt");
    if (!file.existsAsFile())
        return;

    juce::StringArray lines;
    file.readLines(lines);
    lines.removeEmptyStrings(true);
    const juce::ScopedLock lock(knownPluginsLock_);
    blacklistedFiles_ = std::move(lines);
}

void PadPluginHost::saveBlacklistToDisk() const
{
    juce::String text;
    {
        const juce::ScopedLock lock(knownPluginsLock_);
        text = blacklistedFiles_.joinIntoString("\n");
    }
    const auto file = rokaj::io::FavoritesManager::getAppDataDirectory().getChildFile("plugin_blacklist.txt");
    (void) file.replaceWithText(text);
}

void PadPluginHost::clearPluginCacheAndBlacklist()
{
    stopScan();
    {
        const juce::ScopedLock lock(knownPluginsLock_);
        knownPlugins_.clear();
        blacklistedFiles_.clear();
        scanStatus_.clear();
    }
    const auto appDir = rokaj::io::FavoritesManager::getAppDataDirectory();
    (void) appDir.getChildFile("known_plugins.xml").deleteFile();
    (void) appDir.getChildFile("plugin_blacklist.txt").deleteFile();
    (void) appDir.getChildFile("scan_crash_guard.txt").deleteFile();
    notifyPluginListChangedAsync();
}

void PadPluginHost::startScan(const juce::FileSearchPath& customPaths, bool clearExisting)
{
    stopScan();

    if (clearExisting)
    {
        const juce::ScopedLock lock(knownPluginsLock_);
        knownPlugins_.clear();
        blacklistedFiles_.clear();
        const auto appDir = rokaj::io::FavoritesManager::getAppDataDirectory();
        (void) appDir.getChildFile("known_plugins.xml").deleteFile();
        (void) appDir.getChildFile("plugin_blacklist.txt").deleteFile();
    }

    juce::FileSearchPath targetPaths;
    if (customPaths.getNumPaths() > 0)
    {
        targetPaths = customPaths;
    }
    else
    {
        for (int i = 0; i < formatManager_.getNumFormats(); ++i)
        {
            if (auto* fmt = formatManager_.getFormat(i))
            {
                const auto defaults = fmt->getDefaultLocationsToSearch();
                for (int p = 0; p < defaults.getNumPaths(); ++p)
                    targetPaths.addIfNotAlreadyThere(defaults[p]);
            }
        }
#if JUCE_WINDOWS
        const juce::File altVst3("C:\\Program Files\\VST3");
        if (altVst3.isDirectory())
            targetPaths.addIfNotAlreadyThere(altVst3);
#endif
    }

    if (targetPaths.getNumPaths() == 0)
    {
        const juce::ScopedLock lock(knownPluginsLock_);
        scanStatus_ = "No VST3 folders configured";
        notifyPluginListChangedAsync();
        return;
    }

    {
        const juce::ScopedLock lock(knownPluginsLock_);
        scanStatus_ = "Starting safe VST3 scan...";
    }
    scanning_.store(true, std::memory_order_release);
    scanThread_ = std::make_unique<ScanWorkerThread>(*this, std::move(targetPaths));
    scanThread_->startThread(juce::Thread::Priority::normal);
}

void PadPluginHost::stopScan()
{
    if (scanThread_)
    {
        scanThread_->signalThreadShouldExit();
        scanThread_->stopThread(4000);
        scanThread_.reset();
    }
    scanning_.store(false, std::memory_order_release);
}

juce::String PadPluginHost::getScanStatusText() const
{
    const juce::ScopedLock lock(knownPluginsLock_);
    return scanStatus_;
}

juce::Array<juce::PluginDescription> PadPluginHost::getKnownPlugins() const
{
    const juce::ScopedLock lock(knownPluginsLock_);
    return knownPlugins_.getTypes();
}

std::optional<juce::PluginDescription> PadPluginHost::findPluginByIdentifier(const juce::String& id) const
{
    const juce::ScopedLock lock(knownPluginsLock_);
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
    bool active = (pad.instrument != nullptr && !pad.instrumentBypassed);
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

void PadPluginHost::installKeyboardHookIfNeeded()
{
#if JUCE_WINDOWS
    if (keyboardHookHandle_ != nullptr)
        return;

    gActiveKeyboardHookHost = this;
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD, &rokajPluginWindowKeyboardHookProc, nullptr, GetCurrentThreadId());
    if (hook != nullptr)
    {
        gActiveKeyboardHook = hook;
        keyboardHookHandle_ = static_cast<void*>(hook);
    }
    else
    {
        gActiveKeyboardHookHost = nullptr;
    }
#endif
}

void PadPluginHost::uninstallKeyboardHook()
{
#if JUCE_WINDOWS
    if (keyboardHookHandle_ != nullptr)
    {
        UnhookWindowsHookEx(static_cast<HHOOK>(keyboardHookHandle_));
        if (gActiveKeyboardHook == static_cast<HHOOK>(keyboardHookHandle_))
            gActiveKeyboardHook = nullptr;
        if (gActiveKeyboardHookHost == this)
            gActiveKeyboardHookHost = nullptr;
        keyboardHookHandle_ = nullptr;
    }
    pluginWindowHeldKeys_.fill(false);
#endif
}

bool PadPluginHost::handlePluginWindowVirtualKey(unsigned int vkCode, bool isKeyUp, bool wasDown)
{
#if JUCE_WINDOWS
    if (editorWindows_.empty())
        return false;

    const HWND fg = GetForegroundWindow();
    if (fg == nullptr)
        return false;

    bool pluginWindowActive = false;
    for (const auto& entry : editorWindows_)
    {
        if (entry.window && entry.window->isVisible())
        {
            if (auto* peer = entry.window->getPeer())
            {
                const auto hwnd = static_cast<HWND>(peer->getNativeHandle());
                if (hwnd != nullptr && (hwnd == fg || IsChild(hwnd, fg)))
                {
                    pluginWindowActive = true;
                    break;
                }
            }
        }
    }
    if (!pluginWindowActive)
        return false;

    // Never intercept if the user is typing in a text field (e.g., preset name or JUCE TextEditor)
    if (dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;

    if (const HWND focused = GetFocus())
    {
        wchar_t className[64] {};
        if (GetClassNameW(focused, className, 64) > 0)
        {
            if (juce::String(className).containsIgnoreCase("edit"))
                return false;
        }
    }

    // Do not steal Ctrl/Alt shortcuts (Ctrl+C, Alt+F4, etc.)
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0 || (GetKeyState(VK_MENU) & 0x8000) != 0)
        return false;

    // Spacebar toggles Play/Stop while tweaking VST3/Synth settings
    if (vkCode == VK_SPACE)
    {
        if (!isKeyUp && !wasDown && onPluginWindowPlayToggle)
            onPluginWindowPlayToggle();
        return true;
    }

    // When Piano Roll Musical Typing Keyboard is active, forward musical keys chromatically instead of pad hits
    if (onPluginWindowTypingKey && onPluginWindowTypingKey(vkCode, isKeyUp, wasDown))
        return true;

    // Forward all 16 pad trigger shortcuts (1-4, Q-R, A-F, Z-V) without stealing focus from the VST3 GUI
    for (std::size_t i = 0; i < kPadVirtualKeys.size(); ++i)
    {
        if (vkCode == kPadVirtualKeys[i])
        {
            if (!isKeyUp)
            {
                if (!wasDown)
                {
                    pluginWindowHeldKeys_[i] = true;
                    if (onPluginWindowPadKey)
                        onPluginWindowPadKey(i, true);
                }
            }
            else
            {
                pluginWindowHeldKeys_[i] = false;
                if (onPluginWindowPadKey)
                    onPluginWindowPadKey(i, false);
            }
            return true;
        }
    }
    return false;
#else
    juce::ignoreUnused(vkCode, isKeyUp, wasDown);
    return false;
#endif
}

void PadPluginHost::closeEditorWindowForKey(const juce::String& key)
{
    editorWindows_.erase(
        std::remove_if(editorWindows_.begin(), editorWindows_.end(), [&](const EditorWindowEntry& e) {
            return e.key == key;
        }),
        editorWindows_.end());

    if (editorWindows_.empty())
        uninstallKeyboardHook();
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
            installKeyboardHookIfNeeded();
            return;
        }
    }

    // Defensive cleanup in case an editor pointer was ever orphaned before this window opened
    if (auto* stale = instance->getActiveEditor())
        instance->editorBeingDeleted(stale);

    juce::AudioProcessorEditor* ed = instance->createEditorAndMakeActive();
    if (ed == nullptr)
        ed = new juce::GenericAudioProcessorEditor(*instance);

    std::weak_ptr<bool> weakAlive = aliveToken_;
    auto win = std::make_unique<PluginEditorWindow>(title, instance, ed, [this, key, weakAlive] {
        juce::MessageManager::callAsync([this, key, weakAlive] {
            if (auto token = weakAlive.lock())
            {
                if (*token)
                {
                    for (const auto& e : editorWindows_)
                    {
                        if (e.key == key && e.window && e.window->isVisible())
                            return; // Window was re-opened before async close ran
                    }
                    closeEditorWindowForKey(key);
                }
            }
        });
    });
    editorWindows_.push_back(EditorWindowEntry { .key = key, .window = std::move(win) });
    installKeyboardHookIfNeeded();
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
        if (type != rokaj::dsp::BuiltInFxType::None)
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

    std::unique_ptr<juce::AudioPluginInstance> rawInstance;
    try
    {
        rawInstance = formatManager_.createPluginInstance(desc, sampleRate_, maxBlockSize_, outError);
    }
    catch (...)
    {
        outError = "Plugin threw an exception on load";
        return false;
    }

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

bool PadPluginHost::loadBuiltInArpexToPad(std::size_t padIndex, int initialPresetIndex)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return false;

    auto instance = std::make_shared<ArpexAudioPlugin>(initialPresetIndex);
    instance->setBpm(bpm_);
    instance->enableAllBuses();
    instance->prepareToPlay(sampleRate_, maxBlockSize_);

    const juce::String winKey = "inst_" + juce::String(static_cast<int>(padIndex));
    closeEditorWindowForKey(winKey);

    std::shared_ptr<juce::AudioPluginInstance> oldInst;
    {
        auto& pad = pads_[padIndex];
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        oldInst = std::move(pad.instrument);
        pad.instrument = std::move(instance);
        pad.instrumentName = "Arpex";
        pad.instrumentId = kArpexBuiltInId;
        pad.instrumentBypassed = false;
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

bool PadPluginHost::loadVst3InstrumentToPad(
    std::size_t padIndex,
    const juce::PluginDescription& desc,
    juce::String& outError)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return false;

    std::unique_ptr<juce::AudioPluginInstance> rawInstance;
    try
    {
        rawInstance = formatManager_.createPluginInstance(desc, sampleRate_, maxBlockSize_, outError);
    }
    catch (...)
    {
        outError = "Plugin threw an exception on load";
        return false;
    }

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
        pad.instrumentBypassed = false;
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

void PadPluginHost::setPadInstrumentBypassed(std::size_t padIndex, bool bypassed)
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return;

    auto& pad = pads_[padIndex];
    const juce::SpinLock::ScopedLockType lock(pad.lock);
    pad.instrumentBypassed = bypassed;
    if (bypassed)
        pad.midiQueue.push(PadMidiMsg { .isNoteOn = false, .noteNumber = -1, .velocity = 0.0f });
    refreshPadActiveFlag(padIndex);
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
        pad.instrumentBypassed = false;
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
    bool isBuiltIn = false;
    {
        auto& pad = pads_[padIndex];
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        instance = pad.instrument;
        name = pad.instrumentName;
        isBuiltIn = (pad.instrumentId == kArpexBuiltInId);
    }

    if (instance)
    {
        const char bankChar = static_cast<char>('A' + (padIndex / rokaj::dsp::kPadsPerBank));
        const int local = static_cast<int>((padIndex % rokaj::dsp::kPadsPerBank) + 1);
        const juce::String key = "inst_" + juce::String(static_cast<int>(padIndex));
        const juce::String kindTag = isBuiltIn ? "SYNTH: " : "VSTi: ";
        const juce::String title = juce::String::charToString(static_cast<juce::juce_wchar>(bankChar))
            + juce::String(local) + " · " + kindTag + name;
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
    info.bypassed = pad.instrumentBypassed;
    info.isBuiltIn = (pad.instrumentId == kArpexBuiltInId);
    info.name = pad.instrumentName;
    info.pluginId = pad.instrumentId;
    return info;
}

juce::var PadPluginHost::exportPadArpexState(std::size_t padIndex) const
{
    if (padIndex >= rokaj::dsp::kTotalPads)
        return {};

    std::shared_ptr<juce::AudioPluginInstance> instance;
    {
        auto& pad = const_cast<PadRackRuntime&>(pads_[padIndex]);
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        instance = pad.instrument;
    }

    if (auto* arpex = dynamic_cast<ArpexAudioPlugin*>(instance.get()))
        return arpex->toJsonVar();

    return {};
}

bool PadPluginHost::restorePadArpexState(std::size_t padIndex, const juce::var& state)
{
    if (padIndex >= rokaj::dsp::kTotalPads || state.isVoid() || state.isUndefined())
        return false;

    if (!loadBuiltInArpexToPad(padIndex, -1))
        return false;

    std::shared_ptr<juce::AudioPluginInstance> instance;
    {
        auto& pad = pads_[padIndex];
        const juce::SpinLock::ScopedLockType lock(pad.lock);
        instance = pad.instrument;
    }

    if (auto* arpex = dynamic_cast<ArpexAudioPlugin*>(instance.get()))
        return arpex->fromJsonVar(state);

    return false;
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
    std::swap(pads_[padA].instrumentBypassed, pads_[padB].instrumentBypassed);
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

void PadPluginHost::sendAllNotesOffToInstruments() noexcept
{
    for (auto& pad : pads_)
    {
        if (pad.hasActiveProcessing.load(std::memory_order_acquire))
            (void) pad.midiQueue.push(PadMidiMsg { .isNoteOn = false, .noteNumber = -1, .velocity = 0.0f });
    }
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

    // 1. Hosted VST3 Instrument on Slot 1 (renders into scratch & adds to pad buffer)
    if (pad.instrument && !pad.instrumentBypassed)
    {
        pluginScratchMidi_.clear();
        PadMidiMsg msg {};
        while (pad.midiQueue.pop(msg))
        {
            if (msg.noteNumber < 0)
            {
                pluginScratchMidi_.addEvent(juce::MidiMessage::allNotesOff(1), 0);
            }
            else if (msg.isNoteOn)
            {
                pluginScratchMidi_.addEvent(juce::MidiMessage::noteOn(1, msg.noteNumber, msg.velocity), 0);
            }
            else
            {
                pluginScratchMidi_.addEvent(juce::MidiMessage::noteOff(1, msg.noteNumber), 0);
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

    // 2. Per-pad 7 FX Insert Slots (FX 1 -> FX 7)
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
