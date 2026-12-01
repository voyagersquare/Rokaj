#pragma once

#include "../PluginProcessor.h"

#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include <vector>

namespace rokaj::ui
{

class PianoRollViewComponent final : public juce::Component,
                                     private juce::ScrollBar::Listener
{
public:
    explicit PianoRollViewComponent(RokajAudioProcessor& processor);
    ~PianoRollViewComponent() override;

    std::function<void()> onPatternModified;

    void syncFromProcessor();

    // Keyboard shortcuts & Ableton-Live Typing Keyboard forwarded from PluginEditor when Piano Roll tab is active
    bool deleteSelectedNotes();
    void selectAllNotes();
    void clearSelection();
    void duplicateSelectedNotes();
    void quantizeNotes();
    void transposeSelectedNotes(int semitones);
    [[nodiscard]] bool hasSelectedNotes() const noexcept { return !selectedIndices_.empty(); }

    void setTypingKeyboardEnabled(bool enabled);
    [[nodiscard]] bool isTypingKeyboardEnabled() const noexcept { return typingKeyboardEnabled_; }
    bool handleTypingKeyPressed(const juce::KeyPress& key);
    bool handleTypingVirtualKey(unsigned int vkCode, bool isKeyUp, bool wasDown);
    bool handleTypingKeyStateChanged();
    void releaseAllTypingKeys();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

private:
    enum class DragMode
    {
        None,
        DrawResizeNew,
        MoveSelected,
        ResizeSelected,
        MarqueeSelect,
        EraseDrag,
        VelocityPaint,
        AuditionKeys
    };

    struct HeldTypingKey
    {
        int keyCode = 0;
        juce::juce_wchar textChar = 0;
        unsigned int winVkCode = 0;
        int midiNote = 60;
        std::size_t padIndex = 0;
    };

    void scrollBarMoved(juce::ScrollBar* scrollBar, double newRangeStart) override;
    void updateScrollBar();
    void setHorizontalZoom(double newZoom, double anchorNormX);

    // Scale & Chord helpers (FL Studio style)
    [[nodiscard]] bool isNoteInScale(int midiNote) const noexcept;
    [[nodiscard]] bool isRootNote(int midiNote) const noexcept;
    [[nodiscard]] int snapMidiNoteToScale(int midiNote) const noexcept;
    [[nodiscard]] std::vector<int> buildChordMidiNotes(int rootMidiNote) const;
    [[nodiscard]] double getSnapStepBeats() const noexcept;
    [[nodiscard]] double snapBeatFloor(double beat) const noexcept;
    [[nodiscard]] double snapBeatNearest(double beat) const noexcept;
    [[nodiscard]] static juce::String midiNoteName(int midiNote);
    [[nodiscard]] static bool isBlackKey(int midiNote) noexcept;
    [[nodiscard]] static int typingKeyToSemitoneOffset(const juce::KeyPress& key) noexcept;
    [[nodiscard]] static int typingVirtualKeyToSemitoneOffset(unsigned int vkCode) noexcept;
    [[nodiscard]] static bool isHeldTypingKeyStillDown(const HeldTypingKey& held) noexcept;
    [[nodiscard]] juce::String getTypingKeyLabelForMidi(int midiNote) const;
    [[nodiscard]] bool isMidiNoteHeldByTyping(int midiNote) const noexcept;
    void updateTypingKeyboardButtonText();
    void ensureTypingOctaveVisible();
    void triggerTypingNoteOn(std::size_t padIndex, int midiNote, float velocity);
    void triggerTypingNoteOff(std::size_t padIndex, int midiNote);

    // Coordinate mapping
    [[nodiscard]] double getTotalBeats() const noexcept;
    [[nodiscard]] double getVisibleBeats() const noexcept;
    [[nodiscard]] float beatToX(double beat) const noexcept;
    [[nodiscard]] double xToBeat(float x) const noexcept;
    [[nodiscard]] float midiNoteToY(int midiNote) const noexcept;
    [[nodiscard]] int yToMidiNote(float y) const noexcept;
    [[nodiscard]] int findNoteAtPosition(juce::Point<float> pos, bool& outOnResizeHandle) const noexcept;

    void reloadLocalPadNotes();
    void commitLocalNotes(bool recordUndo);
    void auditionNoteOn(int midiNote, float velocity = 0.88f);
    void auditionNoteOff(int midiNote);
    void releaseAuditionNotes();

    static constexpr int kMinMidiNote = 24; // C1
    static constexpr int kMaxMidiNote = 96; // C7
    static constexpr int kNumMidiNotes = kMaxMidiNote - kMinMidiNote + 1; // 73 keys (6 octaves)
    static constexpr float kKeyWidth = 74.0f;
    static constexpr float kRulerHeight = 24.0f;
    static constexpr float kRowHeight = 16.0f;

    RokajAudioProcessor& processor_;
    bool suppressCallbacks_ = false;

    // Working copy of the active pad's notes in the active pattern for silky real-time dragging
    std::vector<rokaj::dsp::SeqEvent> padNotes_;
    std::vector<rokaj::dsp::SeqEvent> ghostNotes_;
    std::set<std::size_t> selectedIndices_;
    double lastNoteDurationBeats_ = 0.5;

    // View state
    double hZoom_ = 1.0;        // [1.0, 6.0]
    double hScrollBeats_ = 0.0;
    float vScrollPx_ = 0.0f;    // Vertical scroll offset (starts centered around C4)
    bool initialScrollSet_ = false;

    // Scale & Chord Stamp state
    int scaleRoot_ = 0;         // 0=C .. 11=B
    int scaleType_ = 2;         // Default: Natural Minor (0=Chromatic, 1=Major, 2=Natural Minor, ...)
    bool snapToScale_ = true;
    int chordStamp_ = 0;        // 0=Single Note, 1=Scale Triad, 2=Scale 7th, 3=Major, 4=Minor, ...
    bool showGhostNotes_ = true;
    int snapDivisionId_ = 16;   // 4, 8, 16, 32, 12 (1/8T), 24 (1/16T), 0 (None)

    // Single-Row Musical Typing Keyboard (Ableton Live / Logic / Cubase: A..L/; white, W/E/T/Y/U/O/P black, Z/X octave, C/V velocity)
    bool typingKeyboardEnabled_ = true;
    int typingBaseOctave_ = 3;          // Base octave: 1=C1 (MIDI 24) .. 6=C6 (MIDI 84); default C3 (MIDI 48)
    float typingVelocity_ = 0.88f;      // [0.20, 1.0]
    std::vector<HeldTypingKey> heldTypingKeys_;
    std::size_t lastSyncedPadIndex_ = 0;

    // Drag / hover interaction state
    DragMode dragMode_ = DragMode::None;
    std::vector<rokaj::dsp::SeqEvent> dragStartSnapshot_;
    std::size_t dragAnchorIndex_ = 0;
    double dragStartBeat_ = 0.0;
    int dragStartMidi_ = 60;
    bool dragDirty_ = false;
    juce::Point<float> marqueeStart_;
    juce::Point<float> marqueeCurrent_;
    bool hoverInGrid_ = false;
    double hoverBeat_ = 0.0;
    int hoverMidiNote_ = 60;
    std::vector<int> activeAuditionNotes_;

    // Custom vector mini-keyboard icon button for opening the active pad's VST3 Instrument GUI
    class KeyboardIconButton final : public juce::Button
    {
    public:
        KeyboardIconButton() : Button("ShowVSTi") {}

        void setHasInstrument(bool loaded) noexcept
        {
            if (hasInstrument_ != loaded)
            {
                hasInstrument_ = loaded;
                repaint();
            }
        }

        void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    private:
        bool hasInstrument_ = false;
    };

    // Row 1 controls
    std::array<juce::TextButton, rokaj::dsp::kNumPatterns> patternButtons_;
    juce::ComboBox lengthCombo_;
    juce::ComboBox targetPadCombo_;
    KeyboardIconButton showVstInstBtn_;
    juce::TextButton undoButton_ { "Undo" };
    juce::TextButton redoButton_ { "Redo" };
    juce::TextButton quantizeButton_ { "Quant" };
    juce::TextButton clearPadNotesBtn_ { "Clear" };

    // Row 2 controls (FL Studio Scale / Stamp / Snap / Ghost / Typing Keyboard / Zoom)
    juce::ComboBox snapCombo_;
    juce::ComboBox rootCombo_;
    juce::ComboBox scaleCombo_;
    juce::TextButton snapScaleBtn_ { "Snap Scale" };
    juce::ComboBox chordStampCombo_;
    juce::TextButton typingKeysBtn_ { "KEYS: C3" };
    juce::TextButton ghostNotesBtn_ { "Ghost" };
    juce::TextButton zoomOutBtn_ { "-" };
    juce::TextButton zoomInBtn_ { "+" };

    juce::ScrollBar hScrollBar_ { false };

    juce::Rectangle<int> rulerBounds_;
    juce::Rectangle<int> keysBounds_;
    juce::Rectangle<int> gridBounds_;
    juce::Rectangle<int> velocityBounds_;
    juce::Rectangle<int> scrollBarBounds_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoRollViewComponent)
};

} // namespace rokaj::ui
