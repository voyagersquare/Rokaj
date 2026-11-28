#include "WaveformEditorComponent.h"
#include "RokajLookAndFeel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace rokaj::ui
{

namespace
{
struct ColorOpt
{
    const char* name;
    std::uint32_t argb;
};

constexpr std::array<ColorOpt, 10> kPadColors { {
    { "Coral Red",   0xffe11d48U },
    { "Orange",      0xfff97316U },
    { "Amber Gold",  0xfff59e0bU },
    { "Lime",        0xff84cc16U },
    { "Emerald",     0xff10b981U },
    { "Cyan",        0xff06b6d4U },
    { "Sky Blue",    0xff3b82f6U },
    { "Indigo",      0xff6366f1U },
    { "Violet",      0xff8b5cf6U },
    { "Magenta",     0xffec4899U }
} };
} // namespace

WaveformEditorComponent::WaveformEditorComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
    titleLabel_.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    titleLabel_.setColour(juce::Label::textColourId, colours::textPrimary);
    addAndMakeVisible(titleLabel_);

    infoLabel_.setFont(juce::Font(juce::FontOptions(11.0f)));
    infoLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    infoLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(infoLabel_);

    colorButton_.setTooltip("Pad Color");
    colorButton_.onClick = [this] { showColorMenu(); };
    addAndMakeVisible(colorButton_);

    for (auto* btn : { &loadButton_, &cropButton_, &normalizeButton_, &clearButton_,
                       &zoomOutButton_, &zoomFitButton_, &zoomInButton_,
                       &autoChopButton_, &sliceGridButton_, &applySlicesButton_ })
        addAndMakeVisible(*btn);

    loadButton_.onClick = [this] {
        const std::size_t pad = processor_.getSelectedPad();
        fileChooser_ = std::make_unique<juce::FileChooser>(
            "Load Sample",
            juce::File {},
            processor_.getFileIO().getWildcardForAllFormats());

        fileChooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this, pad](const juce::FileChooser& chooser) {
                const auto f = chooser.getResult();
                if (f.existsAsFile() && processor_.loadAudioFileToPad(pad, f))
                {
                    previewSlices_.clear();
                    zoom_ = 1.0f;
                    viewStart_ = 0.0f;
                    syncFromSelectedPad();
                    if (onPadModified)
                        onPadModified();
                }
            });
    };

    cropButton_.onClick = [this] {
        processor_.cropPadToTrim(processor_.getSelectedPad());
        previewSlices_.clear();
        zoom_ = 1.0f;
        viewStart_ = 0.0f;
        syncFromSelectedPad();
        if (onPadModified)
            onPadModified();
    };

    normalizeButton_.onClick = [this] {
        processor_.normalizePad(processor_.getSelectedPad());
        syncFromSelectedPad();
        if (onPadModified)
            onPadModified();
    };

    clearButton_.onClick = [this] {
        processor_.clearPad(processor_.getSelectedPad());
        previewSlices_.clear();
        syncFromSelectedPad();
        if (onPadModified)
            onPadModified();
    };

    zoomOutButton_.onClick = [this] { setZoom(zoom_ * 0.65f, viewStart_ + 0.5f / zoom_); };
    zoomInButton_.onClick = [this] { setZoom(zoom_ * 1.55f, viewStart_ + 0.5f / zoom_); };
    zoomFitButton_.onClick = [this] { setZoom(1.0f, 0.0f); };

    // Auto-Chop & Equal Slice controls
    autoChopButton_.setColour(juce::TextButton::buttonColourId, colours::accentCyan.darker(0.35f));
    autoChopButton_.onClick = [this] { runAutoChopTransient(); };

    sliceGridButton_.onClick = [this] { showSliceMenu(); };

    applySlicesButton_.setColour(juce::TextButton::buttonColourId, colours::accent.darker(0.2f));
    applySlicesButton_.setEnabled(false);
    applySlicesButton_.onClick = [this] {
        if (!previewSlices_.empty())
        {
            processor_.applySlicesToPads(processor_.getSelectedPad(), previewSlices_, true);
            previewSlices_.clear();
            applySlicesButton_.setEnabled(false);
            syncFromSelectedPad();
            if (onPadModified)
                onPadModified();
        }
    };

    chopSensSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    chopSensSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    chopSensSlider_.setRange(0.1, 0.95, 0.01);
    chopSensSlider_.setValue(0.55, juce::dontSendNotification);
    chopSensSlider_.setTooltip("Auto-Chop Transient Sensitivity");
    chopSensSlider_.onValueChange = [this] {
        if (!previewSlices_.empty())
            runAutoChopTransient();
    };
    addAndMakeVisible(chopSensSlider_);

    setupKnob(gainSlider_, gainLabel_, "VOLUME", -48.0, 12.0, 0.1, " dB");
    setupKnob(pitchSlider_, pitchLabel_, "PITCH", -24.0, 24.0, 0.1, " st");
    setupKnob(panSlider_, panLabel_, "PAN", -1.0, 1.0, 0.01, "");
    setupKnob(attackSlider_, attackLabel_, "ATTACK", 0.0, 1000.0, 1.0, " ms");
    setupKnob(releaseSlider_, releaseLabel_, "RELEASE", 1.0, 3000.0, 1.0, " ms");

    for (auto* toggle : { &oneShotButton_, &loopButton_, &reverseButton_, &stretchButton_ })
    {
        toggle->setClickingTogglesState(true);
        toggle->onClick = [this] { pushSettingsToProcessor(); };
        addAndMakeVisible(*toggle);
    }

    oneShotButton_.setColour(juce::TextButton::buttonOnColourId, colours::accentCyan);
    loopButton_.setColour(juce::TextButton::buttonOnColourId, colours::accentGreen);
    reverseButton_.setColour(juce::TextButton::buttonOnColourId, colours::accentAmber);
    stretchButton_.setColour(juce::TextButton::buttonOnColourId, colours::accent);

    stretchBeatsCombo_.addItem("1 Beat", 1);
    stretchBeatsCombo_.addItem("2 Beats", 2);
    stretchBeatsCombo_.addItem("4 Beats", 4);
    stretchBeatsCombo_.addItem("8 Beats", 8);
    stretchBeatsCombo_.addItem("16 Beats", 16);
    stretchBeatsCombo_.onChange = [this] { pushSettingsToProcessor(); };
    addAndMakeVisible(stretchBeatsCombo_);

    chokeCombo_.addItem("Choke: Off", 1);
    chokeCombo_.addItem("Choke: 1", 2);
    chokeCombo_.addItem("Choke: 2", 3);
    chokeCombo_.addItem("Choke: 3", 4);
    chokeCombo_.addItem("Choke: 4", 5);
    chokeCombo_.onChange = [this] { pushSettingsToProcessor(); };
    addAndMakeVisible(chokeCombo_);

    syncFromSelectedPad();
}

void WaveformEditorComponent::setupKnob(
    juce::Slider& slider,
    juce::Label& label,
    const juce::String& title,
    double minVal,
    double maxVal,
    double step,
    const juce::String& suffix)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 18);
    slider.setRange(minVal, maxVal, step);
    slider.setTextValueSuffix(suffix);
    slider.setColour(juce::Slider::rotarySliderFillColourId, colours::accent);
    slider.onValueChange = [this] { pushSettingsToProcessor(); };
    addAndMakeVisible(slider);

    label.setText(title, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    label.setColour(juce::Label::textColourId, colours::textMuted);
    addAndMakeVisible(label);
}

void WaveformEditorComponent::setZoom(float newZoom, float anchorNormalized)
{
    const float clampedZoom = std::clamp(newZoom, 1.0f, 16.0f);
    const float oldVisible = 1.0f / zoom_;
    const float newVisible = 1.0f / clampedZoom;
    const float relAnchor = std::clamp((anchorNormalized - viewStart_) / std::max(1e-4f, oldVisible), 0.0f, 1.0f);

    zoom_ = clampedZoom;
    viewStart_ = std::clamp(anchorNormalized - relAnchor * newVisible, 0.0f, std::max(0.0f, 1.0f - newVisible));
    repaint();
}

void WaveformEditorComponent::runAutoChopTransient()
{
    const std::size_t pad = processor_.getSelectedPad();
    const auto sample = processor_.getPadSampleCopy(pad);
    if (!sample || sample->empty())
        return;

    const auto s = processor_.getPadSettingsCopy(pad);
    previewSlices_ = rokaj::dsp::SampleSlicer::sliceByTransients(
        *sample,
        s.startNormalized,
        s.endNormalized,
        static_cast<float>(chopSensSlider_.getValue()),
        16,
        55.0);

    applySlicesButton_.setEnabled(!previewSlices_.empty());
    applySlicesButton_.setButtonText("To Pads (" + juce::String(static_cast<int>(previewSlices_.size())) + ")");
    repaint();
}

void WaveformEditorComponent::showSliceMenu()
{
    const std::size_t pad = processor_.getSelectedPad();
    const auto sample = processor_.getPadSampleCopy(pad);
    if (!sample || sample->empty())
        return;

    juce::PopupMenu menu;
    menu.addItem(2, "Equal 2 Slices");
    menu.addItem(4, "Equal 4 Slices");
    menu.addItem(8, "Equal 8 Slices");
    menu.addItem(16, "Equal 16 Slices");
    menu.addSeparator();
    menu.addItem(99, "Clear Slice Preview");

    menu.showMenuAsync(juce::PopupMenu::Options {}.withTargetComponent(&sliceGridButton_), [this, pad](int choice) {
        if (choice == 99)
        {
            previewSlices_.clear();
            applySlicesButton_.setEnabled(false);
            applySlicesButton_.setButtonText("To Pads");
            repaint();
            return;
        }
        if (choice == 2 || choice == 4 || choice == 8 || choice == 16)
        {
            const auto s = processor_.getPadSettingsCopy(pad);
            previewSlices_ = rokaj::dsp::SampleSlicer::sliceEqual(s.startNormalized, s.endNormalized, static_cast<std::size_t>(choice));
            applySlicesButton_.setEnabled(!previewSlices_.empty());
            applySlicesButton_.setButtonText("To Pads (" + juce::String(static_cast<int>(previewSlices_.size())) + ")");
            repaint();
        }
    });
}

void WaveformEditorComponent::showColorMenu()
{
    const std::size_t pad = processor_.getSelectedPad();
    juce::PopupMenu menu;
    for (std::size_t i = 0; i < kPadColors.size(); ++i)
        menu.addItem(static_cast<int>(i + 1), kPadColors[i].name);

    menu.showMenuAsync(juce::PopupMenu::Options {}.withTargetComponent(&colorButton_), [this, pad](int choice) {
        if (choice >= 1 && choice <= static_cast<int>(kPadColors.size()))
        {
            auto s = processor_.getPadSettingsCopy(pad);
            s.colourArgb = kPadColors[static_cast<std::size_t>(choice - 1)].argb;
            processor_.updatePadSettings(pad, s);
            syncFromSelectedPad();
            if (onPadModified)
                onPadModified();
        }
    });
}

void WaveformEditorComponent::syncFromSelectedPad()
{
    suppressCallbacks_ = true;

    const std::size_t pad = processor_.getSelectedPad();
    const char bankChar = static_cast<char>('A' + (pad / rokaj::dsp::kPadsPerBank));
    const int localNum = static_cast<int>((pad % rokaj::dsp::kPadsPerBank) + 1);
    const auto sample = processor_.getPadSampleCopy(pad);
    const auto s = processor_.getPadSettingsCopy(pad);

    colorButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(s.colourArgb));

    const juce::String padTag = juce::String::charToString(static_cast<juce::juce_wchar>(bankChar)) + juce::String(localNum);
    if (sample && !sample->empty())
    {
        titleLabel_.setText(padTag + "  •  " + juce::String(sample->name), juce::dontSendNotification);
        const double dur = static_cast<double>(sample->numSamples()) / std::max(1.0, sample->sampleRate);
        infoLabel_.setText(juce::String(dur, 2) + " s | " + juce::String(static_cast<int>(sample->sampleRate)) + " Hz", juce::dontSendNotification);
    }
    else
    {
        titleLabel_.setText(padTag + "  •  Empty Pad", juce::dontSendNotification);
        infoLabel_.setText("Drop audio or Load", juce::dontSendNotification);
    }

    gainSlider_.setValue(s.gainDb, juce::dontSendNotification);
    pitchSlider_.setValue(s.pitchSemitones, juce::dontSendNotification);
    panSlider_.setValue(s.pan, juce::dontSendNotification);
    attackSlider_.setValue(s.attackMs, juce::dontSendNotification);
    releaseSlider_.setValue(s.releaseMs, juce::dontSendNotification);

    oneShotButton_.setToggleState(s.oneShot, juce::dontSendNotification);
    oneShotButton_.setButtonText(s.oneShot ? "1-SHOT" : "HOLD");
    loopButton_.setToggleState(s.loop, juce::dontSendNotification);
    reverseButton_.setToggleState(s.reverse, juce::dontSendNotification);
    stretchButton_.setToggleState(s.stretchEnabled, juce::dontSendNotification);
    stretchBeatsCombo_.setSelectedId(s.stretchBeats, juce::dontSendNotification);
    chokeCombo_.setSelectedId(s.chokeGroup + 1, juce::dontSendNotification);

    if (previewSlices_.empty())
    {
        applySlicesButton_.setEnabled(false);
        applySlicesButton_.setButtonText("To Pads");
    }

    suppressCallbacks_ = false;
    repaint();
}

void WaveformEditorComponent::pushSettingsToProcessor()
{
    if (suppressCallbacks_)
        return;

    const std::size_t pad = processor_.getSelectedPad();
    auto s = processor_.getPadSettingsCopy(pad);
    s.gainDb = static_cast<float>(gainSlider_.getValue());
    s.pitchSemitones = static_cast<float>(pitchSlider_.getValue());
    s.pan = static_cast<float>(panSlider_.getValue());
    s.attackMs = static_cast<float>(attackSlider_.getValue());
    s.releaseMs = static_cast<float>(releaseSlider_.getValue());
    s.oneShot = oneShotButton_.getToggleState();
    oneShotButton_.setButtonText(s.oneShot ? "1-SHOT" : "HOLD");
    s.loop = loopButton_.getToggleState();
    s.reverse = reverseButton_.getToggleState();
    s.stretchEnabled = stretchButton_.getToggleState();
    if (stretchBeatsCombo_.getSelectedId() > 0)
        s.stretchBeats = stretchBeatsCombo_.getSelectedId();
    s.chokeGroup = std::max(0, chokeCombo_.getSelectedId() - 1);

    processor_.updatePadSettings(pad, s);
    if (onPadModified)
        onPadModified();
    repaint();
}

juce::Rectangle<float> WaveformEditorComponent::getWaveformArea() const noexcept
{
    return waveformBounds_.toFloat().reduced(2.0f);
}

float WaveformEditorComponent::normToScreenX(float norm, const juce::Rectangle<float>& wf) const noexcept
{
    const float visibleSpan = 1.0f / zoom_;
    return wf.getX() + ((norm - viewStart_) / visibleSpan) * wf.getWidth();
}

float WaveformEditorComponent::screenXToNorm(float x, const juce::Rectangle<float>& wf) const noexcept
{
    const float visibleSpan = 1.0f / zoom_;
    const float rel = (x - wf.getX()) / std::max(1.0f, wf.getWidth());
    return std::clamp(viewStart_ + rel * visibleSpan, 0.0f, 1.0f);
}

void WaveformEditorComponent::paint(juce::Graphics& g)
{
    const auto panel = getLocalBounds().toFloat();
    g.setColour(colours::bgPanel);
    g.fillRoundedRectangle(panel, 10.0f);
    g.setColour(colours::border);
    g.drawRoundedRectangle(panel.reduced(0.5f), 10.0f, 1.0f);

    const auto wf = getWaveformArea();
    g.setColour(colours::bgDark);
    g.fillRoundedRectangle(wf, 7.0f);

    const std::size_t pad = processor_.getSelectedPad();
    const auto sample = processor_.getPadSampleCopy(pad);
    const auto s = processor_.getPadSettingsCopy(pad);

    g.setColour(colours::border.withAlpha(0.5f));
    g.drawHorizontalLine(static_cast<int>(wf.getCentreY()), wf.getX() + 4.0f, wf.getRight() - 4.0f);

    if (sample && !sample->empty())
    {
        g.saveState();
        g.reduceClipRegion(wf.toNearestInt());

        const float visibleSpan = 1.0f / zoom_;
        const float viewEnd = std::min(1.0f, viewStart_ + visibleSpan);
        const int numCols = std::max(16, static_cast<int>(wf.getWidth()));
        const std::size_t total = sample->numSamples();
        const float midY = wf.getCentreY();
        const float halfH = wf.getHeight() * 0.44f;
        const juce::Colour waveCol(s.colourArgb);

        g.setColour(waveCol);
        for (int x = 0; x < numCols; ++x)
        {
            const float n0 = viewStart_ + (static_cast<float>(x) / static_cast<float>(numCols)) * (viewEnd - viewStart_);
            const float n1 = viewStart_ + (static_cast<float>(x + 1) / static_cast<float>(numCols)) * (viewEnd - viewStart_);
            const auto i0 = std::min(total - 1, static_cast<std::size_t>(static_cast<double>(n0) * static_cast<double>(total)));
            const auto i1 = std::min(total, std::max(i0 + 1, static_cast<std::size_t>(static_cast<double>(n1) * static_cast<double>(total))));

            float peak = 0.0f;
            const std::size_t stride = std::max<std::size_t>(1, (i1 - i0) / 32);
            for (std::size_t k = i0; k < i1; k += stride)
                peak = std::max(peak, std::max(std::abs(sample->left[k]), std::abs(sample->right[k])));

            const float px = wf.getX() + static_cast<float>(x);
            const float h = std::max(1.0f, std::min(1.0f, peak) * halfH);
            g.drawVerticalLine(static_cast<int>(px), midY - h, midY + h);
        }

        const float startX = normToScreenX(s.startNormalized, wf);
        const float endX = normToScreenX(s.endNormalized, wf);

        // Dim trimmed regions outside [start, end]
        g.setColour(juce::Colours::black.withAlpha(0.58f));
        if (startX > wf.getX())
            g.fillRect(wf.getX(), wf.getY(), std::min(wf.getWidth(), startX - wf.getX()), wf.getHeight());
        if (endX < wf.getRight())
            g.fillRect(std::max(wf.getX(), endX), wf.getY(), wf.getRight() - std::max(wf.getX(), endX), wf.getHeight());

        // Auto-Chop preview slice markers
        for (std::size_t idx = 0; idx < previewSlices_.size(); ++idx)
        {
            const float sx = normToScreenX(previewSlices_[idx].startNormalized, wf);
            if (sx >= wf.getX() && sx <= wf.getRight())
            {
                g.setColour(colours::accentCyan.withAlpha(0.85f));
                g.drawVerticalLine(static_cast<int>(sx), wf.getY(), wf.getBottom());
                g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
                g.drawText(juce::String(static_cast<int>(idx + 1)), juce::Rectangle<float>(sx + 2.0f, wf.getBottom() - 16.0f, 18.0f, 14.0f), juce::Justification::centredLeft);
            }
        }

        // Start handle (green)
        g.setColour(colours::accentGreen);
        g.fillRect(startX - 1.5f, wf.getY(), 3.0f, wf.getHeight());
        g.fillRoundedRectangle(startX - 1.5f, wf.getY(), 18.0f, 16.0f, 3.0f);
        g.setColour(juce::Colours::black);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText("S", juce::Rectangle<float>(startX - 1.5f, wf.getY(), 18.0f, 16.0f), juce::Justification::centred);

        // End handle (orange)
        g.setColour(colours::accent);
        g.fillRect(endX - 1.5f, wf.getY(), 3.0f, wf.getHeight());
        g.fillRoundedRectangle(endX - 16.5f, wf.getY(), 18.0f, 16.0f, 3.0f);
        g.setColour(juce::Colours::black);
        g.drawText("E", juce::Rectangle<float>(endX - 16.5f, wf.getY(), 18.0f, 16.0f), juce::Justification::centred);

        // Live playhead cursor
        if (processor_.getEngine().isPadPlaying(pad))
        {
            const float playX = normToScreenX(processor_.getEngine().getPadPlayheadNormalized(pad), wf);
            g.setColour(juce::Colours::white);
            g.fillRect(playX - 1.0f, wf.getY(), 2.0f, wf.getHeight());
        }

        // Zoom badge when zoomed in
        if (zoom_ > 1.05f)
        {
            g.setColour(colours::bgPanel.withAlpha(0.85f));
            const auto zb = juce::Rectangle<float>(wf.getRight() - 56.0f, wf.getBottom() - 18.0f, 52.0f, 15.0f);
            g.fillRoundedRectangle(zb, 3.0f);
            g.setColour(colours::textMuted);
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
            g.drawText(juce::String(zoom_, 1) + "x", zb, juce::Justification::centred);
        }

        g.restoreState();
    }
    else
    {
        g.setColour(colours::textMuted.withAlpha(0.7f));
        g.setFont(juce::Font(juce::FontOptions(12.5f)));
        g.drawText("Drag & drop WAV/MP3/FLAC onto a pad or click Load / Record", wf, juce::Justification::centred);
    }

    g.setColour(colours::border);
    g.drawRoundedRectangle(wf, 7.0f, 1.0f);
}

void WaveformEditorComponent::resized()
{
    auto area = getLocalBounds().reduced(10);

    // Header row
    auto topRow = area.removeFromTop(24);
    colorButton_.setBounds(topRow.removeFromLeft(22).reduced(1, 2));
    topRow.removeFromLeft(6);
    infoLabel_.setBounds(topRow.removeFromRight(142));
    titleLabel_.setBounds(topRow);

    area.removeFromTop(5);

    // Action & Zoom row
    auto actionRow = area.removeFromTop(24);
    zoomInButton_.setBounds(actionRow.removeFromRight(24));
    actionRow.removeFromRight(3);
    zoomFitButton_.setBounds(actionRow.removeFromRight(32));
    actionRow.removeFromRight(3);
    zoomOutButton_.setBounds(actionRow.removeFromRight(24));
    actionRow.removeFromRight(8);

    const int btnW = (actionRow.getWidth() - 12) / 4;
    loadButton_.setBounds(actionRow.removeFromLeft(btnW));
    actionRow.removeFromLeft(4);
    cropButton_.setBounds(actionRow.removeFromLeft(btnW));
    actionRow.removeFromLeft(4);
    normalizeButton_.setBounds(actionRow.removeFromLeft(btnW));
    actionRow.removeFromLeft(4);
    clearButton_.setBounds(actionRow);

    area.removeFromTop(6);

    // Waveform display
    const int waveH = std::max(104, static_cast<int>(static_cast<float>(area.getHeight()) * 0.38f));
    waveformBounds_ = area.removeFromTop(waveH);

    area.removeFromTop(6);

    // Auto-Chop & Slice row
    auto chopRow = area.removeFromTop(24);
    autoChopButton_.setBounds(chopRow.removeFromLeft(78));
    chopRow.removeFromLeft(4);
    sliceGridButton_.setBounds(chopRow.removeFromLeft(64));
    chopRow.removeFromLeft(4);
    applySlicesButton_.setBounds(chopRow.removeFromRight(86));
    chopRow.removeFromRight(6);
    chopSensSlider_.setBounds(chopRow);

    area.removeFromTop(6);

    // Mode toggles + Time-Stretch + Choke row
    auto toggleRow = area.removeFromTop(26);
    oneShotButton_.setBounds(toggleRow.removeFromLeft(56));
    toggleRow.removeFromLeft(4);
    loopButton_.setBounds(toggleRow.removeFromLeft(48));
    toggleRow.removeFromLeft(4);
    reverseButton_.setBounds(toggleRow.removeFromLeft(42));
    toggleRow.removeFromLeft(6);
    stretchButton_.setBounds(toggleRow.removeFromLeft(68));
    toggleRow.removeFromLeft(4);
    stretchBeatsCombo_.setBounds(toggleRow.removeFromLeft(76));
    toggleRow.removeFromLeft(6);
    chokeCombo_.setBounds(toggleRow);

    area.removeFromTop(6);

    // 5 Rotary knobs row
    const int knobW = area.getWidth() / 5;
    auto placeKnob = [&](juce::Slider& s, juce::Label& l) {
        auto col = area.removeFromLeft(knobW).reduced(2, 0);
        l.setBounds(col.removeFromTop(15));
        s.setBounds(col);
    };

    placeKnob(gainSlider_, gainLabel_);
    placeKnob(pitchSlider_, pitchLabel_);
    placeKnob(panSlider_, panLabel_);
    placeKnob(attackSlider_, attackLabel_);
    placeKnob(releaseSlider_, releaseLabel_);
}

void WaveformEditorComponent::mouseDown(const juce::MouseEvent& event)
{
    const auto wf = getWaveformArea();
    if (!wf.contains(event.position))
        return;

    const std::size_t pad = processor_.getSelectedPad();
    const auto sample = processor_.getPadSampleCopy(pad);
    if (!sample || sample->empty())
        return;

    if (event.mods.isShiftDown() || event.mods.isMiddleButtonDown() || event.mods.isRightButtonDown())
    {
        activeHandle_ = DragHandle::PanView;
        panDragStartX_ = event.position.x;
        panDragStartView_ = viewStart_;
        return;
    }

    const auto s = processor_.getPadSettingsCopy(pad);
    const float startX = normToScreenX(s.startNormalized, wf);
    const float endX = normToScreenX(s.endNormalized, wf);

    const float distStart = std::abs(event.position.x - startX);
    const float distEnd = std::abs(event.position.x - endX);

    if (distStart <= 18.0f && distStart <= distEnd)
        activeHandle_ = DragHandle::Start;
    else if (distEnd <= 18.0f)
        activeHandle_ = DragHandle::End;
    else
        activeHandle_ = (distStart < distEnd) ? DragHandle::Start : DragHandle::End;

    mouseDrag(event);
}

void WaveformEditorComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (activeHandle_ == DragHandle::None)
        return;

    const auto wf = getWaveformArea();

    if (activeHandle_ == DragHandle::PanView)
    {
        const float visibleSpan = 1.0f / zoom_;
        const float dxNorm = ((event.position.x - panDragStartX_) / std::max(1.0f, wf.getWidth())) * visibleSpan;
        viewStart_ = std::clamp(panDragStartView_ - dxNorm, 0.0f, std::max(0.0f, 1.0f - visibleSpan));
        repaint();
        return;
    }

    const float norm = screenXToNorm(event.position.x, wf);
    const std::size_t pad = processor_.getSelectedPad();
    auto s = processor_.getPadSettingsCopy(pad);

    if (activeHandle_ == DragHandle::Start)
        s.startNormalized = std::min(norm, s.endNormalized - 0.005f);
    else if (activeHandle_ == DragHandle::End)
        s.endNormalized = std::max(norm, s.startNormalized + 0.005f);

    processor_.updatePadSettings(pad, s);
    repaint();
}

void WaveformEditorComponent::mouseUp(const juce::MouseEvent&)
{
    activeHandle_ = DragHandle::None;
}

void WaveformEditorComponent::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const auto wf = getWaveformArea();
    if (!wf.contains(event.position))
        return;

    const float anchor = screenXToNorm(event.position.x, wf);
    const float factor = wheel.deltaY > 0.0f ? 1.25f : 0.8f;
    setZoom(zoom_ * factor, anchor);
}

} // namespace rokaj::ui
