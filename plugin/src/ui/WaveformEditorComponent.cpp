#include "WaveformEditorComponent.h"
#include "RokajLookAndFeel.h"

#include <algorithm>
#include <cmath>

namespace rokaj::ui
{

WaveformEditorComponent::WaveformEditorComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
    titleLabel_.setFont(juce::Font(juce::FontOptions(14.5f, juce::Font::bold)));
    titleLabel_.setColour(juce::Label::textColourId, colours::textPrimary);
    addAndMakeVisible(titleLabel_);

    infoLabel_.setFont(juce::Font(juce::FontOptions(11.5f)));
    infoLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    infoLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(infoLabel_);

    for (auto* btn : { &loadButton_, &cropButton_, &normalizeButton_, &clearButton_ })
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
                    syncFromSelectedPad();
                    if (onPadModified)
                        onPadModified();
                }
            });
    };

    cropButton_.onClick = [this] {
        processor_.cropPadToTrim(processor_.getSelectedPad());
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
        syncFromSelectedPad();
        if (onPadModified)
            onPadModified();
    };

    setupKnob(gainSlider_, gainLabel_, "VOLUME", -48.0, 12.0, 0.1, " dB");
    setupKnob(pitchSlider_, pitchLabel_, "PITCH", -24.0, 24.0, 0.1, " st");
    setupKnob(panSlider_, panLabel_, "PAN", -1.0, 1.0, 0.01, "");
    setupKnob(attackSlider_, attackLabel_, "ATTACK", 0.0, 1000.0, 1.0, " ms");
    setupKnob(releaseSlider_, releaseLabel_, "RELEASE", 1.0, 3000.0, 1.0, " ms");

    for (auto* toggle : { &oneShotButton_, &loopButton_, &reverseButton_ })
    {
        toggle->setClickingTogglesState(true);
        toggle->onClick = [this] { pushSettingsToProcessor(); };
        addAndMakeVisible(*toggle);
    }

    oneShotButton_.setColour(juce::TextButton::buttonOnColourId, colours::accentCyan);
    loopButton_.setColour(juce::TextButton::buttonOnColourId, colours::accentGreen);
    reverseButton_.setColour(juce::TextButton::buttonOnColourId, colours::accentAmber);

    chokeLabel_.setText("CHOKE", juce::dontSendNotification);
    chokeLabel_.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    chokeLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    chokeLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(chokeLabel_);

    chokeCombo_.addItem("Off", 1);
    chokeCombo_.addItem("Group 1", 2);
    chokeCombo_.addItem("Group 2", 3);
    chokeCombo_.addItem("Group 3", 4);
    chokeCombo_.addItem("Group 4", 5);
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
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 18);
    slider.setRange(minVal, maxVal, step);
    slider.setTextValueSuffix(suffix);
    slider.setColour(juce::Slider::rotarySliderFillColourId, colours::accent);
    slider.onValueChange = [this] { pushSettingsToProcessor(); };
    addAndMakeVisible(slider);

    label.setText(title, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    label.setColour(juce::Label::textColourId, colours::textMuted);
    addAndMakeVisible(label);
}

void WaveformEditorComponent::syncFromSelectedPad()
{
    suppressCallbacks_ = true;

    const std::size_t pad = processor_.getSelectedPad();
    const char bankChar = static_cast<char>('A' + (pad / rokaj::dsp::kPadsPerBank));
    const int localNum = static_cast<int>((pad % rokaj::dsp::kPadsPerBank) + 1);
    const auto sample = processor_.getPadSampleCopy(pad);
    const auto s = processor_.getPadSettingsCopy(pad);

    const juce::String padTag = juce::String::charToString(bankChar) + juce::String(localNum);
    if (sample && !sample->empty())
    {
        titleLabel_.setText(padTag + "  •  " + juce::String(sample->name), juce::dontSendNotification);
        const double dur = static_cast<double>(sample->numSamples()) / std::max(1.0, sample->sampleRate);
        infoLabel_.setText(juce::String(dur, 2) + " s  |  " + juce::String(static_cast<int>(sample->sampleRate)) + " Hz", juce::dontSendNotification);
    }
    else
    {
        titleLabel_.setText(padTag + "  •  Empty Pad", juce::dontSendNotification);
        infoLabel_.setText("Drop audio or click Load", juce::dontSendNotification);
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
    chokeCombo_.setSelectedId(s.chokeGroup + 1, juce::dontSendNotification);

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

    // Center line
    g.setColour(colours::border.withAlpha(0.5f));
    g.drawHorizontalLine(static_cast<int>(wf.getCentreY()), wf.getX() + 4.0f, wf.getRight() - 4.0f);

    if (sample && !sample->empty())
    {
        const int numCols = std::max(16, static_cast<int>(wf.getWidth()));
        const std::size_t total = sample->numSamples();
        const float midY = wf.getCentreY();
        const float halfH = wf.getHeight() * 0.44f;
        const juce::Colour waveCol(s.colourArgb);

        g.setColour(waveCol);
        for (int x = 0; x < numCols; ++x)
        {
            const auto i0 = static_cast<std::size_t>((static_cast<double>(x) / static_cast<double>(numCols)) * static_cast<double>(total));
            const auto i1 = std::min(total, std::max(i0 + 1, static_cast<std::size_t>((static_cast<double>(x + 1) / static_cast<double>(numCols)) * static_cast<double>(total))));

            float peak = 0.0f;
            const std::size_t stride = std::max<std::size_t>(1, (i1 - i0) / 32);
            for (std::size_t k = i0; k < i1; k += stride)
                peak = std::max(peak, std::max(std::abs(sample->left[k]), std::abs(sample->right[k])));

            const float px = wf.getX() + static_cast<float>(x);
            const float h = std::max(1.0f, std::min(1.0f, peak) * halfH);
            g.drawVerticalLine(static_cast<int>(px), midY - h, midY + h);
        }

        const float startX = wf.getX() + s.startNormalized * wf.getWidth();
        const float endX = wf.getX() + s.endNormalized * wf.getWidth();

        // Dim trimmed regions outside [start, end]
        g.setColour(juce::Colours::black.withAlpha(0.58f));
        if (startX > wf.getX())
            g.fillRect(wf.getX(), wf.getY(), startX - wf.getX(), wf.getHeight());
        if (endX < wf.getRight())
            g.fillRect(endX, wf.getY(), wf.getRight() - endX, wf.getHeight());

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
            const float playX = wf.getX() + processor_.getEngine().getPadPlayheadNormalized(pad) * wf.getWidth();
            g.setColour(juce::Colours::white);
            g.fillRect(playX - 1.0f, wf.getY(), 2.0f, wf.getHeight());
        }
    }
    else
    {
        g.setColour(colours::textMuted.withAlpha(0.7f));
        g.setFont(juce::Font(juce::FontOptions(13.0f)));
        g.drawText("Drag & drop WAV/MP3/FLAC onto a pad or click Load / Record", wf, juce::Justification::centred);
    }

    g.setColour(colours::border);
    g.drawRoundedRectangle(wf, 7.0f, 1.0f);
}

void WaveformEditorComponent::resized()
{
    auto area = getLocalBounds().reduced(12);

    // Header row
    auto topRow = area.removeFromTop(26);
    infoLabel_.setBounds(topRow.removeFromRight(155));
    titleLabel_.setBounds(topRow);

    area.removeFromTop(6);

    // Action buttons row
    auto actionRow = area.removeFromTop(26);
    const int btnW = (actionRow.getWidth() - 18) / 4;
    loadButton_.setBounds(actionRow.removeFromLeft(btnW));
    actionRow.removeFromLeft(6);
    cropButton_.setBounds(actionRow.removeFromLeft(btnW));
    actionRow.removeFromLeft(6);
    normalizeButton_.setBounds(actionRow.removeFromLeft(btnW));
    actionRow.removeFromLeft(6);
    clearButton_.setBounds(actionRow);

    area.removeFromTop(8);

    // Waveform display (takes ~42% of remaining height)
    const int waveH = std::max(110, static_cast<int>(static_cast<float>(area.getHeight()) * 0.44f));
    waveformBounds_ = area.removeFromTop(waveH);

    area.removeFromTop(10);

    // Toggle & choke row
    auto toggleRow = area.removeFromTop(28);
    oneShotButton_.setBounds(toggleRow.removeFromLeft(68));
    toggleRow.removeFromLeft(6);
    loopButton_.setBounds(toggleRow.removeFromLeft(58));
    toggleRow.removeFromLeft(6);
    reverseButton_.setBounds(toggleRow.removeFromLeft(52));
    toggleRow.removeFromLeft(8);
    chokeLabel_.setBounds(toggleRow.removeFromLeft(48));
    toggleRow.removeFromLeft(4);
    chokeCombo_.setBounds(toggleRow);

    area.removeFromTop(10);

    // 5 Rotary knobs row
    const int knobW = area.getWidth() / 5;
    auto placeKnob = [&](juce::Slider& s, juce::Label& l) {
        auto col = area.removeFromLeft(knobW).reduced(2, 0);
        l.setBounds(col.removeFromTop(16));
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

    const auto s = processor_.getPadSettingsCopy(pad);
    const float startX = wf.getX() + s.startNormalized * wf.getWidth();
    const float endX = wf.getX() + s.endNormalized * wf.getWidth();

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
    const float norm = std::clamp((event.position.x - wf.getX()) / std::max(1.0f, wf.getWidth()), 0.0f, 1.0f);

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

} // namespace rokaj::ui
