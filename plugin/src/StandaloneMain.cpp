#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone

#include "PluginProcessor.h"
#include "ui/RokajLookAndFeel.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include <memory>

namespace
{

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

class RokajStandaloneWindow final : public juce::StandaloneFilterWindow
{
public:
    RokajStandaloneWindow(
        const juce::String& title,
        juce::Colour backgroundColour,
        std::unique_ptr<juce::StandalonePluginHolder> pluginHolderIn,
        std::function<void()> onRequestExitIn)
        : StandaloneFilterWindow(title, backgroundColour, std::move(pluginHolderIn))
        , onRequestExit_(std::move(onRequestExitIn))
    {
        setTitleBarButtonsRequired(
            juce::DocumentWindow::minimiseButton
                | juce::DocumentWindow::maximiseButton
                | juce::DocumentWindow::closeButton,
            false);
        setResizable(true, true);
    }

    void closeButtonPressed() override
    {
        if (onRequestExit_)
            onRequestExit_();
        else
            StandaloneFilterWindow::closeButtonPressed();
    }

private:
    std::function<void()> onRequestExit_;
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

        mainWindow_->setVisible(true);

        // If user double-clicked a .rokaj project file, load it immediately
        const juce::String arg = commandLine.trim().unquoted();
        if (arg.isNotEmpty())
        {
            const juce::File projFile(arg);
            if (projFile.existsAsFile() && projFile.hasFileExtension(".rokaj"))
            {
                if (auto* proc = getRokajProcessor())
                {
                    (void) proc->loadProject(projFile);
                }
            }
        }
    }

    void shutdown() override
    {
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
        if (mainWindow_ != nullptr && mainWindow_->pluginHolder != nullptr)
            return dynamic_cast<RokajAudioProcessor*>(mainWindow_->pluginHolder->processor.get());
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
                juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("MyBeat.rokaj"),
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
    std::unique_ptr<RokajStandaloneWindow> mainWindow_;
    juce::Component::SafePointer<juce::DialogWindow> exitDialogWindow_;
    std::unique_ptr<juce::FileChooser> saveFileChooser_;
    bool exitConfirmed_ = false;
};

} // namespace

JUCE_CREATE_APPLICATION_DEFINE(RokajStandaloneApp)

#endif
