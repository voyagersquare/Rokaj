#include "ExportDialogComponent.h"
#include "../FavoritesManager.h"
#include "RokajLookAndFeel.h"

namespace rokaj::ui
{

ExportDialogComponent::ExportDialogComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
    auto styleLabel = [](juce::Label& l, const juce::String& text, float fontSize = 13.0f, bool bold = true) {
        l.setText(text, juce::dontSendNotification);
        l.setFont(juce::Font(juce::FontOptions(fontSize, bold ? juce::Font::bold : juce::Font::plain)));
        l.setColour(juce::Label::textColourId, colours::textPrimary);
        l.setJustificationType(juce::Justification::centredLeft);
    };

    styleLabel(headerLabel_, "EXPORT AUDIO  (WAV / MP3)", 16.0f, true);
    headerLabel_.setColour(juce::Label::textColourId, colours::accentBright);
    addAndMakeVisible(headerLabel_);

    styleLabel(sourceLabel_, "Export Source:", 13.0f, true);
    addAndMakeVisible(sourceLabel_);

    sourceCombo_.addItem("Active Pattern Loop", 1);
    sourceCombo_.addItem("Full Song Chain", 2);
    sourceCombo_.addItem("Selected Pad Sample", 3);
    sourceCombo_.setSelectedId(processor_.isSongModeEnabled() ? 2 : 1, juce::dontSendNotification);
    sourceCombo_.onChange = [this] {
        updateControlStates();
        const auto cur = juce::File(outputPathEdit_.getText());
        const auto dir = cur.getParentDirectory().isDirectory()
            ? cur.getParentDirectory()
            : rokaj::io::FavoritesManager::getExportsDirectory();
        juce::String base = "RokajPattern";
        if (sourceCombo_.getSelectedId() == 2) base = "RokajSong";
        else if (sourceCombo_.getSelectedId() == 3) base = "RokajPad";
        const juce::String ext = (selectedFormat_ == rokaj::io::ExportFormat::Mp3) ? ".mp3" : ".wav";
        outputPathEdit_.setText(dir.getChildFile(base + ext).getFullPathName(), false);
    };
    addAndMakeVisible(sourceCombo_);

    styleLabel(formatLabel_, "Format:", 13.0f, true);
    addAndMakeVisible(formatLabel_);

    wavFormatBtn_.onClick = [this] { setFormat(rokaj::io::ExportFormat::Wav); };
    mp3FormatBtn_.onClick = [this] { setFormat(rokaj::io::ExportFormat::Mp3); };
    addAndMakeVisible(wavFormatBtn_);
    addAndMakeVisible(mp3FormatBtn_);

    styleLabel(sampleRateLabel_, "Sample Rate:", 12.5f, false);
    addAndMakeVisible(sampleRateLabel_);
    sampleRateCombo_.addItem("44100 Hz (CD)", 44100);
    sampleRateCombo_.addItem("48000 Hz (Studio)", 48000);
    sampleRateCombo_.addItem("96000 Hz (Hi-Res WAV)", 96000);
    sampleRateCombo_.setSelectedId(48000, juce::dontSendNotification);
    addAndMakeVisible(sampleRateCombo_);

    styleLabel(channelsLabel_, "Channels:", 12.5f, false);
    addAndMakeVisible(channelsLabel_);
    channelsCombo_.addItem("Stereo", 2);
    channelsCombo_.addItem("Mono", 1);
    channelsCombo_.setSelectedId(2, juce::dontSendNotification);
    channelsCombo_.onChange = [this] { updateControlStates(); };
    addAndMakeVisible(channelsCombo_);

    // WAV section
    styleLabel(wavBitDepthLabel_, "Bit Depth:", 12.5f, false);
    addAndMakeVisible(wavBitDepthLabel_);
    wavBitDepthCombo_.addItem("16-bit PCM", 16);
    wavBitDepthCombo_.addItem("24-bit PCM (Standard)", 24);
    wavBitDepthCombo_.addItem("32-bit Float", 32);
    wavBitDepthCombo_.setSelectedId(24, juce::dontSendNotification);
    wavBitDepthCombo_.onChange = [this] { updateControlStates(); };
    addAndMakeVisible(wavBitDepthCombo_);

    styleLabel(wavDitherLabel_, "Dithering:", 12.5f, false);
    addAndMakeVisible(wavDitherLabel_);
    wavDitherCombo_.addItem("Off", 1);
    wavDitherCombo_.addItem("Triangular (TPDF)", 2);
    wavDitherCombo_.setSelectedId(2, juce::dontSendNotification);
    addAndMakeVisible(wavDitherCombo_);

    // MP3 section
    styleLabel(mp3BitrateLabel_, "Bitrate:", 12.5f, false);
    addAndMakeVisible(mp3BitrateLabel_);
    mp3BitrateCombo_.addItem("128 kbps", 128);
    mp3BitrateCombo_.addItem("192 kbps", 192);
    mp3BitrateCombo_.addItem("256 kbps", 256);
    mp3BitrateCombo_.addItem("320 kbps (Best)", 320);
    mp3BitrateCombo_.setSelectedId(320, juce::dontSendNotification);
    addAndMakeVisible(mp3BitrateCombo_);

    styleLabel(mp3ModeLabel_, "MP3 Mode:", 12.5f, false);
    addAndMakeVisible(mp3ModeLabel_);
    mp3ModeCombo_.addItem("Joint Stereo", 1);
    mp3ModeCombo_.addItem("Stereo", 2);
    mp3ModeCombo_.addItem("Mono", 3);
    mp3ModeCombo_.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(mp3ModeCombo_);

    // Tail & Normalize
    styleLabel(tailLabel_, "FX Tail:", 12.5f, false);
    addAndMakeVisible(tailLabel_);
    tailCombo_.addItem("0 s (Exact Loop)", 1);
    tailCombo_.addItem("1 s (Short Tail)", 2);
    tailCombo_.addItem("2 s (Reverb Tail)", 3);
    tailCombo_.addItem("4 s (Long Tail)", 4);
    tailCombo_.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(tailCombo_);

    normalizeBtn_.setClickingTogglesState(true);
    normalizeBtn_.setColour(juce::TextButton::buttonOnColourId, colours::accentGreen);
    addAndMakeVisible(normalizeBtn_);

    // Output file path
    styleLabel(outputLabel_, "Output File:", 13.0f, true);
    addAndMakeVisible(outputLabel_);

    const auto defaultFile = rokaj::io::FavoritesManager::getExportsDirectory()
        .getChildFile(processor_.isSongModeEnabled() ? "RokajSong.wav" : "RokajPattern.wav");
    outputPathEdit_.setText(defaultFile.getFullPathName(), false);
    outputPathEdit_.setFont(juce::Font(juce::FontOptions(13.0f)));
    outputPathEdit_.setColour(juce::TextEditor::backgroundColourId, colours::bgDark);
    outputPathEdit_.setColour(juce::TextEditor::outlineColourId, colours::border);
    outputPathEdit_.setColour(juce::TextEditor::focusedOutlineColourId, colours::accent);
    outputPathEdit_.setColour(juce::TextEditor::textColourId, colours::textPrimary);
    addAndMakeVisible(outputPathEdit_);

    browseBtn_.onClick = [this] { openBrowseDialog(); };
    addAndMakeVisible(browseBtn_);

    statusLabel_.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
    statusLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    statusLabel_.setText("Configure export settings and click Export Audio.", juce::dontSendNotification);
    addAndMakeVisible(statusLabel_);

    cancelBtn_.onClick = [this] {
        if (onRequestClose)
            onRequestClose();
    };
    addAndMakeVisible(cancelBtn_);

    exportBtn_.setColour(juce::TextButton::buttonColourId, colours::accentBright);
    exportBtn_.setColour(juce::TextButton::buttonOnColourId, colours::accentBright);
    exportBtn_.onClick = [this] { runExport(); };
    addAndMakeVisible(exportBtn_);

    setFormat(rokaj::io::ExportFormat::Wav);
    setSize(580, 490);
}

void ExportDialogComponent::setFormat(rokaj::io::ExportFormat fmt)
{
    selectedFormat_ = fmt;

    const bool isWav = (fmt == rokaj::io::ExportFormat::Wav);
    wavFormatBtn_.setToggleState(isWav, juce::dontSendNotification);
    wavFormatBtn_.setColour(juce::TextButton::buttonColourId, isWav ? colours::accentBright : juce::Colour(0xff2c3442));
    mp3FormatBtn_.setToggleState(!isWav, juce::dontSendNotification);
    mp3FormatBtn_.setColour(juce::TextButton::buttonColourId, !isWav ? colours::accentBright : juce::Colour(0xff2c3442));

    if (!isWav && sampleRateCombo_.getSelectedId() == 96000)
        sampleRateCombo_.setSelectedId(48000, juce::dontSendNotification);

    updateOutputFileExtension();
    updateControlStates();
    repaint();
}

void ExportDialogComponent::updateOutputFileExtension()
{
    const juce::String curText = outputPathEdit_.getText().trim();
    if (curText.isEmpty())
        return;

    juce::File f(curText);
    const juce::String targetExt = (selectedFormat_ == rokaj::io::ExportFormat::Mp3) ? ".mp3" : ".wav";
    outputPathEdit_.setText(f.withFileExtension(targetExt).getFullPathName(), false);
}

void ExportDialogComponent::updateControlStates()
{
    const bool isWav = (selectedFormat_ == rokaj::io::ExportFormat::Wav);
    const bool isMp3 = !isWav;
    const bool isMono = (channelsCombo_.getSelectedId() == 1);
    const bool isPad = (sourceCombo_.getSelectedId() == 3);

    sampleRateCombo_.setItemEnabled(96000, isWav);

    wavBitDepthLabel_.setEnabled(isWav);
    wavBitDepthCombo_.setEnabled(isWav);
    const bool canDither = isWav && (wavBitDepthCombo_.getSelectedId() == 16);
    wavDitherLabel_.setEnabled(canDither);
    wavDitherCombo_.setEnabled(canDither);

    mp3BitrateLabel_.setEnabled(isMp3);
    mp3BitrateCombo_.setEnabled(isMp3);
    mp3ModeLabel_.setEnabled(isMp3 && !isMono);
    mp3ModeCombo_.setEnabled(isMp3 && !isMono);
    if (isMono)
        mp3ModeCombo_.setSelectedId(3, juce::dontSendNotification);

    tailLabel_.setEnabled(!isPad);
    tailCombo_.setEnabled(!isPad);
}

void ExportDialogComponent::openBrowseDialog()
{
    const bool isMp3 = (selectedFormat_ == rokaj::io::ExportFormat::Mp3);
    const juce::String wildcard = isMp3 ? "*.mp3" : "*.wav";
    const juce::File currentFile(outputPathEdit_.getText().trim());

    fileChooser_ = std::make_unique<juce::FileChooser>(
        isMp3 ? "Export MP3 Audio" : "Export WAV Audio",
        currentFile,
        wildcard);

    fileChooser_->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this, isMp3](const juce::FileChooser& chooser) {
            auto f = chooser.getResult();
            if (f != juce::File {})
            {
                const juce::String ext = isMp3 ? ".mp3" : ".wav";
                if (!f.hasFileExtension(ext))
                    f = f.withFileExtension(ext);
                outputPathEdit_.setText(f.getFullPathName(), false);
            }
        });
}

void ExportDialogComponent::runExport()
{
    const juce::String pathStr = outputPathEdit_.getText().trim();
    if (pathStr.isEmpty())
    {
        statusLabel_.setColour(juce::Label::textColourId, colours::accentRed);
        statusLabel_.setText("Please choose an output file path.", juce::dontSendNotification);
        return;
    }

    juce::File target(pathStr);
    const juce::String requiredExt = (selectedFormat_ == rokaj::io::ExportFormat::Mp3) ? ".mp3" : ".wav";
    if (!target.hasFileExtension(requiredExt))
        target = target.withFileExtension(requiredExt);

    rokaj::io::ExportOptions opts {};
    const int srcId = sourceCombo_.getSelectedId();
    opts.source = (srcId == 2)
        ? rokaj::io::ExportSource::FullSong
        : (srcId == 3 ? rokaj::io::ExportSource::SelectedPad : rokaj::io::ExportSource::ActivePattern);

    opts.format = selectedFormat_;
    opts.sampleRate = static_cast<double>(sampleRateCombo_.getSelectedId() > 0 ? sampleRateCombo_.getSelectedId() : 48000);
    opts.mono = (channelsCombo_.getSelectedId() == 1);

    opts.wavBitDepth = wavBitDepthCombo_.getSelectedId() > 0 ? wavBitDepthCombo_.getSelectedId() : 24;
    opts.wavDither = (wavDitherCombo_.getSelectedId() == 2);

    opts.mp3BitrateKbps = mp3BitrateCombo_.getSelectedId() > 0 ? mp3BitrateCombo_.getSelectedId() : 320;
    const int mp3ModeId = mp3ModeCombo_.getSelectedId();
    opts.mp3Mode = (mp3ModeId == 2)
        ? rokaj::io::Mp3ChannelMode::Stereo
        : (mp3ModeId == 3 ? rokaj::io::Mp3ChannelMode::Mono : rokaj::io::Mp3ChannelMode::JointStereo);

    const int tailId = tailCombo_.getSelectedId();
    opts.tailSeconds = (tailId == 2) ? 1.0 : (tailId == 3 ? 2.0 : (tailId == 4 ? 4.0 : 0.0));
    opts.normalize = normalizeBtn_.getToggleState();

    juce::String err;
    if (processor_.exportAudio(target, opts, err))
    {
        statusLabel_.setColour(juce::Label::textColourId, colours::accentGreen);
        statusLabel_.setText("Exported: " + target.getFileName(), juce::dontSendNotification);

        juce::Timer::callAfterDelay(650, [safe = juce::Component::SafePointer<ExportDialogComponent>(this)] {
            if (safe != nullptr && safe->onRequestClose)
                safe->onRequestClose();
        });
    }
    else
    {
        statusLabel_.setColour(juce::Label::textColourId, colours::accentRed);
        statusLabel_.setText("Export failed: " + (err.isNotEmpty() ? err : "Unknown error"), juce::dontSendNotification);
    }
}

void ExportDialogComponent::paint(juce::Graphics& g)
{
    g.fillAll(colours::bgPanel);

    const bool isWav = (selectedFormat_ == rokaj::io::ExportFormat::Wav);

    auto drawCard = [&](const juce::Rectangle<int>& r, const juce::String& title, bool active) {
        const auto rf = r.toFloat();
        g.setColour(active ? juce::Colour(0xff1e2938) : juce::Colour(0xff171d26));
        g.fillRoundedRectangle(rf, 6.0f);
        g.setColour(active ? colours::accent.withAlpha(0.75f) : colours::border.withAlpha(0.45f));
        g.drawRoundedRectangle(rf.reduced(0.5f), 6.0f, active ? 1.5f : 1.0f);
        g.setColour(active ? colours::accentBright : colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        g.drawText(title, r.getX() + 10, r.getY() + 5, r.getWidth() - 20, 18, juce::Justification::centredLeft);
    };

    drawCard(wavCardBounds_, "WAV SETTINGS", isWav);
    drawCard(mp3CardBounds_, "MP3 SETTINGS", !isWav);
}

void ExportDialogComponent::resized()
{
    auto area = getLocalBounds().reduced(16);

    headerLabel_.setBounds(area.removeFromTop(26));
    area.removeFromTop(8);

    // Row 1: Source
    auto rowSource = area.removeFromTop(30);
    sourceLabel_.setBounds(rowSource.removeFromLeft(116));
    sourceCombo_.setBounds(rowSource);
    area.removeFromTop(8);

    // Row 2: Format toggle buttons (WAV | MP3)
    auto rowFmt = area.removeFromTop(32);
    formatLabel_.setBounds(rowFmt.removeFromLeft(116));
    const int fmtW = (rowFmt.getWidth() - 8) / 2;
    wavFormatBtn_.setBounds(rowFmt.removeFromLeft(fmtW));
    rowFmt.removeFromLeft(8);
    mp3FormatBtn_.setBounds(rowFmt);
    area.removeFromTop(10);

    // Row 3: Sample Rate & Channels
    auto rowAudio = area.removeFromTop(28);
    sampleRateLabel_.setBounds(rowAudio.removeFromLeft(96));
    sampleRateCombo_.setBounds(rowAudio.removeFromLeft(182));
    rowAudio.removeFromLeft(16);
    channelsLabel_.setBounds(rowAudio.removeFromLeft(74));
    channelsCombo_.setBounds(rowAudio);
    area.removeFromTop(12);

    // Row 4: Two side-by-side cards (WAV Settings | MP3 Settings)
    auto cardsRow = area.removeFromTop(104);
    const int cardW = (cardsRow.getWidth() - 10) / 2;
    wavCardBounds_ = cardsRow.removeFromLeft(cardW);
    cardsRow.removeFromLeft(10);
    mp3CardBounds_ = cardsRow;

    {
        auto w = wavCardBounds_.withTrimmedTop(26).reduced(10, 6);
        auto r1 = w.removeFromTop(28);
        wavBitDepthLabel_.setBounds(r1.removeFromLeft(78));
        wavBitDepthCombo_.setBounds(r1);
        w.removeFromTop(8);
        auto r2 = w.removeFromTop(28);
        wavDitherLabel_.setBounds(r2.removeFromLeft(78));
        wavDitherCombo_.setBounds(r2);
    }

    {
        auto m = mp3CardBounds_.withTrimmedTop(26).reduced(10, 6);
        auto r1 = m.removeFromTop(28);
        mp3BitrateLabel_.setBounds(r1.removeFromLeft(78));
        mp3BitrateCombo_.setBounds(r1);
        m.removeFromTop(8);
        auto r2 = m.removeFromTop(28);
        mp3ModeLabel_.setBounds(r2.removeFromLeft(78));
        mp3ModeCombo_.setBounds(r2);
    }

    area.removeFromTop(12);

    // Row 5: FX Tail + Normalize
    auto rowMaster = area.removeFromTop(30);
    tailLabel_.setBounds(rowMaster.removeFromLeft(74));
    tailCombo_.setBounds(rowMaster.removeFromLeft(186));
    rowMaster.removeFromLeft(16);
    normalizeBtn_.setBounds(rowMaster);
    area.removeFromTop(12);

    // Row 6: Output File Path + Browse...
    outputLabel_.setBounds(area.removeFromTop(20));
    area.removeFromTop(4);
    auto rowFile = area.removeFromTop(30);
    browseBtn_.setBounds(rowFile.removeFromRight(94));
    rowFile.removeFromRight(6);
    outputPathEdit_.setBounds(rowFile);
    area.removeFromTop(12);

    // Bottom Action Row
    auto botRow = area.removeFromBottom(34);
    exportBtn_.setBounds(botRow.removeFromRight(142));
    botRow.removeFromRight(8);
    cancelBtn_.setBounds(botRow.removeFromRight(96));
    statusLabel_.setBounds(botRow);
}

} // namespace rokaj::ui
