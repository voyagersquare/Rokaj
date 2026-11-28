#pragma once

#include "../PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace rokaj::ui
{

class ChromaticKeyboardComponent final : public juce::Component
{
public:
    explicit ChromaticKeyboardComponent(RokajAudioProcessor& processor);

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

private:
    static constexpr int kMinSemitone = -12;
    static constexpr int kMaxSemitone = 12;

    [[nodiscard]] int getSemitoneAtPosition(juce::Point<int> pos) const noexcept;
    [[nodiscard]] static bool isBlackKey(int semitone) noexcept;
    void triggerSemitone(int semitone);
    void releaseActiveSemitone();

    RokajAudioProcessor& processor_;
    int activeSemitone_ = 999;
};

} // namespace rokaj::ui
