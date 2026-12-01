#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone

#include "BinaryData.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "ui/RokajLookAndFeel.h"

#include <algorithm>
#include <cmath>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include <memory>
#include <vector>

namespace
{

juce::Image loadRokajEmblemImage()
{
    return juce::ImageCache::getFromMemory(BinaryData::rokaj_icon_png, BinaryData::rokaj_icon_pngSize);
}

juce::Image loadRokajWordmarkImage()
{
    return juce::ImageCache::getFromMemory(BinaryData::rokaj_wordmark_png, BinaryData::rokaj_wordmark_pngSize);
}

// Frameless dark-studio Splash Screen featuring the circular ROKAJ emblem
class RokajSplashScreen final : public juce::Component,
                                private juce::Timer
{
public:
    explicit RokajSplashScreen(std::function<void()> onFinishedIn)
        : emblem_(loadRokajEmblemImage())
        , onFinished_(std::move(onFinishedIn))
        , startTimeMs_(juce::Time::getMillisecondCounterHiRes())
    {
        setOpaque(false);
        setAlwaysOnTop(true);
        setSize(460, 520);

        if (const auto* disp = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            setCentrePosition(disp->userBounds.getCentre().roundToInt());

        addToDesktop(juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowHasDropShadow);
        setVisible(true);
        toFront(false);
        startTimerHz(60);
    }

    ~RokajSplashScreen() override
    {
        stopTimer();
        removeFromDesktop();
    }

    void markAppReady()
    {
        appReady_ = true;
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        if (appReady_ && !fadingOut_)
            beginFadeOut();
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(6.0f);

        // Sleek dark-navy rounded card with crisp amber/steel border
        const juce::ColourGradient bgGrad(
            juce::Colour(0xff141c2b), bounds.getX(), bounds.getY(),
            juce::Colour(0xff090d14), bounds.getX(), bounds.getBottom(),
            false);
        g.setGradientFill(bgGrad);
        g.fillRoundedRectangle(bounds, 18.0f);

        // Warm radial orange/navy studio glow behind circular emblem
        const juce::Point<float> emblemCenter(bounds.getCentreX(), bounds.getY() + 196.0f);
        juce::ColourGradient glowGrad(
            juce::Colour(0x66ff8800), emblemCenter.x, emblemCenter.y,
            juce::Colour(0x00090d14), emblemCenter.x, emblemCenter.y - 195.0f,
            true);
        g.setGradientFill(glowGrad);
        g.fillRoundedRectangle(bounds.reduced(2.0f), 16.0f);

        // Crisp metallic outer frame
        g.setColour(rokaj::ui::colours::accent.withAlpha(0.65f));
        g.drawRoundedRectangle(bounds.reduced(0.75f), 18.0f, 1.5f);
        g.setColour(juce::Colours::white.withAlpha(0.14f));
        g.drawRoundedRectangle(bounds.reduced(2.5f), 16.5f, 1.0f);

        // High-res circular ROKAJ fist emblem
        if (emblem_.isValid())
        {
            const float emblemSize = 336.0f;
            const juce::Rectangle<float> emblemRect(
                emblemCenter.x - emblemSize * 0.5f,
                emblemCenter.y - emblemSize * 0.5f,
                emblemSize,
                emblemSize);
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g.drawImage(emblem_, emblemRect, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
        }

        // Subtitle & Version
        const float textTop = bounds.getY() + 382.0f;
        g.setColour(rokaj::ui::colours::textPrimary);
        g.setFont(juce::Font(juce::FontOptions(14.5f, juce::Font::bold)));
        g.drawText(
            juce::String::fromUTF8("SAMPLER  \xc2\xb7  SEQUENCER  \xc2\xb7  ARPEX SYNTH"),
            static_cast<int>(bounds.getX() + 16.0f),
            static_cast<int>(textTop),
            static_cast<int>(bounds.getWidth() - 32.0f),
            22,
            juce::Justification::centred);

        g.setColour(rokaj::ui::colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(11.5f)));
        g.drawText(
            "Version " + juce::String(JucePlugin_VersionString) + juce::String::fromUTF8("  \xc2\xb7  Windows 11 x64  \xc2\xb7  VoyagerSquare"),
            static_cast<int>(bounds.getX() + 16.0f),
            static_cast<int>(textTop + 22.0f),
            static_cast<int>(bounds.getWidth() - 32.0f),
            18,
            juce::Justification::centred);

        // Animated progress bar at bottom
        const juce::Rectangle<float> barBg(bounds.getX() + 42.0f, bounds.getBottom() - 52.0f, bounds.getWidth() - 84.0f, 8.0f);
        g.setColour(juce::Colour(0xff1e293b));
        g.fillRoundedRectangle(barBg, 4.0f);

        const float fillW = std::max(8.0f, barBg.getWidth() * std::clamp(progress_, 0.0f, 1.0f));
        const juce::ColourGradient barGrad(
            juce::Colour(0xffff8a00), barBg.getX(), barBg.getY(),
            rokaj::ui::colours::accentBright, barBg.getX() + fillW, barBg.getY(),
            false);
        g.setGradientFill(barGrad);
        g.fillRoundedRectangle(barBg.getX(), barBg.getY(), fillW, barBg.getHeight(), 4.0f);

        juce::String status = "Initializing Audio & MIDI Engine...";
        if (progress_ >= 0.85f)
            status = "Ready — Let's Rokaj!";
        else if (progress_ >= 0.45f)
            status = "Loading Arpex Synth & Factory Presets...";

        g.setColour(rokaj::ui::colours::textMuted.withAlpha(0.9f));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(
            status,
            static_cast<int>(barBg.getX()),
            static_cast<int>(barBg.getBottom() + 7.0f),
            static_cast<int>(barBg.getWidth()),
            16,
            juce::Justification::centred);
    }

private:
    void beginFadeOut()
    {
        fadingOut_ = true;
        fadeStartMs_ = juce::Time::getMillisecondCounterHiRes();
    }

    void timerCallback() override
    {
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        const double elapsedMs = nowMs - startTimeMs_;

        if (!fadingOut_)
        {
            constexpr double kMinDisplayMs = 1550.0;
            const float target = appReady_
                ? std::min(1.0f, static_cast<float>(elapsedMs / kMinDisplayMs))
                : std::min(0.82f, static_cast<float>(elapsedMs / 1800.0));
            progress_ = std::max(progress_, target);
            repaint();

            if (appReady_ && elapsedMs >= kMinDisplayMs)
                beginFadeOut();
        }
        else
        {
            constexpr double kFadeMs = 260.0;
            const double fadeElapsed = nowMs - fadeStartMs_;
            const float alpha = std::clamp(1.0f - static_cast<float>(fadeElapsed / kFadeMs), 0.0f, 1.0f);
            setAlpha(alpha);
            if (fadeElapsed >= kFadeMs)
            {
                stopTimer();
                setVisible(false);
                if (onFinished_)
                {
                    auto cb = std::move(onFinished_);
                    cb();
                }
            }
        }
    }

    juce::Image emblem_;
    std::function<void()> onFinished_;
    double startTimeMs_ = 0.0;
    double fadeStartMs_ = 0.0;
    float progress_ = 0.05f;
    bool appReady_ = false;
    bool fadingOut_ = false;
};

class ExitPromptComponent final : public juce::Component
{
public:
    std::function<void()> onYes;
    std::function<void()> onNo;
    std::function<void()> onCancel;

    ExitPromptComponent()
    {
        questionLabel_.setText(
            juce::String::fromUTF8("Da li \xc5\xbe" "elite spremiti project?"),
            juce::dontSendNotification);
        questionLabel_.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
        questionLabel_.setColour(juce::Label::textColourId, rokaj::ui::colours::textPrimary);
        questionLabel_.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(questionLabel_);

        yesBtn_.setColour(juce::TextButton::buttonColourId, rokaj::ui::colours::accentBright);
        yesBtn_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentBright);
        yesBtn_.onClick = [this] {
            if (onYes) onYes();
        };

        noBtn_.setColour(juce::TextButton::buttonColourId, rokaj::ui::colours::accentRed.darker(0.25f));
        noBtn_.onClick = [this] {
            if (onNo) onNo();
        };

        cancelBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff343c47));
        cancelBtn_.onClick = [this] {
            if (onCancel) onCancel();
        };

        addAndMakeVisible(yesBtn_);
        addAndMakeVisible(noBtn_);
        addAndMakeVisible(cancelBtn_);

        setSize(420, 142);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(rokaj::ui::colours::bgPanel);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(18, 16);
        questionLabel_.setBounds(area.removeFromTop(54));
        area.removeFromTop(14);

        auto btnRow = area.removeFromBottom(36);
        const int gap = 10;
        const int btnW = (btnRow.getWidth() - gap * 2) / 3;
        yesBtn_.setBounds(btnRow.removeFromLeft(btnW));
        btnRow.removeFromLeft(gap);
        noBtn_.setBounds(btnRow.removeFromLeft(btnW));
        btnRow.removeFromLeft(gap);
        cancelBtn_.setBounds(btnRow);
    }

private:
    juce::Label questionLabel_;
    juce::TextButton yesBtn_ { "YES" };
    juce::TextButton noBtn_ { "NO" };
    juce::TextButton cancelBtn_ { "CANCEL" };
};

// Dedicated Audio Settings dialog (File -> Audio Settings...)
class AudioSettingsPanel final : public juce::Component
{
public:
    explicit AudioSettingsPanel(juce::StandalonePluginHolder& holder)
        : holder_(holder)
        , selector_(
              holder.deviceManager,
              0,
              std::max(2, holder.getNumInputChannels()),
              0,
              std::max(2, holder.getNumOutputChannels()),
              false, // MIDI inputs have their own dedicated File -> MIDI Settings... dialog
              false, // MIDI outputs are in File -> MIDI Settings...
              true,
              false)
    {
        setOpaque(true);
        addAndMakeVisible(selector_);

        if (holder_.getProcessorHasPotentialFeedbackLoop())
        {
            muteInputToggle_.setButtonText("Mute audio input (prevent feedback loop)");
            muteInputToggle_.setClickingTogglesState(true);
            muteInputToggle_.getToggleStateValue().referTo(holder_.getMuteInputValue());
            muteInputToggle_.setColour(juce::ToggleButton::textColourId, rokaj::ui::colours::textPrimary);
            muteInputToggle_.setColour(juce::ToggleButton::tickColourId, rokaj::ui::colours::accentBright);
            addAndMakeVisible(muteInputToggle_);
        }

        setSize(520, 440);
    }

    ~AudioSettingsPanel() override
    {
        holder_.saveAudioDeviceState();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(rokaj::ui::colours::bgPanel);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(12);
        if (muteInputToggle_.isVisible())
        {
            muteInputToggle_.setBounds(r.removeFromBottom(28));
            r.removeFromBottom(6);
        }
        selector_.setBounds(r);
    }

private:
    juce::StandalonePluginHolder& holder_;
    juce::AudioDeviceSelectorComponent selector_;
    juce::ToggleButton muteInputToggle_;
};

// Dedicated MIDI Settings dialog (File -> MIDI Settings...)
class MidiSettingsPanel final : public juce::Component
{
public:
    MidiSettingsPanel(juce::StandalonePluginHolder& holder, RokajAudioProcessor* proc)
        : holder_(holder)
        , processor_(proc)
    {
        setOpaque(true);

        inputsTitle_.setText("Active MIDI Inputs", juce::dontSendNotification);
        inputsTitle_.setFont(juce::Font(juce::FontOptions(14.5f, juce::Font::bold)));
        inputsTitle_.setColour(juce::Label::textColourId, rokaj::ui::colours::accentBright);
        addAndMakeVisible(inputsTitle_);

        refreshBtn_.setTooltip("Rescan connected USB / virtual MIDI controllers");
        refreshBtn_.onClick = [this] { rebuildDeviceLists(); };
        addAndMakeVisible(refreshBtn_);

        inputsViewport_.setViewedComponent(&inputsListContainer_, false);
        inputsViewport_.setScrollBarsShown(true, false);
        addAndMakeVisible(inputsViewport_);

        outputLabel_.setText("Default MIDI Output:", juce::dontSendNotification);
        outputLabel_.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        outputLabel_.setColour(juce::Label::textColourId, rokaj::ui::colours::textPrimary);
        addAndMakeVisible(outputLabel_);

        outputCombo_.onChange = [this] {
            if (suppressCallbacks_)
                return;
            const int id = outputCombo_.getSelectedId();
            if (id <= 1)
            {
                holder_.deviceManager.setDefaultMidiOutputDevice({});
            }
            else if (id - 2 < static_cast<int>(midiOutputs_.size()))
            {
                holder_.deviceManager.setDefaultMidiOutputDevice(midiOutputs_[static_cast<std::size_t>(id - 2)].identifier);
            }
            holder_.saveAudioDeviceState();
        };
        addAndMakeVisible(outputCombo_);

        if (processor_ != nullptr)
        {
            chromaticToggle_.setButtonText("Route MIDI keyboard chromatically to selected pad (MIDI -> KEYS)");
            chromaticToggle_.setToggleState(processor_->isChromaticMode(), juce::dontSendNotification);
            chromaticToggle_.setColour(juce::ToggleButton::textColourId, rokaj::ui::colours::textPrimary);
            chromaticToggle_.setColour(juce::ToggleButton::tickColourId, rokaj::ui::colours::accentBright);
            chromaticToggle_.onClick = [this] {
                if (processor_ != nullptr)
                    processor_->setChromaticMode(chromaticToggle_.getToggleState());
            };
            addAndMakeVisible(chromaticToggle_);
        }

        rebuildDeviceLists();
        setSize(480, 360);
    }

    ~MidiSettingsPanel() override
    {
        holder_.saveAudioDeviceState();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(rokaj::ui::colours::bgPanel);

        const auto box = inputsViewport_.getBounds().toFloat().expanded(1.0f);
        g.setColour(rokaj::ui::colours::bgDark);
        g.fillRoundedRectangle(box, 5.0f);
        g.setColour(rokaj::ui::colours::border);
        g.drawRoundedRectangle(box, 5.0f, 1.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(16);

        auto topRow = r.removeFromTop(28);
        refreshBtn_.setBounds(topRow.removeFromRight(112));
        topRow.removeFromRight(8);
        inputsTitle_.setBounds(topRow);

        r.removeFromTop(8);

        if (chromaticToggle_.isVisible())
        {
            chromaticToggle_.setBounds(r.removeFromBottom(28));
            r.removeFromBottom(8);
        }

        auto outRow = r.removeFromBottom(28);
        outputLabel_.setBounds(outRow.removeFromLeft(148));
        outRow.removeFromLeft(6);
        outputCombo_.setBounds(outRow);

        r.removeFromBottom(12);
        inputsViewport_.setBounds(r);
        layoutInputRows();
    }

private:
    void rebuildDeviceLists()
    {
        suppressCallbacks_ = true;

        inputToggles_.clear();
        inputsListContainer_.removeAllChildren();
        emptyInputsLabel_.reset();

        const auto inputs = juce::MidiInput::getAvailableDevices();
        if (inputs.isEmpty())
        {
            emptyInputsLabel_ = std::make_unique<juce::Label>("emptyMidi", "No MIDI input devices detected. Connect a MIDI controller and click Refresh.");
            emptyInputsLabel_->setColour(juce::Label::textColourId, rokaj::ui::colours::textMuted);
            emptyInputsLabel_->setJustificationType(juce::Justification::centred);
            inputsListContainer_.addAndMakeVisible(*emptyInputsLabel_);
        }
        else
        {
            for (const auto& dev : inputs)
            {
                auto tb = std::make_unique<juce::ToggleButton>(dev.name);
                tb->setToggleState(holder_.deviceManager.isMidiInputDeviceEnabled(dev.identifier), juce::dontSendNotification);
                tb->setColour(juce::ToggleButton::textColourId, rokaj::ui::colours::textPrimary);
                tb->setColour(juce::ToggleButton::tickColourId, rokaj::ui::colours::accentBright);
                const juce::String devId = dev.identifier;
                auto* rawTb = tb.get();
                tb->onClick = [this, devId, rawTb] {
                    holder_.deviceManager.setMidiInputDeviceEnabled(devId, rawTb->getToggleState());
                    holder_.saveAudioDeviceState();
                };
                inputsListContainer_.addAndMakeVisible(*tb);
                inputToggles_.push_back(std::move(tb));
            }
        }

        // Populate MIDI output dropdown
        outputCombo_.clear(juce::dontSendNotification);
        outputCombo_.addItem("(None)", 1);
        midiOutputs_.clear();
        const auto currentOut = holder_.deviceManager.getDefaultMidiOutputIdentifier();
        int selectedId = 1;
        for (const auto& dev : juce::MidiOutput::getAvailableDevices())
        {
            midiOutputs_.push_back(dev);
            const int itemId = static_cast<int>(midiOutputs_.size()) + 1;
            outputCombo_.addItem(dev.name, itemId);
            if (dev.identifier == currentOut)
                selectedId = itemId;
        }
        outputCombo_.setSelectedId(selectedId, juce::dontSendNotification);

        suppressCallbacks_ = false;
        layoutInputRows();
        repaint();
    }

    void layoutInputRows()
    {
        const int vpW = std::max(100, inputsViewport_.getMaximumVisibleWidth());
        constexpr int rowH = 30;
        if (emptyInputsLabel_)
        {
            const int h = std::max(60, inputsViewport_.getHeight());
            inputsListContainer_.setSize(vpW, h);
            emptyInputsLabel_->setBounds(8, 0, vpW - 16, h);
            return;
        }

        const int totalH = std::max(inputsViewport_.getHeight(), static_cast<int>(inputToggles_.size()) * rowH + 12);
        inputsListContainer_.setSize(vpW, totalH);
        int y = 6;
        for (auto& tb : inputToggles_)
        {
            tb->setBounds(10, y, vpW - 20, rowH - 2);
            y += rowH;
        }
    }

    juce::StandalonePluginHolder& holder_;
    RokajAudioProcessor* processor_ = nullptr;
    bool suppressCallbacks_ = false;

    juce::Label inputsTitle_;
    juce::TextButton refreshBtn_ { "Refresh" };
    juce::Viewport inputsViewport_;
    juce::Component inputsListContainer_;
    std::vector<std::unique_ptr<juce::ToggleButton>> inputToggles_;
    std::unique_ptr<juce::Label> emptyInputsLabel_;

    juce::Label outputLabel_;
    juce::ComboBox outputCombo_;
    std::vector<juce::MidiDeviceInfo> midiOutputs_;
    juce::ToggleButton chromaticToggle_;
};

class RokajStandaloneWindow final : public juce::DocumentWindow,
                                    private juce::MenuBarModel
{
public:
    RokajStandaloneWindow(
        const juce::String& title,
        juce::Colour backgroundColour,
        std::unique_ptr<juce::StandalonePluginHolder> pluginHolderIn,
        std::function<void()> onRequestExitIn)
        : DocumentWindow(title, backgroundColour,
                         DocumentWindow::minimiseButton | DocumentWindow::maximiseButton | DocumentWindow::closeButton)
        , pluginHolder(std::move(pluginHolderIn))
        , onRequestExit_(std::move(onRequestExitIn))
    {
        windowLookAndFeel_.setTitleBarWordmark(loadRokajWordmarkImage());
        setLookAndFeel(&windowLookAndFeel_);
        setUsingNativeTitleBar(false);
        setTitleBarHeight(30);
        if (const auto icon = loadRokajEmblemImage(); icon.isValid())
            setIcon(icon);
        setTitleBarButtonsRequired(
            juce::DocumentWindow::minimiseButton
                | juce::DocumentWindow::maximiseButton
                | juce::DocumentWindow::closeButton,
            false);

        // Standard top File menu bar right below the window title bar (replaces JUCE Options & muted-input banner)
        setMenuBar(this, 26);
        if (auto* mb = getMenuBarComponent())
            mb->setWantsKeyboardFocus(false);

        setResizeLimits(1240, 760, 4096, 2560);

        int desiredW = 1630;
        int desiredH = 950;
        if (pluginHolder != nullptr && pluginHolder->processor != nullptr)
        {
            juce::AudioProcessorEditor* ed = pluginHolder->processor->hasEditor()
                ? pluginHolder->processor->createEditorAndMakeActive()
                : new juce::GenericAudioProcessorEditor(*pluginHolder->processor);

            if (ed != nullptr)
            {
                if (ed->getWidth() >= 1240 && ed->getHeight() >= 760)
                {
                    desiredW = ed->getWidth();
                    desiredH = ed->getHeight();
                }
                setContentOwned(ed, true);
            }
        }

        setResizable(true, true);
        setContentComponentSize(desiredW, desiredH);

        bool restoredPos = false;
        if (pluginHolder != nullptr && pluginHolder->settings != nullptr)
        {
            const int savedX = pluginHolder->settings->getIntValue("windowX", -100000);
            const int savedY = pluginHolder->settings->getIntValue("windowY", -100000);
            if (savedX > -50000 && savedY > -50000)
            {
                const auto totalArea = juce::Desktop::getInstance().getDisplays().getTotalBounds(true);
                const int clampedX = std::clamp(savedX, totalArea.getX(), std::max(totalArea.getX(), totalArea.getRight() - 200));
                const int clampedY = std::clamp(savedY, totalArea.getY(), std::max(totalArea.getY(), totalArea.getBottom() - 120));
                setTopLeftPosition(clampedX, clampedY);
                restoredPos = true;
            }
        }
        if (!restoredPos)
            centreWithSize(getWidth(), getHeight());
    }

    ~RokajStandaloneWindow() override
    {
        closeDialogWindow(audioSettingsWindow_);
        closeDialogWindow(midiSettingsWindow_);

        setMenuBar(nullptr);

        if (pluginHolder != nullptr)
        {
            if (auto* props = pluginHolder->settings.get())
            {
                props->setValue("windowX", getX());
                props->setValue("windowY", getY());
            }

            pluginHolder->stopPlaying();

            if (auto* ed = dynamic_cast<juce::AudioProcessorEditor*>(getContentComponent()))
            {
                if (pluginHolder->processor != nullptr)
                    pluginHolder->processor->editorBeingDeleted(ed);
            }
        }

        clearContentComponent();
        setLookAndFeel(nullptr);
        pluginHolder = nullptr;
    }

    void closeButtonPressed() override
    {
        if (onRequestExit_)
            onRequestExit_();
        else
            juce::JUCEApplicationBase::quit();
    }

    RokajAudioProcessorEditor* getRokajEditor() const noexcept
    {
        return dynamic_cast<RokajAudioProcessorEditor*>(getContentComponent());
    }

    RokajAudioProcessor* getRokajProcessor() const noexcept
    {
        if (pluginHolder != nullptr)
            return dynamic_cast<RokajAudioProcessor*>(pluginHolder->processor.get());
        return nullptr;
    }

    std::unique_ptr<juce::StandalonePluginHolder> pluginHolder;

private:
    enum FileMenuIds
    {
        kFileNew = 1,
        kFileLoad = 2,
        kFileSave = 3,
        kFileExport = 4,
        kFileAudioSettings = 5,
        kFileMidiSettings = 6,
        kFileQuit = 7
    };

    juce::StringArray getMenuBarNames() override
    {
        return { "File" };
    }

    juce::PopupMenu getMenuForIndex(int menuIndex, const juce::String&) override
    {
        juce::PopupMenu menu;
        if (menuIndex == 0)
        {
            auto addWithShortcut = [&](int id, const juce::String& label, const juce::String& shortcut = {}) {
                juce::PopupMenu::Item item(label);
                item.itemID = id;
                if (shortcut.isNotEmpty())
                    item.shortcutKeyDescription = shortcut;
                menu.addItem(item);
            };

            addWithShortcut(kFileNew, "New", "Ctrl+N");
            addWithShortcut(kFileLoad, "Load...", "Ctrl+O");
            addWithShortcut(kFileSave, "Save...", "Ctrl+S");
            menu.addSeparator();
            addWithShortcut(kFileExport, "Export Audio (WAV / MP3)...");
            menu.addSeparator();
            addWithShortcut(kFileAudioSettings, "Audio Settings...");
            addWithShortcut(kFileMidiSettings, "MIDI Settings...");
            menu.addSeparator();
            addWithShortcut(kFileQuit, "Quit", "Alt+F4");
        }
        return menu;
    }

    void menuItemSelected(int menuItemID, int) override
    {
        switch (menuItemID)
        {
            case kFileNew:
                if (auto* ed = getRokajEditor())
                    ed->triggerNewProject();
                break;

            case kFileLoad:
                if (auto* ed = getRokajEditor())
                    ed->openLoadProjectDialog();
                break;

            case kFileSave:
                if (auto* ed = getRokajEditor())
                    ed->openSaveProjectDialog();
                break;

            case kFileExport:
                if (auto* ed = getRokajEditor())
                    ed->showExportMenu();
                break;

            case kFileAudioSettings:
                showAudioSettingsDialog();
                break;

            case kFileMidiSettings:
                showMidiSettingsDialog();
                break;

            case kFileQuit:
                if (onRequestExit_)
                    onRequestExit_();
                else
                    juce::JUCEApplicationBase::quit();
                break;

            default:
                break;
        }
    }

    static void closeDialogWindow(juce::Component::SafePointer<juce::DialogWindow>& win)
    {
        if (win != nullptr)
        {
            win->setLookAndFeel(nullptr);
            if (auto* c = win->getContentComponent())
                c->setLookAndFeel(nullptr);
            win->exitModalState(0);
            delete win.getComponent();
            win = nullptr;
        }
    }

    void showAudioSettingsDialog()
    {
        if (pluginHolder == nullptr)
            return;

        if (audioSettingsWindow_ != nullptr)
        {
            audioSettingsWindow_->toFront(true);
            return;
        }

        auto panel = std::make_unique<AudioSettingsPanel>(*pluginHolder);
        panel->setLookAndFeel(&windowLookAndFeel_);

        juce::DialogWindow::LaunchOptions opts;
        opts.dialogTitle = "Rokaj - Audio Settings";
        opts.dialogBackgroundColour = rokaj::ui::colours::bgPanel;
        opts.content.setOwned(panel.release());
        opts.componentToCentreAround = this;
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = false;
        opts.resizable = true;

        if (auto* dw = opts.launchAsync())
        {
            dw->setLookAndFeel(&windowLookAndFeel_);
            audioSettingsWindow_ = dw;
        }
    }

    void showMidiSettingsDialog()
    {
        if (pluginHolder == nullptr)
            return;

        if (midiSettingsWindow_ != nullptr)
        {
            midiSettingsWindow_->toFront(true);
            return;
        }

        auto panel = std::make_unique<MidiSettingsPanel>(*pluginHolder, getRokajProcessor());
        panel->setLookAndFeel(&windowLookAndFeel_);

        juce::DialogWindow::LaunchOptions opts;
        opts.dialogTitle = "Rokaj - MIDI Settings";
        opts.dialogBackgroundColour = rokaj::ui::colours::bgPanel;
        opts.content.setOwned(panel.release());
        opts.componentToCentreAround = this;
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = false;
        opts.resizable = true;

        if (auto* dw = opts.launchAsync())
        {
            dw->setLookAndFeel(&windowLookAndFeel_);
            midiSettingsWindow_ = dw;
        }
    }

    rokaj::ui::RokajLookAndFeel windowLookAndFeel_;
    std::function<void()> onRequestExit_;
    juce::Component::SafePointer<juce::DialogWindow> audioSettingsWindow_;
    juce::Component::SafePointer<juce::DialogWindow> midiSettingsWindow_;
};

class RokajStandaloneApp final : public juce::JUCEApplication
{
public:
    RokajStandaloneApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = juce::CharPointer_UTF8(JucePlugin_Name);
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName = "~/.config";
       #else
        options.folderName = "";
       #endif
        appProperties_.setStorageParameters(options);
    }

    const juce::String getApplicationName() override { return juce::CharPointer_UTF8(JucePlugin_Name); }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override { return true; }
    void anotherInstanceStarted(const juce::String&) override {}

    void initialise(const juce::String& commandLine) override
    {
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
            return;

        // Show splash screen immediately so the user sees the ROKAJ emblem right away
        splashScreen_ = std::make_unique<RokajSplashScreen>([this] {
            splashScreen_.reset();
            if (mainWindow_ != nullptr)
            {
                mainWindow_->setVisible(true);
                mainWindow_->toFront(true);
            }
        });

        // Defer audio/UI init to the next message tick so the splash paints its very first frame immediately
        juce::MessageManager::callAsync([this, commandLine] {
            if (isShuttingDown_)
                return;

            // Ensure Rokaj's dedicated folders in Documents (Documents/Rokaj/Projects & Exports) exist
            (void) rokaj::io::FavoritesManager::getProjectsDirectory();
            (void) rokaj::io::FavoritesManager::getExportsDirectory();

            auto holder = std::make_unique<juce::StandalonePluginHolder>(
                appProperties_.getUserSettings(),
                false,
                juce::String {},
                nullptr,
                juce::Array<juce::StandalonePluginHolder::PluginInOuts> {},
                false);

            mainWindow_ = std::make_unique<RokajStandaloneWindow>(
                getApplicationName(),
                rokaj::ui::colours::bezelInner,
                std::move(holder),
                [this] { requestExitWithSavePrompt(); });

            // If user double-clicked a .rokaj project file, load it immediately
            const juce::String arg = commandLine.trim().unquoted();
            if (arg.isNotEmpty())
            {
                const juce::File projFile(arg);
                if (projFile.existsAsFile() && projFile.hasFileExtension(".rokaj"))
                {
                    if (auto* proc = getRokajProcessor())
                    {
                        if (proc->loadProject(projFile))
                        {
                            if (auto* ed = mainWindow_->getRokajEditor())
                                ed->refreshAllViews();
                        }
                    }
                }
            }

            mainWindow_->setVisible(true);
            if (splashScreen_ != nullptr)
            {
                splashScreen_->toFront(false);
                splashScreen_->markAppReady();
            }
        });
    }

    void shutdown() override
    {
        isShuttingDown_ = true;
        splashScreen_.reset();
        closeExitDialog();
        saveFileChooser_.reset();
        mainWindow_.reset();
        appProperties_.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (exitConfirmed_)
        {
            performFinalQuit();
            return;
        }
        requestExitWithSavePrompt();
    }

private:
    RokajAudioProcessor* getRokajProcessor() const noexcept
    {
        if (mainWindow_ != nullptr)
            return mainWindow_->getRokajProcessor();
        return nullptr;
    }

    void closeExitDialog()
    {
        if (exitDialogWindow_ != nullptr)
        {
            exitDialogWindow_->setLookAndFeel(nullptr);
            if (auto* c = exitDialogWindow_->getContentComponent())
                c->setLookAndFeel(nullptr);
            exitDialogWindow_->exitModalState(0);
            delete exitDialogWindow_.getComponent();
            exitDialogWindow_ = nullptr;
        }
    }

    void performFinalQuit()
    {
        closeExitDialog();
        if (mainWindow_ != nullptr && mainWindow_->pluginHolder != nullptr)
            mainWindow_->pluginHolder->savePluginState();

        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
        {
            juce::Timer::callAfterDelay(100, [] {
                if (auto* app = juce::JUCEApplicationBase::getInstance())
                    app->systemRequestedQuit();
            });
        }
        else
        {
            quit();
        }
    }

    void requestExitWithSavePrompt()
    {
        if (exitConfirmed_)
        {
            performFinalQuit();
            return;
        }

        if (exitDialogWindow_ != nullptr)
        {
            exitDialogWindow_->toFront(true);
            return;
        }

        auto content = std::make_unique<ExitPromptComponent>();
        content->setLookAndFeel(&dialogLookAndFeel_);

        content->onYes = [this] {
            closeExitDialog();
            auto* proc = getRokajProcessor();
            if (proc == nullptr)
            {
                exitConfirmed_ = true;
                performFinalQuit();
                return;
            }

            saveFileChooser_ = std::make_unique<juce::FileChooser>(
                "Save Rokaj Project",
                rokaj::io::FavoritesManager::getProjectsDirectory().getChildFile("MyBeat.rokaj"),
                "*.rokaj");

            saveFileChooser_->launchAsync(
                juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                [this](const juce::FileChooser& chooser) {
                    auto f = chooser.getResult();
                    if (f != juce::File {})
                    {
                        if (!f.hasFileExtension(".rokaj"))
                            f = f.withFileExtension(".rokaj");
                        if (auto* p = getRokajProcessor())
                            (void) p->saveProject(f);
                        exitConfirmed_ = true;
                        performFinalQuit();
                    }
                    // If user cancelled the Save dialog, remain in Rokaj so no work is lost.
                });
        };

        content->onNo = [this] {
            exitConfirmed_ = true;
            performFinalQuit();
        };

        content->onCancel = [this] {
            closeExitDialog();
        };

        juce::DialogWindow::LaunchOptions opts;
        opts.dialogTitle = "Rokaj";
        opts.dialogBackgroundColour = rokaj::ui::colours::bgPanel;
        opts.content.setOwned(content.release());
        opts.componentToCentreAround = mainWindow_.get();
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = false;
        opts.resizable = false;

        if (auto* dw = opts.launchAsync())
        {
            dw->setLookAndFeel(&dialogLookAndFeel_);
            exitDialogWindow_ = dw;
        }
    }

    juce::ApplicationProperties appProperties_;
    rokaj::ui::RokajLookAndFeel dialogLookAndFeel_;
    std::unique_ptr<RokajSplashScreen> splashScreen_;
    std::unique_ptr<RokajStandaloneWindow> mainWindow_;
    juce::Component::SafePointer<juce::DialogWindow> exitDialogWindow_;
    std::unique_ptr<juce::FileChooser> saveFileChooser_;
    bool exitConfirmed_ = false;
    bool isShuttingDown_ = false;
};

} // namespace

JUCE_CREATE_APPLICATION_DEFINE(RokajStandaloneApp)

#endif
