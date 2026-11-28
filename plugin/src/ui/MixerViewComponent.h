#pragma once

#include "../PluginProcessor.h"

#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace rokaj::ui
{

class MixerViewComponent final : public juce::Component
{
public:
    explicit MixerViewComponent(RokajAudioProcessor& processor);

    std::function<void()> onMixerChanged;

    void syncFromProcessor();

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    static constexpr std::size_t kVisibleStrips = 8;

    struct ChannelStripUi
    {
        juce::Label nameLabel;
        juce::Slider eqLow;
        juce::Slider eqMid;
        juce::Slider eqHigh;
        juce::Slider comp;
        juce::Slider delSend;
        juce::Slider revSend;
        juce::Slider pan;
        juce::Slider volume;
        juce::TextButton muteBtn { "M" };
        juce::TextButton soloBtn { "S" };
    };

    void setupMiniSlider(juce::Slider& s, double minV, double maxV, double step, const juce::String& tip, juce::Colour col);
    void applyStripToProcessor(std::size_t stripIdx);
    void pushSendBusToProcessor();

    RokajAudioProcessor& processor_;
    bool suppressCallbacks_ = false;
    bool secondHalfBank_ = false; // false = pads 1..8, true = pads 9..16

    juce::TextButton padsFirstHalfBtn_ { "Pads 1-8" };
    juce::TextButton padsSecondHalfBtn_ { "Pads 9-16" };
    juce::TextButton clearMsButton_ { "Clear M/S" };

    // Master Send Return controls (Ping-Pong Delay & Send Reverb)
    juce::Label delLabel_;
    juce::Slider delReturnSlider_;
    juce::Slider delFbSlider_;
    juce::ComboBox delDivCombo_;

    juce::Label revLabel_;
    juce::Slider revReturnSlider_;
    juce::Slider revDecaySlider_;

    std::array<ChannelStripUi, kVisibleStrips> strips_;
    std::array<juce::Rectangle<int>, kVisibleStrips> stripRects_;
};

} // namespace rokaj::ui
