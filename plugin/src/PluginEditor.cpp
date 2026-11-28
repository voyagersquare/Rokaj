#include "PluginEditor.h"

#include <algorithm>
#include <array>

namespace
{
constexpr std::array<int, 16> kPadKeyCodes {
    '1', '2', '3', '4',
    'Q', 'W', 'E', 'R',
    'A', 'S', 'D', 'F',
    'Z', 'X', 'C', 'V'
};
} // namespace

RokajAudioProcessorEditor::RokajAudioProcessorEditor(RokajAudioProcessor& processor)
    : AudioProcessorEditor(&processor)
    , processor_(processor)
    , padGrid_(processor)
    , waveformEditor_(processor)
    , chromaticKeyboard_(processor)
    , sequencerView_(processor)
    , performView_(processor)
{
    setLookAndFeel(&lookAndFeel_);
    setWantsKeyboardFocus(true);

    // Top Mode Tabs
    for (auto* btn : { &sampleTabBtn_, &sequenceTabBtn_, &performTabBtn_ })
    {
        btn->setClickingTogglesState(false);
        addAndMakeVisible(*btn);
    }
    sampleTabBtn_.onClick = [this] { setActiveTab(TabMode::Sample); };
    sequenceTabBtn_.onClick = [this] { setActiveTab(TabMode::Sequence); };
    performTabBtn_.onClick = [this] { setActiveTab(TabMode::Perform); };

    // Transport
    playButton_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentGreen);
    playButton_.onClick = [this] {
        const bool next = !processor_.getEngine().isSequencerPlaying();
        processor_.setSequencerPlaying(next);
        playButton_.setToggleState(next, juce::dontSendNotification);
        playButton_.setButtonText(next ? "STOP" : "PLAY");
    };
    addAndMakeVisible(playButton_);

    seqRecButton_.setClickingTogglesState(true);
    seqRecButton_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentRed);
    seqRecButton_.onClick = [this] {
        const bool rec = seqRecButton_.getToggleState();
        processor_.setSequencerRecording(rec);
        if (rec && !processor_.getEngine().isSequencerPlaying())
            processor_.setSequencerPlaying(true);
    };
    addAndMakeVisible(seqRecButton_);

    metroButton_.setClickingTogglesState(true);
    metroButton_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentCyan);
    metroButton_.onClick = [this] {
        processor_.setMetronomeEnabled(metroButton_.getToggleState());
    };
    addAndMakeVisible(metroButton_);

    bpmSlider_.setSliderStyle(juce::Slider::LinearBar);
    bpmSlider_.setRange(40.0, 240.0, 0.5);
    bpmSlider_.setValue(processor_.getBpm(), juce::dontSendNotification);
    bpmSlider_.setTextValueSuffix(" BPM");
    bpmSlider_.onValueChange = [this] { processor_.setBpm(bpmSlider_.getValue()); };
    addAndMakeVisible(bpmSlider_);

    quantizeCombo_.addItem("Q: Off", 1);
    quantizeCombo_.addItem("Q: 1/4", 4);
    quantizeCombo_.addItem("Q: 1/8", 8);
    quantizeCombo_.addItem("Q: 1/16", 16);
    quantizeCombo_.addItem("Q: 1/32", 32);
    quantizeCombo_.setSelectedId(processor_.getQuantizeDivision() == 0 ? 1 : processor_.getQuantizeDivision(), juce::dontSendNotification);
    quantizeCombo_.onChange = [this] {
        const int id = quantizeCombo_.getSelectedId();
        processor_.setQuantizeDivision(id == 1 ? 0 : id);
    };
    addAndMakeVisible(quantizeCombo_);

    masterSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    masterSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    masterSlider_.setRange(-36.0, 6.0, 0.1);
    masterSlider_.setValue(processor_.getMasterGainDb(), juce::dontSendNotification);
    masterSlider_.setTooltip("Master Output Gain (dB)");
    masterSlider_.onValueChange = [this] {
        processor_.setMasterGainDb(static_cast<float>(masterSlider_.getValue()));
    };
    addAndMakeVisible(masterSlider_);

    // Project buttons
    saveButton_.onClick = [this] { openSaveProjectDialog(); };
    loadButton_.onClick = [this] { openLoadProjectDialog(); };
    exportButton_.onClick = [this] { showExportMenu(); };
    demoKitButton_.onClick = [this] {
        processor_.loadDemoKit();
        refreshAllViews();
    };
    for (auto* btn : { &saveButton_, &loadButton_, &exportButton_, &demoKitButton_ })
        addAndMakeVisible(*btn);

    // Bank buttons A..D
    for (std::size_t b = 0; b < rokaj::dsp::kNumBanks; ++b)
    {
        auto& btn = bankButtons_[b];
        btn.setButtonText(juce::String::charToString(static_cast<char>('A' + b)));
        btn.onClick = [this, b] { selectBank(b); };
        addAndMakeVisible(btn);
    }

    // Pad recording source & controls
    recSourceCombo_.addItem("Mic / In", 1);
    recSourceCombo_.addItem("Resample", 2);
    recSourceCombo_.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(recSourceCombo_);

    recPadButton_.setColour(juce::TextButton::buttonColourId, rokaj::ui::colours::accentRed.darker(0.35f));
    recPadButton_.onClick = [this] {
        const auto src = (recSourceCombo_.getSelectedId() == 2)
            ? rokaj::dsp::RecordSource::ResampleMaster
            : rokaj::dsp::RecordSource::AudioInput;
        toggleRecordToPad(processor_.getSelectedPad(), src);
    };
    addAndMakeVisible(recPadButton_);

    chromaticToggle_.setClickingTogglesState(true);
    chromaticToggle_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentCyan);
    chromaticToggle_.onClick = [this] {
        const bool showKeys = chromaticToggle_.getToggleState();
        processor_.setChromaticMode(showKeys);
        chromaticKeyboard_.setVisible(showKeys && activeTab_ == TabMode::Sample);
        resized();
    };
    addAndMakeVisible(chromaticToggle_);

    // Subviews & wiring
    padGrid_.onPadSelected = [this](std::size_t) {
        waveformEditor_.syncFromSelectedPad();
    };
    padGrid_.onSamplesChanged = [this] {
        waveformEditor_.syncFromSelectedPad();
        sequencerView_.syncFromProcessor();
    };
    padGrid_.onRequestRecordToPad = [this](std::size_t pad, rokaj::dsp::RecordSource src) {
        recSourceCombo_.setSelectedId(src == rokaj::dsp::RecordSource::ResampleMaster ? 2 : 1, juce::dontSendNotification);
        toggleRecordToPad(pad, src);
    };

    waveformEditor_.onPadModified = [this] {
        padGrid_.repaint();
        sequencerView_.repaint();
    };

    sequencerView_.onPatternModified = [this] {
        padGrid_.repaint();
        waveformEditor_.syncFromSelectedPad();
    };

    performView_.onRequestResampleToggle = [this] {
        toggleRecordToPad(processor_.getSelectedPad(), rokaj::dsp::RecordSource::ResampleMaster);
    };

    addAndMakeVisible(padGrid_);
    addAndMakeVisible(waveformEditor_);
    addChildComponent(chromaticKeyboard_);
    addChildComponent(sequencerView_);
    addChildComponent(performView_);

    setResizable(true, true);
    setResizeLimits(960, 600, 1920, 1200);
    setSize(1180, 720);

    selectBank(processor_.getActiveBank());
    setActiveTab(TabMode::Sample);
    startTimerHz(30);
}

RokajAudioProcessorEditor::~RokajAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void RokajAudioProcessorEditor::setActiveTab(TabMode mode)
{
    activeTab_ = mode;

    auto styleTab = [](juce::TextButton& b, bool active) {
        b.setToggleState(active, juce::dontSendNotification);
        b.setColour(
            juce::TextButton::buttonColourId,
            active ? rokaj::ui::colours::accent : rokaj::ui::colours::bgCard);
    };

    styleTab(sampleTabBtn_, mode == TabMode::Sample);
    styleTab(sequenceTabBtn_, mode == TabMode::Sequence);
    styleTab(performTabBtn_, mode == TabMode::Perform);

    const bool isSample = (mode == TabMode::Sample);
    const bool isSeq = (mode == TabMode::Sequence);
    const bool isPerf = (mode == TabMode::Perform);

    padGrid_.setVisible(isSample);
    waveformEditor_.setVisible(isSample);
    chromaticKeyboard_.setVisible(isSample && chromaticToggle_.getToggleState());
    recSourceCombo_.setVisible(isSample);
    recPadButton_.setVisible(isSample);
    chromaticToggle_.setVisible(isSample);

    for (auto& b : bankButtons_)
        b.setVisible(isSample || isSeq);

    sequencerView_.setVisible(isSeq);
    performView_.setVisible(isPerf);

    if (isSample)
        waveformEditor_.syncFromSelectedPad();
    else if (isSeq)
        sequencerView_.syncFromProcessor();
    else if (isPerf)
        performView_.syncFromProcessor();

    resized();
    repaint();
}

void RokajAudioProcessorEditor::selectBank(std::size_t bank)
{
    processor_.setActiveBank(bank);
    for (std::size_t i = 0; i < rokaj::dsp::kNumBanks; ++i)
    {
        const bool active = (i == bank);
        bankButtons_[i].setToggleState(active, juce::dontSendNotification);
        bankButtons_[i].setColour(
            juce::TextButton::buttonColourId,
            active ? rokaj::ui::colours::accentCyan : rokaj::ui::colours::bgCard);
    }
    waveformEditor_.syncFromSelectedPad();
    padGrid_.repaint();
    sequencerView_.repaint();
}

void RokajAudioProcessorEditor::toggleRecordToPad(std::size_t padIndex, rokaj::dsp::RecordSource source)
{
    if (processor_.isRecordingToPad())
    {
        processor_.stopRecordingAndCommit();
        recPadButton_.setButtonText("REC PAD");
        recPadButton_.setColour(juce::TextButton::buttonColourId, rokaj::ui::colours::accentRed.darker(0.35f));
        refreshAllViews();
    }
    else
    {
        processor_.setSelectedPad(padIndex);
        processor_.startRecordingToPad(padIndex, source);
        recPadButton_.setButtonText("STOP REC");
        recPadButton_.setColour(juce::TextButton::buttonColourId, rokaj::ui::colours::accentRed);
        performView_.syncFromProcessor();
        padGrid_.repaint();
    }
}

void RokajAudioProcessorEditor::refreshAllViews()
{
    bpmSlider_.setValue(processor_.getBpm(), juce::dontSendNotification);
    masterSlider_.setValue(processor_.getMasterGainDb(), juce::dontSendNotification);
    quantizeCombo_.setSelectedId(processor_.getQuantizeDivision() == 0 ? 1 : processor_.getQuantizeDivision(), juce::dontSendNotification);
    selectBank(processor_.getActiveBank());
    waveformEditor_.syncFromSelectedPad();
    sequencerView_.syncFromProcessor();
    performView_.syncFromProcessor();
    padGrid_.repaint();
}

void RokajAudioProcessorEditor::timerCallback()
{
    processor_.collectRetiredSamples();
    processor_.pollRecordingBuffer();

    const bool playing = processor_.getEngine().isSequencerPlaying();
    if (playButton_.getToggleState() != playing)
    {
        playButton_.setToggleState(playing, juce::dontSendNotification);
        playButton_.setButtonText(playing ? "STOP" : "PLAY");
    }

    if (processor_.isRecordingToPad())
    {
        const double sec = processor_.getRecordedSeconds();
        recPadButton_.setButtonText("STOP " + juce::String(sec, 1) + "s");
    }

    // Smooth peak meter decay
    const float targetL = processor_.getEngine().getOutputPeakLeft();
    const float targetR = processor_.getEngine().getOutputPeakRight();
    const float targetIn = processor_.getEngine().getInputPeak();
    meterL_ = std::max(targetL, meterL_ * 0.82f);
    meterR_ = std::max(targetR, meterR_ * 0.82f);
    meterIn_ = std::max(targetIn, meterIn_ * 0.82f);

    if (activeTab_ == TabMode::Sample)
    {
        padGrid_.repaint();
        waveformEditor_.repaint();
    }
    else if (activeTab_ == TabMode::Sequence)
    {
        sequencerView_.repaint();
    }

    repaint(masterMeterBounds_);
    if (activeTab_ == TabMode::Sample)
        repaint(inputMeterBounds_);
}

void RokajAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(rokaj::ui::colours::bgDark);

    // Top navigation bar
    const auto header = getLocalBounds().removeFromTop(54);
    g.setColour(rokaj::ui::colours::bgPanel);
    g.fillRect(header);
    g.setColour(rokaj::ui::colours::border);
    g.drawHorizontalLine(header.getBottom() - 1, 0.0f, static_cast<float>(getWidth()));

    // Brand mark
    g.setColour(rokaj::ui::colours::accent);
    g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
    g.drawText("ROKAJ", 16, 8, 92, 24, juce::Justification::centredLeft);
    g.setColour(rokaj::ui::colours::textMuted);
    g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
    g.drawText("SAMPLER  •  WIN11", 16, 32, 102, 14, juce::Justification::centredLeft);

    // Master stereo peak meter
    if (!masterMeterBounds_.isEmpty())
    {
        const auto m = masterMeterBounds_.toFloat();
        g.setColour(rokaj::ui::colours::bgDark);
        g.fillRoundedRectangle(m, 3.0f);

        const float halfH = (m.getHeight() - 3.0f) * 0.5f;
        const float wL = std::clamp(meterL_, 0.0f, 1.0f) * (m.getWidth() - 2.0f);
        const float wR = std::clamp(meterR_, 0.0f, 1.0f) * (m.getWidth() - 2.0f);

        g.setColour(meterL_ > 0.9f ? rokaj::ui::colours::accentRed : rokaj::ui::colours::accentGreen);
        g.fillRoundedRectangle(m.getX() + 1.0f, m.getY() + 1.0f, wL, halfH, 2.0f);
        g.setColour(meterR_ > 0.9f ? rokaj::ui::colours::accentRed : rokaj::ui::colours::accentGreen);
        g.fillRoundedRectangle(m.getX() + 1.0f, m.getY() + halfH + 2.0f, wR, halfH, 2.0f);
    }

    // Input level meter in Sample mode
    if (activeTab_ == TabMode::Sample && !inputMeterBounds_.isEmpty())
    {
        const auto m = inputMeterBounds_.toFloat();
        g.setColour(rokaj::ui::colours::bgDark);
        g.fillRoundedRectangle(m, 4.0f);
        const float w = std::clamp(meterIn_, 0.0f, 1.0f) * (m.getWidth() - 2.0f);
        g.setColour(processor_.isRecordingToPad() ? rokaj::ui::colours::accentRed : rokaj::ui::colours::accentCyan);
        g.fillRoundedRectangle(m.getX() + 1.0f, m.getY() + 1.0f, w, m.getHeight() - 2.0f, 3.0f);
        g.setColour(rokaj::ui::colours::border);
        g.drawRoundedRectangle(m, 4.0f, 1.0f);
    }
}

void RokajAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    // Header bar
    auto header = area.removeFromTop(54).reduced(12, 11);
    header.removeFromLeft(108); // brand logo area

    // Mode tabs
    sampleTabBtn_.setBounds(header.removeFromLeft(74));
    header.removeFromLeft(4);
    sequenceTabBtn_.setBounds(header.removeFromLeft(84));
    header.removeFromLeft(4);
    performTabBtn_.setBounds(header.removeFromLeft(78));
    header.removeFromLeft(14);

    // Transport
    playButton_.setBounds(header.removeFromLeft(56));
    header.removeFromLeft(4);
    seqRecButton_.setBounds(header.removeFromLeft(68));
    header.removeFromLeft(4);
    metroButton_.setBounds(header.removeFromLeft(56));
    header.removeFromLeft(6);
    bpmSlider_.setBounds(header.removeFromLeft(88));
    header.removeFromLeft(6);
    quantizeCombo_.setBounds(header.removeFromLeft(74));

    // Right side: project buttons + master meter + master gain
    demoKitButton_.setBounds(header.removeFromRight(52));
    header.removeFromRight(4);
    exportButton_.setBounds(header.removeFromRight(58));
    header.removeFromRight(4);
    loadButton_.setBounds(header.removeFromRight(48));
    header.removeFromRight(4);
    saveButton_.setBounds(header.removeFromRight(48));
    header.removeFromRight(10);

    masterMeterBounds_ = header.removeFromRight(68).reduced(0, 6);
    header.removeFromRight(6);
    masterSlider_.setBounds(header.removeFromRight(std::min(90, std::max(50, header.getWidth()))));

    // Main content body
    auto body = area.reduced(12, 10);

    if (activeTab_ == TabMode::Sample)
    {
        const int leftW = static_cast<int>(static_cast<float>(body.getWidth()) * 0.53f);
        auto leftCol = body.removeFromLeft(leftW);
        body.removeFromLeft(12);
        auto rightCol = body;

        // Top toolbar over pads: Banks A/B/C/D + Rec controls + Keys toggle
        auto padBar = leftCol.removeFromTop(30);
        for (std::size_t b = 0; b < rokaj::dsp::kNumBanks; ++b)
        {
            bankButtons_[b].setBounds(padBar.removeFromLeft(34));
            padBar.removeFromLeft(4);
        }

        chromaticToggle_.setBounds(padBar.removeFromRight(56));
        padBar.removeFromRight(6);
        recPadButton_.setBounds(padBar.removeFromRight(88));
        padBar.removeFromRight(6);
        recSourceCombo_.setBounds(padBar.removeFromRight(88));
        padBar.removeFromRight(6);
        inputMeterBounds_ = padBar.reduced(2, 6);

        leftCol.removeFromTop(8);

        if (chromaticToggle_.getToggleState())
        {
            auto keysArea = leftCol.removeFromBottom(86);
            leftCol.removeFromBottom(8);
            chromaticKeyboard_.setBounds(keysArea);
        }

        padGrid_.setBounds(leftCol);
        waveformEditor_.setBounds(rightCol);
    }
    else if (activeTab_ == TabMode::Sequence)
    {
        auto bankBar = body.removeFromTop(28);
        for (std::size_t b = 0; b < rokaj::dsp::kNumBanks; ++b)
        {
            bankButtons_[b].setBounds(bankBar.removeFromLeft(40));
            bankBar.removeFromLeft(5);
        }
        body.removeFromTop(8);
        sequencerView_.setBounds(body);
    }
    else if (activeTab_ == TabMode::Perform)
    {
        performView_.setBounds(body);
    }
}

bool RokajAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        const bool next = !processor_.getEngine().isSequencerPlaying();
        processor_.setSequencerPlaying(next);
        return true;
    }

    if (key == juce::KeyPress::F1Key)
    {
        setActiveTab(TabMode::Sample);
        return true;
    }
    if (key == juce::KeyPress::F2Key)
    {
        setActiveTab(TabMode::Sequence);
        return true;
    }
    if (key == juce::KeyPress::F3Key)
    {
        setActiveTab(TabMode::Perform);
        return true;
    }

    const int code = juce::CharacterFunctions::toUpperCase(key.getKeyCode());
    for (std::size_t i = 0; i < kPadKeyCodes.size(); ++i)
    {
        if (code == kPadKeyCodes[i])
        {
            if (!heldKeyPads_[i])
            {
                heldKeyPads_[i] = true;
                const std::size_t padIdx = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + i;
                processor_.setSelectedPad(padIdx);
                processor_.triggerPadFromUi(padIdx, 0.95f, 0, false);
                waveformEditor_.syncFromSelectedPad();
            }
            return true;
        }
    }

    return false;
}

bool RokajAudioProcessorEditor::keyStateChanged(bool)
{
    bool handled = false;
    for (std::size_t i = 0; i < kPadKeyCodes.size(); ++i)
    {
        if (heldKeyPads_[i] && !juce::KeyPress::isKeyCurrentlyDown(kPadKeyCodes[i]))
        {
            heldKeyPads_[i] = false;
            const std::size_t padIdx = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + i;
            processor_.releasePadFromUi(padIdx, 0);
            handled = true;
        }
    }
    return handled;
}

void RokajAudioProcessorEditor::openSaveProjectDialog()
{
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Save Rokaj Project",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("MyBeat.rokaj"),
        "*.rokaj");

    fileChooser_->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& chooser) {
            auto f = chooser.getResult();
            if (f != juce::File {})
            {
                if (!f.hasFileExtension(".rokaj"))
                    f = f.withFileExtension(".rokaj");
                (void) processor_.saveProject(f);
            }
        });
}

void RokajAudioProcessorEditor::openLoadProjectDialog()
{
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Open Rokaj Project",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.rokaj");

    fileChooser_->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& chooser) {
            const auto f = chooser.getResult();
            if (f.existsAsFile() && processor_.loadProject(f))
                refreshAllViews();
        });
}

void RokajAudioProcessorEditor::showExportMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Export Active Pattern Loop to WAV (24-bit)...");
    menu.addItem(2, "Export Selected Pad to WAV (24-bit)...");

    menu.showMenuAsync(juce::PopupMenu::Options {}.withTargetComponent(&exportButton_), [this](int choice) {
        if (choice == 1)
        {
            fileChooser_ = std::make_unique<juce::FileChooser>(
                "Export Pattern WAV",
                juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("RokajPattern.wav"),
                "*.wav");
            fileChooser_->launchAsync(
                juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                [this](const juce::FileChooser& chooser) {
                    auto f = chooser.getResult();
                    if (f != juce::File {})
                    {
                        if (!f.hasFileExtension(".wav"))
                            f = f.withFileExtension(".wav");
                        (void) processor_.exportActivePatternWav(f);
                    }
                });
        }
        else if (choice == 2)
        {
            fileChooser_ = std::make_unique<juce::FileChooser>(
                "Export Selected Pad WAV",
                juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("RokajPad.wav"),
                "*.wav");
            fileChooser_->launchAsync(
                juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                [this](const juce::FileChooser& chooser) {
                    auto f = chooser.getResult();
                    if (f != juce::File {})
                    {
                        if (!f.hasFileExtension(".wav"))
                            f = f.withFileExtension(".wav");
                        (void) processor_.exportSelectedPadWav(f);
                    }
                });
        }
    });
}
