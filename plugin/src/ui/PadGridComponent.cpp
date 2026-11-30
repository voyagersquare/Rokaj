#include "PadGridComponent.h"
#include "FilePluginBrowserComponent.h"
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

struct ColorPreset
{
    const char* name;
    std::uint32_t argb;
};

constexpr std::array<ColorPreset, 10> kColorPresets { {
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
        const auto instInfo = processor_.getPluginHost().getPadInstrumentInfo(padIdx);
        const bool hasSample = (sample != nullptr && !sample->empty());
        const bool hasInst = instInfo.loaded;
        const bool hasContent = hasSample || hasInst;
        int activeFxCount = 0;
        for (std::size_t s = 0; s < rokaj::dsp::kFxSlotsPerPad; ++s)
        {
            const auto fxInfo = processor_.getPluginHost().getFxSlotInfo(padIdx, s);
            if (fxInfo.kind != rokaj::host::FxSlotKind::Empty && !fxInfo.bypassed)
                ++activeFxCount;
        }

        const bool isSelected = (padIdx == selectedPad);
        const bool isPlaying = processor_.getEngine().isPadPlaying(padIdx);
        const bool isRecording = (recordingPad == static_cast<int>(padIdx));
        const bool isDropHover = (dragHoverLocalPad_ == static_cast<int>(local));
        const bool isSwapSource = (swapSourcePad_ == static_cast<int>(padIdx));
        const bool isSwapTarget = (swapSourcePad_ >= 0 && swapTargetLocalPad_ == static_cast<int>(local) && !isSwapSource);

        const juce::Colour padCol(settings.colourArgb);
        juce::Colour fillCol = hasContent ? padCol.withAlpha(settings.mute ? 0.08f : 0.24f) : colours::bgCard;
        if (isPlaying)
            fillCol = padCol.withAlpha(0.62f);
        if (isRecording)
            fillCol = colours::accentRed.withAlpha(0.45f);
        if (isDropHover || isSwapTarget)
            fillCol = colours::accentCyan.withAlpha(0.45f);
        else if (isSwapSource)
            fillCol = colours::accentAmber.withAlpha(0.35f);

        g.setColour(fillCol);
        g.fillRoundedRectangle(rect, 9.0f);

        if (hasContent || isRecording)
        {
            g.setColour(isRecording ? colours::accentRed : (hasInst && !hasSample ? juce::Colour(0xffc084fc) : padCol.withAlpha(settings.mute ? 0.35f : 1.0f)));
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
                const auto regionStart = static_cast<std::size_t>(static_cast<double>(settings.startNormalized) * static_cast<double>(total));
                const auto regionEnd = std::min(total, std::max(regionStart + 1, static_cast<std::size_t>(static_cast<double>(settings.endNormalized) * static_cast<double>(total))));
                const std::size_t regionLen = regionEnd - regionStart;
                const float midY = waveRect.getCentreY();
                const float halfH = waveRect.getHeight() * 0.45f;

                g.setColour((isPlaying ? juce::Colours::white : padCol).withAlpha(settings.mute ? 0.25f : 0.6f));
                for (int c = 0; c < numCols; ++c)
                {
                    const auto idx0 = regionStart + static_cast<std::size_t>((static_cast<double>(c) / static_cast<double>(numCols)) * static_cast<double>(regionLen));
                    const auto idx1 = std::min(regionEnd, std::max(idx0 + 1, regionStart + static_cast<std::size_t>((static_cast<double>(c + 1) / static_cast<double>(numCols)) * static_cast<double>(regionLen))));
                    float peak = 0.0f;
                    const std::size_t stride = std::max<std::size_t>(1, (idx1 - idx0) / 16);
                    for (std::size_t s = idx0; s < idx1; s += stride)
                        peak = std::max(peak, std::abs(sample->left[s]));

                    const float x = waveRect.getX() + (static_cast<float>(c) / static_cast<float>(numCols)) * waveRect.getWidth();
                    const float h = std::max(1.5f, std::min(1.0f, peak) * halfH);
                    g.drawVerticalLine(static_cast<int>(x), midY - h, midY + h);
                }

                if (isPlaying)
                {
                    const float norm = processor_.getEngine().getPadPlayheadNormalized(padIdx);
                    const float rel = std::clamp((norm - settings.startNormalized) / std::max(0.001f, settings.endNormalized - settings.startNormalized), 0.0f, 1.0f);
                    const float px = waveRect.getX() + rel * waveRect.getWidth();
                    g.setColour(juce::Colours::white);
                    g.fillRect(px - 1.0f, waveRect.getY(), 2.0f, waveRect.getHeight());
                }
            }
        }
        else if (hasInst)
        {
            g.setColour(juce::Colour(0xffc084fc).withAlpha(0.85f));
            g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
            g.drawText("VST3 INST", rect.reduced(8.0f, 24.0f), juce::Justification::centred);
        }

        // Border highlight
        const bool isMultiSelected = (multiSelectedPads_.size() > 1 && multiSelectedPads_.count(padIdx) > 0);
        if (isMultiSelected)
        {
            g.setColour(colours::accentCyan.withAlpha(0.16f));
            g.fillRoundedRectangle(rect, 9.0f);
        }

        juce::Colour borderCol = colours::border;
        float borderWidth = 1.2f;
        if (isMultiSelected)
        {
            borderCol = colours::accentBright;
            borderWidth = 2.4f;
        }
        else if (isSelected)
        {
            borderCol = juce::Colours::white;
            borderWidth = 2.2f;
        }
        if (isRecording)
        {
            borderCol = colours::accentRed;
            borderWidth = 2.5f;
        }
        else if (isDropHover || isSwapTarget)
        {
            borderCol = colours::accentCyan;
            borderWidth = 2.5f;
        }
        else if (isSwapSource)
        {
            borderCol = colours::accentAmber;
            borderWidth = 2.5f;
        }

        g.setColour(borderCol);
        g.drawRoundedRectangle(rect, 9.0f, borderWidth);

        // Top-left pad ID
        g.setColour(isMultiSelected ? colours::accentBright : colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
        g.drawText(
            juce::String::charToString(static_cast<juce::juce_wchar>(bankLetter)) + juce::String(static_cast<int>(local + 1)),
            rect.reduced(7.0f, 6.0f).removeFromTop(18.0f),
            juce::Justification::topLeft);

        // Top-right shortcut or SWAP badge
        g.setColour(swapMode_ ? colours::accentAmber : colours::textMuted.withAlpha(0.8f));
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        g.drawText(
            swapMode_ ? "SWAP" : kKeyShortcuts[local],
            rect.reduced(7.0f, 6.0f).removeFromTop(18.0f),
            juce::Justification::topRight);

        // Bottom sample / instrument name
        const auto labelArea = rect.reduced(6.0f, 6.0f).removeFromBottom(20.0f);
        g.setFont(juce::Font(juce::FontOptions(13.0f, hasContent ? juce::Font::bold : juce::Font::plain)));
        if (isRecording)
        {
            g.setColour(juce::Colours::white);
            g.drawText("REC...", labelArea, juce::Justification::centred);
        }
        else if (isSwapTarget)
        {
            g.setColour(juce::Colours::white);
            g.drawText("DROP TO SWAP", labelArea, juce::Justification::centred);
        }
        else if (hasSample)
        {
            g.setColour(settings.mute ? colours::textMuted : colours::textPrimary);
            g.drawText(juce::String(sample->name), labelArea, juce::Justification::centred, true);
        }
        else if (hasInst)
        {
            g.setColour(settings.mute ? colours::textMuted : juce::Colour(0xffe9d5ff));
            g.drawText(instInfo.name, labelArea, juce::Justification::centred, true);
        }
        else
        {
            g.setColour(colours::textMuted.withAlpha(0.55f));
            g.drawText("Drop Sample/VSTi", labelArea, juce::Justification::centred);
        }

        // Status pills (FX / VSTi / Choke / Sync / Mute / Solo)
        float badgeX = rect.getRight() - 6.0f;
        auto drawBadge = [&](const juce::String& text, juce::Colour col, float width) {
            badgeX -= width;
            const juce::Rectangle<float> b(badgeX, rect.getBottom() - 40.0f, width, 16.0f);
            g.setColour(colours::bgDark.withAlpha(0.85f));
            g.fillRoundedRectangle(b, 3.0f);
            g.setColour(col);
            g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
            g.drawText(text, b, juce::Justification::centred);
            badgeX -= 3.0f;
        };

        if (activeFxCount > 0)
            drawBadge("FX" + juce::String(activeFxCount), colours::accentBright, 22.0f);
        if (hasInst)
            drawBadge("VSTi", juce::Colour(0xffc084fc), 26.0f);
        if (settings.chokeGroup > 0 && hasSample)
            drawBadge("C" + juce::String(settings.chokeGroup), colours::accentAmber, 18.0f);
        if (settings.stretchEnabled && hasSample)
            drawBadge("SYNC", colours::accentCyan, 28.0f);
        if (settings.solo)
            drawBadge("S", colours::accentAmber, 14.0f);
        if (settings.mute)
            drawBadge("M", colours::accentRed, 14.0f);
    }
}

void PadGridComponent::mouseDown(const juce::MouseEvent& event)
{
    const int local = getLocalPadAtPosition(event.getPosition());
    if (local < 0)
        return;

    const std::size_t padIdx = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(local);

    if (event.mods.isPopupMenu())
    {
        if (multiSelectedPads_.size() <= 1)
        {
            processor_.setSelectedPad(padIdx);
            if (onPadSelected)
                onPadSelected(padIdx);
        }
        showPadContextMenu(padIdx);
        repaint();
        return;
    }

    // Ctrl + Left-Click: select inclusive range from anchor pad (e.g. Pad 1 -> Ctrl+Click Pad 16 selects all 16 pads!)
    if (event.mods.isCommandDown())
    {
        const std::size_t lo = std::min(anchorPad_, padIdx);
        const std::size_t hi = std::max(anchorPad_, padIdx);
        multiSelectedPads_.clear();
        for (std::size_t i = lo; i <= hi; ++i)
            multiSelectedPads_.insert(i);

        processor_.setSelectedPad(padIdx);
        if (onPadSelected)
            onPadSelected(padIdx);
        repaint();
        return;
    }

    // Normal click: reset multi-selection to single pad and set anchor
    multiSelectedPads_.clear();
    multiSelectedPads_.insert(padIdx);
    anchorPad_ = padIdx;

    processor_.setSelectedPad(padIdx);
    if (onPadSelected)
        onPadSelected(padIdx);

    if (swapMode_ || event.mods.isShiftDown())
    {
        swapSourcePad_ = static_cast<int>(padIdx);
        swapTargetLocalPad_ = local;
        repaint();
        return;
    }

    const auto rect = getPadBounds(static_cast<std::size_t>(local));
    const float relY = std::clamp((event.position.y - rect.getY()) / std::max(1.0f, rect.getHeight()), 0.0f, 1.0f);
    const float velocity = 0.65f + relY * 0.35f;

    heldPadIndex_ = static_cast<int>(padIdx);
    processor_.triggerPadFromUi(padIdx, velocity, 0, false);
    repaint();
}

void PadGridComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (swapSourcePad_ < 0)
        return;

    const int local = getLocalPadAtPosition(event.getPosition());
    if (local != swapTargetLocalPad_)
    {
        swapTargetLocalPad_ = local;
        repaint();
    }
}

void PadGridComponent::mouseUp(const juce::MouseEvent&)
{
    if (swapSourcePad_ >= 0)
    {
        if (swapTargetLocalPad_ >= 0)
        {
            const std::size_t dstPad = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(swapTargetLocalPad_);
            if (static_cast<int>(dstPad) != swapSourcePad_)
            {
                processor_.swapPads(static_cast<std::size_t>(swapSourcePad_), dstPad);
                processor_.setSelectedPad(dstPad);
                if (onPadSelected)
                    onPadSelected(dstPad);
                if (onSamplesChanged)
                    onSamplesChanged();
            }
        }
        swapSourcePad_ = -1;
        swapTargetLocalPad_ = -1;
        repaint();
        return;
    }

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

bool PadGridComponent::isInterestedInDragSource(const SourceDetails& dragSourceDetails)
{
    const juce::String desc = dragSourceDetails.description.toString();
    return desc.startsWith(drag::kSamplePrefix)
        || desc.startsWith(drag::kBuiltInInstPrefix)
        || desc.startsWith(drag::kVstInstPrefix)
        || desc.startsWith(drag::kBuiltInFxPrefix)
        || desc.startsWith(drag::kVstFxPrefix);
}

void PadGridComponent::itemDragMove(const SourceDetails& dragSourceDetails)
{
    const int local = getLocalPadAtPosition(dragSourceDetails.localPosition);
    if (local != dragHoverLocalPad_)
    {
        dragHoverLocalPad_ = local;
        repaint();
    }
}

void PadGridComponent::itemDragExit(const SourceDetails&)
{
    dragHoverLocalPad_ = -1;
    repaint();
}

void PadGridComponent::itemDropped(const SourceDetails& dragSourceDetails)
{
    dragHoverLocalPad_ = -1;
    const int local = getLocalPadAtPosition(dragSourceDetails.localPosition);
    if (local < 0)
    {
        repaint();
        return;
    }

    const std::size_t padIdx = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(local);
    const juce::String desc = dragSourceDetails.description.toString();
    bool changed = false;

    if (desc.startsWith(drag::kSamplePrefix))
    {
        const juce::String path = desc.fromFirstOccurrenceOf(drag::kSamplePrefix, false, false);
        changed = processor_.loadAudioFileToPad(padIdx, juce::File(path));
    }
    else if (desc.startsWith(drag::kBuiltInInstPrefix))
    {
        changed = processor_.getPluginHost().loadBuiltInArpexToPad(padIdx, 0);
        if (changed)
            processor_.getPluginHost().openPadInstrumentEditor(padIdx);
    }
    else if (desc.startsWith(drag::kVstInstPrefix))
    {
        const juce::String pluginId = desc.fromFirstOccurrenceOf(drag::kVstInstPrefix, false, false);
        if (const auto pluginDesc = processor_.getPluginHost().findPluginByIdentifier(pluginId))
        {
            juce::String err;
            changed = processor_.getPluginHost().loadVst3InstrumentToPad(padIdx, *pluginDesc, err);
        }
    }
    else if (desc.startsWith(drag::kBuiltInFxPrefix))
    {
        const int slot = processor_.getPluginHost().findFirstEmptyFxSlot(padIdx);
        if (slot >= 0)
        {
            const auto fxType = static_cast<rokaj::dsp::BuiltInFxType>(desc.fromFirstOccurrenceOf(drag::kBuiltInFxPrefix, false, false).getIntValue());
            changed = processor_.getPluginHost().loadBuiltInFxToSlot(padIdx, static_cast<std::size_t>(slot), fxType, 0.6f);
        }
    }
    else if (desc.startsWith(drag::kVstFxPrefix))
    {
        const int slot = processor_.getPluginHost().findFirstEmptyFxSlot(padIdx);
        if (slot >= 0)
        {
            const juce::String pluginId = desc.fromFirstOccurrenceOf(drag::kVstFxPrefix, false, false);
            if (const auto pluginDesc = processor_.getPluginHost().findPluginByIdentifier(pluginId))
            {
                juce::String err;
                changed = processor_.getPluginHost().loadVst3FxToSlot(padIdx, static_cast<std::size_t>(slot), *pluginDesc, err);
            }
        }
    }

    if (changed)
    {
        processor_.setSelectedPad(padIdx);
        if (onPadSelected)
            onPadSelected(padIdx);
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
    juce::PopupMenu colorMenu;
    for (std::size_t i = 0; i < kColorPresets.size(); ++i)
        colorMenu.addItem(100 + static_cast<int>(i), kColorPresets[i].name);

    const auto instInfo = processor_.getPluginHost().getPadInstrumentInfo(padIndex);
    const std::size_t bank = processor_.getActiveBank();
    const char bankLetter = static_cast<char>('A' + bank);
    const juce::String bankName = juce::String::charToString(static_cast<juce::juce_wchar>(bankLetter));

    juce::PopupMenu menu;
    if (multiSelectedPads_.size() > 1)
    {
        menu.addItem(20, "Clear All Selected Pads (" + juce::String(static_cast<int>(multiSelectedPads_.size())) + " pads)");
        menu.addItem(21, "Clear Selection");
        menu.addSeparator();
    }

    menu.addItem(1, "Load Audio File (WAV/MP3/FLAC)...");
    menu.addItem(9, "Load Built-In Synth: Arpex (Arp Lead)");
    if (instInfo.loaded)
    {
        menu.addSeparator();
        menu.addItem(7, "Open Instrument GUI (" + instInfo.name + ")");
        menu.addItem(8, "Unload Instrument");
    }
    menu.addSeparator();
    menu.addItem(2, "Record Mic / Input to Pad");
    menu.addItem(3, "Resample Master to Pad");
    menu.addSeparator();
    menu.addSubMenu("Pad Color", colorMenu);
    menu.addItem(4, "Normalize Sample");
    menu.addItem(5, "Duplicate to Next Empty Pad");
    menu.addItem(6, "Clear Pad Sample");
    menu.addSeparator();
    menu.addItem(22, "Select All Pads (" + bankName + "1-" + bankName + "16)");
    menu.addItem(23, "Clear All Pads (Bank " + bankName + ")");

    menu.showMenuAsync(juce::PopupMenu::Options {}, [this, padIndex, bank](int result) {
        if (result >= 100 && result < 100 + static_cast<int>(kColorPresets.size()))
        {
            auto s = processor_.getPadSettingsCopy(padIndex);
            s.colourArgb = kColorPresets[static_cast<std::size_t>(result - 100)].argb;
            processor_.updatePadSettings(padIndex, s);
            if (onSamplesChanged)
                onSamplesChanged();
            repaint();
            return;
        }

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
            case 7:
                processor_.getPluginHost().openPadInstrumentEditor(padIndex);
                break;
            case 8:
                processor_.getPluginHost().clearPadInstrument(padIndex);
                if (onSamplesChanged)
                    onSamplesChanged();
                repaint();
                break;
            case 9:
                if (processor_.getPluginHost().loadBuiltInArpexToPad(padIndex, 0))
                {
                    processor_.getPluginHost().openPadInstrumentEditor(padIndex);
                    if (onSamplesChanged)
                        onSamplesChanged();
                    repaint();
                }
                break;
            case 20:
            {
                std::vector<std::size_t> toClear(multiSelectedPads_.begin(), multiSelectedPads_.end());
                processor_.clearPadsCompletely(toClear);
                multiSelectedPads_.clear();
                if (onSamplesChanged)
                    onSamplesChanged();
                repaint();
                break;
            }
            case 21:
                multiSelectedPads_.clear();
                repaint();
                break;
            case 22:
            {
                multiSelectedPads_.clear();
                const std::size_t start = bank * rokaj::dsp::kPadsPerBank;
                for (std::size_t i = 0; i < rokaj::dsp::kPadsPerBank; ++i)
                    multiSelectedPads_.insert(start + i);
                anchorPad_ = start;
                repaint();
                break;
            }
            case 23:
            {
                std::vector<std::size_t> allInBank;
                allInBank.reserve(rokaj::dsp::kPadsPerBank);
                const std::size_t start = bank * rokaj::dsp::kPadsPerBank;
                for (std::size_t i = 0; i < rokaj::dsp::kPadsPerBank; ++i)
                    allInBank.push_back(start + i);
                processor_.clearPadsCompletely(allInBank);
                multiSelectedPads_.clear();
                if (onSamplesChanged)
                    onSamplesChanged();
                repaint();
                break;
            }
            default:
                break;
        }
    });
}

} // namespace rokaj::ui
