#include "WaveformEditorComponent.h"
#include "FilePluginBrowserComponent.h"
#include "RokajLookAndFeel.h"
#include "rokaj/dsp/ArpexPresets.h"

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
    titleLabel_.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
    titleLabel_.setColour(juce::Label::textColourId, colours::textPrimary);
    addAndMakeVisible(titleLabel_);

    infoLabel_.setFont(juce::Font(juce::FontOptions(12.5f)));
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
            lastSyncedPad_ = static_cast<std::size_t>(-1); // Re-frame newly sliced pad 1 immediately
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

    stretchModeCombo_.addItem("Beats", 1);
    stretchModeCombo_.addItem("Melodic", 2);
    stretchModeCombo_.setTooltip("Time-Stretch Algorithm: Beats (drums & percussion transients) or Melodic (phase-locked tonal/chords/vocals)");
    stretchModeCombo_.onChange = [this] { pushSettingsToProcessor(); };
    addAndMakeVisible(stretchModeCombo_);

    stretchBeatsCombo_.addItem("1 Beat", 1);
    stretchBeatsCombo_.addItem("2 Bts", 2);
    stretchBeatsCombo_.addItem("4 Bts", 4);
    stretchBeatsCombo_.addItem("8 Bts", 8);
    stretchBeatsCombo_.addItem("16 Bts", 16);
    stretchBeatsCombo_.addItem("32 Bts", 32);
    stretchBeatsCombo_.onChange = [this] { pushSettingsToProcessor(); };
    addAndMakeVisible(stretchBeatsCombo_);

    chokeCombo_.addItem("Chk: Off", 1);
    chokeCombo_.addItem("Chk: 1", 2);
    chokeCombo_.addItem("Chk: 2", 3);
    chokeCombo_.addItem("Chk: 3", 4);
    chokeCombo_.addItem("Chk: 4", 5);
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
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 66, 20);
    slider.setRange(minVal, maxVal, step);
    slider.setTextValueSuffix(suffix);
    slider.setColour(juce::Slider::rotarySliderFillColourId, colours::accent);
    slider.onValueChange = [this] { pushSettingsToProcessor(); };
    addAndMakeVisible(slider);

    label.setText(title, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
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

void WaveformEditorComponent::focusViewOnPadSlice(const rokaj::dsp::PadSettings& s)
{
    const bool isSliced = (s.startNormalized > 0.002f || s.endNormalized < 0.998f);
    if (!isSliced)
    {
        zoom_ = 1.0f;
        viewStart_ = 0.0f;
        return;
    }

    const float sliceSpan = std::max(0.004f, s.endNormalized - s.startNormalized);
    // Frame the slice with comfortable ~22% context margin on both sides so S and E handles are clearly visible
    const float desiredVisible = std::clamp(sliceSpan * 1.45f, 1.0f / 16.0f, 1.0f);
    zoom_ = std::clamp(1.0f / desiredVisible, 1.0f, 16.0f);
    const float actualVisible = 1.0f / zoom_;
    const float sliceCenter = 0.5f * (s.startNormalized + s.endNormalized);
    viewStart_ = std::clamp(sliceCenter - actualVisible * 0.5f, 0.0f, std::max(0.0f, 1.0f - actualVisible));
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

int WaveformEditorComponent::getFxSlotAtPosition(juce::Point<int> pos) const noexcept
{
    for (std::size_t i = 0; i < rokaj::dsp::kFxSlotsPerPad; ++i)
    {
        if (fxSlotBounds_[i].contains(pos))
            return static_cast<int>(i);
    }
    return -1;
}

void WaveformEditorComponent::showInstrumentSlotMenu(std::size_t padIndex, juce::Point<int> screenPos)
{
    auto& host = processor_.getPluginHost();
    const auto info = host.getPadInstrumentInfo(padIndex);

    juce::PopupMenu menu;
    if (info.loaded)
    {
        menu.addItem(1, "Open Instrument GUI (" + info.name + ")");
        menu.addItem(2, info.bypassed ? "Enable Instrument" : "Bypass Instrument");
        menu.addItem(3, "Remove Instrument");
        menu.addSeparator();
    }

    // Built-In Arpex Synth (Nexus-style Arpeggio Lead Synth — starts with Default Sawtooth)
    menu.addItem(100, "Load Built-In Synth: Arpex (Default Sawtooth)");
    {
        juce::PopupMenu arpexPresetMenu;
        const auto& presets = rokaj::dsp::getArpexFactoryPresets();
        static constexpr std::array<const char*, 7> kCats {
            "EDM / Trance",
            "Trap / Hip-Hop",
            "Synthwave / 80s",
            "House / Techno",
            "Cinematic / Ambient",
            "DnB / Bass",
            "Pop / Club"
        };
        for (const char* cat : kCats)
        {
            juce::PopupMenu catMenu;
            for (std::size_t i = 0; i < presets.size() && i < 98; ++i)
            {
                if (presets[i].category == cat)
                    catMenu.addItem(101 + static_cast<int>(i), juce::String(presets[i].presetName));
            }
            arpexPresetMenu.addSubMenu(cat, catMenu);
        }
        menu.addSubMenu("Load Arpex Factory Preset (" + juce::String(static_cast<int>(presets.size())) + ")", arpexPresetMenu);
    }
    menu.addSeparator();

    const auto known = host.getKnownPlugins();
    juce::Array<juce::PluginDescription> vstInstruments;
    for (const auto& d : known)
    {
        if (d.isInstrument)
            vstInstruments.add(d);
    }

    if (!vstInstruments.isEmpty())
    {
        juce::PopupMenu instMenu;
        for (int i = 0; i < vstInstruments.size() && i < 200; ++i)
            instMenu.addItem(200 + i, vstInstruments[i].name);
        menu.addSubMenu("Load VST3 Instrument (Synth / Drums)", instMenu);
    }
    else
    {
        menu.addItem(999, "No VST3 Instruments scanned yet (use Browser -> VST/FX -> Scan)", false, false);
    }

    menu.showMenuAsync(
        juce::PopupMenu::Options {}.withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
        [this, padIndex, info, vstInstruments](int choice) {
            auto& h = processor_.getPluginHost();
            if (choice == 1)
            {
                h.openPadInstrumentEditor(padIndex);
                return;
            }
            if (choice == 2)
            {
                h.setPadInstrumentBypassed(padIndex, !info.bypassed);
                syncFromSelectedPad();
                if (onPadModified) onPadModified();
                return;
            }
            if (choice == 3)
            {
                h.clearPadInstrument(padIndex);
                syncFromSelectedPad();
                if (onPadModified) onPadModified();
                return;
            }
            if (choice == 100)
            {
                if (h.loadBuiltInArpexToPad(padIndex))
                {
                    h.openPadInstrumentEditor(padIndex);
                    syncFromSelectedPad();
                    if (onPadModified) onPadModified();
                }
                return;
            }
            if (choice >= 101 && choice < 101 + static_cast<int>(rokaj::dsp::getArpexFactoryPresetCount()))
            {
                if (h.loadBuiltInArpexToPad(padIndex, choice - 101))
                {
                    h.openPadInstrumentEditor(padIndex);
                    syncFromSelectedPad();
                    if (onPadModified) onPadModified();
                }
                return;
            }
            if (choice >= 200 && (choice - 200) < vstInstruments.size())
            {
                juce::String err;
                if (h.loadVst3InstrumentToPad(padIndex, vstInstruments[choice - 200], err))
                {
                    syncFromSelectedPad();
                    if (onPadModified) onPadModified();
                }
            }
        });
}

void WaveformEditorComponent::showFxSlotMenu(std::size_t padIndex, std::size_t slotIndex, juce::Point<int> screenPos)
{
    auto& host = processor_.getPluginHost();
    const auto info = host.getFxSlotInfo(padIndex, slotIndex);

    juce::PopupMenu menu;
    if (info.kind == rokaj::host::FxSlotKind::Vst3)
    {
        menu.addItem(1, "Open Plugin GUI");
        menu.addItem(2, info.bypassed ? "Enable FX" : "Bypass FX");
        menu.addItem(3, "Remove FX");
        menu.addSeparator();
    }
    else if (info.kind == rokaj::host::FxSlotKind::BuiltIn)
    {
        juce::PopupMenu mixMenu;
        mixMenu.addItem(21, "25% Wet", true, std::abs(info.builtInMix - 0.25f) < 0.08f);
        mixMenu.addItem(22, "50% Wet", true, std::abs(info.builtInMix - 0.50f) < 0.08f);
        mixMenu.addItem(23, "75% Wet", true, std::abs(info.builtInMix - 0.75f) < 0.08f);
        mixMenu.addItem(24, "100% Wet", true, info.builtInMix > 0.90f);
        menu.addSubMenu("Mix (" + juce::String(static_cast<int>(info.builtInMix * 100.0f)) + "%)", mixMenu);
        menu.addItem(2, info.bypassed ? "Enable FX" : "Bypass FX");
        menu.addItem(3, "Remove FX");
        menu.addSeparator();
    }

    // Quick insert submenu (Built-in + discovered VST3 effects)
    juce::PopupMenu builtInMenu;
    builtInMenu.addItem(101, "Chorus");
    builtInMenu.addItem(102, "Flanger");
    builtInMenu.addItem(103, "Tape Drive");
    builtInMenu.addItem(104, "Stereo Delay");
    builtInMenu.addItem(105, "Room Reverb");
    builtInMenu.addItem(106, "Auto-Pan");
    menu.addSubMenu("Load Built-In FX", builtInMenu);

    const auto known = host.getKnownPlugins();
    juce::Array<juce::PluginDescription> vstEffects;
    for (const auto& d : known)
    {
        if (!d.isInstrument)
            vstEffects.add(d);
    }

    if (!vstEffects.isEmpty())
    {
        juce::PopupMenu vstMenu;
        for (int i = 0; i < vstEffects.size() && i < 200; ++i)
            vstMenu.addItem(200 + i, vstEffects[i].name);
        menu.addSubMenu("Load VST3 Effect", vstMenu);
    }

    menu.showMenuAsync(
        juce::PopupMenu::Options {}.withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
        [this, padIndex, slotIndex, info, vstEffects](int choice) {
            auto& h = processor_.getPluginHost();
            if (choice == 1)
            {
                h.openFxSlotEditor(padIndex, slotIndex);
                return;
            }
            if (choice == 2)
            {
                h.setSlotBypassed(padIndex, slotIndex, !info.bypassed);
                repaint();
                if (onPadModified) onPadModified();
                return;
            }
            if (choice == 3)
            {
                h.clearFxSlot(padIndex, slotIndex);
                repaint();
                if (onPadModified) onPadModified();
                return;
            }
            if (choice >= 21 && choice <= 24)
            {
                const float mixes[4] = { 0.25f, 0.50f, 0.75f, 1.0f };
                h.setBuiltInSlotMix(padIndex, slotIndex, mixes[choice - 21]);
                repaint();
                return;
            }
            if (choice >= 101 && choice <= 106)
            {
                const auto fxType = static_cast<rokaj::dsp::BuiltInFxType>(choice - 100);
                h.loadBuiltInFxToSlot(padIndex, slotIndex, fxType, 0.6f);
                repaint();
                if (onPadModified) onPadModified();
                return;
            }
            if (choice >= 200 && (choice - 200) < vstEffects.size())
            {
                juce::String err;
                if (h.loadVst3FxToSlot(padIndex, slotIndex, vstEffects[choice - 200], err))
                {
                    repaint();
                    if (onPadModified) onPadModified();
                }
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
    const auto instInfo = processor_.getPluginHost().getPadInstrumentInfo(pad);

    if (pad != lastSyncedPad_)
    {
        lastSyncedPad_ = pad;
        previewSlices_.clear();
        if (sample && !sample->empty())
            focusViewOnPadSlice(s);
        else
        {
            zoom_ = 1.0f;
            viewStart_ = 0.0f;
        }
    }

    colorButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(s.colourArgb));

    const juce::String padTag = juce::String::charToString(static_cast<juce::juce_wchar>(bankChar)) + juce::String(localNum);
    if (sample && !sample->empty())
    {
        const juce::String suffix = instInfo.loaded ? (" + [VSTi: " + instInfo.name + "]") : "";
        titleLabel_.setText(padTag + "  •  " + juce::String(sample->name) + suffix, juce::dontSendNotification);
        const double dur = static_cast<double>(sample->numSamples()) / std::max(1.0, sample->sampleRate);
        infoLabel_.setText(juce::String(dur, 2) + " s | " + juce::String(static_cast<int>(sample->sampleRate)) + " Hz", juce::dontSendNotification);
    }
    else if (instInfo.loaded)
    {
        titleLabel_.setText(padTag + "  •  VSTi: " + instInfo.name, juce::dontSendNotification);
        infoLabel_.setText("VST3 Instrument", juce::dontSendNotification);
    }
    else
    {
        titleLabel_.setText(padTag + "  •  Empty Pad", juce::dontSendNotification);
        infoLabel_.setText("Drop audio or Load", juce::dontSendNotification);
    }

    gainSlider_.setValue(s.gainDb, juce::dontSendNotification);
    pitchSlider_.setValue(s.pitchSemitones, juce::dontSendNotification);
    panSlider_.setValue(s.pan, juce::dontSendNotification);

    oneShotButton_.setToggleState(s.oneShot, juce::dontSendNotification);
    oneShotButton_.setButtonText(s.oneShot ? "1-SHOT" : "HOLD");
    loopButton_.setToggleState(s.loop, juce::dontSendNotification);
    reverseButton_.setToggleState(s.reverse, juce::dontSendNotification);
    stretchButton_.setToggleState(s.stretchEnabled, juce::dontSendNotification);
    stretchModeCombo_.setSelectedId(s.stretchMode == rokaj::dsp::StretchMode::Melodic ? 2 : 1, juce::dontSendNotification);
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
    s.oneShot = oneShotButton_.getToggleState();
    oneShotButton_.setButtonText(s.oneShot ? "1-SHOT" : "HOLD");
    s.loop = loopButton_.getToggleState();
    s.reverse = reverseButton_.getToggleState();
    s.stretchEnabled = stretchButton_.getToggleState();
    s.stretchMode = (stretchModeCombo_.getSelectedId() == 2)
        ? rokaj::dsp::StretchMode::Melodic
        : rokaj::dsp::StretchMode::Beats;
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
    const auto instInfo = processor_.getPluginHost().getPadInstrumentInfo(pad);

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
    else if (instInfo.loaded)
    {
        const juce::Colour bannerCol = instInfo.isBuiltIn ? juce::Colour(0xff38bdf8) : juce::Colour(0xffc084fc);
        g.setColour(bannerCol);
        g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
        g.drawText((instInfo.isBuiltIn ? "Built-In Synth: " : "VST3 Instrument: ") + instInfo.name, wf.withTrimmedBottom(20.0f), juce::Justification::centred);
        g.setColour(colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawText("Click here to open synth / plugin GUI · Play pad or piano keys", wf.withTrimmedTop(24.0f), juce::Justification::centred);
    }
    else
    {
        g.setColour(colours::textMuted.withAlpha(0.7f));
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
        g.drawText("Drag sample, Arpex synth, or VST3 instrument here, or click Load", wf, juce::Justification::centred);
    }

    g.setColour(dragHoverWaveform_ ? colours::accentBright : colours::border);
    g.drawRoundedRectangle(wf, 7.0f, dragHoverWaveform_ ? 2.2f : 1.0f);

    // 8-Slot Per-Pad Rack: Slot 1 = VST3 Instrument (Synth / Drum Machine), Slots 2..8 = 7 FX Insert Slots
    if (!fxRackBounds_.isEmpty())
    {
        const auto rack = fxRackBounds_.toFloat();
        g.setColour(colours::bgDark);
        g.fillRoundedRectangle(rack, 6.0f);
        g.setColour(colours::border);
        g.drawRoundedRectangle(rack.reduced(0.5f), 6.0f, 1.0f);

        const char bankChar = static_cast<char>('A' + (pad / rokaj::dsp::kPadsPerBank));
        const int localNum = static_cast<int>((pad % rokaj::dsp::kPadsPerBank) + 1);
        const juce::String rackTitle = "PAD "
            + juce::String::charToString(static_cast<juce::juce_wchar>(bankChar))
            + juce::String(localNum)
            + " RACK  (1 INST + 7 FX)";
        g.setColour(colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        g.drawText(rackTitle, fxRackBounds_.getX() + 6, fxRackBounds_.getY() + 2, fxRackBounds_.getWidth() - 12, 16, juce::Justification::centredLeft);

        constexpr float kPillW = 38.0f;
        constexpr float kLedD = 6.0f;
        constexpr float kBadgeW = 38.0f;
        const juce::Colour instAccent(0xffc084fc); // Soft violet for VSTi Instrument slot

        // --- SLOT 1 (Top): VST3 Instrument / Synth / Drum Machine ---
        if (!instSlotBounds_.isEmpty())
        {
            const auto slotR = instSlotBounds_.toFloat();
            const bool occupied = instInfo.loaded;
            const bool bypassed = instInfo.bypassed;

            juce::Colour bgCol = occupied ? juce::Colour(0xff271d3a) : juce::Colour(0xff171522);
            if (occupied && bypassed)
                bgCol = juce::Colour(0xff1c1a27);
            if (dragHoverInstSlot_)
                bgCol = instAccent.withAlpha(0.32f);

            g.setColour(bgCol);
            g.fillRoundedRectangle(slotR, 3.0f);

            g.setColour(dragHoverInstSlot_
                ? instAccent.brighter(0.25f)
                : (occupied ? instAccent.withAlpha(bypassed ? 0.35f : 0.72f) : instAccent.withAlpha(0.28f)));
            g.drawRoundedRectangle(slotR.reduced(0.5f), 3.0f, dragHoverInstSlot_ ? 1.6f : 1.0f);

            const juce::Rectangle<float> pill(slotR.getX() + 3.0f, slotR.getY() + 2.0f, kPillW, std::max(10.0f, slotR.getHeight() - 4.0f));
            g.setColour(juce::Colour(0xff140f20));
            g.fillRoundedRectangle(pill, 2.0f);
            g.setColour(occupied && !bypassed ? instAccent.brighter(0.2f) : instAccent.withAlpha(0.75f));
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
            g.drawText("INST", pill, juce::Justification::centred);

            const float ledX = pill.getRight() + 5.0f;
            const float ledY = slotR.getCentreY() - kLedD * 0.5f;
            juce::Colour ledCol = juce::Colour(0xff343045);
            if (occupied)
                ledCol = bypassed ? colours::accentRed.withAlpha(0.55f) : instAccent.brighter(0.15f);
            g.setColour(ledCol);
            g.fillEllipse(ledX, ledY, kLedD, kLedD);

            float textRight = slotR.getRight() - 5.0f;
            if (occupied)
            {
                const juce::Rectangle<float> badgeR(slotR.getRight() - kBadgeW - 3.0f, slotR.getY() + 2.0f, kBadgeW, std::max(10.0f, slotR.getHeight() - 4.0f));
                const juce::Colour bCol = instInfo.isBuiltIn ? juce::Colour(0xff38bdf8) : instAccent;
                g.setColour(bCol.withAlpha(bypassed ? 0.12f : 0.24f));
                g.fillRoundedRectangle(badgeR, 2.0f);
                g.setColour(bypassed ? colours::textMuted : bCol.brighter(0.15f));
                g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
                g.drawText(instInfo.isBuiltIn ? "SYNTH" : "VSTi", badgeR, juce::Justification::centred);
                textRight = badgeR.getX() - 4.0f;
            }

            const float textX = ledX + kLedD + 6.0f;
            g.setFont(juce::Font(juce::FontOptions(11.5f, occupied ? juce::Font::bold : juce::Font::plain)));
            g.setColour(occupied
                ? (bypassed ? colours::textMuted : colours::textPrimary)
                : instAccent.withAlpha(0.62f));
            const juce::String label = occupied
                ? instInfo.name
                : (dragHoverInstSlot_ ? "Drop VST3 Instrument" : "Empty VSTi (Synth / Drums)");
            g.drawText(label, juce::Rectangle<float>(textX, slotR.getY(), std::max(10.0f, textRight - textX), slotR.getHeight()), juce::Justification::centredLeft, true);

            // Subtle divider separating Slot 1 (INST) from Slots 2..8 (FX 1..7)
            g.setColour(colours::border.withAlpha(0.55f));
            g.drawHorizontalLine(instSlotBounds_.getBottom() + 2, rack.getX() + 6.0f, rack.getRight() - 6.0f);
        }

        // --- SLOTS 2..8: 7 Per-Pad FX Insert Slots (VST3 FX & Built-In FX) ---
        for (std::size_t i = 0; i < rokaj::dsp::kFxSlotsPerPad; ++i)
        {
            const auto slotR = fxSlotBounds_[i].toFloat();
            const auto info = processor_.getPluginHost().getFxSlotInfo(pad, i);
            const bool isHovered = (dragHoverFxSlot_ == static_cast<int>(i));
            const bool occupied = (info.kind != rokaj::host::FxSlotKind::Empty);

            juce::Colour bgCol = occupied ? juce::Colour(0xff233142) : juce::Colour(0xff141a22);
            if (occupied && info.bypassed)
                bgCol = juce::Colour(0xff1c222b);
            if (isHovered)
                bgCol = colours::accent.withAlpha(0.32f);

            g.setColour(bgCol);
            g.fillRoundedRectangle(slotR, 3.0f);

            g.setColour(isHovered ? colours::accentBright : (occupied ? colours::border.brighter(0.25f) : colours::border.withAlpha(0.50f)));
            g.drawRoundedRectangle(slotR.reduced(0.5f), 3.0f, isHovered ? 1.6f : 0.9f);

            // Slot pill ("FX 1" .. "FX 7")
            const juce::Rectangle<float> numPill(slotR.getX() + 3.0f, slotR.getY() + 2.0f, kPillW, std::max(10.0f, slotR.getHeight() - 4.0f));
            g.setColour(colours::bezelInner);
            g.fillRoundedRectangle(numPill, 2.0f);
            g.setColour(occupied ? colours::accentBright : colours::textMuted.withAlpha(0.72f));
            g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
            g.drawText("FX " + juce::String(static_cast<int>(i + 1)), numPill, juce::Justification::centred);

            // Power / Active LED dot
            const float ledX = numPill.getRight() + 5.0f;
            const float ledY = slotR.getCentreY() - kLedD * 0.5f;
            juce::Colour ledCol = juce::Colour(0xff303844);
            if (occupied)
                ledCol = info.bypassed ? colours::accentRed.withAlpha(0.55f) : colours::accentGreen;
            g.setColour(ledCol);
            g.fillEllipse(ledX, ledY, kLedD, kLedD);

            // Right kind/mix badge
            float textRight = slotR.getRight() - 5.0f;
            if (occupied)
            {
                const juce::String badge = (info.kind == rokaj::host::FxSlotKind::Vst3)
                    ? "VST3"
                    : (juce::String(static_cast<int>(info.builtInMix * 100.0f)) + "%");
                const juce::Rectangle<float> badgeR(slotR.getRight() - kBadgeW - 3.0f, slotR.getY() + 2.0f, kBadgeW, std::max(10.0f, slotR.getHeight() - 4.0f));
                const auto badgeCol = (info.kind == rokaj::host::FxSlotKind::Vst3) ? colours::accentBright : colours::accentCyan;
                g.setColour(badgeCol.withAlpha(info.bypassed ? 0.12f : 0.22f));
                g.fillRoundedRectangle(badgeR, 2.0f);
                g.setColour(info.bypassed ? colours::textMuted : badgeCol);
                g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
                g.drawText(badge, badgeR, juce::Justification::centred);
                textRight = badgeR.getX() - 4.0f;
            }

            // Slot name
            const float textX = ledX + kLedD + 6.0f;
            g.setFont(juce::Font(juce::FontOptions(11.5f, occupied ? juce::Font::bold : juce::Font::plain)));
            g.setColour(occupied
                ? (info.bypassed ? colours::textMuted : colours::textPrimary)
                : colours::textMuted.withAlpha(0.52f));
            const juce::String label = occupied
                ? info.name
                : (isHovered ? "Drop to load FX" : "Empty FX Slot");
            g.drawText(label, juce::Rectangle<float>(textX, slotR.getY(), std::max(10.0f, textRight - textX), slotR.getHeight()), juce::Justification::centredLeft, true);
        }
    }
}

void WaveformEditorComponent::resized()
{
    auto area = getLocalBounds().reduced(10);

    // Header row
    auto topRow = area.removeFromTop(26);
    colorButton_.setBounds(topRow.removeFromLeft(24).reduced(1, 2));
    topRow.removeFromLeft(6);
    infoLabel_.setBounds(topRow.removeFromRight(170));
    titleLabel_.setBounds(topRow);

    area.removeFromTop(5);

    // Action & Zoom row
    auto actionRow = area.removeFromTop(28);
    zoomInButton_.setBounds(actionRow.removeFromRight(28));
    actionRow.removeFromRight(3);
    zoomFitButton_.setBounds(actionRow.removeFromRight(38));
    actionRow.removeFromRight(3);
    zoomOutButton_.setBounds(actionRow.removeFromRight(28));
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
    const int waveH = std::max(104, static_cast<int>(static_cast<float>(area.getHeight()) * 0.34f));
    waveformBounds_ = area.removeFromTop(waveH);

    area.removeFromTop(6);

    // Auto-Chop & Slice row
    auto chopRow = area.removeFromTop(28);
    autoChopButton_.setBounds(chopRow.removeFromLeft(94));
    chopRow.removeFromLeft(4);
    sliceGridButton_.setBounds(chopRow.removeFromLeft(74));
    chopRow.removeFromLeft(4);
    applySlicesButton_.setBounds(chopRow.removeFromRight(98));
    chopRow.removeFromRight(6);
    chopSensSlider_.setBounds(chopRow);

    area.removeFromTop(6);

    // Mode toggles + Time-Stretch (Beats / Melodic) + Beats + Choke row
    auto toggleRow = area.removeFromTop(28);
    oneShotButton_.setBounds(toggleRow.removeFromLeft(64));
    toggleRow.removeFromLeft(3);
    loopButton_.setBounds(toggleRow.removeFromLeft(52));
    toggleRow.removeFromLeft(3);
    reverseButton_.setBounds(toggleRow.removeFromLeft(44));
    toggleRow.removeFromLeft(4);
    stretchButton_.setBounds(toggleRow.removeFromLeft(74));
    toggleRow.removeFromLeft(3);
    stretchModeCombo_.setBounds(toggleRow.removeFromLeft(88));
    toggleRow.removeFromLeft(3);
    stretchBeatsCombo_.setBounds(toggleRow.removeFromLeft(84));
    toggleRow.removeFromLeft(3);
    chokeCombo_.setBounds(toggleRow);

    area.removeFromTop(6);

    // Bottom split: Left = 3 Knobs (VOLUME, PITCH, PAN), Right = 8-Slot Pad Rack (1 INST + 7 FX)
    const int knobsTotalW = std::clamp(static_cast<int>(static_cast<float>(area.getWidth()) * 0.42f), 186, 260);
    auto knobsArea = area.removeFromLeft(knobsTotalW);
    area.removeFromLeft(8);
    fxRackBounds_ = area;

    const int knobW = knobsArea.getWidth() / 3;
    auto placeKnob = [&](juce::Slider& s, juce::Label& l) {
        auto col = knobsArea.removeFromLeft(knobW).reduced(2, 0);
        l.setBounds(col.removeFromTop(16));
        s.setBounds(col);
    };
    placeKnob(gainSlider_, gainLabel_);
    placeKnob(pitchSlider_, pitchLabel_);
    placeKnob(panSlider_, panLabel_);

    // 8 stacked slots inside fxRackBounds_: Slot 1 = VST3 Instrument (INST), Slots 2..8 = 7 FX Insert Slots
    auto slotsInner = fxRackBounds_.withTrimmedTop(18).reduced(5, 3);
    const int numFx = static_cast<int>(rokaj::dsp::kFxSlotsPerPad);
    const int totalSlots = 1 + numFx; // 8 slots total
    const int gap = 2;
    const int instDividerGap = 3;
    const int totalGaps = gap * (totalSlots - 1) + instDividerGap;
    const int slotH = std::max(16, (slotsInner.getHeight() - totalGaps) / totalSlots);

    instSlotBounds_ = slotsInner.removeFromTop(slotH);
    slotsInner.removeFromTop(gap + instDividerGap);
    for (std::size_t i = 0; i < rokaj::dsp::kFxSlotsPerPad; ++i)
    {
        fxSlotBounds_[i] = slotsInner.removeFromTop(slotH);
        slotsInner.removeFromTop(gap);
    }
}

void WaveformEditorComponent::mouseDown(const juce::MouseEvent& event)
{
    const std::size_t pad = processor_.getSelectedPad();

    // Check Slot 1 (VST3 Instrument / Synth / Drum Machine) first
    if (instSlotBounds_.contains(event.getPosition()))
    {
        const auto instInfo = processor_.getPluginHost().getPadInstrumentInfo(pad);
        if (event.mods.isPopupMenu() || !instInfo.loaded)
        {
            showInstrumentSlotMenu(pad, event.getScreenPosition());
        }
        else
        {
            // Left-click on loaded VST3 Instrument opens its native GUI!
            processor_.getPluginHost().openPadInstrumentEditor(pad);
        }
        return;
    }

    // Check Slots 2..8 (7 Per-Pad FX Insert Slots)
    const int fxSlot = getFxSlotAtPosition(event.getPosition());
    if (fxSlot >= 0)
    {
        const auto slotIdx = static_cast<std::size_t>(fxSlot);
        const auto info = processor_.getPluginHost().getFxSlotInfo(pad, slotIdx);

        if (event.mods.isPopupMenu() || info.kind != rokaj::host::FxSlotKind::Vst3)
        {
            showFxSlotMenu(pad, slotIdx, event.getScreenPosition());
        }
        else
        {
            // Left-click on a loaded VST3 effect opens its native GUI!
            processor_.getPluginHost().openFxSlotEditor(pad, slotIdx);
        }
        return;
    }

    const auto wf = getWaveformArea();
    if (!wf.contains(event.position))
        return;

    const auto sample = processor_.getPadSampleCopy(pad);
    if (!sample || sample->empty())
    {
        // If pad hosts a VST3 instrument and no sample, clicking waveform area opens VSTi GUI!
        if (processor_.getPluginHost().getPadInstrumentInfo(pad).loaded)
            processor_.getPluginHost().openPadInstrumentEditor(pad);
        return;
    }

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

bool WaveformEditorComponent::isInterestedInDragSource(const SourceDetails& dragSourceDetails)
{
    const juce::String desc = dragSourceDetails.description.toString();
    return desc.startsWith(drag::kBuiltInFxPrefix)
        || desc.startsWith(drag::kBuiltInInstPrefix)
        || desc.startsWith(drag::kVstFxPrefix)
        || desc.startsWith(drag::kSamplePrefix)
        || desc.startsWith(drag::kVstInstPrefix);
}

void WaveformEditorComponent::itemDragMove(const SourceDetails& dragSourceDetails)
{
    const juce::String desc = dragSourceDetails.description.toString();
    const auto pos = dragSourceDetails.localPosition;
    int newSlot = -1;
    bool newInst = false;
    bool newWave = false;

    if (desc.startsWith(drag::kBuiltInFxPrefix) || desc.startsWith(drag::kVstFxPrefix))
    {
        newSlot = getFxSlotAtPosition(pos);
        if (newSlot < 0 && fxRackBounds_.contains(pos))
            newSlot = processor_.getPluginHost().findFirstEmptyFxSlot(processor_.getSelectedPad());
    }
    else if (desc.startsWith(drag::kVstInstPrefix) || desc.startsWith(drag::kBuiltInInstPrefix))
    {
        newInst = instSlotBounds_.contains(pos) || fxRackBounds_.contains(pos);
        newWave = waveformBounds_.contains(pos);
        if (newWave)
            newInst = true; // Visual cue: dropping instrument loads into Slot 1 (INST)
    }
    else if (desc.startsWith(drag::kSamplePrefix))
    {
        newWave = waveformBounds_.contains(pos);
    }

    if (newSlot != dragHoverFxSlot_ || newInst != dragHoverInstSlot_ || newWave != dragHoverWaveform_)
    {
        dragHoverFxSlot_ = newSlot;
        dragHoverInstSlot_ = newInst;
        dragHoverWaveform_ = newWave;
        repaint();
    }
}

void WaveformEditorComponent::itemDragExit(const SourceDetails&)
{
    dragHoverFxSlot_ = -1;
    dragHoverInstSlot_ = false;
    dragHoverWaveform_ = false;
    repaint();
}

void WaveformEditorComponent::itemDropped(const SourceDetails& dragSourceDetails)
{
    const juce::String desc = dragSourceDetails.description.toString();
    const auto pos = dragSourceDetails.localPosition;
    const std::size_t pad = processor_.getSelectedPad();

    dragHoverFxSlot_ = -1;
    dragHoverInstSlot_ = false;
    dragHoverWaveform_ = false;

    if (desc.startsWith(drag::kBuiltInFxPrefix))
    {
        int slot = getFxSlotAtPosition(pos);
        if (slot < 0)
            slot = processor_.getPluginHost().findFirstEmptyFxSlot(pad);
        if (slot >= 0)
        {
            const auto fxType = static_cast<rokaj::dsp::BuiltInFxType>(desc.fromFirstOccurrenceOf(drag::kBuiltInFxPrefix, false, false).getIntValue());
            processor_.getPluginHost().loadBuiltInFxToSlot(pad, static_cast<std::size_t>(slot), fxType, 0.6f);
            if (onPadModified)
                onPadModified();
        }
    }
    else if (desc.startsWith(drag::kBuiltInInstPrefix))
    {
        if (processor_.getPluginHost().loadBuiltInArpexToPad(pad))
        {
            processor_.getPluginHost().openPadInstrumentEditor(pad);
            syncFromSelectedPad();
            if (onPadModified)
                onPadModified();
        }
    }
    else if (desc.startsWith(drag::kVstFxPrefix))
    {
        int slot = getFxSlotAtPosition(pos);
        if (slot < 0)
            slot = processor_.getPluginHost().findFirstEmptyFxSlot(pad);
        if (slot >= 0)
        {
            const juce::String pluginId = desc.fromFirstOccurrenceOf(drag::kVstFxPrefix, false, false);
            if (const auto pluginDesc = processor_.getPluginHost().findPluginByIdentifier(pluginId))
            {
                juce::String err;
                if (processor_.getPluginHost().loadVst3FxToSlot(pad, static_cast<std::size_t>(slot), *pluginDesc, err))
                {
                    if (onPadModified)
                        onPadModified();
                }
            }
        }
    }
    else if (desc.startsWith(drag::kSamplePrefix))
    {
        const juce::String path = desc.fromFirstOccurrenceOf(drag::kSamplePrefix, false, false);
        if (processor_.loadAudioFileToPad(pad, juce::File(path)))
        {
            previewSlices_.clear();
            zoom_ = 1.0f;
            viewStart_ = 0.0f;
            syncFromSelectedPad();
            if (onPadModified)
                onPadModified();
        }
    }
    else if (desc.startsWith(drag::kVstInstPrefix))
    {
        const juce::String pluginId = desc.fromFirstOccurrenceOf(drag::kVstInstPrefix, false, false);
        if (const auto pluginDesc = processor_.getPluginHost().findPluginByIdentifier(pluginId))
        {
            juce::String err;
            if (processor_.getPluginHost().loadVst3InstrumentToPad(pad, *pluginDesc, err))
            {
                syncFromSelectedPad();
                if (onPadModified)
                    onPadModified();
            }
        }
    }

    repaint();
}

} // namespace rokaj::ui
