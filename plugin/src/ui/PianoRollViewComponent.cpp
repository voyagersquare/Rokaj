#include "PianoRollViewComponent.h"
#include "RokajLookAndFeel.h"

#include <algorithm>
#include <cmath>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace rokaj::ui
{

namespace
{
struct ScaleDef
{
    const char* name;
    std::uint16_t mask; // Bit i (0..11) set if pitch class i relative to root is in scale
};

constexpr std::uint16_t makeScaleMask(std::initializer_list<int> intervals)
{
    std::uint16_t m = 0;
    for (int iv : intervals)
        m |= static_cast<std::uint16_t>(1U << (iv % 12));
    return m;
}

constexpr std::array<ScaleDef, 13> kScales { {
    { "Chromatic (Off)", makeScaleMask({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }) },
    { "Major (Ionian)",  makeScaleMask({ 0, 2, 4, 5, 7, 9, 11 }) },
    { "Natural Minor",   makeScaleMask({ 0, 2, 3, 5, 7, 8, 10 }) },
    { "Harmonic Minor",  makeScaleMask({ 0, 2, 3, 5, 7, 8, 11 }) },
    { "Melodic Minor",   makeScaleMask({ 0, 2, 3, 5, 7, 9, 11 }) },
    { "Dorian",          makeScaleMask({ 0, 2, 3, 5, 7, 9, 10 }) },
    { "Phrygian",        makeScaleMask({ 0, 1, 3, 5, 7, 8, 10 }) },
    { "Lydian",          makeScaleMask({ 0, 2, 4, 6, 7, 9, 11 }) },
    { "Mixolydian",      makeScaleMask({ 0, 2, 4, 5, 7, 9, 10 }) },
    { "Pentatonic Maj",  makeScaleMask({ 0, 2, 4, 7, 9 }) },
    { "Pentatonic Min",  makeScaleMask({ 0, 3, 5, 7, 10 }) },
    { "Blues",           makeScaleMask({ 0, 3, 5, 6, 7, 10 }) },
    { "Trap / PhrygDom", makeScaleMask({ 0, 1, 4, 5, 7, 8, 10 }) }
} };

constexpr std::array<const char*, 12> kNoteNames {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

struct ChordStampDef
{
    const char* name;
    bool diatonicFromScale;
    int diatonicCount; // 3 for triad, 4 for 7th
    std::array<int, 5> intervals;
    int count;
};

constexpr std::array<ChordStampDef, 16> kChordStamps { {
    { "Note (Single)",     false, 0, { 0, 0, 0, 0, 0 },     1 },
    { "Scale Triad (135)", true,  3, { 0, 0, 0, 0, 0 },     3 },
    { "Scale 7th (1357)",  true,  4, { 0, 0, 0, 0, 0 },     4 },
    { "Major",             false, 0, { 0, 4, 7, 0, 0 },     3 },
    { "Minor",             false, 0, { 0, 3, 7, 0, 0 },     3 },
    { "Sus2",              false, 0, { 0, 2, 7, 0, 0 },     3 },
    { "Sus4",              false, 0, { 0, 5, 7, 0, 0 },     3 },
    { "Diminished",        false, 0, { 0, 3, 6, 0, 0 },     3 },
    { "Augmented",         false, 0, { 0, 4, 8, 0, 0 },     3 },
    { "Major 7",           false, 0, { 0, 4, 7, 11, 0 },    4 },
    { "Minor 7",           false, 0, { 0, 3, 7, 10, 0 },    4 },
    { "Dominant 7",        false, 0, { 0, 4, 7, 10, 0 },    4 },
    { "Major 9",           false, 0, { 0, 4, 7, 11, 14 },   5 },
    { "Minor 9",           false, 0, { 0, 3, 7, 10, 14 },   5 },
    { "Add9",              false, 0, { 0, 4, 7, 14, 0 },    4 },
    { "Power (5th)",       false, 0, { 0, 7, 12, 0, 0 },    3 }
} };
} // namespace

void PianoRollViewComponent::KeyboardIconButton::paintButton(
    juce::Graphics& g,
    bool shouldDrawButtonAsHighlighted,
    bool shouldDrawButtonAsDown)
{
    const auto bg = hasInstrument_ ? juce::Colour(0xff7c3aed) : juce::Colour(0xff2c3442);
    getLookAndFeel().drawButtonBackground(g, *this, bg, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);

    // Crisp mini piano keyboard icon (5 white keys + 3 black keys)
    const auto box = getLocalBounds().toFloat().reduced(6.0f, 5.0f);
    const float w = box.getWidth();
    const float h = box.getHeight();
    if (w < 10.0f || h < 8.0f)
        return;

    const auto frameCol = hasInstrument_ ? juce::Colour(0xfff5f3ff) : colours::textMuted;
    const auto whiteKeyCol = hasInstrument_ ? juce::Colour(0xfff8fafc) : colours::textMuted.withAlpha(0.85f);
    const auto blackKeyCol = juce::Colour(0xff141820);

    // White key bed
    g.setColour(whiteKeyCol);
    g.fillRoundedRectangle(box, 2.0f);

    // 5 white key dividers
    const int numWhite = 5;
    const float keyW = w / static_cast<float>(numWhite);
    g.setColour(blackKeyCol.withAlpha(0.65f));
    for (int k = 1; k < numWhite; ++k)
    {
        const float x = box.getX() + static_cast<float>(k) * keyW;
        g.drawLine(x, box.getY() + 0.5f, x, box.getBottom() - 0.5f, 1.0f);
    }

    // 3 black keys (positions after white keys 0, 1, and 3 -> classic C-D-E-F-G silhouette!)
    const float blackW = keyW * 0.58f;
    const float blackH = h * 0.58f;
    g.setColour(blackKeyCol);
    for (const int idx : { 0, 1, 3 })
    {
        const float bx = box.getX() + static_cast<float>(idx + 1) * keyW - blackW * 0.5f;
        g.fillRoundedRectangle(bx, box.getY(), blackW, blackH, 1.0f);
    }

    // Outer crisp outline
    g.setColour(frameCol.withAlpha(hasInstrument_ ? 0.9f : 0.5f));
    g.drawRoundedRectangle(box, 2.0f, 1.0f);
}

PianoRollViewComponent::PianoRollViewComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
    // Row 1: Pattern P1..P8 + Bars + Pad Selector + Show VSTi (Keyboard Icon) + Undo/Redo/Quantize/Clear
    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
    {
        auto& btn = patternButtons_[p];
        btn.setButtonText("P" + juce::String(static_cast<int>(p + 1)));
        btn.onClick = [this, p] {
            processor_.setActivePattern(p);
            clearSelection();
            syncFromProcessor();
            if (onPatternModified) onPatternModified();
        };
        addAndMakeVisible(btn);
    }

    lengthCombo_.addItem("1 Bar", 1);
    lengthCombo_.addItem("2 Bars", 2);
    lengthCombo_.addItem("4 Bars", 4);
    lengthCombo_.addItem("8 Bars", 8);
    lengthCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        const int bars = lengthCombo_.getSelectedId();
        if (bars > 0)
        {
            processor_.setPatternLengthBars(processor_.getActivePattern(), bars);
            updateScrollBar();
            repaint();
            if (onPatternModified) onPatternModified();
        }
    };
    addAndMakeVisible(lengthCombo_);

    targetPadCombo_.setTooltip("Active Pad edited in Piano Roll");
    targetPadCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        const int id = targetPadCombo_.getSelectedId();
        if (id >= 1 && id <= static_cast<int>(rokaj::dsp::kTotalPads))
        {
            const auto padIdx = static_cast<std::size_t>(id - 1);
            processor_.setActiveBank(padIdx / rokaj::dsp::kPadsPerBank);
            processor_.setSelectedPad(padIdx);
            clearSelection();
            syncFromProcessor();
            if (onPatternModified) onPatternModified();
        }
    };
    addAndMakeVisible(targetPadCombo_);

    showVstInstBtn_.setTooltip("Show / Open VST3 Instrument GUI for the active pad (or load a VSTi if empty)");
    showVstInstBtn_.onClick = [this] {
        const std::size_t pad = processor_.getSelectedPad();
        auto& host = processor_.getPluginHost();
        if (host.getPadInstrumentInfo(pad).loaded)
        {
            host.openPadInstrumentEditor(pad);
            return;
        }

        const auto known = host.getKnownPlugins();
        juce::Array<juce::PluginDescription> insts;
        for (const auto& d : known)
        {
            if (d.isInstrument)
                insts.add(d);
        }

        juce::PopupMenu menu;
        menu.addItem(1000, "Load Built-In Synth: Arpex (Arp Lead)");
        menu.addSeparator();
        if (insts.isEmpty())
        {
            menu.addItem(999, "No VST3 Instruments scanned (use Browser -> VST/FX -> Scan)", false, false);
        }
        else
        {
            for (int i = 0; i < insts.size() && i < 200; ++i)
                menu.addItem(1 + i, insts[i].name);
        }

        menu.showMenuAsync(
            juce::PopupMenu::Options {}.withTargetComponent(&showVstInstBtn_),
            [this, pad, insts](int choice) {
                if (choice == 1000)
                {
                    if (processor_.getPluginHost().loadBuiltInArpexToPad(pad))
                    {
                        processor_.getPluginHost().openPadInstrumentEditor(pad);
                        syncFromProcessor();
                        if (onPatternModified) onPatternModified();
                    }
                    return;
                }
                if (choice >= 1 && (choice - 1) < insts.size())
                {
                    juce::String err;
                    if (processor_.getPluginHost().loadVst3InstrumentToPad(pad, insts[choice - 1], err))
                    {
                        processor_.getPluginHost().openPadInstrumentEditor(pad);
                        syncFromProcessor();
                        if (onPatternModified) onPatternModified();
                    }
                }
            });
    };
    addAndMakeVisible(showVstInstBtn_);

    undoButton_.setTooltip("Undo (Ctrl+Z)");
    undoButton_.onClick = [this] {
        processor_.undoPatternEdit();
        clearSelection();
        syncFromProcessor();
        if (onPatternModified) onPatternModified();
    };
    addAndMakeVisible(undoButton_);

    redoButton_.setTooltip("Redo (Ctrl+Y)");
    redoButton_.onClick = [this] {
        processor_.redoPatternEdit();
        clearSelection();
        syncFromProcessor();
        if (onPatternModified) onPatternModified();
    };
    addAndMakeVisible(redoButton_);

    quantizeButton_.setTooltip("Quantize selected (or all) notes to Snap grid (Ctrl+Q)");
    quantizeButton_.onClick = [this] { quantizeNotes(); };
    addAndMakeVisible(quantizeButton_);

    clearPadNotesBtn_.setTooltip("Clear all Piano Roll notes for the selected pad");
    clearPadNotesBtn_.onClick = [this] {
        padNotes_.clear();
        clearSelection();
        commitLocalNotes(true);
        repaint();
    };
    addAndMakeVisible(clearPadNotesBtn_);

    // Row 2: FL Studio Snap + Scale Root + Scale Type + Snap Scale + Chord Stamp + Ghost + Zoom
    snapCombo_.addItem("Snap: 1/4", 4);
    snapCombo_.addItem("Snap: 1/8", 8);
    snapCombo_.addItem("Snap: 1/16", 16);
    snapCombo_.addItem("Snap: 1/32", 32);
    snapCombo_.addItem("Snap: 1/8T", 12);
    snapCombo_.addItem("Snap: 1/16T", 24);
    snapCombo_.addItem("Snap: Free", 99);
    snapCombo_.setSelectedId(16, juce::dontSendNotification);
    snapCombo_.onChange = [this] {
        const int id = snapCombo_.getSelectedId();
        snapDivisionId_ = (id == 99) ? 0 : id;
        repaint();
    };
    addAndMakeVisible(snapCombo_);

    for (int i = 0; i < 12; ++i)
        rootCombo_.addItem(kNoteNames[static_cast<std::size_t>(i)], i + 1);
    rootCombo_.setSelectedId(scaleRoot_ + 1, juce::dontSendNotification);
    rootCombo_.setTooltip("Scale Root Key");
    rootCombo_.onChange = [this] {
        scaleRoot_ = std::clamp(rootCombo_.getSelectedId() - 1, 0, 11);
        repaint();
    };
    addAndMakeVisible(rootCombo_);

    for (std::size_t i = 0; i < kScales.size(); ++i)
        scaleCombo_.addItem(kScales[i].name, static_cast<int>(i + 1));
    scaleCombo_.setSelectedId(scaleType_ + 1, juce::dontSendNotification);
    scaleCombo_.setTooltip("Scale Highlighting on Keyboard & Grid (FL Studio Style)");
    scaleCombo_.onChange = [this] {
        scaleType_ = std::clamp(scaleCombo_.getSelectedId() - 1, 0, static_cast<int>(kScales.size() - 1));
        repaint();
    };
    addAndMakeVisible(scaleCombo_);

    snapScaleBtn_.setClickingTogglesState(true);
    snapScaleBtn_.setToggleState(snapToScale_, juce::dontSendNotification);
    snapScaleBtn_.setColour(juce::TextButton::buttonOnColourId, colours::accentBright);
    snapScaleBtn_.setTooltip("Snap to Scale: lock drawn, moved, and transposed notes to the selected scale");
    snapScaleBtn_.onClick = [this] {
        snapToScale_ = snapScaleBtn_.getToggleState();
        repaint();
    };
    addAndMakeVisible(snapScaleBtn_);

    for (std::size_t i = 0; i < kChordStamps.size(); ++i)
        chordStampCombo_.addItem(kChordStamps[i].name, static_cast<int>(i + 1));
    chordStampCombo_.setSelectedId(1, juce::dontSendNotification);
    chordStampCombo_.setTooltip("Chord Stamp Tool (FL Studio): click grid to stamp full chords or diatonic scale chords");
    chordStampCombo_.onChange = [this] {
        chordStamp_ = std::clamp(chordStampCombo_.getSelectedId() - 1, 0, static_cast<int>(kChordStamps.size() - 1));
        repaint();
    };
    addAndMakeVisible(chordStampCombo_);

    typingKeysBtn_.setClickingTogglesState(true);
    typingKeysBtn_.setToggleState(typingKeyboardEnabled_, juce::dontSendNotification);
    typingKeysBtn_.setColour(juce::TextButton::buttonOnColourId, colours::accentGreen);
    typingKeysBtn_.onClick = [this] {
        setTypingKeyboardEnabled(typingKeysBtn_.getToggleState());
    };
    addAndMakeVisible(typingKeysBtn_);
    updateTypingKeyboardButtonText();

    ghostNotesBtn_.setClickingTogglesState(true);
    ghostNotesBtn_.setToggleState(showGhostNotes_, juce::dontSendNotification);
    ghostNotesBtn_.setColour(juce::TextButton::buttonOnColourId, colours::accentCyan);
    ghostNotesBtn_.setTooltip("Show Ghost Notes from other pads in this pattern");
    ghostNotesBtn_.onClick = [this] {
        showGhostNotes_ = ghostNotesBtn_.getToggleState();
        repaint();
    };
    addAndMakeVisible(ghostNotesBtn_);

    zoomOutBtn_.setTooltip("Zoom Out Horizontal (or Ctrl+Wheel)");
    zoomOutBtn_.onClick = [this] { setHorizontalZoom(hZoom_ / 1.35, 0.5); };
    addAndMakeVisible(zoomOutBtn_);

    zoomInBtn_.setTooltip("Zoom In Horizontal (or Ctrl+Wheel)");
    zoomInBtn_.onClick = [this] { setHorizontalZoom(hZoom_ * 1.35, 0.5); };
    addAndMakeVisible(zoomInBtn_);

    hScrollBar_.setAutoHide(false);
    hScrollBar_.addListener(this);
    addAndMakeVisible(hScrollBar_);

    // Prevent toolbar buttons/combos from stealing keyboard focus away from Musical Typing
    setWantsKeyboardFocus(true);
    for (auto& btn : patternButtons_)
        btn.setWantsKeyboardFocus(false);
    const std::array<juce::Component*, 17> noFocusComps {
        &lengthCombo_, &targetPadCombo_, &showVstInstBtn_, &undoButton_, &redoButton_,
        &quantizeButton_, &clearPadNotesBtn_, &snapCombo_, &rootCombo_, &scaleCombo_,
        &snapScaleBtn_, &chordStampCombo_, &typingKeysBtn_, &ghostNotesBtn_,
        &zoomOutBtn_, &zoomInBtn_, &hScrollBar_
    };
    for (auto* c : noFocusComps)
        c->setWantsKeyboardFocus(false);

    lastSyncedPadIndex_ = processor_.getSelectedPad();
    syncFromProcessor();
}

PianoRollViewComponent::~PianoRollViewComponent()
{
    releaseAllTypingKeys();
    releaseAuditionNotes();
    hScrollBar_.removeListener(this);
}

void PianoRollViewComponent::updateTypingKeyboardButtonText()
{
    const juce::String octLabel = "C" + juce::String(typingBaseOctave_);
    typingKeysBtn_.setButtonText(typingKeyboardEnabled_ ? ("KEYS: " + octLabel) : "KEYS: OFF");
    const int velPct = static_cast<int>(std::round(typingVelocity_ * 100.0f));
    typingKeysBtn_.setTooltip(
        "Musical Typing Keyboard (" + octLabel + ", Vel " + juce::String(velPct) + "%)\n"
        "White Keys: A S D F G H J K L ; '  (C..F+1)\n"
        "Black Keys: W E (C#,D#) · T Y U (F#,G#,A#) · O P (C#,D#)\n"
        "Octave Down/Up: Z / X   |   Velocity Down/Up: C / V");
}

void PianoRollViewComponent::setTypingKeyboardEnabled(bool enabled)
{
    if (typingKeyboardEnabled_ == enabled)
    {
        typingKeysBtn_.setToggleState(enabled, juce::dontSendNotification);
        updateTypingKeyboardButtonText();
        return;
    }

    typingKeyboardEnabled_ = enabled;
    typingKeysBtn_.setToggleState(enabled, juce::dontSendNotification);
    if (!enabled)
        releaseAllTypingKeys();
    updateTypingKeyboardButtonText();
    repaint();
}

void PianoRollViewComponent::ensureTypingOctaveVisible()
{
    if (gridBounds_.getHeight() <= 20)
        return;

    const int baseMidi = (typingBaseOctave_ + 1) * 12;
    const float totalGridPx = static_cast<float>(kNumMidiNotes) * kRowHeight;
    const float maxScroll = std::max(0.0f, totalGridPx - static_cast<float>(gridBounds_.getHeight()));

    const float topNotePx = static_cast<float>(kMaxMidiNote - std::min(kMaxMidiNote, baseMidi + 12)) * kRowHeight;
    const float botNotePx = static_cast<float>(kMaxMidiNote - std::max(kMinMidiNote, baseMidi)) * kRowHeight + kRowHeight;
    const float viewTop = vScrollPx_;
    const float viewBot = vScrollPx_ + static_cast<float>(gridBounds_.getHeight());

    if (botNotePx < viewTop || topNotePx > viewBot)
    {
        const float centerPx = 0.5f * (topNotePx + botNotePx);
        vScrollPx_ = std::clamp(centerPx - static_cast<float>(gridBounds_.getHeight()) * 0.5f, 0.0f, maxScroll);
    }
}

void PianoRollViewComponent::triggerTypingNoteOn(std::size_t padIndex, int midiNote, float velocity)
{
    const int semi = std::clamp(midiNote - 60, -36, 36);
    processor_.triggerPadFromUi(padIndex, velocity, semi, true);
}

void PianoRollViewComponent::triggerTypingNoteOff(std::size_t padIndex, int midiNote)
{
    const int semi = std::clamp(midiNote - 60, -36, 36);
    processor_.releasePadFromUi(padIndex, semi);
}

int PianoRollViewComponent::typingKeyToSemitoneOffset(const juce::KeyPress& key) noexcept
{
    const auto textCh = juce::CharacterFunctions::toUpperCase(key.getTextCharacter());
    const auto codeCh = juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(key.getKeyCode()));

    // Standard DAW Single-Row Piano Layout (Ableton Live, Logic Pro, GarageBand, Cubase):
    // White Keys (Home Row): A=C, S=D, D=E, F=F, G=G, H=A, J=B, K=C+1, L=D+1, ;=E+1, '=F+1
    // Black Keys (Top Row):  W=C#, E=D#, T=F#, Y=G#, U=A#, O=C#+1, P=D#+1
    auto mapChar = [](juce::juce_wchar c) noexcept -> int {
        switch (c)
        {
            case 'A': return 0;   // C
            case 'W': return 1;   // C#
            case 'S': return 2;   // D
            case 'E': return 3;   // D#
            case 'D': return 4;   // E
            case 'F': return 5;   // F
            case 'T': return 6;   // F#
            case 'G': return 7;   // G
            case 'Y': return 8;   // G#
            case 'H': return 9;   // A
            case 'U': return 10;  // A#
            case 'J': return 11;  // B
            case 'K': return 12;  // C (+1 oct)
            case 'O': return 13;  // C# (+1 oct)
            case 'L': return 14;  // D (+1 oct)
            case 'P': return 15;  // D# (+1 oct)
            case ';':
            case ':':
            case 0x010C: // Č (Croatian key at physical ';' position right of L)
            case 0x010D: // č
                return 16;        // E (+1 oct)
            case '\'':
            case '"':
            case 0x0106: // Ć (Croatian key at physical '\'' position)
            case 0x0107: // ć
                return 17;        // F (+1 oct)
            default:
                return -1;
        }
    };

    const int fromText = mapChar(textCh);
    if (fromText >= 0)
        return fromText;
    return mapChar(codeCh);
}

int PianoRollViewComponent::typingVirtualKeyToSemitoneOffset(unsigned int vkCode) noexcept
{
    switch (vkCode)
    {
        case 'A': return 0;   // C
        case 'W': return 1;   // C#
        case 'S': return 2;   // D
        case 'E': return 3;   // D#
        case 'D': return 4;   // E
        case 'F': return 5;   // F
        case 'T': return 6;   // F#
        case 'G': return 7;   // G
        case 'Y': return 8;   // G#
        case 'H': return 9;   // A
        case 'U': return 10;  // A#
        case 'J': return 11;  // B
        case 'K': return 12;  // C (+1 oct)
        case 'O': return 13;  // C# (+1 oct)
        case 'L': return 14;  // D (+1 oct)
        case 'P': return 15;  // D# (+1 oct)
        case 0xBA: return 16; // VK_OEM_1 (';' on US, 'Č' on HRV) -> E (+1 oct)
        case 0xDE: return 17; // VK_OEM_7 ('\'' on US, 'Ć' on HRV) -> F (+1 oct)
        default:   return -1;
    }
}

bool PianoRollViewComponent::isHeldTypingKeyStillDown(const HeldTypingKey& held) noexcept
{
#if JUCE_WINDOWS
    if (held.winVkCode != 0)
        return (GetAsyncKeyState(static_cast<int>(held.winVkCode)) & 0x8000) != 0;

    if (held.textChar != 0)
    {
        const SHORT scanned = VkKeyScanW(static_cast<WCHAR>(held.textChar));
        const int vk = scanned & 0xff;
        if (scanned != -1 && vk != 0 && vk != 0xff)
            return (GetAsyncKeyState(vk) & 0x8000) != 0;
    }
#endif
    if (held.keyCode != 0)
        return juce::KeyPress::isKeyCurrentlyDown(held.keyCode);
    return false;
}

juce::String PianoRollViewComponent::getTypingKeyLabelForMidi(int midiNote) const
{
    if (!typingKeyboardEnabled_)
        return {};

    const int baseMidi = (typingBaseOctave_ + 1) * 12;
    const int offset = midiNote - baseMidi;
    static constexpr std::array<const char*, 18> kLabels {
        "A", "W", "S", "E", "D", "F", "T", "G", "Y", "H", "U", "J", "K", "O", "L", "P", ";", "'"
    };
    if (offset >= 0 && offset < static_cast<int>(kLabels.size()))
        return juce::String(kLabels[static_cast<std::size_t>(offset)]);
    return {};
}

bool PianoRollViewComponent::isMidiNoteHeldByTyping(int midiNote) const noexcept
{
    for (const auto& h : heldTypingKeys_)
    {
        if (h.midiNote == midiNote)
            return true;
    }
    return false;
}

bool PianoRollViewComponent::handleTypingKeyPressed(const juce::KeyPress& key)
{
    if (!typingKeyboardEnabled_)
        return false;

    if (key.getModifiers().isCommandDown() || key.getModifiers().isAltDown())
        return false;

    const auto textCh = juce::CharacterFunctions::toUpperCase(key.getTextCharacter());
    const auto codeCh = juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(key.getKeyCode()));

    // Single-Row Piano Layout Octave Down / Up: Z / X
    if (textCh == 'Z' || codeCh == 'Z')
    {
        releaseAllTypingKeys();
        typingBaseOctave_ = std::clamp(typingBaseOctave_ - 1, 1, 6);
        ensureTypingOctaveVisible();
        updateTypingKeyboardButtonText();
        repaint();
        return true;
    }
    if (textCh == 'X' || codeCh == 'X')
    {
        releaseAllTypingKeys();
        typingBaseOctave_ = std::clamp(typingBaseOctave_ + 1, 1, 6);
        ensureTypingOctaveVisible();
        updateTypingKeyboardButtonText();
        repaint();
        return true;
    }

    // Velocity Down / Up: C / V
    if (textCh == 'C' || codeCh == 'C')
    {
        typingVelocity_ = std::clamp(typingVelocity_ - 0.15f, 0.20f, 1.0f);
        updateTypingKeyboardButtonText();
        return true;
    }
    if (textCh == 'V' || codeCh == 'V')
    {
        typingVelocity_ = std::clamp(typingVelocity_ + 0.15f, 0.20f, 1.0f);
        updateTypingKeyboardButtonText();
        return true;
    }

    const int semiOffset = typingKeyToSemitoneOffset(key);
    if (semiOffset < 0)
        return false;

    const int keyCode = key.getKeyCode();
    const juce::juce_wchar rawTextCh = key.getTextCharacter();
    const int baseMidi = (typingBaseOctave_ + 1) * 12;
    const int midiNote = std::clamp(baseMidi + semiOffset, kMinMidiNote, kMaxMidiNote);

    for (const auto& h : heldTypingKeys_)
    {
        if (h.midiNote == midiNote || (keyCode != 0 && h.keyCode == keyCode))
            return true; // Ignore OS auto-repeat while key is held
    }

    const std::size_t pad = processor_.getSelectedPad();
    heldTypingKeys_.push_back(HeldTypingKey {
        .keyCode = keyCode,
        .textChar = rawTextCh,
        .winVkCode = 0,
        .midiNote = midiNote,
        .padIndex = pad
    });
    triggerTypingNoteOn(pad, midiNote, typingVelocity_);

    // triggerPadFromUi automatically records live notes when Play + REC is active; refresh local view
    const auto& eng = processor_.getEngine();
    if (eng.isSequencerPlaying() && processor_.isSequencerRecording() && !eng.isCountingIn())
        reloadLocalPadNotes();

    repaint();
    return true;
}

bool PianoRollViewComponent::handleTypingVirtualKey(unsigned int vkCode, bool isKeyUp, bool wasDown)
{
    if (!typingKeyboardEnabled_)
        return false;

    // Octave Down / Up: Z / X
    if (vkCode == 'Z')
    {
        if (!isKeyUp && !wasDown)
        {
            releaseAllTypingKeys();
            typingBaseOctave_ = std::clamp(typingBaseOctave_ - 1, 1, 6);
            ensureTypingOctaveVisible();
            updateTypingKeyboardButtonText();
            repaint();
        }
        return true;
    }
    if (vkCode == 'X')
    {
        if (!isKeyUp && !wasDown)
        {
            releaseAllTypingKeys();
            typingBaseOctave_ = std::clamp(typingBaseOctave_ + 1, 1, 6);
            ensureTypingOctaveVisible();
            updateTypingKeyboardButtonText();
            repaint();
        }
        return true;
    }

    // Velocity Down / Up: C / V
    if (vkCode == 'C')
    {
        if (!isKeyUp && !wasDown)
        {
            typingVelocity_ = std::clamp(typingVelocity_ - 0.15f, 0.20f, 1.0f);
            updateTypingKeyboardButtonText();
        }
        return true;
    }
    if (vkCode == 'V')
    {
        if (!isKeyUp && !wasDown)
        {
            typingVelocity_ = std::clamp(typingVelocity_ + 0.15f, 0.20f, 1.0f);
            updateTypingKeyboardButtonText();
        }
        return true;
    }

    const int semiOffset = typingVirtualKeyToSemitoneOffset(vkCode);
    if (semiOffset < 0)
        return false;

    if (isKeyUp)
    {
        bool changed = false;
        for (auto it = heldTypingKeys_.begin(); it != heldTypingKeys_.end();)
        {
            const auto upperKey = static_cast<unsigned int>(juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(it->keyCode)));
            if (it->winVkCode == vkCode || (it->winVkCode == 0 && upperKey == vkCode))
            {
                triggerTypingNoteOff(it->padIndex, it->midiNote);
                it = heldTypingKeys_.erase(it);
                changed = true;
            }
            else
            {
                ++it;
            }
        }
        if (changed)
            repaint();
        return true;
    }

    if (wasDown)
        return true; // Ignore OS auto-repeat

    const int baseMidi = (typingBaseOctave_ + 1) * 12;
    const int midiNote = std::clamp(baseMidi + semiOffset, kMinMidiNote, kMaxMidiNote);
    for (const auto& h : heldTypingKeys_)
    {
        if (h.winVkCode == vkCode || h.midiNote == midiNote)
            return true;
    }

    const std::size_t pad = processor_.getSelectedPad();
    heldTypingKeys_.push_back(HeldTypingKey {
        .keyCode = static_cast<int>(vkCode),
        .textChar = 0,
        .winVkCode = vkCode,
        .midiNote = midiNote,
        .padIndex = pad
    });
    triggerTypingNoteOn(pad, midiNote, typingVelocity_);

    const auto& eng = processor_.getEngine();
    if (eng.isSequencerPlaying() && processor_.isSequencerRecording() && !eng.isCountingIn())
        reloadLocalPadNotes();

    repaint();
    return true;
}

bool PianoRollViewComponent::handleTypingKeyStateChanged()
{
    if (heldTypingKeys_.empty())
        return false;

    bool changed = false;
    for (auto it = heldTypingKeys_.begin(); it != heldTypingKeys_.end();)
    {
        if (!isHeldTypingKeyStillDown(*it))
        {
            triggerTypingNoteOff(it->padIndex, it->midiNote);
            it = heldTypingKeys_.erase(it);
            changed = true;
        }
        else
        {
            ++it;
        }
    }

    if (changed)
        repaint();
    return changed;
}

void PianoRollViewComponent::releaseAllTypingKeys()
{
    if (heldTypingKeys_.empty())
        return;

    for (const auto& h : heldTypingKeys_)
        triggerTypingNoteOff(h.padIndex, h.midiNote);
    heldTypingKeys_.clear();
    repaint();
}

bool PianoRollViewComponent::isBlackKey(int midiNote) noexcept
{
    const int pc = ((midiNote % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

juce::String PianoRollViewComponent::midiNoteName(int midiNote)
{
    const int pc = ((midiNote % 12) + 12) % 12;
    const int oct = (midiNote / 12) - 1;
    return juce::String(kNoteNames[static_cast<std::size_t>(pc)]) + juce::String(oct);
}

bool PianoRollViewComponent::isNoteInScale(int midiNote) const noexcept
{
    if (scaleType_ <= 0 || scaleType_ >= static_cast<int>(kScales.size()))
        return true;

    const int rel = (((midiNote - scaleRoot_) % 12) + 12) % 12;
    return (kScales[static_cast<std::size_t>(scaleType_)].mask & (1U << rel)) != 0;
}

bool PianoRollViewComponent::isRootNote(int midiNote) const noexcept
{
    if (scaleType_ <= 0)
        return (((midiNote % 12) + 12) % 12) == 0; // Highlight C in Chromatic mode
    return (((midiNote - scaleRoot_) % 12) + 12) % 12 == 0;
}

int PianoRollViewComponent::snapMidiNoteToScale(int midiNote) const noexcept
{
    midiNote = std::clamp(midiNote, kMinMidiNote, kMaxMidiNote);
    if (!snapToScale_ || scaleType_ <= 0 || isNoteInScale(midiNote))
        return midiNote;

    for (int d = 1; d <= 6; ++d)
    {
        if (midiNote - d >= kMinMidiNote && isNoteInScale(midiNote - d))
            return midiNote - d;
        if (midiNote + d <= kMaxMidiNote && isNoteInScale(midiNote + d))
            return midiNote + d;
    }
    return midiNote;
}

std::vector<int> PianoRollViewComponent::buildChordMidiNotes(int rootMidiNote) const
{
    const int base = snapMidiNoteToScale(rootMidiNote);
    const auto& stamp = kChordStamps[static_cast<std::size_t>(std::clamp(chordStamp_, 0, static_cast<int>(kChordStamps.size() - 1)))];

    std::vector<int> notes;
    if (stamp.diatonicFromScale && scaleType_ > 0)
    {
        // Collect ascending scale notes starting from base and stack 1st, 3rd, 5th (, 7th) diatonic degrees!
        std::vector<int> scaleDegrees;
        scaleDegrees.push_back(base);
        for (int n = base + 1; n <= kMaxMidiNote && scaleDegrees.size() < 8; ++n)
        {
            if (isNoteInScale(n))
                scaleDegrees.push_back(n);
        }
        const int wanted = stamp.diatonicCount; // 3 = triad (0, 2, 4), 4 = 7th (0, 2, 4, 6)
        for (int k = 0; k < wanted; ++k)
        {
            const std::size_t degIdx = static_cast<std::size_t>(k * 2);
            if (degIdx < scaleDegrees.size())
                notes.push_back(scaleDegrees[degIdx]);
        }
    }
    else
    {
        // Fixed interval chord (or fallback Major triad/7th when Chromatic is chosen with Scale Triad)
        if (stamp.diatonicFromScale)
        {
            const int fallback[4] = { 0, 4, 7, 11 };
            for (int k = 0; k < stamp.diatonicCount; ++k)
            {
                const int n = base + fallback[k];
                if (n <= kMaxMidiNote)
                    notes.push_back(n);
            }
        }
        else
        {
            for (int k = 0; k < stamp.count; ++k)
            {
                int n = base + stamp.intervals[static_cast<std::size_t>(k)];
                if (snapToScale_ && scaleType_ > 0)
                    n = snapMidiNoteToScale(n);
                if (n >= kMinMidiNote && n <= kMaxMidiNote)
                {
                    if (std::find(notes.begin(), notes.end(), n) == notes.end())
                        notes.push_back(n);
                }
            }
        }
    }

    if (notes.empty())
        notes.push_back(base);
    return notes;
}

double PianoRollViewComponent::getSnapStepBeats() const noexcept
{
    switch (snapDivisionId_)
    {
        case 4:  return 1.0;          // 1/4 beat
        case 8:  return 0.5;          // 1/8
        case 16: return 0.25;         // 1/16
        case 32: return 0.125;        // 1/32
        case 12: return 1.0 / 3.0;    // 1/8T triplet
        case 24: return 1.0 / 6.0;    // 1/16T triplet
        default: return 0.0;          // Free
    }
}

double PianoRollViewComponent::snapBeatFloor(double beat) const noexcept
{
    const double step = getSnapStepBeats();
    if (step <= 0.0)
        return std::max(0.0, beat);
    return std::max(0.0, std::floor(beat / step + 1e-6) * step);
}

double PianoRollViewComponent::snapBeatNearest(double beat) const noexcept
{
    const double step = getSnapStepBeats();
    if (step <= 0.0)
        return std::max(0.0, beat);
    return std::max(0.0, std::round(beat / step) * step);
}

double PianoRollViewComponent::getTotalBeats() const noexcept
{
    return processor_.getPatternCopy(processor_.getActivePattern()).lengthBeats();
}

double PianoRollViewComponent::getVisibleBeats() const noexcept
{
    const double total = getTotalBeats();
    const double baseVisible = std::min(total, 8.0); // Default shows up to 2 bars nicely; zoom widens/narrows
    return std::clamp(baseVisible / std::max(0.25, hZoom_), 2.0, total);
}

float PianoRollViewComponent::beatToX(double beat) const noexcept
{
    const double vis = std::max(0.5, getVisibleBeats());
    const double rel = (beat - hScrollBeats_) / vis;
    return static_cast<float>(gridBounds_.getX()) + static_cast<float>(rel * static_cast<double>(gridBounds_.getWidth()));
}

double PianoRollViewComponent::xToBeat(float x) const noexcept
{
    const double vis = std::max(0.5, getVisibleBeats());
    const double rel = (static_cast<double>(x) - static_cast<double>(gridBounds_.getX()))
        / std::max(1.0, static_cast<double>(gridBounds_.getWidth()));
    return std::clamp(hScrollBeats_ + rel * vis, 0.0, getTotalBeats());
}

float PianoRollViewComponent::midiNoteToY(int midiNote) const noexcept
{
    const int rowFromTop = kMaxMidiNote - midiNote;
    return static_cast<float>(gridBounds_.getY()) + static_cast<float>(rowFromTop) * kRowHeight - vScrollPx_;
}

int PianoRollViewComponent::yToMidiNote(float y) const noexcept
{
    const float localY = (y - static_cast<float>(gridBounds_.getY())) + vScrollPx_;
    const int rowFromTop = static_cast<int>(std::floor(localY / kRowHeight));
    return std::clamp(kMaxMidiNote - rowFromTop, kMinMidiNote, kMaxMidiNote);
}

int PianoRollViewComponent::findNoteAtPosition(juce::Point<float> pos, bool& outOnResizeHandle) const noexcept
{
    outOnResizeHandle = false;
    for (int i = static_cast<int>(padNotes_.size()) - 1; i >= 0; --i)
    {
        const auto& ev = padNotes_[static_cast<std::size_t>(i)];
        const int midi = 60 + ev.semitoneOffset;
        const double dur = (ev.durationBeats > 0.0) ? ev.durationBeats : 0.25;
        const float x0 = beatToX(ev.beatPosition);
        const float x1 = std::max(x0 + 8.0f, beatToX(ev.beatPosition + dur));
        const float y0 = midiNoteToY(midi) + 1.0f;
        const float y1 = y0 + kRowHeight - 2.0f;

        if (pos.x >= x0 && pos.x <= x1 && pos.y >= y0 && pos.y <= y1)
        {
            const float handleW = std::min(8.0f, (x1 - x0) * 0.35f);
            outOnResizeHandle = (pos.x >= x1 - handleW);
            return i;
        }
    }
    return -1;
}

void PianoRollViewComponent::reloadLocalPadNotes()
{
    const std::size_t activePat = processor_.getActivePattern();
    const std::size_t selPad = processor_.getSelectedPad();
    const auto pat = processor_.getPatternCopy(activePat);

    padNotes_.clear();
    ghostNotes_.clear();
    for (const auto& ev : pat.events)
    {
        if (ev.padIndex == selPad)
            padNotes_.push_back(ev);
        else
            ghostNotes_.push_back(ev);
    }
}

void PianoRollViewComponent::commitLocalNotes(bool recordUndo)
{
    processor_.replacePatternEventsForPad(
        processor_.getActivePattern(),
        processor_.getSelectedPad(),
        padNotes_,
        recordUndo);

    undoButton_.setEnabled(processor_.canUndo());
    redoButton_.setEnabled(processor_.canRedo());
    if (onPatternModified)
        onPatternModified();
}

void PianoRollViewComponent::auditionNoteOn(int midiNote, float velocity)
{
    const std::size_t pad = processor_.getSelectedPad();
    const int semi = std::clamp(midiNote - 60, -36, 36);
    processor_.triggerPadFromUi(pad, velocity, semi, true);
    activeAuditionNotes_.push_back(midiNote);
}

void PianoRollViewComponent::auditionNoteOff(int midiNote)
{
    const std::size_t pad = processor_.getSelectedPad();
    const int semi = std::clamp(midiNote - 60, -36, 36);
    processor_.releasePadFromUi(pad, semi);
    activeAuditionNotes_.erase(
        std::remove(activeAuditionNotes_.begin(), activeAuditionNotes_.end(), midiNote),
        activeAuditionNotes_.end());
}

void PianoRollViewComponent::releaseAuditionNotes()
{
    const auto notesCopy = activeAuditionNotes_;
    activeAuditionNotes_.clear();
    for (const int n : notesCopy)
    {
        const std::size_t pad = processor_.getSelectedPad();
        const int semi = std::clamp(n - 60, -36, 36);
        processor_.releasePadFromUi(pad, semi);
    }
}

void PianoRollViewComponent::syncFromProcessor()
{
    suppressCallbacks_ = true;

    const std::size_t activePat = processor_.getActivePattern();
    const auto pat = processor_.getPatternCopy(activePat);
    const std::size_t selPad = processor_.getSelectedPad();
    if (selPad != lastSyncedPadIndex_)
    {
        releaseAllTypingKeys();
        lastSyncedPadIndex_ = selPad;
    }

    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
    {
        const bool active = (p == activePat);
        patternButtons_[p].setToggleState(active, juce::dontSendNotification);
        patternButtons_[p].setColour(
            juce::TextButton::buttonColourId,
            active ? colours::accentBright : juce::Colour(0xff2a3442));
    }

    lengthCombo_.setSelectedId(pat.lengthBars, juce::dontSendNotification);

    // Populate target pad selector for current bank
    targetPadCombo_.clear(juce::dontSendNotification);
    const std::size_t bank = processor_.getActiveBank();
    const char bankChar = static_cast<char>('A' + bank);
    for (std::size_t local = 0; local < rokaj::dsp::kPadsPerBank; ++local)
    {
        const std::size_t padIdx = bank * rokaj::dsp::kPadsPerBank + local;
        const auto sample = processor_.getPadSampleCopy(padIdx);
        const auto inst = processor_.getPluginHost().getPadInstrumentInfo(padIdx);
        juce::String label = juce::String::charToString(static_cast<juce::juce_wchar>(bankChar)) + juce::String(static_cast<int>(local + 1));
        if (inst.loaded)
            label += (inst.isBuiltIn ? " [SYNTH] " : " [VSTi] ") + inst.name;
        else if (sample && !sample->empty())
            label += " " + juce::String(sample->name);
        else
            label += " (Empty)";
        targetPadCombo_.addItem(label, static_cast<int>(padIdx + 1));
    }
    targetPadCombo_.setSelectedId(static_cast<int>(selPad + 1), juce::dontSendNotification);

    const auto activeInst = processor_.getPluginHost().getPadInstrumentInfo(selPad);
    showVstInstBtn_.setHasInstrument(activeInst.loaded);
    showVstInstBtn_.setTooltip(activeInst.loaded
        ? ((activeInst.isBuiltIn ? "Show Synth GUI: " : "Show VST3 Instrument GUI: ") + activeInst.name)
        : "Load Arpex Synth or VST3 Instrument on active pad");

    undoButton_.setEnabled(processor_.canUndo());
    redoButton_.setEnabled(processor_.canRedo());

    reloadLocalPadNotes();
    updateScrollBar();

    suppressCallbacks_ = false;
    repaint();
}

void PianoRollViewComponent::updateScrollBar()
{
    const double total = getTotalBeats();
    const double visible = getVisibleBeats();
    hScrollBeats_ = std::clamp(hScrollBeats_, 0.0, std::max(0.0, total - visible));
    hScrollBar_.setRangeLimits(0.0, total, juce::dontSendNotification);
    hScrollBar_.setCurrentRange(hScrollBeats_, visible, juce::dontSendNotification);
}

void PianoRollViewComponent::scrollBarMoved(juce::ScrollBar*, double newRangeStart)
{
    hScrollBeats_ = std::clamp(newRangeStart, 0.0, std::max(0.0, getTotalBeats() - getVisibleBeats()));
    repaint();
}

void PianoRollViewComponent::setHorizontalZoom(double newZoom, double anchorNormX)
{
    const double total = getTotalBeats();
    const double oldVis = getVisibleBeats();
    const double anchorBeat = hScrollBeats_ + std::clamp(anchorNormX, 0.0, 1.0) * oldVis;

    hZoom_ = std::clamp(newZoom, 0.5, 6.0);
    const double newVis = getVisibleBeats();
    hScrollBeats_ = std::clamp(anchorBeat - std::clamp(anchorNormX, 0.0, 1.0) * newVis, 0.0, std::max(0.0, total - newVis));
    updateScrollBar();
    repaint();
}

bool PianoRollViewComponent::deleteSelectedNotes()
{
    if (selectedIndices_.empty())
        return false;

    std::vector<rokaj::dsp::SeqEvent> remaining;
    remaining.reserve(padNotes_.size());
    for (std::size_t i = 0; i < padNotes_.size(); ++i)
    {
        if (selectedIndices_.find(i) == selectedIndices_.end())
            remaining.push_back(padNotes_[i]);
    }
    padNotes_ = std::move(remaining);
    selectedIndices_.clear();
    commitLocalNotes(true);
    repaint();
    return true;
}

void PianoRollViewComponent::selectAllNotes()
{
    selectedIndices_.clear();
    for (std::size_t i = 0; i < padNotes_.size(); ++i)
        selectedIndices_.insert(i);
    repaint();
}

void PianoRollViewComponent::clearSelection()
{
    selectedIndices_.clear();
    repaint();
}

void PianoRollViewComponent::duplicateSelectedNotes()
{
    if (selectedIndices_.empty())
        return;

    double minBeat = getTotalBeats();
    double maxEnd = 0.0;
    for (const std::size_t idx : selectedIndices_)
    {
        if (idx < padNotes_.size())
        {
            const auto& ev = padNotes_[idx];
            minBeat = std::min(minBeat, ev.beatPosition);
            maxEnd = std::max(maxEnd, ev.beatPosition + std::max(0.25, ev.durationBeats));
        }
    }

    const double span = std::max(getSnapStepBeats() > 0.0 ? getSnapStepBeats() : 0.5, maxEnd - minBeat);
    const double totalBeats = getTotalBeats();
    std::set<std::size_t> newSelection;
    std::vector<rokaj::dsp::SeqEvent> copies;

    for (const std::size_t idx : selectedIndices_)
    {
        if (idx < padNotes_.size())
        {
            auto copy = padNotes_[idx];
            copy.beatPosition += span;
            if (copy.beatPosition < totalBeats - 0.01)
                copies.push_back(copy);
        }
    }

    if (copies.empty())
        return;

    const std::size_t startIdx = padNotes_.size();
    for (std::size_t k = 0; k < copies.size(); ++k)
    {
        padNotes_.push_back(copies[k]);
        newSelection.insert(startIdx + k);
    }
    selectedIndices_ = std::move(newSelection);
    commitLocalNotes(true);
    repaint();
}

void PianoRollViewComponent::quantizeNotes()
{
    if (padNotes_.empty())
        return;

    const double step = (getSnapStepBeats() > 0.0) ? getSnapStepBeats() : 0.25;
    const double totalBeats = getTotalBeats();
    const bool onlySel = !selectedIndices_.empty();

    for (std::size_t i = 0; i < padNotes_.size(); ++i)
    {
        if (onlySel && selectedIndices_.find(i) == selectedIndices_.end())
            continue;
        auto& ev = padNotes_[i];
        ev.beatPosition = std::clamp(std::round(ev.beatPosition / step) * step, 0.0, std::max(0.0, totalBeats - step));
        if (ev.durationBeats > 0.0)
            ev.durationBeats = std::max(step, std::round(ev.durationBeats / step) * step);
    }

    commitLocalNotes(true);
    repaint();
}

void PianoRollViewComponent::transposeSelectedNotes(int semitones)
{
    if (padNotes_.empty() || semitones == 0)
        return;

    const bool onlySel = !selectedIndices_.empty();
    for (std::size_t i = 0; i < padNotes_.size(); ++i)
    {
        if (onlySel && selectedIndices_.find(i) == selectedIndices_.end())
            continue;
        int midi = std::clamp(60 + padNotes_[i].semitoneOffset + semitones, kMinMidiNote, kMaxMidiNote);
        if (snapToScale_ && scaleType_ > 0 && std::abs(semitones) < 12)
        {
            // Step to next/prev scale degree cleanly
            int dir = (semitones > 0) ? 1 : -1;
            int cur = 60 + padNotes_[i].semitoneOffset;
            for (int step = 0; step < std::abs(semitones); ++step)
            {
                cur += dir;
                while (cur >= kMinMidiNote && cur <= kMaxMidiNote && !isNoteInScale(cur))
                    cur += dir;
            }
            midi = std::clamp(cur, kMinMidiNote, kMaxMidiNote);
        }
        padNotes_[i].semitoneOffset = midi - 60;
    }

    commitLocalNotes(true);
    repaint();
}

void PianoRollViewComponent::paint(juce::Graphics& g)
{
    const auto panel = getLocalBounds().toFloat();
    g.setColour(colours::bgPanel);
    g.fillRoundedRectangle(panel, 8.0f);
    g.setColour(colours::border);
    g.drawRoundedRectangle(panel.reduced(0.5f), 8.0f, 1.0f);

    if (gridBounds_.isEmpty())
        return;

    const double totalBeats = getTotalBeats();
    const double visBeats = getVisibleBeats();
    const double snapStep = (getSnapStepBeats() > 0.0) ? getSnapStepBeats() : 0.25;
    const auto padSettings = processor_.getPadSettingsCopy(processor_.getSelectedPad());
    const juce::Colour padColour(padSettings.colourArgb);

    // 1. Top Beat Ruler
    {
        g.saveState();
        g.reduceClipRegion(rulerBounds_);
        g.setColour(juce::Colour(0xff141b24));
        g.fillRect(rulerBounds_);

        const int firstBeat = std::max(0, static_cast<int>(std::floor(hScrollBeats_)));
        const int lastBeat = std::min(static_cast<int>(totalBeats), static_cast<int>(std::ceil(hScrollBeats_ + visBeats)));
        for (int b = firstBeat; b <= lastBeat; ++b)
        {
            const float x = beatToX(static_cast<double>(b));
            const bool isBar = (b % 4) == 0;
            g.setColour(isBar ? colours::accentBright : colours::textMuted.withAlpha(0.75f));
            g.drawVerticalLine(static_cast<int>(x), static_cast<float>(rulerBounds_.getY() + (isBar ? 2 : 10)), static_cast<float>(rulerBounds_.getBottom()));
            if (isBar || visBeats <= 12.0)
            {
                const juce::String txt = juce::String((b / 4) + 1) + "." + juce::String((b % 4) + 1);
                g.setFont(juce::Font(juce::FontOptions(isBar ? 12.5f : 10.5f, isBar ? juce::Font::bold : juce::Font::plain)));
                g.drawText(txt, static_cast<int>(x) + 4, rulerBounds_.getY(), 36, rulerBounds_.getHeight(), juce::Justification::centredLeft);
            }
        }
        g.restoreState();
    }

    // 2. Left Piano Keyboard WITH Scale Highlighting!
    {
        g.saveState();
        g.reduceClipRegion(keysBounds_);
        g.setColour(colours::bgDark);
        g.fillRect(keysBounds_);

        for (int midi = kMinMidiNote; midi <= kMaxMidiNote; ++midi)
        {
            const float y = midiNoteToY(midi);
            if (y + kRowHeight < static_cast<float>(keysBounds_.getY()) || y > static_cast<float>(keysBounds_.getBottom()))
                continue;

            const bool black = isBlackKey(midi);
            const bool inScale = isNoteInScale(midi);
            const bool isRoot = isRootNote(midi);
            const bool isHovered = (hoverInGrid_ && hoverMidiNote_ == midi);
            const bool isTypedHeld = isMidiNoteHeldByTyping(midi);

            const juce::Rectangle<float> keyRect(static_cast<float>(keysBounds_.getX()), y, static_cast<float>(keysBounds_.getWidth()), kRowHeight);

            juce::Colour keyCol = black ? juce::Colour(0xff1c222b) : juce::Colour(0xffdce2ea);
            if (scaleType_ > 0 && !inScale)
                keyCol = black ? juce::Colour(0xff13171e) : juce::Colour(0xff9aa5b4);
            if (isRoot && scaleType_ > 0)
                keyCol = black ? juce::Colour(0xff6b4d12) : juce::Colour(0xfffde68a);
            if (isHovered)
                keyCol = keyCol.interpolatedWith(colours::accentBright, 0.35f);
            if (isTypedHeld)
                keyCol = colours::accentCyan;

            g.setColour(keyCol);
            g.fillRect(keyRect);

            // Black key inner glossy cap
            if (black && !isTypedHeld)
            {
                g.setColour(juce::Colours::black.withAlpha(0.35f));
                g.fillRect(keyRect.withTrimmedRight(18.0f));
            }

            // FL Studio Scale Marker Dot right on the keyboard edge!
            if (scaleType_ > 0 && inScale)
            {
                g.setColour(isRoot ? colours::accent : colours::accentCyan);
                g.fillEllipse(keyRect.getRight() - 8.5f, keyRect.getCentreY() - 2.5f, 5.0f, 5.0f);
            }

            // Key label on C notes & Root notes
            if ((midi % 12) == 0 || (scaleType_ > 0 && isRoot) || isHovered || isTypedHeld)
            {
                g.setColour((black && !(isRoot && scaleType_ > 0) && !isTypedHeld) ? colours::textPrimary : colours::textDark);
                g.setFont(juce::Font(juce::FontOptions(10.5f, (isRoot || isTypedHeld) ? juce::Font::bold : juce::Font::plain)));
                g.drawText(midiNoteName(midi), keyRect.reduced(3.0f, 0.0f).withTrimmedRight(24.0f), juce::Justification::centredLeft);
            }

            // Ableton Live Typing Keyboard key-letter badge on active octave keys
            const juce::String keyHint = getTypingKeyLabelForMidi(midi);
            if (keyHint.isNotEmpty())
            {
                g.setColour(isTypedHeld ? colours::textDark : (black ? colours::accentCyan.brighter(0.25f) : juce::Colour(0xff0f4c81)));
                g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
                g.drawText(keyHint, keyRect.withLeft(keyRect.getRight() - 23.0f).withTrimmedRight(10.0f), juce::Justification::centredRight);
            }

            g.setColour(juce::Colour(0xff10141a));
            g.drawHorizontalLine(static_cast<int>(y + kRowHeight), keyRect.getX(), keyRect.getRight());
        }

        g.setColour(colours::border);
        g.drawRect(keysBounds_, 1);
        g.restoreState();
    }

    // 3. Main Piano Roll Grid + FL Studio Scale Highlighting Rows + Ghost Notes + Notes + Hover Chord Preview
    {
        g.saveState();
        g.reduceClipRegion(gridBounds_);

        // Row backgrounds with FL Studio Scale Highlighting
        for (int midi = kMinMidiNote; midi <= kMaxMidiNote; ++midi)
        {
            const float y = midiNoteToY(midi);
            if (y + kRowHeight < static_cast<float>(gridBounds_.getY()) || y > static_cast<float>(gridBounds_.getBottom()))
                continue;

            const bool black = isBlackKey(midi);
            const bool inScale = isNoteInScale(midi);
            const bool isRoot = isRootNote(midi);

            juce::Colour rowCol;
            if (scaleType_ > 0)
            {
                if (isRoot)
                    rowCol = juce::Colour(0xff2b2e26); // Subtle warm amber-tinted root lane
                else if (inScale)
                    rowCol = juce::Colour(0xff1e2937); // Light in-scale lane
                else
                    rowCol = juce::Colour(0xff11161e); // Dark out-of-scale lane
            }
            else
            {
                rowCol = black ? juce::Colour(0xff141b24) : juce::Colour(0xff1c2532);
                if (isRoot)
                    rowCol = juce::Colour(0xff232d3b);
            }

            g.setColour(rowCol);
            g.fillRect(static_cast<float>(gridBounds_.getX()), y, static_cast<float>(gridBounds_.getWidth()), kRowHeight);
            g.setColour(juce::Colours::black.withAlpha((midi % 12 == 0) ? 0.45f : 0.22f));
            g.drawHorizontalLine(static_cast<int>(y + kRowHeight), static_cast<float>(gridBounds_.getX()), static_cast<float>(gridBounds_.getRight()));
        }

        // Vertical Snap / Beat / Bar grid lines
        const double firstLine = std::floor(hScrollBeats_ / snapStep) * snapStep;
        for (double b = firstLine; b <= hScrollBeats_ + visBeats + snapStep; b += snapStep)
        {
            const float x = beatToX(b);
            if (x < static_cast<float>(gridBounds_.getX()) - 1.0f || x > static_cast<float>(gridBounds_.getRight()) + 1.0f)
                continue;

            const double modBar = std::fmod(b, 4.0);
            const double modBeat = std::fmod(b, 1.0);
            const bool isBar = (modBar < 1e-4 || std::abs(modBar - 4.0) < 1e-4);
            const bool isBeat = (modBeat < 1e-4 || std::abs(modBeat - 1.0) < 1e-4);

            g.setColour(isBar
                ? colours::accent.withAlpha(0.45f)
                : (isBeat ? colours::border.withAlpha(0.75f) : colours::border.withAlpha(0.24f)));
            g.drawVerticalLine(static_cast<int>(x), static_cast<float>(gridBounds_.getY()), static_cast<float>(gridBounds_.getBottom()));
        }

        // Ghost Notes (other pads in the same pattern)
        if (showGhostNotes_)
        {
            for (const auto& gev : ghostNotes_)
            {
                const int midi = 60 + gev.semitoneOffset;
                const double dur = (gev.durationBeats > 0.0) ? gev.durationBeats : 0.25;
                const float x0 = beatToX(gev.beatPosition);
                const float x1 = std::max(x0 + 6.0f, beatToX(gev.beatPosition + dur));
                const float y = midiNoteToY(midi) + 1.5f;
                const juce::Rectangle<float> r(x0, y, x1 - x0, kRowHeight - 3.0f);
                g.setColour(colours::textMuted.withAlpha(0.18f));
                g.fillRoundedRectangle(r, 2.5f);
                g.setColour(colours::textMuted.withAlpha(0.28f));
                g.drawRoundedRectangle(r, 2.5f, 0.8f);
            }
        }

        // Live Chord Stamp / Note Hover Preview (so chords visibly "stick" to scale & grid!)
        if (hoverInGrid_ && dragMode_ == DragMode::None && chordStamp_ > 0)
        {
            const double previewBeat = snapBeatFloor(hoverBeat_);
            const auto previewNotes = buildChordMidiNotes(hoverMidiNote_);
            for (const int n : previewNotes)
            {
                const float x0 = beatToX(previewBeat);
                const float x1 = std::max(x0 + 10.0f, beatToX(previewBeat + lastNoteDurationBeats_));
                const float y = midiNoteToY(n) + 1.0f;
                const juce::Rectangle<float> pr(x0, y, x1 - x0, kRowHeight - 2.0f);
                g.setColour(colours::accentBright.withAlpha(0.22f));
                g.fillRoundedRectangle(pr, 3.0f);
                g.setColour(colours::accentBright.withAlpha(0.75f));
                g.drawRoundedRectangle(pr, 3.0f, 1.0f);
            }
        }

        // Active Pad Notes (FL Studio beveled green/mint/pad-color pills with note names!)
        for (std::size_t i = 0; i < padNotes_.size(); ++i)
        {
            const auto& ev = padNotes_[i];
            const int midi = 60 + ev.semitoneOffset;
            const double dur = (ev.durationBeats > 0.0) ? ev.durationBeats : 0.25;
            const float x0 = beatToX(ev.beatPosition);
            const float x1 = std::max(x0 + 8.0f, beatToX(ev.beatPosition + dur));
            const float y = midiNoteToY(midi) + 1.0f;
            const bool isSel = (selectedIndices_.find(i) != selectedIndices_.end());

            const juce::Rectangle<float> nr(x0, y, x1 - x0, kRowHeight - 2.0f);
            if (!nr.intersects(gridBounds_.toFloat()))
                continue;

            const juce::Colour baseCol = isSel
                ? colours::accentBright
                : padColour.interpolatedWith(colours::accentGreen, 0.45f).withMultipliedBrightness(0.65f + 0.45f * ev.velocity);

            const juce::ColourGradient grad(baseCol.brighter(0.2f), nr.getX(), nr.getY(), baseCol.darker(0.25f), nr.getX(), nr.getBottom(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(nr, 3.0f);

            // Subtle resize grip notch on right edge
            if (nr.getWidth() > 14.0f)
            {
                g.setColour(juce::Colours::black.withAlpha(0.35f));
                g.drawVerticalLine(static_cast<int>(nr.getRight() - 4.0f), nr.getY() + 2.0f, nr.getBottom() - 2.0f);
            }

            g.setColour(isSel ? juce::Colours::white : juce::Colours::black.withAlpha(0.65f));
            g.drawRoundedRectangle(nr, 3.0f, isSel ? 1.5f : 0.9f);

            if (nr.getWidth() >= 24.0f)
            {
                g.setColour(isSel ? colours::textDark : juce::Colour(0xff0b1118));
                g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
                g.drawText(midiNoteName(midi), nr.reduced(3.0f, 0.0f), juce::Justification::centredLeft, false);
            }
        }

        // Marquee Selection Box
        if (dragMode_ == DragMode::MarqueeSelect)
        {
            const auto box = juce::Rectangle<float>::leftTopRightBottom(
                std::min(marqueeStart_.x, marqueeCurrent_.x),
                std::min(marqueeStart_.y, marqueeCurrent_.y),
                std::max(marqueeStart_.x, marqueeCurrent_.x),
                std::max(marqueeStart_.y, marqueeCurrent_.y));
            g.setColour(colours::accentCyan.withAlpha(0.18f));
            g.fillRect(box);
            g.setColour(colours::accentCyan);
            g.drawRect(box, 1.3f);
        }

        // Live Playhead Cursor
        if (processor_.getEngine().isSequencerPlaying())
        {
            const float px = beatToX(processor_.getEngine().getCurrentBeat());
            if (px >= static_cast<float>(gridBounds_.getX()) && px <= static_cast<float>(gridBounds_.getRight()))
            {
                g.setColour(colours::accentBright);
                g.fillRect(px - 1.0f, static_cast<float>(gridBounds_.getY()), 2.0f, static_cast<float>(gridBounds_.getHeight()));
            }
        }

        g.setColour(colours::border);
        g.drawRect(gridBounds_, 1);
        g.restoreState();
    }

    // 4. Bottom Velocity Lane (FL Studio style!)
    if (!velocityBounds_.isEmpty())
    {
        g.setColour(juce::Colour(0xff121821));
        g.fillRect(velocityBounds_);

        // Left caption inside keys column aligned with velocity lane
        const juce::Rectangle<int> velCaption(keysBounds_.getX(), velocityBounds_.getY(), keysBounds_.getWidth(), velocityBounds_.getHeight());
        g.setColour(juce::Colour(0xff161d27));
        g.fillRect(velCaption);
        g.setColour(colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
        g.drawText("VEL", velCaption, juce::Justification::centred);
        g.setColour(colours::border);
        g.drawRect(velCaption, 1);

        g.saveState();
        g.reduceClipRegion(velocityBounds_);

        // Mid reference line (50%)
        g.setColour(colours::border.withAlpha(0.3f));
        g.drawHorizontalLine(velocityBounds_.getCentreY(), static_cast<float>(velocityBounds_.getX()), static_cast<float>(velocityBounds_.getRight()));

        for (std::size_t i = 0; i < padNotes_.size(); ++i)
        {
            const auto& ev = padNotes_[i];
            const float x = beatToX(ev.beatPosition) + 3.0f;
            if (x < static_cast<float>(velocityBounds_.getX()) - 4.0f || x > static_cast<float>(velocityBounds_.getRight()) + 4.0f)
                continue;

            const bool isSel = (selectedIndices_.find(i) != selectedIndices_.end());
            const float h = std::clamp(ev.velocity, 0.05f, 1.0f) * static_cast<float>(velocityBounds_.getHeight() - 8);
            const float topY = static_cast<float>(velocityBounds_.getBottom() - 2) - h;
            const auto col = isSel ? colours::accentBright : colours::accentGreen;

            g.setColour(col.withAlpha(0.85f));
            g.fillRect(x - 1.5f, topY, 3.0f, h);
            g.setColour(isSel ? juce::Colours::white : col.brighter(0.25f));
            g.fillEllipse(x - 3.0f, topY - 3.0f, 6.0f, 6.0f);
        }

        if (processor_.getEngine().isSequencerPlaying())
        {
            const float px = beatToX(processor_.getEngine().getCurrentBeat());
            g.setColour(colours::accentBright.withAlpha(0.6f));
            g.drawVerticalLine(static_cast<int>(px), static_cast<float>(velocityBounds_.getY()), static_cast<float>(velocityBounds_.getBottom()));
        }

        g.restoreState();
        g.setColour(colours::border);
        g.drawRect(velocityBounds_, 1);
    }
}

void PianoRollViewComponent::resized()
{
    auto area = getLocalBounds().reduced(6);

    // Toolbar Row 1: P1..P8 | Bars | Pad Selector | Undo | Redo | Quant | Clear
    auto row1 = area.removeFromTop(28);
    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
    {
        patternButtons_[p].setBounds(row1.removeFromLeft(34));
        row1.removeFromLeft(2);
    }
    row1.removeFromLeft(6);
    lengthCombo_.setBounds(row1.removeFromLeft(84));
    row1.removeFromLeft(6);

    clearPadNotesBtn_.setBounds(row1.removeFromRight(56));
    row1.removeFromRight(3);
    quantizeButton_.setBounds(row1.removeFromRight(60));
    row1.removeFromRight(3);
    redoButton_.setBounds(row1.removeFromRight(54));
    row1.removeFromRight(3);
    undoButton_.setBounds(row1.removeFromRight(54));
    row1.removeFromRight(6);
    showVstInstBtn_.setBounds(row1.removeFromRight(44));
    row1.removeFromRight(5);
    targetPadCombo_.setBounds(row1);

    area.removeFromTop(5);

    // Toolbar Row 2: Snap | Root | Scale | Snap Scale | Chord Stamp | Ghost | -/+
    auto row2 = area.removeFromTop(28);
    snapCombo_.setBounds(row2.removeFromLeft(112));
    row2.removeFromLeft(5);
    rootCombo_.setBounds(row2.removeFromLeft(62));
    row2.removeFromLeft(4);
    scaleCombo_.setBounds(row2.removeFromLeft(164));
    row2.removeFromLeft(5);
    snapScaleBtn_.setBounds(row2.removeFromLeft(98));
    row2.removeFromLeft(6);

    zoomInBtn_.setBounds(row2.removeFromRight(28));
    row2.removeFromRight(2);
    zoomOutBtn_.setBounds(row2.removeFromRight(28));
    row2.removeFromRight(5);
    ghostNotesBtn_.setBounds(row2.removeFromRight(56));
    row2.removeFromRight(4);
    typingKeysBtn_.setBounds(row2.removeFromRight(78));
    row2.removeFromRight(5);
    chordStampCombo_.setBounds(row2);

    area.removeFromTop(5);

    // Bottom horizontal scrollbar + Velocity lane
    scrollBarBounds_ = area.removeFromBottom(16);
    area.removeFromBottom(3);
    auto velRow = area.removeFromBottom(58);
    area.removeFromBottom(3);

    // Top ruler row
    auto rulerRow = area.removeFromTop(static_cast<int>(kRulerHeight));
    rulerRow.removeFromLeft(static_cast<int>(kKeyWidth));
    rulerBounds_ = rulerRow;

    keysBounds_ = area.removeFromLeft(static_cast<int>(kKeyWidth));
    gridBounds_ = area;
    velocityBounds_ = velRow.withTrimmedLeft(static_cast<int>(kKeyWidth));
    hScrollBar_.setBounds(scrollBarBounds_.withTrimmedLeft(static_cast<int>(kKeyWidth)));

    // Center vertically around C4 (MIDI 60) on first layout
    const float totalGridPx = static_cast<float>(kNumMidiNotes) * kRowHeight;
    const float maxScroll = std::max(0.0f, totalGridPx - static_cast<float>(gridBounds_.getHeight()));
    if (!initialScrollSet_ && gridBounds_.getHeight() > 20)
    {
        const float c4FromTop = static_cast<float>(kMaxMidiNote - 60) * kRowHeight;
        vScrollPx_ = std::clamp(c4FromTop - static_cast<float>(gridBounds_.getHeight()) * 0.5f, 0.0f, maxScroll);
        initialScrollSet_ = true;
    }
    else
    {
        vScrollPx_ = std::clamp(vScrollPx_, 0.0f, maxScroll);
    }

    updateScrollBar();
}

void PianoRollViewComponent::mouseMove(const juce::MouseEvent& event)
{
    if (gridBounds_.contains(event.getPosition()))
    {
        hoverInGrid_ = true;
        hoverBeat_ = xToBeat(event.position.x);
        hoverMidiNote_ = snapMidiNoteToScale(yToMidiNote(event.position.y));
        bool onResize = false;
        const int hit = findNoteAtPosition(event.position, onResize);
        setMouseCursor(hit >= 0 && onResize ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    else
    {
        if (hoverInGrid_)
        {
            hoverInGrid_ = false;
            setMouseCursor(juce::MouseCursor::NormalCursor);
            repaint();
        }
    }
}

void PianoRollViewComponent::mouseExit(const juce::MouseEvent&)
{
    if (hoverInGrid_)
    {
        hoverInGrid_ = false;
        repaint();
    }
}

void PianoRollViewComponent::mouseDown(const juce::MouseEvent& event)
{
    grabKeyboardFocus();
    releaseAuditionNotes();
    dragDirty_ = false;

    // 1. Clicking left piano keyboard auditions notes chromatically!
    if (keysBounds_.contains(event.getPosition()))
    {
        dragMode_ = DragMode::AuditionKeys;
        const int midi = yToMidiNote(event.position.y);
        dragStartMidi_ = midi;
        auditionNoteOn(midi, 0.9f);
        repaint();
        return;
    }

    // 2. Clicking bottom Velocity Lane paints note velocities!
    if (velocityBounds_.contains(event.getPosition()))
    {
        dragMode_ = DragMode::VelocityPaint;
        mouseDrag(event);
        return;
    }

    if (!gridBounds_.contains(event.getPosition()))
        return;

    const bool isCtrl = event.mods.isCommandDown();
    const bool isRight = event.mods.isPopupMenu();
    bool onResize = false;
    const int hitIdx = findNoteAtPosition(event.position, onResize);

    // 3. Ctrl + Drag (Left or Right) -> Marquee Selection!
    if (isCtrl)
    {
        dragMode_ = DragMode::MarqueeSelect;
        marqueeStart_ = event.position;
        marqueeCurrent_ = event.position;
        if (!event.mods.isShiftDown())
            selectedIndices_.clear();
        repaint();
        return;
    }

    // 4. Right-Click / Drag -> FL Studio instant note eraser!
    if (isRight)
    {
        dragMode_ = DragMode::EraseDrag;
        if (hitIdx >= 0)
        {
            padNotes_.erase(padNotes_.begin() + hitIdx);
            selectedIndices_.clear();
            dragDirty_ = true;
            repaint();
        }
        return;
    }

    // 5. Left-Click on an existing note -> Select & Move (or Resize right edge)!
    if (hitIdx >= 0)
    {
        const auto idx = static_cast<std::size_t>(hitIdx);
        if (event.mods.isShiftDown())
        {
            if (selectedIndices_.count(idx) > 0)
                selectedIndices_.erase(idx);
            else
                selectedIndices_.insert(idx);
        }
        else if (selectedIndices_.count(idx) == 0)
        {
            selectedIndices_.clear();
            selectedIndices_.insert(idx);
        }

        dragAnchorIndex_ = idx;
        dragStartSnapshot_ = padNotes_;
        dragStartBeat_ = xToBeat(event.position.x);
        dragStartMidi_ = yToMidiNote(event.position.y);
        dragMode_ = onResize ? DragMode::ResizeSelected : DragMode::MoveSelected;

        auditionNoteOn(60 + padNotes_[idx].semitoneOffset, padNotes_[idx].velocity);
        repaint();
        return;
    }

    // 6. Left-Click on empty grid -> Draw new Note OR Stamp full Chord (snapped to grid & scale!)
    const double beat = std::clamp(snapBeatFloor(xToBeat(event.position.x)), 0.0, std::max(0.0, getTotalBeats() - 0.0625));
    const int rawMidi = yToMidiNote(event.position.y);
    const auto chordMidis = buildChordMidiNotes(rawMidi);
    const double initialDur = std::max(getSnapStepBeats() > 0.0 ? getSnapStepBeats() : 0.25, lastNoteDurationBeats_);

    selectedIndices_.clear();
    const std::size_t firstNewIdx = padNotes_.size();
    for (const int midi : chordMidis)
    {
        padNotes_.push_back(rokaj::dsp::SeqEvent {
            .beatPosition = beat,
            .padIndex = processor_.getSelectedPad(),
            .velocity = 0.88f,
            .semitoneOffset = midi - 60,
            .durationBeats = std::min(initialDur, std::max(0.0625, getTotalBeats() - beat))
        });
        selectedIndices_.insert(padNotes_.size() - 1);
        auditionNoteOn(midi, 0.85f);
    }

    dragAnchorIndex_ = firstNewIdx;
    dragStartSnapshot_ = padNotes_;
    dragStartBeat_ = beat;
    dragStartMidi_ = chordMidis.front();
    dragMode_ = DragMode::DrawResizeNew;
    dragDirty_ = true;
    repaint();
}

void PianoRollViewComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (dragMode_ == DragMode::AuditionKeys)
    {
        const int midi = yToMidiNote(event.position.y);
        if (midi != dragStartMidi_)
        {
            releaseAuditionNotes();
            dragStartMidi_ = midi;
            auditionNoteOn(midi, 0.9f);
            repaint();
        }
        return;
    }

    if (dragMode_ == DragMode::VelocityPaint)
    {
        const float relY = 1.0f - std::clamp(
            (event.position.y - static_cast<float>(velocityBounds_.getY() + 3))
                / std::max(1.0f, static_cast<float>(velocityBounds_.getHeight() - 6)),
            0.0f,
            1.0f);
        const float newVel = std::clamp(0.08f + relY * 0.92f, 0.08f, 1.0f);
        const double dragBeat = xToBeat(event.position.x);
        const double tolerance = std::max(0.12, getVisibleBeats() * 0.015);

        bool changed = false;
        for (std::size_t i = 0; i < padNotes_.size(); ++i)
        {
            if (std::abs(padNotes_[i].beatPosition - dragBeat) <= tolerance)
            {
                if (!selectedIndices_.empty() && selectedIndices_.count(i) == 0)
                    continue;
                padNotes_[i].velocity = newVel;
                changed = true;
            }
        }
        if (changed)
        {
            dragDirty_ = true;
            repaint();
        }
        return;
    }

    if (dragMode_ == DragMode::MarqueeSelect)
    {
        marqueeCurrent_ = event.position;
        const auto box = juce::Rectangle<float>::leftTopRightBottom(
            std::min(marqueeStart_.x, marqueeCurrent_.x),
            std::min(marqueeStart_.y, marqueeCurrent_.y),
            std::max(marqueeStart_.x, marqueeCurrent_.x),
            std::max(marqueeStart_.y, marqueeCurrent_.y));

        selectedIndices_.clear();
        for (std::size_t i = 0; i < padNotes_.size(); ++i)
        {
            const auto& ev = padNotes_[i];
            const int midi = 60 + ev.semitoneOffset;
            const double dur = (ev.durationBeats > 0.0) ? ev.durationBeats : 0.25;
            const juce::Rectangle<float> nr(
                beatToX(ev.beatPosition),
                midiNoteToY(midi) + 1.0f,
                std::max(8.0f, beatToX(ev.beatPosition + dur) - beatToX(ev.beatPosition)),
                kRowHeight - 2.0f);
            if (box.intersects(nr))
                selectedIndices_.insert(i);
        }
        repaint();
        return;
    }

    if (dragMode_ == DragMode::EraseDrag)
    {
        bool dummy = false;
        const int hit = findNoteAtPosition(event.position, dummy);
        if (hit >= 0)
        {
            padNotes_.erase(padNotes_.begin() + hit);
            selectedIndices_.clear();
            dragDirty_ = true;
            repaint();
        }
        return;
    }

    if (dragMode_ == DragMode::DrawResizeNew)
    {
        const double curBeat = snapBeatNearest(xToBeat(event.position.x));
        const double minDur = (getSnapStepBeats() > 0.0) ? getSnapStepBeats() : 0.125;
        const double newDur = std::clamp(curBeat - dragStartBeat_, minDur, getTotalBeats() - dragStartBeat_);
        lastNoteDurationBeats_ = newDur;
        for (const std::size_t idx : selectedIndices_)
        {
            if (idx < padNotes_.size())
                padNotes_[idx].durationBeats = newDur;
        }
        dragDirty_ = true;
        repaint();
        return;
    }

    if (dragMode_ == DragMode::ResizeSelected)
    {
        const double curBeat = xToBeat(event.position.x);
        const double delta = curBeat - dragStartBeat_;
        const double minDur = (getSnapStepBeats() > 0.0) ? getSnapStepBeats() : 0.0625;
        const double totalBeats = getTotalBeats();

        for (const std::size_t idx : selectedIndices_)
        {
            if (idx < padNotes_.size() && idx < dragStartSnapshot_.size())
            {
                const double baseDur = (dragStartSnapshot_[idx].durationBeats > 0.0) ? dragStartSnapshot_[idx].durationBeats : 0.25;
                double nextDur = baseDur + delta;
                if (getSnapStepBeats() > 0.0)
                    nextDur = std::round(nextDur / minDur) * minDur;
                nextDur = std::clamp(nextDur, minDur, std::max(minDur, totalBeats - padNotes_[idx].beatPosition));
                padNotes_[idx].durationBeats = nextDur;
                if (idx == dragAnchorIndex_)
                    lastNoteDurationBeats_ = nextDur;
            }
        }
        dragDirty_ = true;
        repaint();
        return;
    }

    if (dragMode_ == DragMode::MoveSelected)
    {
        const double curBeat = xToBeat(event.position.x);
        double deltaBeat = curBeat - dragStartBeat_;
        const double step = getSnapStepBeats();
        if (step > 0.0)
            deltaBeat = std::round(deltaBeat / step) * step;

        const int curMidi = yToMidiNote(event.position.y);
        const int deltaMidi = curMidi - dragStartMidi_;
        const double totalBeats = getTotalBeats();

        int prevAnchorMidi = (dragAnchorIndex_ < padNotes_.size()) ? (60 + padNotes_[dragAnchorIndex_].semitoneOffset) : 60;

        for (const std::size_t idx : selectedIndices_)
        {
            if (idx < padNotes_.size() && idx < dragStartSnapshot_.size())
            {
                const auto& base = dragStartSnapshot_[idx];
                const double dur = (base.durationBeats > 0.0) ? base.durationBeats : 0.25;
                padNotes_[idx].beatPosition = std::clamp(base.beatPosition + deltaBeat, 0.0, std::max(0.0, totalBeats - std::min(dur, 0.25)));
                int nextMidi = std::clamp(60 + base.semitoneOffset + deltaMidi, kMinMidiNote, kMaxMidiNote);
                if (snapToScale_ && scaleType_ > 0)
                    nextMidi = snapMidiNoteToScale(nextMidi);
                padNotes_[idx].semitoneOffset = nextMidi - 60;
            }
        }

        if (dragAnchorIndex_ < padNotes_.size())
        {
            const int newAnchorMidi = 60 + padNotes_[dragAnchorIndex_].semitoneOffset;
            if (newAnchorMidi != prevAnchorMidi)
            {
                releaseAuditionNotes();
                auditionNoteOn(newAnchorMidi, padNotes_[dragAnchorIndex_].velocity);
            }
        }

        dragDirty_ = true;
        repaint();
    }
}

void PianoRollViewComponent::mouseUp(const juce::MouseEvent&)
{
    releaseAuditionNotes();

    if (dragDirty_)
    {
        commitLocalNotes(true);
        dragDirty_ = false;
    }

    dragMode_ = DragMode::None;
    dragStartSnapshot_.clear();
    repaint();
}

void PianoRollViewComponent::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (event.mods.isCommandDown())
    {
        // Ctrl + Wheel: horizontal zoom anchored at mouse X
        const double anchorNorm = gridBounds_.getWidth() > 0
            ? std::clamp((static_cast<double>(event.position.x) - static_cast<double>(gridBounds_.getX())) / static_cast<double>(gridBounds_.getWidth()), 0.0, 1.0)
            : 0.5;
        const double delta = (std::abs(wheel.deltaY) > 1e-4f) ? static_cast<double>(wheel.deltaY) : static_cast<double>(wheel.deltaX);
        setHorizontalZoom(hZoom_ * (delta > 0.0 ? 1.25 : 0.8), anchorNorm);
        return;
    }

    if (event.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY))
    {
        // Shift + Wheel: horizontal scroll across bars
        const double delta = (std::abs(wheel.deltaX) > 1e-4f) ? static_cast<double>(-wheel.deltaX) : static_cast<double>(-wheel.deltaY);
        const double total = getTotalBeats();
        const double vis = getVisibleBeats();
        hScrollBeats_ = std::clamp(hScrollBeats_ + delta * vis * 0.25, 0.0, std::max(0.0, total - vis));
        updateScrollBar();
        repaint();
        return;
    }

    // Normal Wheel: vertical octave scroll (C2..C7)
    const float totalGridPx = static_cast<float>(kNumMidiNotes) * kRowHeight;
    const float maxScroll = std::max(0.0f, totalGridPx - static_cast<float>(gridBounds_.getHeight()));
    vScrollPx_ = std::clamp(vScrollPx_ - wheel.deltaY * kRowHeight * 6.0f, 0.0f, maxScroll);
    repaint();
}

} // namespace rokaj::ui
