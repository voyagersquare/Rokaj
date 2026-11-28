#include "PadGridComponent.h"
#include "RokajLookAndFeel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace rokaj::ui
{

namespace
{
constexpr std::array<const char*, 16> kKeyShortcuts {
    "1", "2", "3", "4",
    "Q", "W", "E", "R",
    "A", "S", "D", "F",
    "Z", "X", "C", "V"
};
} // namespace

PadGridComponent::PadGridComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
}

const char* PadGridComponent::getShortcutLabel(std::size_t localIndex) noexcept
{
    return kKeyShortcuts[localIndex % kKeyShortcuts.size()];
}

juce::Rectangle<float> PadGridComponent::getPadBounds(std::size_t localIndex) const noexcept
{
    const auto area = getLocalBounds().toFloat().reduced(4.0f);
    constexpr float gap = 8.0f;
    const float cellW = (area.getWidth() - gap * 3.0f) * 0.25f;
    const float cellH = (area.getHeight() - gap * 3.0f) * 0.25f;

    const auto col = static_cast<float>(localIndex % 4);
    const auto row = static_cast<float>(localIndex / 4);

    return {
        area.getX() + col * (cellW + gap),
        area.getY() + row * (cellH + gap),
        cellW,
        cellH
    };
}

int PadGridComponent::getLocalPadAtPosition(juce::Point<int> pos) const noexcept
{
    const auto p = pos.toFloat();
    for (std::size_t i = 0; i < rokaj::dsp::kPadsPerBank; ++i)
    {
        if (getPadBounds(i).contains(p))
            return static_cast<int>(i);
    }
    return -1;
}

void PadGridComponent::paint(juce::Graphics& g)
{
    const std::size_t bank = processor_.getActiveBank();
    const std::size_t selectedPad = processor_.getSelectedPad();
    const int recordingPad = processor_.getRecordingTargetPad();
    const char bankLetter = static_cast<char>('A' + bank);

    for (std::size_t local = 0; local < rokaj::dsp::kPadsPerBank; ++local)
    {
        const std::size_t padIdx = bank * rokaj::dsp::kPadsPerBank + local;
        const auto rect = getPadBounds(local);
        const auto sample = processor_.getPadSampleCopy(padIdx);
        const auto settings = processor_.getPadSettingsCopy(padIdx);
        const bool hasSample = (sample != nullptr && !sample->empty());
        const bool isSelected = (padIdx == selectedPad);
        const bool isPlaying = processor_.getEngine().isPadPlaying(padIdx);
        const bool isRecording = (recordingPad == static_cast<int>(padIdx));
        const bool isDropHover = (dragHoverLocalPad_ == static_cast<int>(local));

        const juce::Colour padCol(settings.colourArgb);
        juce::Colour fillCol = hasSample ? padCol.withAlpha(0.24f) : colours::bgCard;
        if (isPlaying)
            fillCol = padCol.withAlpha(0.62f);
        if (isRecording)
            fillCol = colours::accentRed.withAlpha(0.45f);
        if (isDropHover)
            fillCol = colours::accentCyan.withAlpha(0.42f);

        g.setColour(fillCol);
        g.fillRoundedRectangle(rect, 9.0f);

        // Top color bar
        if (hasSample || isRecording)
        {
            g.setColour(isRecording ? colours::accentRed : padCol);
            g.fillRoundedRectangle(rect.getX() + 2.0f, rect.getY() + 2.0f, rect.getWidth() - 4.0f, 4.0f, 2.0f);
        }

        // Mini waveform preview inside pad
        if (hasSample)
        {
            const auto waveRect = rect.reduced(8.0f, 24.0f);
            if (waveRect.getWidth() > 12.0f && waveRect.getHeight() > 10.0f)
            {
                const int numCols = std::max(8, static_cast<int>(waveRect.getWidth() * 0.5f));
                const std::size_t total = sample->numSamples();
                const float midY = waveRect.getCentreY();
                const float halfH = waveRect.getHeight() * 0.45f;

                g.setColour((isPlaying ? juce::Colours::white : padCol).withAlpha(0.6f));
                for (int c = 0; c < numCols; ++c)
                {
                    const auto idx0 = static_cast<std::size_t>((static_cast<double>(c) / static_cast<double>(numCols)) * static_cast<double>(total));
                    const auto idx1 = std::min(total, std::max(idx0 + 1, static_cast<std::size_t>((static_cast<double>(c + 1) / static_cast<double>(numCols)) * static_cast<double>(total))));
                    float peak = 0.0f;
                    const std::size_t stride = std::max<std::size_t>(1, (idx1 - idx0) / 16);
                    for (std::size_t s = idx0; s < idx1; s += stride)
                        peak = std::max(peak, std::abs(sample->left[s]));

                    const float x = waveRect.getX() + (static_cast<float>(c) / static_cast<float>(numCols)) * waveRect.getWidth();
                    const float h = std::max(1.5f, std::min(1.0f, peak) * halfH);
                    g.drawVerticalLine(static_cast<int>(x), midY - h, midY + h);
                }

                // Live playhead bar
                if (isPlaying)
                {
                    const float norm = processor_.getEngine().getPadPlayheadNormalized(padIdx);
                    const float px = waveRect.getX() + norm * waveRect.getWidth();
                    g.setColour(juce::Colours::white);
                    g.fillRect(px - 1.0f, waveRect.getY(), 2.0f, waveRect.getHeight());
                }
            }
        }

        // Border highlight
        juce::Colour borderCol = colours::border;
        float borderWidth = 1.2f;
        if (isSelected)
        {
            borderCol = juce::Colours::white;
            borderWidth = 2.2f;
        }
        if (isRecording)
        {
            borderCol = colours::accentRed;
            borderWidth = 2.5f;
        }
        else if (isDropHover)
        {
            borderCol = colours::accentCyan;
            borderWidth = 2.5f;
        }

        g.setColour(borderCol);
        g.drawRoundedRectangle(rect, 9.0f, borderWidth);

        // Top-left pad ID + bank letter (e.g. A1..A16)
        g.setColour(colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(
            juce::String::charToString(bankLetter) + juce::String(static_cast<int>(local + 1)),
            rect.reduced(7.0f, 7.0f).removeFromTop(16.0f),
            juce::Justification::topLeft);

        // Top-right keyboard shortcut badge
        g.setColour(colours::textMuted.withAlpha(0.8f));
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        g.drawText(
            kKeyShortcuts[local],
            rect.reduced(7.0f, 7.0f).removeFromTop(16.0f),
            juce::Justification::topRight);

        // Bottom sample name or empty hint
        const auto labelArea = rect.reduced(6.0f, 6.0f).removeFromBottom(18.0f);
        g.setFont(juce::Font(juce::FontOptions(11.5f, hasSample ? juce::Font::bold : juce::Font::plain)));
        if (isRecording)
        {
            g.setColour(juce::Colours::white);
            g.drawText("REC...", labelArea, juce::Justification::centred);
        }
        else if (hasSample)
        {
            g.setColour(colours::textPrimary);
            g.drawText(juce::String(sample->name), labelArea, juce::Justification::centred, true);
        }
        else
        {
            g.setColour(colours::textMuted.withAlpha(0.5f));
            g.drawText("Drop WAV/MP3", labelArea, juce::Justification::centred);
        }

        // Choke group pill if assigned
        if (settings.chokeGroup > 0 && hasSample)
        {
            const auto badge = juce::Rectangle<float>(rect.getRight() - 24.0f, rect.getBottom() - 36.0f, 18.0f, 14.0f);
            g.setColour(colours::bgDark.withAlpha(0.8f));
            g.fillRoundedRectangle(badge, 3.0f);
            g.setColour(colours::accentAmber);
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
            g.drawText("C" + juce::String(settings.chokeGroup), badge, juce::Justification::centred);
        }
    }
}

void PadGridComponent::mouseDown(const juce::MouseEvent& event)
{
    const int local = getLocalPadAtPosition(event.getPosition());
    if (local < 0)
        return;

    const std::size_t padIdx = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(local);
    processor_.setSelectedPad(padIdx);
    if (onPadSelected)
        onPadSelected(padIdx);

    if (event.mods.isPopupMenu())
    {
        showPadContextMenu(padIdx);
        repaint();
        return;
    }

    // Velocity sensitive along pad height (bottom = louder, top = softer, clamped [0.55..1.0])
    const auto rect = getPadBounds(static_cast<std::size_t>(local));
    const float relY = std::clamp((event.position.y - rect.getY()) / std::max(1.0f, rect.getHeight()), 0.0f, 1.0f);
    const float velocity = 0.65f + relY * 0.35f;

    heldPadIndex_ = static_cast<int>(padIdx);
    processor_.triggerPadFromUi(padIdx, velocity, 0, false);
    repaint();
}

void PadGridComponent::mouseUp(const juce::MouseEvent&)
{
    if (heldPadIndex_ >= 0)
    {
        processor_.releasePadFromUi(static_cast<std::size_t>(heldPadIndex_), 0);
        heldPadIndex_ = -1;
    }
}

bool PadGridComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const auto ext = juce::File(f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".mp3"
            || ext == ".flac" || ext == ".ogg" || ext == ".wma" || ext == ".m4a")
            return true;
    }
    return false;
}

void PadGridComponent::fileDragMove(const juce::StringArray&, int x, int y)
{
    const int local = getLocalPadAtPosition({ x, y });
    if (local != dragHoverLocalPad_)
    {
        dragHoverLocalPad_ = local;
        repaint();
    }
}

void PadGridComponent::fileDragExit(const juce::StringArray&)
{
    dragHoverLocalPad_ = -1;
    repaint();
}

void PadGridComponent::filesDropped(const juce::StringArray& files, int x, int y)
{
    dragHoverLocalPad_ = -1;
    const int localStart = std::max(0, getLocalPadAtPosition({ x, y }));
    std::size_t targetPad = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(localStart);
    std::size_t firstLoaded = targetPad;
    bool loadedAny = false;

    for (const auto& path : files)
    {
        if (targetPad >= rokaj::dsp::kTotalPads)
            break;

        if (processor_.loadAudioFileToPad(targetPad, juce::File(path)))
        {
            if (!loadedAny)
                firstLoaded = targetPad;
            loadedAny = true;
            ++targetPad;
        }
    }

    if (loadedAny)
    {
        processor_.setSelectedPad(firstLoaded);
        if (onPadSelected)
            onPadSelected(firstLoaded);
        if (onSamplesChanged)
            onSamplesChanged();
    }
    repaint();
}

void PadGridComponent::openFileChooserForPad(std::size_t padIndex)
{
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Load Audio Sample to Pad",
        juce::File {},
        processor_.getFileIO().getWildcardForAllFormats());

    const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser_->launchAsync(flags, [this, padIndex](const juce::FileChooser& chooser) {
        const auto file = chooser.getResult();
        if (file.existsAsFile() && processor_.loadAudioFileToPad(padIndex, file))
        {
            if (onPadSelected)
                onPadSelected(padIndex);
            if (onSamplesChanged)
                onSamplesChanged();
            repaint();
        }
    });
}

void PadGridComponent::showPadContextMenu(std::size_t padIndex)
{
    juce::PopupMenu menu;
    menu.addItem(1, "Load Audio File (WAV/MP3/FLAC)...");
    menu.addSeparator();
    menu.addItem(2, "Record Mic / Input to Pad");
    menu.addItem(3, "Resample Master to Pad");
    menu.addSeparator();
    menu.addItem(4, "Normalize Sample");
    menu.addItem(5, "Duplicate to Next Empty Pad");
    menu.addItem(6, "Clear Pad");

    menu.showMenuAsync(juce::PopupMenu::Options {}, [this, padIndex](int result) {
        switch (result)
        {
            case 1:
                openFileChooserForPad(padIndex);
                break;
            case 2:
                if (onRequestRecordToPad)
                    onRequestRecordToPad(padIndex, rokaj::dsp::RecordSource::AudioInput);
                break;
            case 3:
                if (onRequestRecordToPad)
                    onRequestRecordToPad(padIndex, rokaj::dsp::RecordSource::ResampleMaster);
                break;
            case 4:
                processor_.normalizePad(padIndex);
                if (onSamplesChanged)
                    onSamplesChanged();
                repaint();
                break;
            case 5:
                for (std::size_t dst = 0; dst < rokaj::dsp::kTotalPads; ++dst)
                {
                    if (!processor_.getPadSampleCopy(dst))
                    {
                        processor_.duplicatePad(padIndex, dst);
                        if (onSamplesChanged)
                            onSamplesChanged();
                        repaint();
                        break;
                    }
                }
                break;
            case 6:
                processor_.clearPad(padIndex);
                if (onSamplesChanged)
                    onSamplesChanged();
                repaint();
                break;
            default:
                break;
        }
    });
}

} // namespace rokaj::ui
