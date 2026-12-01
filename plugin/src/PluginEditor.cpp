#include "PluginEditor.h"
#include "BinaryData.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
constexpr std::array<int, 16> kPadKeyCodes {
    '1', '2', '3', '4',
    'Q', 'W', 'E', 'R',
    'A', 'S', 'D', 'F',
    'Z', 'X', 'C', 'V'
};
} // namespace

void RokajAudioProcessorEditor::MetronomeIconButton::paintButton(
    juce::Graphics& g,
    bool shouldDrawButtonAsHighlighted,
    bool shouldDrawButtonAsDown)
{
    const bool isOn = getToggleState();
    const auto bg = isOn ? rokaj::ui::colours::accentBright : juce::Colour(0xff343c47);
    getLookAndFeel().drawButtonBackground(g, *this, bg, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    const auto iconCol = isOn ? rokaj::ui::colours::textDark : rokaj::ui::colours::textPrimary;
    const auto b = getLocalBounds().toFloat().reduced(5.0f, 3.5f);
    const float cx = b.getCentreX();
    const float topY = b.getY() + 1.0f;
    const float botY = b.getBottom() - 1.0f;
    const float h = std::max(8.0f, botY - topY);
    const float halfBot = std::min(b.getWidth() * 0.42f, h * 0.44f);
    const float halfTop = halfBot * 0.36f;

    // Classic trapezoidal metronome body
    juce::Path body;
    body.startNewSubPath(cx - halfTop, topY);
    body.lineTo(cx + halfTop, topY);
    body.lineTo(cx + halfBot, botY);
    body.lineTo(cx - halfBot, botY);
    body.closeSubPath();

    g.setColour(iconCol);
    g.strokePath(body, juce::PathStrokeType(1.55f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

    // Base crossbar
    const float baseBarY = botY - h * 0.22f;
    g.drawLine(cx - halfBot * 0.86f, baseBarY, cx + halfBot * 0.86f, baseBarY, 1.3f);

    // Tilted pendulum arm + sliding weight dot
    const float pivotY = baseBarY;
    const float tipX = cx + halfBot * 0.78f;
    const float tipY = topY + h * 0.14f;
    g.drawLine(cx, pivotY, tipX, tipY, 1.6f);

    const float weightX = cx + (tipX - cx) * 0.62f;
    const float weightY = pivotY + (tipY - pivotY) * 0.62f;
    g.fillEllipse(weightX - 2.1f, weightY - 2.1f, 4.2f, 4.2f);
}

RokajAudioProcessorEditor::RokajAudioProcessorEditor(RokajAudioProcessor& processor)
    : AudioProcessorEditor(&processor)
    , processor_(processor)
    , fileBrowser_(processor)
    , padGrid_(processor)
    , waveformEditor_(processor)
    , chromaticKeyboard_(processor)
    , sequencerView_(processor)
    , pianoRollView_(processor)
    , mixerView_(processor)
    , performView_(processor)
{
    rokajIconImg_ = juce::ImageCache::getFromMemory(BinaryData::rokaj_icon_png, BinaryData::rokaj_icon_pngSize);
    rokajWordmarkImg_ = juce::ImageCache::getFromMemory(BinaryData::rokaj_wordmark_png, BinaryData::rokaj_wordmark_pngSize);
    setLookAndFeel(&lookAndFeel_);
    setWantsKeyboardFocus(true);

    // 5 Main Structure-style top tabs (SAMPLE | SEQUENCE | PIANO ROLL | MIXER | PERFORM)
    for (auto* btn : { &sampleTabBtn_, &sequenceTabBtn_, &pianoRollTabBtn_, &mixerTabBtn_, &performTabBtn_ })
    {
        btn->setClickingTogglesState(false);
        addAndMakeVisible(*btn);
    }
    sampleTabBtn_.onClick = [this] { setActiveTab(TabMode::Sample); };
    sequenceTabBtn_.onClick = [this] { setActiveTab(TabMode::Sequence); };
    pianoRollTabBtn_.onClick = [this] { setActiveTab(TabMode::PianoRoll); };
    mixerTabBtn_.onClick = [this] { setActiveTab(TabMode::Mixer); };
    performTabBtn_.onClick = [this] { setActiveTab(TabMode::Perform); };

    // Left Rack: Bank buttons A..D + Swap
    for (std::size_t b = 0; b < rokaj::dsp::kNumBanks; ++b)
    {
        auto& btn = bankButtons_[b];
        btn.setButtonText(juce::String::charToString(static_cast<juce::juce_wchar>('A' + b)));
        btn.onClick = [this, b] { selectBank(b); };
        addAndMakeVisible(btn);
    }

    swapModeButton_.setClickingTogglesState(true);
    swapModeButton_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentBright);
    swapModeButton_.setTooltip("Drag any pad onto another pad to swap them (or hold Shift+Drag)");
    swapModeButton_.onClick = [this] {
        padGrid_.setSwapMode(swapModeButton_.getToggleState());
    };
    addAndMakeVisible(swapModeButton_);

    // Left Rack Module 1: Selected Pad Strip (S, M, Volume, Pan, LOAD)
    rackSoloBtn_.setClickingTogglesState(true);
    rackSoloBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffcfd5dd));
    rackSoloBtn_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentBright);
    rackSoloBtn_.onClick = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.solo = rackSoloBtn_.getToggleState();
        processor_.updatePadSettings(pad, s);
        padGrid_.repaint();
        mixerView_.syncFromProcessor();
    };
    addAndMakeVisible(rackSoloBtn_);

    rackMuteBtn_.setClickingTogglesState(true);
    rackMuteBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffcfd5dd));
    rackMuteBtn_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentRed);
    rackMuteBtn_.onClick = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.mute = rackMuteBtn_.getToggleState();
        processor_.updatePadSettings(pad, s);
        padGrid_.repaint();
        mixerView_.syncFromProcessor();
    };
    addAndMakeVisible(rackMuteBtn_);

    rackLoadBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffd5dbe3));
    rackLoadBtn_.onClick = [this] { openLoadSampleForSelectedPad(); };
    addAndMakeVisible(rackLoadBtn_);

    rackPadVolSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    rackPadVolSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    rackPadVolSlider_.setRange(-48.0, 12.0, 0.2);
    rackPadVolSlider_.setTooltip("Selected Pad Volume (dB)");
    rackPadVolSlider_.setColour(juce::Slider::trackColourId, rokaj::ui::colours::accent);
    rackPadVolSlider_.onValueChange = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.gainDb = static_cast<float>(rackPadVolSlider_.getValue());
        processor_.updatePadSettings(pad, s);
        waveformEditor_.syncFromSelectedPad();
        mixerView_.syncFromProcessor();
    };
    addAndMakeVisible(rackPadVolSlider_);

    rackPadPanSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    rackPadPanSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    rackPadPanSlider_.setRange(-1.0, 1.0, 0.02);
    rackPadPanSlider_.setTooltip("Selected Pad Pan");
    rackPadPanSlider_.setColour(juce::Slider::trackColourId, rokaj::ui::colours::accentCyan);
    rackPadPanSlider_.onValueChange = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.pan = static_cast<float>(rackPadPanSlider_.getValue());
        processor_.updatePadSettings(pad, s);
        waveformEditor_.syncFromSelectedPad();
        mixerView_.syncFromProcessor();
    };
    addAndMakeVisible(rackPadPanSlider_);

    // Left Rack Module 2: Transport (PLAY | LOOP | REC SEQ | Metro Icon), Recorder & Project Buttons
    playButton_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentGreen);
    playButton_.onClick = [this] {
        const bool wasPlaying = processor_.getEngine().isSequencerPlaying();
        processor_.toggleTransportPlay();
        playButton_.setToggleState(!wasPlaying, juce::dontSendNotification);
        playButton_.setButtonText(!wasPlaying ? "STOP" : "PLAY");
    };
    addAndMakeVisible(playButton_);

    transportLoopButton_.setClickingTogglesState(true);
    transportLoopButton_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentGreen);
    transportLoopButton_.setTooltip("Loop playback for the selected pad (independent of step sequencer)");
    transportLoopButton_.onClick = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.loop = transportLoopButton_.getToggleState();
        processor_.updatePadSettings(pad, s);
        waveformEditor_.syncFromSelectedPad();
        padGrid_.repaint();
        repaint(rackSlot1Bounds_);
    };
    addAndMakeVisible(transportLoopButton_);

    seqRecButton_.setClickingTogglesState(true);
    seqRecButton_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentRed);
    seqRecButton_.onClick = [this] {
        const bool rec = seqRecButton_.getToggleState();
        processor_.setSequencerRecording(rec);
        if (rec && !processor_.getEngine().isSequencerPlaying())
            processor_.setSequencerPlaying(true);
    };
    addAndMakeVisible(seqRecButton_);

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
    chromaticToggle_.setColour(juce::TextButton::buttonOnColourId, rokaj::ui::colours::accentBright);
    chromaticToggle_.setTooltip("Route external MIDI keyboard notes chromatically to the selected pad");
    chromaticToggle_.onClick = [this] {
        processor_.setChromaticMode(chromaticToggle_.getToggleState());
    };
    addAndMakeVisible(chromaticToggle_);

    // 7 Signature Structure 2 Glowing Hardware Macro Knobs
    const auto amber = rokaj::ui::colours::accentBright;
    const auto whiteHalo = juce::Colour(0xffe8eef6);

    setupMacroKnob(macroBassSlider_, macroBassLabel_, "Bass", -12.0, 12.0, 0.2, amber);
    setupMacroKnob(macroTrebleSlider_, macroTrebleLabel_, "Treble", -12.0, 12.0, 0.2, amber);
    setupMacroKnob(macroCutoffSlider_, macroCutoffLabel_, "Cutoff", -1.0, 1.0, 0.01, amber);
    setupMacroKnob(macroDirtSlider_, macroDirtLabel_, "Dirt", 0.0, 1.0, 0.01, amber);
    setupMacroKnob(macroAttackSlider_, macroAttackLabel_, "Attack", 0.0, 1000.0, 1.0, amber);
    setupMacroKnob(macroDecaySlider_, macroDecayLabel_, "Decay", 1.0, 3000.0, 1.0, amber);
    setupMacroKnob(macroMasterSlider_, macroMasterLabel_, "Master", -36.0, 6.0, 0.1, whiteHalo);

    macroBassSlider_.setDoubleClickReturnValue(true, 0.0);
    macroTrebleSlider_.setDoubleClickReturnValue(true, 0.0);
    macroCutoffSlider_.setDoubleClickReturnValue(true, 0.0);
    macroDirtSlider_.setDoubleClickReturnValue(true, 0.0);
    macroAttackSlider_.setDoubleClickReturnValue(true, 2.0);
    macroDecaySlider_.setDoubleClickReturnValue(true, 15.0);
    macroMasterSlider_.setDoubleClickReturnValue(true, 0.0);

    macroBassSlider_.onValueChange = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.eqLowDb = static_cast<float>(macroBassSlider_.getValue());
        processor_.updatePadSettings(pad, s);
        mixerView_.syncFromProcessor();
        repaint(rackSlot1Bounds_);
    };
    macroTrebleSlider_.onValueChange = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.eqHighDb = static_cast<float>(macroTrebleSlider_.getValue());
        processor_.updatePadSettings(pad, s);
        mixerView_.syncFromProcessor();
        repaint(rackSlot1Bounds_);
    };
    macroCutoffSlider_.onValueChange = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.filterCutoff = static_cast<float>(macroCutoffSlider_.getValue());
        processor_.updatePadSettings(pad, s);
        repaint(rackSlot1Bounds_);
    };
    macroDirtSlider_.onValueChange = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.dirtAmount = static_cast<float>(macroDirtSlider_.getValue());
        processor_.updatePadSettings(pad, s);
        repaint(rackSlot1Bounds_);
    };
    macroAttackSlider_.onValueChange = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.attackMs = static_cast<float>(macroAttackSlider_.getValue());
        processor_.updatePadSettings(pad, s);
        waveformEditor_.syncFromSelectedPad();
    };
    macroDecaySlider_.onValueChange = [this] {
        if (suppressMacroCallbacks_) return;
        const std::size_t pad = processor_.getSelectedPad();
        auto s = processor_.getPadSettingsCopy(pad);
        s.releaseMs = static_cast<float>(macroDecaySlider_.getValue());
        processor_.updatePadSettings(pad, s);
        waveformEditor_.syncFromSelectedPad();
    };
    macroMasterSlider_.onValueChange = [this] {
        if (suppressMacroCallbacks_) return;
        processor_.setMasterGainDb(static_cast<float>(macroMasterSlider_.getValue()));
    };

    // Subviews & wiring
    padGrid_.onPadSelected = [this](std::size_t) {
        waveformEditor_.syncFromSelectedPad();
        pianoRollView_.syncFromProcessor();
        syncRackAndMacros();
    };
    padGrid_.onSamplesChanged = [this] {
        waveformEditor_.syncFromSelectedPad();
        sequencerView_.syncFromProcessor();
        pianoRollView_.syncFromProcessor();
        mixerView_.syncFromProcessor();
        syncRackAndMacros();
    };
    padGrid_.onRequestRecordToPad = [this](std::size_t pad, rokaj::dsp::RecordSource src) {
        recSourceCombo_.setSelectedId(src == rokaj::dsp::RecordSource::ResampleMaster ? 2 : 1, juce::dontSendNotification);
        toggleRecordToPad(pad, src);
    };

    waveformEditor_.onPadModified = [this] {
        padGrid_.repaint();
        sequencerView_.repaint();
        pianoRollView_.repaint();
        mixerView_.syncFromProcessor();
        syncRackAndMacros();
    };

    sequencerView_.onPatternModified = [this] {
        padGrid_.repaint();
        waveformEditor_.syncFromSelectedPad();
        pianoRollView_.syncFromProcessor();
        syncRackAndMacros();
    };

    pianoRollView_.onPatternModified = [this] {
        padGrid_.repaint();
        waveformEditor_.syncFromSelectedPad();
        sequencerView_.syncFromProcessor();
        syncRackAndMacros();
    };

    mixerView_.onMixerChanged = [this] {
        padGrid_.repaint();
        waveformEditor_.syncFromSelectedPad();
        syncRackAndMacros();
    };

    performView_.onRequestResampleToggle = [this] {
        toggleRecordToPad(processor_.getSelectedPad(), rokaj::dsp::RecordSource::ResampleMaster);
    };

    fileBrowser_.onDataChanged = [this] { refreshAllViews(); };

    addAndMakeVisible(fileBrowser_);
    addAndMakeVisible(padGrid_);
    addAndMakeVisible(waveformEditor_);
    addAndMakeVisible(chromaticKeyboard_); // Always visible along bottom like Structure 2!
    addChildComponent(sequencerView_);
    addChildComponent(pianoRollView_);
    addChildComponent(mixerView_);
    addChildComponent(performView_);

    // Prevent transport/tab/rack buttons from stealing keyboard focus from Musical Typing
    const std::array<juce::Component*, 14> noFocusComps {
        &sampleTabBtn_, &sequenceTabBtn_, &pianoRollTabBtn_, &mixerTabBtn_, &performTabBtn_,
        &swapModeButton_, &rackSoloBtn_, &rackMuteBtn_, &rackLoadBtn_,
        &playButton_, &transportLoopButton_, &seqRecButton_, &metroButton_, &chromaticToggle_
    };
    for (auto* c : noFocusComps)
        c->setWantsKeyboardFocus(false);
    for (auto& b : bankButtons_)
        b.setWantsKeyboardFocus(false);

    // Forward computer-keyboard musical notes from floating Arpex/VSTi windows while Piano Roll is open
    processor_.getPluginHost().onPluginWindowTypingKey = [this](unsigned int vkCode, bool isKeyUp, bool wasDown) {
        if (activeTab_ == TabMode::PianoRoll && pianoRollView_.isTypingKeyboardEnabled())
            return pianoRollView_.handleTypingVirtualKey(vkCode, isKeyUp, wasDown);
        return false;
    };

    setResizable(true, true);
    setResizeLimits(1240, 760, 4096, 2560);
    int initW = 1630;
    int initH = 950;
    if (const auto* disp = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        initW = std::clamp(initW, 1240, std::max(1240, disp->userArea.getWidth() - 28));
        initH = std::clamp(initH, 760, std::max(760, disp->userArea.getHeight() - 72));
    }
    setSize(initW, initH);

    selectBank(processor_.getActiveBank());
    setActiveTab(TabMode::Sample);
    syncRackAndMacros();
    startTimerHz(30);
}

RokajAudioProcessorEditor::~RokajAudioProcessorEditor()
{
    stopTimer();
    processor_.getPluginHost().onPluginWindowTypingKey = nullptr;
    if (exportDialogWindow_ != nullptr)
    {
        exportDialogWindow_->setLookAndFeel(nullptr);
        if (auto* c = exportDialogWindow_->getContentComponent())
            c->setLookAndFeel(nullptr);
        exportDialogWindow_->exitModalState(0);
        delete exportDialogWindow_.getComponent();
        exportDialogWindow_ = nullptr;
    }
    processor_.getPluginHost().closeAllPluginWindows();
    setLookAndFeel(nullptr);
}

void RokajAudioProcessorEditor::parentHierarchyChanged()
{
    if (auto* dw = findParentComponentOfClass<juce::DocumentWindow>())
    {
        dw->setTitleBarButtonsRequired(
            juce::DocumentWindow::minimiseButton
                | juce::DocumentWindow::maximiseButton
                | juce::DocumentWindow::closeButton,
            false);
        if (!dw->isResizable() && dw->getWidth() > 0 && dw->getHeight() > 0)
            dw->setResizable(true, true);
    }
}

void RokajAudioProcessorEditor::setupMacroKnob(
    juce::Slider& slider,
    juce::Label& label,
    const juce::String& title,
    double minVal,
    double maxVal,
    double step,
    juce::Colour haloCol)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange(minVal, maxVal, step);
    slider.setColour(juce::Slider::rotarySliderFillColourId, haloCol);
    slider.setTooltip(title);
    addAndMakeVisible(slider);

    label.setText(title, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setFont(juce::Font(juce::FontOptions(13.5f, juce::Font::bold)));
    label.setColour(juce::Label::textColourId, haloCol == rokaj::ui::colours::accentBright ? juce::Colour(0xffe6d08a) : rokaj::ui::colours::textPrimary);
    addAndMakeVisible(label);
}

void RokajAudioProcessorEditor::syncRackAndMacros()
{
    suppressMacroCallbacks_ = true;

    const std::size_t pad = processor_.getSelectedPad();
    const auto s = processor_.getPadSettingsCopy(pad);

    rackSoloBtn_.setToggleState(s.solo, juce::dontSendNotification);
    rackMuteBtn_.setToggleState(s.mute, juce::dontSendNotification);
    rackPadVolSlider_.setValue(s.gainDb, juce::dontSendNotification);
    rackPadPanSlider_.setValue(s.pan, juce::dontSendNotification);
    transportLoopButton_.setToggleState(s.loop, juce::dontSendNotification);

    macroBassSlider_.setValue(s.eqLowDb, juce::dontSendNotification);
    macroTrebleSlider_.setValue(s.eqHighDb, juce::dontSendNotification);
    macroCutoffSlider_.setValue(s.filterCutoff, juce::dontSendNotification);
    macroDirtSlider_.setValue(s.dirtAmount, juce::dontSendNotification);
    macroAttackSlider_.setValue(s.attackMs, juce::dontSendNotification);
    macroDecaySlider_.setValue(s.releaseMs, juce::dontSendNotification);
    macroMasterSlider_.setValue(processor_.getMasterGainDb(), juce::dontSendNotification);

    suppressMacroCallbacks_ = false;
    repaint(rackSlot1Bounds_);
}

void RokajAudioProcessorEditor::setActiveTab(TabMode mode)
{
    activeTab_ = mode;

    auto styleTab = [](juce::TextButton& b, bool active) {
        b.setToggleState(active, juce::dontSendNotification);
        b.setColour(
            juce::TextButton::buttonColourId,
            active ? rokaj::ui::colours::accentBright : juce::Colour(0xff2c323b));
        b.setColour(
            juce::TextButton::buttonOnColourId,
            rokaj::ui::colours::accentBright);
    };

    styleTab(sampleTabBtn_, mode == TabMode::Sample);
    styleTab(sequenceTabBtn_, mode == TabMode::Sequence);
    styleTab(pianoRollTabBtn_, mode == TabMode::PianoRoll);
    styleTab(mixerTabBtn_, mode == TabMode::Mixer);
    styleTab(performTabBtn_, mode == TabMode::Perform);

    const bool isSample = (mode == TabMode::Sample);
    const bool isSeq = (mode == TabMode::Sequence);
    const bool isPianoRoll = (mode == TabMode::PianoRoll);
    const bool isMix = (mode == TabMode::Mixer);
    const bool isPerf = (mode == TabMode::Perform);

    padGrid_.setVisible(isSample);
    waveformEditor_.setVisible(isSample);
    sequencerView_.setVisible(isSeq);
    pianoRollView_.setVisible(isPianoRoll);
    mixerView_.setVisible(isMix);
    performView_.setVisible(isPerf);

    if (!isPianoRoll)
        pianoRollView_.releaseAllTypingKeys();

    if (isSample)
        waveformEditor_.syncFromSelectedPad();
    else if (isSeq)
        sequencerView_.syncFromProcessor();
    else if (isPianoRoll)
    {
        pianoRollView_.setTypingKeyboardEnabled(true);
        processor_.setChromaticMode(true);
        chromaticToggle_.setToggleState(true, juce::dontSendNotification);
        pianoRollView_.syncFromProcessor();
        grabKeyboardFocus();
    }
    else if (isMix)
        mixerView_.syncFromProcessor();
    else if (isPerf)
        performView_.syncFromProcessor();

    syncRackAndMacros();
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
            active ? rokaj::ui::colours::accentBright : juce::Colour(0xff343c47));
    }
    waveformEditor_.syncFromSelectedPad();
    mixerView_.syncFromProcessor();
    padGrid_.repaint();
    sequencerView_.clearSelection();
    pianoRollView_.syncFromProcessor();
    syncRackAndMacros();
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
    quantizeCombo_.setSelectedId(processor_.getQuantizeDivision() == 0 ? 1 : processor_.getQuantizeDivision(), juce::dontSendNotification);
    selectBank(processor_.getActiveBank());
    waveformEditor_.syncFromSelectedPad();
    sequencerView_.syncFromProcessor();
    pianoRollView_.syncFromProcessor();
    mixerView_.syncFromProcessor();
    performView_.syncFromProcessor();
    syncRackAndMacros();
    padGrid_.repaint();
}

void RokajAudioProcessorEditor::timerCallback()
{
    processor_.collectRetiredSamples();
    processor_.pollRecordingBuffer();
    (void) pianoRollView_.handleTypingKeyStateChanged();

    if (processor_.getSelectedPad() != lastSyncedPad_)
    {
        lastSyncedPad_ = processor_.getSelectedPad();
        syncRackAndMacros();
        waveformEditor_.syncFromSelectedPad();
        if (activeTab_ == TabMode::PianoRoll)
            pianoRollView_.syncFromProcessor();
    }

    const bool playing = processor_.getEngine().isSequencerPlaying();
    const bool countingIn = processor_.getEngine().isCountingIn();
    if (countingIn)
    {
        playButton_.setToggleState(true, juce::dontSendNotification);
        playButton_.setButtonText("IN: " + juce::String(processor_.getEngine().getCountInBeat()));
    }
    else if (playButton_.getToggleState() != playing || playButton_.getButtonText().startsWith("IN:"))
    {
        playButton_.setToggleState(playing, juce::dontSendNotification);
        playButton_.setButtonText(playing ? "STOP" : "PLAY");
    }

    if (processor_.isRecordingToPad())
    {
        const double sec = processor_.getRecordedSeconds();
        recPadButton_.setButtonText("STOP " + juce::String(sec, 1) + "s");
    }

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
    else if (activeTab_ == TabMode::PianoRoll)
    {
        pianoRollView_.repaint();
    }
    else if (activeTab_ == TabMode::Mixer)
    {
        mixerView_.repaint();
    }

    repaint(masterMeterBounds_);
    repaint(inputMeterBounds_);
    repaint(rackStatusBounds_);
}

void RokajAudioProcessorEditor::paint(juce::Graphics& g)
{
    using namespace rokaj::ui::colours;
    const auto full = getLocalBounds().toFloat();

    // 1. Brushed Silver Aluminum Outer Chassis (Structure 2 signature metallic shell)
    {
        const juce::ColourGradient chassisGrad(chassisLight, 0.0f, 0.0f, chassisDark, 0.0f, full.getBottom(), false);
        g.setGradientFill(chassisGrad);
        g.fillAll();

        // Subtle horizontal brushed-metal micro lines
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        for (int y = 0; y < getHeight(); y += 3)
            g.drawHorizontalLine(y, 0.0f, full.getWidth());

        // Crisp top specular highlight and outer dark border
        g.setColour(juce::Colours::white.withAlpha(0.75f));
        g.drawHorizontalLine(1, 0.0f, full.getWidth());
        g.setColour(bezelOuter);
        g.drawRect(getLocalBounds(), 2);
    }

    // 2. Left Rack Column — Circular ROKAJ Icon + Extracted Comic Wordmark & Dark Rack Bay
    {
        const auto lr = leftRackBounds_.toFloat();
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);

        float textLeftX = lr.getX() + 6.0f;
        if (rokajIconImg_.isValid())
        {
            const juce::Rectangle<float> iconRect(lr.getX() + 4.0f, 5.0f, 38.0f, 38.0f);
            g.drawImage(rokajIconImg_, iconRect, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
            textLeftX = iconRect.getRight() + 7.0f;
        }

        if (rokajWordmarkImg_.isValid())
        {
            const juce::Rectangle<float> wmRect(textLeftX, 5.0f, 118.0f, 38.0f);
            g.drawImage(rokajWordmarkImg_, wmRect, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid | juce::RectanglePlacement::onlyReduceInSize);
        }
        else
        {
            g.setColour(textDark);
            g.setFont(juce::Font(juce::FontOptions(26.0f, juce::Font::bold)));
            g.drawText("r o k a j", textLeftX, 8.0f, lr.getRight() - textLeftX - 10.0f, 34.0f, juce::Justification::centredLeft);
        }

        // Recessed dark left rack container
        const auto bay = lr.withTrimmedTop(46.0f);
        g.setColour(bezelInner);
        g.fillRoundedRectangle(bay, 5.0f);
        g.setColour(juce::Colour(0xff6b7280));
        g.drawRoundedRectangle(bay, 5.0f, 1.2f);

        // Dark top bank header bar ("BANK")
        g.setColour(juce::Colour(0xff191d23));
        g.fillRect(leftBankBarBounds_);
        g.setColour(textMuted);
        g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        g.drawText("BANK", leftBankBarBounds_.getX() + 6, leftBankBarBounds_.getY(), 46, leftBankBarBounds_.getHeight(), juce::Justification::centredLeft);
    }

    // 3. Left Rack Slot 1: Selected Pad Silver Metallic Card + Steel-Blue FX Sub-Panel
    if (!rackSlot1Bounds_.isEmpty())
    {
        const auto card = rackSlot1Bounds_.toFloat();
        const auto topSilver = card.withHeight(76.0f);
        const auto botSteel = card.withTrimmedTop(76.0f);

        const std::size_t pad = processor_.getSelectedPad();
        const auto sample = processor_.getPadSampleCopy(pad);
        const auto s = processor_.getPadSettingsCopy(pad);
        const auto instInfo = processor_.getPluginHost().getPadInstrumentInfo(pad);
        const char bankChar = static_cast<char>('A' + (pad / rokaj::dsp::kPadsPerBank));
        const int localNum = static_cast<int>((pad % rokaj::dsp::kPadsPerBank) + 1);

        // Silver header plate
        const juce::ColourGradient silverGrad(rackSilverTop, topSilver.getX(), topSilver.getY(), rackSilverBot, topSilver.getX(), topSilver.getBottom(), false);
        g.setGradientFill(silverGrad);
        g.fillRoundedRectangle(topSilver, 4.0f);

        // Signature Structure 2 glowing yellow/amber active indicator bar on left edge
        g.setColour(accentBright);
        g.fillRect(topSilver.getX() + 2.0f, topSilver.getY() + 3.0f, 6.0f, topSilver.getHeight() - 6.0f);
        g.setColour(accent.darker(0.35f));
        g.drawRect(topSilver.getX() + 2.0f, topSilver.getY() + 3.0f, 6.0f, topSilver.getHeight() - 6.0f, 1.0f);

        // Pad title white inset display bar
        const auto nameBox = juce::Rectangle<float>(topSilver.getX() + 12.0f, topSilver.getY() + 5.0f, topSilver.getWidth() - 78.0f, 24.0f);
        g.setColour(juce::Colour(0xfff4f6f8));
        g.fillRoundedRectangle(nameBox, 3.0f);
        g.setColour(juce::Colour(0xff8e97a4));
        g.drawRoundedRectangle(nameBox, 3.0f, 1.0f);

        const juce::String padLabelText = sample
            ? juce::String(sample->name)
            : (instInfo.loaded ? ("VSTi: " + instInfo.name) : juce::String("Empty Pad"));
        const juce::String padTitle = juce::String::charToString(static_cast<juce::juce_wchar>(bankChar))
            + juce::String(localNum) + "  " + padLabelText;
        g.setColour(textDark);
        g.setFont(juce::Font(juce::FontOptions(13.5f, juce::Font::bold)));
        g.drawText(padTitle, nameBox.reduced(6.0f, 0.0f), juce::Justification::centredLeft, true);

        // Cool steel-blue FX summary sub-panel (mirroring Structure 2's RexPlayer / FX rows)
        const juce::ColourGradient steelGrad(steelTop, botSteel.getX(), botSteel.getY(), steelBot, botSteel.getX(), botSteel.getBottom(), false);
        g.setGradientFill(steelGrad);
        g.fillRoundedRectangle(botSteel, 3.0f);

        auto drawSubRow = [&](float rowY, const char* tag, const juce::String& info, bool active) {
            const juce::Rectangle<float> r(botSteel.getX() + 5.0f, rowY, botSteel.getWidth() - 10.0f, 21.0f);
            g.setColour(juce::Colour(0xff10161e));
            g.fillRoundedRectangle(r.getX(), r.getY() + 2.0f, 26.0f, 17.0f, 2.5f);
            g.setColour(active ? accentBright : textMuted);
            g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
            g.drawText(tag, r.getX(), r.getY() + 2.0f, 26.0f, 17.0f, juce::Justification::centred);

            g.setColour(textPrimary);
            g.setFont(juce::Font(juce::FontOptions(12.0f)));
            g.drawText(info, r.withTrimmedLeft(31.0f), juce::Justification::centredLeft, true);
        };

        const juce::String stretchModeTag = (s.stretchMode == rokaj::dsp::StretchMode::Melodic) ? "Melodic" : "Beats";
        const juce::String modeStr = juce::String(s.oneShot ? "1-Shot" : "Hold")
            + (s.loop ? " · Loop" : "")
            + (s.reverse ? " · Rev" : "")
            + (s.stretchEnabled ? (" · Sync " + juce::String(s.stretchBeats) + "b " + stretchModeTag) : "");

        const juce::String fltStr = std::abs(s.filterCutoff) < 0.02f
            ? "Off"
            : (s.filterCutoff < 0.0f
                ? ("LP " + juce::String(static_cast<int>(-s.filterCutoff * 100.0f)) + "%")
                : ("HP " + juce::String(static_cast<int>(s.filterCutoff * 100.0f)) + "%"));
        const juce::String eqStr = "Flt " + fltStr + " · Dirt " + juce::String(static_cast<int>(s.dirtAmount * 100.0f))
            + "% · B:" + juce::String(s.eqLowDb, 0) + " T:" + juce::String(s.eqHighDb, 0);
        const juce::String sendStr = "Cmp " + juce::String(static_cast<int>(s.compAmount * 100.0f)) + "% · Del "
            + juce::String(static_cast<int>(s.delaySend * 100.0f)) + "% · Rev " + juce::String(static_cast<int>(s.reverbSend * 100.0f)) + "%";

        drawSubRow(botSteel.getY() + 4.0f, "SM", modeStr, sample != nullptr || instInfo.loaded);
        drawSubRow(botSteel.getY() + 26.0f, "FX", eqStr,
            std::abs(s.filterCutoff) > 0.02f || s.dirtAmount > 0.02f
            || std::abs(s.eqLowDb) > 0.1f || std::abs(s.eqHighDb) > 0.1f);
        drawSubRow(botSteel.getY() + 48.0f, "FX", sendStr, s.compAmount > 0.02f || s.delaySend > 0.02f || s.reverbSend > 0.02f);

        g.setColour(borderDark);
        g.drawRoundedRectangle(card, 4.0f, 1.2f);
    }

    // 4. Left Rack Slot 2: Transport, Recorder & Project Module
    if (!rackSlot2Bounds_.isEmpty())
    {
        const auto card = rackSlot2Bounds_.toFloat();
        const auto topSilver = card.withHeight(96.0f);
        const auto botSteel = card.withTrimmedTop(96.0f);

        const juce::ColourGradient silverGrad(rackSilverTop, topSilver.getX(), topSilver.getY(), rackSilverBot, topSilver.getX(), topSilver.getBottom(), false);
        g.setGradientFill(silverGrad);
        g.fillRoundedRectangle(topSilver, 4.0f);

        // Amber vertical indicator bar
        g.setColour(processor_.getEngine().isSequencerPlaying() ? accentGreen : accentBright);
        g.fillRect(topSilver.getX() + 2.0f, topSilver.getY() + 3.0f, 6.0f, topSilver.getHeight() - 6.0f);

        // Steel-blue recorder & project sub-panel
        const juce::ColourGradient steelGrad(steelTop, botSteel.getX(), botSteel.getY(), steelBot, botSteel.getX(), botSteel.getBottom(), false);
        g.setGradientFill(steelGrad);
        g.fillRoundedRectangle(botSteel, 3.0f);

        g.setColour(borderDark);
        g.drawRoundedRectangle(card, 4.0f, 1.2f);
    }

    // 5. Left Rack Bottom: File & Plugin Browser Bay + Status Readout
    if (!rackMeshBounds_.isEmpty())
    {
        const auto m = rackMeshBounds_.toFloat();
        const juce::ColourGradient meshGrad(juce::Colour(0xff202630), m.getX(), m.getY(), juce::Colour(0xff13171d), m.getX(), m.getBottom(), false);
        g.setGradientFill(meshGrad);
        g.fillRoundedRectangle(m, 4.0f);

        // Status readout neatly embedded at bottom of browser bay
        g.setColour(textMuted);
        g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        const juce::String statusTxt = "VOICES: " + juce::String(static_cast<int>(processor_.getEngine().getActiveVoiceCount())) + " / 32  ·  ASIO READY";
        g.drawText(statusTxt, rackStatusBounds_.getX() + 6, rackStatusBounds_.getY() + 2, rackStatusBounds_.getWidth() - 116, 24, juce::Justification::centredLeft);

        g.setColour(juce::Colour(0xff3c434e));
        g.drawRoundedRectangle(m, 4.0f, 1.0f);
    }

    // Stereo Master Output Meter & Input Meter
    if (!masterMeterBounds_.isEmpty())
    {
        const auto m = masterMeterBounds_.toFloat();
        g.setColour(bezelInner);
        g.fillRoundedRectangle(m, 3.0f);
        const float halfH = (m.getHeight() - 3.0f) * 0.5f;
        const float wL = std::clamp(meterL_, 0.0f, 1.0f) * (m.getWidth() - 2.0f);
        const float wR = std::clamp(meterR_, 0.0f, 1.0f) * (m.getWidth() - 2.0f);
        g.setColour(meterL_ > 0.9f ? accentRed : accentGreen);
        g.fillRoundedRectangle(m.getX() + 1.0f, m.getY() + 1.0f, wL, halfH, 1.5f);
        g.setColour(meterR_ > 0.9f ? accentRed : accentGreen);
        g.fillRoundedRectangle(m.getX() + 1.0f, m.getY() + halfH + 2.0f, wR, halfH, 1.5f);
    }

    if (!inputMeterBounds_.isEmpty())
    {
        const auto m = inputMeterBounds_.toFloat();
        g.setColour(bezelInner);
        g.fillRoundedRectangle(m, 3.0f);
        const float w = std::clamp(meterIn_, 0.0f, 1.0f) * (m.getWidth() - 2.0f);
        g.setColour(processor_.isRecordingToPad() ? accentRed : accentBright);
        g.fillRoundedRectangle(m.getX() + 1.0f, m.getY() + 1.0f, w, m.getHeight() - 2.0f, 2.0f);
    }

    // 6. Right Main Chassis: Top Tab Dock, Brand Engraving, Curved Silver LCD Bezel & Macro Knob Deck
    {
        // Recessed dark chrome tab dock housing the 5 main tabs
        const auto dock = tabDockBounds_.toFloat().expanded(4.0f, 3.0f);
        g.setColour(bezelInner);
        g.fillRoundedRectangle(dock, 6.0f);
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.drawRoundedRectangle(dock.expanded(1.0f), 7.0f, 1.0f);

        // Top-right comic ROKAJ wordmark + version tag
        const auto brandArea = juce::Rectangle<float>(
            static_cast<float>(tabDockBounds_.getRight()) + 12.0f,
            4.0f,
            static_cast<float>(rightTopBarBounds_.getRight() - tabDockBounds_.getRight()) - 18.0f,
            42.0f);
        if (rokajWordmarkImg_.isValid())
        {
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            const auto wmBox = brandArea.withHeight(26.0f);
            g.drawImage(
                rokajWordmarkImg_,
                wmBox,
                juce::RectanglePlacement::xRight | juce::RectanglePlacement::yMid | juce::RectanglePlacement::onlyReduceInSize);
        }
        else
        {
            g.setColour(juce::Colour(0xff2c333d));
            g.setFont(juce::Font(juce::FontOptions(20.0f, juce::Font::bold)));
            g.drawText("rokaj", brandArea.withHeight(22.0f), juce::Justification::centredRight);
        }
        g.setColour(juce::Colour(0xff525b68));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(
            juce::String::fromUTF8("Version 2.0 \xc2\xb7 Win11"),
            brandArea.withTrimmedTop(26.0f),
            juce::Justification::centredRight);

        // Curved Brushed Silver LCD Surround + Deep Dark Inner Glass Bezel
        const auto outer = lcdBezelOuterBounds_.toFloat();
        const juce::ColourGradient bezelGrad(juce::Colour(0xffdfe4ea), outer.getX(), outer.getY(), juce::Colour(0xff9da6b3), outer.getX(), outer.getBottom(), false);
        g.setGradientFill(bezelGrad);
        g.fillRoundedRectangle(outer, 12.0f);
        g.setColour(juce::Colour(0xff5b6370));
        g.drawRoundedRectangle(outer, 12.0f, 1.4f);

        const auto glass = lcdScreenBounds_.toFloat().expanded(5.0f);
        g.setColour(bezelInner);
        g.fillRoundedRectangle(glass, 9.0f);
        g.setColour(juce::Colour(0xff46505e));
        g.drawRoundedRectangle(glass, 9.0f, 1.2f);

        // Signature Structure 2 sleek dark recessed slot groove beneath LCD
        const auto groove = lcdSlotGrooveBounds_.toFloat();
        g.setColour(bezelInner);
        g.fillRoundedRectangle(groove, 4.0f);
        g.setColour(juce::Colours::white.withAlpha(0.25f));
        g.drawHorizontalLine(static_cast<int>(groove.getBottom()), groove.getX() + 6.0f, groove.getRight() - 6.0f);

        // Deep Recessed Hardware Macro Knob Deck (Bass, Treble, Cutoff, Dirt, Attack, Decay, Master)
        const auto deck = knobDeckBounds_.toFloat();
        const juce::ColourGradient deckGrad(knobDeckTop, deck.getX(), deck.getY(), knobDeckBot, deck.getX(), deck.getBottom(), false);
        g.setGradientFill(deckGrad);
        g.fillRoundedRectangle(deck, 8.0f);
        g.setColour(juce::Colour(0xff4e5764));
        g.drawRoundedRectangle(deck, 8.0f, 1.2f);

        // Subtle vertical divider lines between the 7 knob bays (like Structure 2)
        const float colW = deck.getWidth() / 7.0f;
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        for (int c = 1; c < 7; ++c)
        {
            const float x = deck.getX() + static_cast<float>(c) * colW;
            g.drawVerticalLine(static_cast<int>(x), deck.getY() + 8.0f, deck.getBottom() - 8.0f);
        }
    }
}

void RokajAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced(8);

    // Split into Left Rack Column (~400 px at 1630 px width) and Right Main Chassis
    const int leftW = std::clamp(static_cast<int>(static_cast<float>(area.getWidth()) * 0.258f), 356, 440);
    leftRackBounds_ = area.removeFromLeft(leftW);
    area.removeFromLeft(8);
    auto rightCol = area;

    // --- LEFT RACK COLUMN LAYOUT ---
    auto leftBay = leftRackBounds_.withTrimmedTop(48).reduced(5, 4);

    // Bank strip at top of left rack
    leftBankBarBounds_ = leftBay.removeFromTop(30);
    {
        auto bRow = leftBankBarBounds_.reduced(4, 2);
        bRow.removeFromLeft(46); // "BANK" caption
        for (std::size_t b = 0; b < rokaj::dsp::kNumBanks; ++b)
        {
            bankButtons_[b].setBounds(bRow.removeFromLeft(38));
            bRow.removeFromLeft(3);
        }
        swapModeButton_.setBounds(bRow.removeFromRight(62));
    }

    leftBay.removeFromTop(6);

    // Slot 1: Selected Pad Silver Patch Module (150 px)
    rackSlot1Bounds_ = leftBay.removeFromTop(150);
    {
        auto s1 = rackSlot1Bounds_;
        auto silverTop = s1.removeFromTop(76);
        auto row1 = silverTop.removeFromTop(34).reduced(5, 5);
        rackLoadBtn_.setBounds(row1.removeFromRight(58));

        auto row2 = silverTop.reduced(12, 4);
        rackSoloBtn_.setBounds(row2.removeFromLeft(28).reduced(0, 3));
        row2.removeFromLeft(4);
        rackMuteBtn_.setBounds(row2.removeFromLeft(28).reduced(0, 3));
        row2.removeFromLeft(8);
        rackPadPanSlider_.setBounds(row2.removeFromRight(80));
        row2.removeFromRight(5);
        rackPadVolSlider_.setBounds(row2);
    }

    leftBay.removeFromTop(7);

    // Slot 2: Transport (PLAY | LOOP | REC SEQ | Metro Icon) & Recorder Controls (150 px)
    rackSlot2Bounds_ = leftBay.removeFromTop(150);
    {
        auto s2 = rackSlot2Bounds_;
        auto silverTop = s2.removeFromTop(96).reduced(12, 5);
        auto tRow1 = silverTop.removeFromTop(28);
        const int metroW = 38;
        metroButton_.setBounds(tRow1.removeFromRight(metroW));
        tRow1.removeFromRight(4);
        const int playW = static_cast<int>(static_cast<float>(tRow1.getWidth() - 8) * 0.34f);
        const int loopW = static_cast<int>(static_cast<float>(tRow1.getWidth() - 8) * 0.30f);
        playButton_.setBounds(tRow1.removeFromLeft(playW));
        tRow1.removeFromLeft(4);
        transportLoopButton_.setBounds(tRow1.removeFromLeft(loopW));
        tRow1.removeFromLeft(4);
        seqRecButton_.setBounds(tRow1);

        silverTop.removeFromTop(5);
        auto tRow2 = silverTop.removeFromTop(28);
        bpmSlider_.setBounds(tRow2.removeFromLeft(static_cast<int>(tRow2.getWidth() * 0.54f)));
        tRow2.removeFromLeft(5);
        quantizeCombo_.setBounds(tRow2);

        silverTop.removeFromTop(6);
        masterMeterBounds_ = silverTop.removeFromTop(13);

        auto steelBot = s2.reduced(6, 5);
        auto rRow1 = steelBot.removeFromTop(28);
        recSourceCombo_.setBounds(rRow1.removeFromLeft(112));
        rRow1.removeFromLeft(5);
        recPadButton_.setBounds(rRow1);

        steelBot.removeFromTop(4);
        inputMeterBounds_ = steelBot.removeFromTop(11);
    }

    leftBay.removeFromTop(7);

    // Remaining lower-left area: File & Plugin Browser + Status strip with MIDI -> KEYS button
    rackMeshBounds_ = leftBay;
    auto browserContainer = rackMeshBounds_;
    rackStatusBounds_ = browserContainer.removeFromBottom(28);
    fileBrowser_.setBounds(browserContainer.reduced(4, 4));
    chromaticToggle_.setBounds(rackStatusBounds_.getRight() - 108, rackStatusBounds_.getY() + 2, 102, 24);

    // --- RIGHT MAIN CHASSIS LAYOUT ---
    rightTopBarBounds_ = rightCol.removeFromTop(46);
    {
        const int tabW = 104;
        const int totalTabsW = tabW * 5 + 12;
        const int dockX = rightTopBarBounds_.getX() + std::max(8, (rightTopBarBounds_.getWidth() - totalTabsW) / 2 - 48);
        tabDockBounds_ = juce::Rectangle<int>(dockX, rightTopBarBounds_.getY() + 6, totalTabsW, 32);

        auto tr = tabDockBounds_;
        sampleTabBtn_.setBounds(tr.removeFromLeft(tabW));
        tr.removeFromLeft(3);
        sequenceTabBtn_.setBounds(tr.removeFromLeft(tabW));
        tr.removeFromLeft(3);
        pianoRollTabBtn_.setBounds(tr.removeFromLeft(tabW));
        tr.removeFromLeft(3);
        mixerTabBtn_.setBounds(tr.removeFromLeft(tabW));
        tr.removeFromLeft(3);
        performTabBtn_.setBounds(tr.removeFromLeft(tabW));
    }

    // Bottom always-visible Realistic 3-Octave Piano Keyboard (82 px)
    keyboardBounds_ = rightCol.removeFromBottom(82);
    chromaticKeyboard_.setBounds(keyboardBounds_);
    rightCol.removeFromBottom(6);

    // Bottom 7 Glowing Hardware Macro Knobs Deck (110 px)
    knobDeckBounds_ = rightCol.removeFromBottom(110);
    {
        auto deck = knobDeckBounds_.reduced(8, 6);
        const int colW = deck.getWidth() / 7;
        auto placeMacro = [&](juce::Slider& s, juce::Label& l, bool isMaster) {
            auto col = deck.removeFromLeft(colW);
            l.setBounds(col.removeFromTop(20));
            s.setBounds(isMaster ? col.reduced(2, 0) : col.reduced(6, 2));
        };
        placeMacro(macroBassSlider_, macroBassLabel_, false);
        placeMacro(macroTrebleSlider_, macroTrebleLabel_, false);
        placeMacro(macroCutoffSlider_, macroCutoffLabel_, false);
        placeMacro(macroDirtSlider_, macroDirtLabel_, false);
        placeMacro(macroAttackSlider_, macroAttackLabel_, false);
        placeMacro(macroDecaySlider_, macroDecayLabel_, false);
        placeMacro(macroMasterSlider_, macroMasterLabel_, true);
    }

    rightCol.removeFromBottom(6);

    // Central Beveled Silver LCD Frame + Recessed Dark Slot Groove
    lcdBezelOuterBounds_ = rightCol;
    auto innerBezel = lcdBezelOuterBounds_.reduced(12, 10);
    lcdSlotGrooveBounds_ = innerBezel.removeFromBottom(12).reduced(6, 0);
    innerBezel.removeFromBottom(8);
    lcdScreenBounds_ = innerBezel.reduced(4);

    // Place active view cleanly inside the central LCD screen
    if (activeTab_ == TabMode::Sample)
    {
        auto lcd = lcdScreenBounds_.reduced(4);
        const int padW = static_cast<int>(static_cast<float>(lcd.getWidth()) * 0.49f);
        padGrid_.setBounds(lcd.removeFromLeft(padW));
        lcd.removeFromLeft(8);
        waveformEditor_.setBounds(lcd);
    }
    else if (activeTab_ == TabMode::Sequence)
    {
        sequencerView_.setBounds(lcdScreenBounds_.reduced(3));
    }
    else if (activeTab_ == TabMode::PianoRoll)
    {
        pianoRollView_.setBounds(lcdScreenBounds_.reduced(3));
    }
    else if (activeTab_ == TabMode::Mixer)
    {
        mixerView_.setBounds(lcdScreenBounds_.reduced(3));
    }
    else if (activeTab_ == TabMode::Perform)
    {
        performView_.setBounds(lcdScreenBounds_.reduced(3));
    }
}

bool RokajAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;

    if (key == juce::KeyPress::spaceKey)
    {
        processor_.toggleTransportPlay();
        return true;
    }

    if (activeTab_ == TabMode::Sequence)
    {
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            if (sequencerView_.deleteSelectedSteps())
                return true;
        }
        if (key == juce::KeyPress::escapeKey && sequencerView_.hasSelectedSteps())
        {
            sequencerView_.clearSelection();
            return true;
        }
    }
    else if (activeTab_ == TabMode::PianoRoll)
    {
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            if (pianoRollView_.deleteSelectedNotes())
                return true;
        }
        if (key == juce::KeyPress::escapeKey && pianoRollView_.hasSelectedNotes())
        {
            pianoRollView_.clearSelection();
            return true;
        }
        if (key.getKeyCode() == juce::KeyPress::upKey)
        {
            if (key.getModifiers().isCommandDown())
            {
                pianoRollView_.transposeSelectedNotes(12);
                return true;
            }
            if (key.getModifiers().isShiftDown())
            {
                pianoRollView_.transposeSelectedNotes(1);
                return true;
            }
        }
        if (key.getKeyCode() == juce::KeyPress::downKey)
        {
            if (key.getModifiers().isCommandDown())
            {
                pianoRollView_.transposeSelectedNotes(-12);
                return true;
            }
            if (key.getModifiers().isShiftDown())
            {
                pianoRollView_.transposeSelectedNotes(-1);
                return true;
            }
        }
    }

    if (key.getModifiers().isCommandDown())
    {
        const auto ch = juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(key.getKeyCode()));
        if (ch == 'A')
        {
            if (activeTab_ == TabMode::Sequence)
            {
                sequencerView_.selectAllVisibleSteps();
                return true;
            }
            if (activeTab_ == TabMode::PianoRoll)
            {
                pianoRollView_.selectAllNotes();
                return true;
            }
        }
        if (ch == 'D' && activeTab_ == TabMode::PianoRoll)
        {
            pianoRollView_.duplicateSelectedNotes();
            return true;
        }
        if (ch == 'Q' && activeTab_ == TabMode::PianoRoll)
        {
            pianoRollView_.quantizeNotes();
            return true;
        }
        if (ch == 'Z')
        {
            if (key.getModifiers().isShiftDown())
                processor_.redoPatternEdit();
            else
                processor_.undoPatternEdit();
            sequencerView_.syncFromProcessor();
            pianoRollView_.syncFromProcessor();
            return true;
        }
        if (ch == 'N')
        {
            triggerNewProject();
            return true;
        }
        if (ch == 'O')
        {
            openLoadProjectDialog();
            return true;
        }
        if (ch == 'S')
        {
            openSaveProjectDialog();
            return true;
        }
        if (ch == 'Y')
        {
            processor_.redoPatternEdit();
            sequencerView_.syncFromProcessor();
            pianoRollView_.syncFromProcessor();
            return true;
        }
    }

    if (key == juce::KeyPress::F1Key) { setActiveTab(TabMode::Sample); return true; }
    if (key == juce::KeyPress::F2Key) { setActiveTab(TabMode::Sequence); return true; }
    if (key == juce::KeyPress::F3Key) { setActiveTab(TabMode::PianoRoll); return true; }
    if (key == juce::KeyPress::F4Key) { setActiveTab(TabMode::Mixer); return true; }
    if (key == juce::KeyPress::F5Key) { setActiveTab(TabMode::Perform); return true; }

    // Ableton Live Typing Keyboard inside Piano Roll (takes priority over 16-pad triggers)
    if (activeTab_ == TabMode::PianoRoll && pianoRollView_.isTypingKeyboardEnabled())
    {
        if (pianoRollView_.handleTypingKeyPressed(key))
            return true;
    }

    const int code = static_cast<int>(juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(key.getKeyCode())));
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
                syncRackAndMacros();
            }
            return true;
        }
    }

    return false;
}

bool RokajAudioProcessorEditor::keyStateChanged(bool)
{
    bool handled = false;
    if (pianoRollView_.handleTypingKeyStateChanged())
        handled = true;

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

void RokajAudioProcessorEditor::triggerNewProject()
{
    processor_.resetNewProject();
    refreshAllViews();
}

void RokajAudioProcessorEditor::openLoadSampleForSelectedPad()
{
    const std::size_t pad = processor_.getSelectedPad();
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Load Audio Sample",
        juce::File {},
        processor_.getFileIO().getWildcardForAllFormats());

    fileChooser_->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this, pad](const juce::FileChooser& chooser) {
            const auto f = chooser.getResult();
            if (f.existsAsFile() && processor_.loadAudioFileToPad(pad, f))
                refreshAllViews();
        });
}

void RokajAudioProcessorEditor::openSaveProjectDialog()
{
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Save Rokaj Project",
        rokaj::io::FavoritesManager::getProjectsDirectory().getChildFile("MyBeat.rokaj"),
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
        rokaj::io::FavoritesManager::getProjectsDirectory(),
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
    if (exportDialogWindow_ != nullptr)
    {
        exportDialogWindow_->toFront(true);
        return;
    }

    auto content = std::make_unique<rokaj::ui::ExportDialogComponent>(processor_);
    content->setLookAndFeel(&lookAndFeel_);
    auto* rawContent = content.get();

    juce::DialogWindow::LaunchOptions opts;
    opts.dialogTitle = "Rokaj - Export Audio (WAV / MP3)";
    opts.dialogBackgroundColour = rokaj::ui::colours::bgPanel;
    opts.content.setOwned(content.release());
    opts.componentToCentreAround = this;
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = false;
    opts.resizable = false;

    auto* dw = opts.launchAsync();
    if (dw != nullptr)
    {
        dw->setLookAndFeel(&lookAndFeel_);
        exportDialogWindow_ = dw;
        rawContent->onRequestClose = [safeDw = juce::Component::SafePointer<juce::DialogWindow>(dw)] {
            if (safeDw != nullptr)
                safeDw->exitModalState(0);
        };
    }
}
