#pragma once

#include "../PluginProcessor.h"

#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <utility>
#include <vector>

namespace rokaj::ui
{

class SequencerViewComponent final : public juce::Component,
                                     private juce::ScrollBar::Listener
{
public:
    explicit SequencerViewComponent(RokajAudioProcessor& processor);
    ~SequencerViewComponent() override;

    std::function<void()> onPatternModified;

    void syncFromProcessor();
    bool deleteSelectedSteps();
    void clearSelection();
    void selectAllVisibleSteps();
    [[nodiscard]] bool hasSelectedSteps() const noexcept { return !selectedSteps_.empty(); }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    static constexpr int kStepsPerBar = 16;
    static constexpr double kMinVisibleSteps = 8.0;
    static constexpr double kDefaultVisibleSteps = 16.0;

    void scrollBarMoved(juce::ScrollBar* scrollBarThatHasMoved, double newRangeStart) override;
    void updateScrollBarMetrics();
    void setScrollOffsetSteps(double newOffset);
    void setVisibleStepsZoom(double newVisibleSteps, double anchorNormalizedX);
    void updatePageLabel();

    [[nodiscard]] int getTotalSteps() const noexcept;
    [[nodiscard]] juce::Rectangle<float> getSongChipBounds(std::size_t idx) const noexcept;
    [[nodiscard]] juce::Rectangle<float> getMarqueeRect() const noexcept;
    [[nodiscard]] bool isStepSelected(std::size_t padIdx, double beatPos) const noexcept;
    void updateSelectionFromMarquee();

    RokajAudioProcessor& processor_;
    double scrollOffsetSteps_ = 0.0;              // Continuous horizontal scroll offset in 16th-note steps
    double visibleSteps_ = kDefaultVisibleSteps;  // Zoom level: number of 16th-note steps visible across width
    juce::Rectangle<int> gridBounds_;
    juce::Rectangle<int> songChainArea_;
    juce::ScrollBar horizontalScrollBar_ { false };

    // Vertical velocity drag state
    bool draggingVelocity_ = false;
    bool velocityUndoPushed_ = false;
    std::size_t dragPadIdx_ = 0;
    double dragBeatPos_ = 0.0;
    float dragStartY_ = 0.0f;
    float dragStartVelocity_ = 0.9f;
    bool dragMovedEnough_ = false;

    // Ctrl + Right-Click drag marquee selection state
    bool marqueeActive_ = false;
    juce::Point<float> marqueeStart_ {};
    juce::Point<float> marqueeEnd_ {};
    std::vector<std::pair<std::size_t, double>> selectedSteps_ {};

    std::array<juce::TextButton, rokaj::dsp::kNumPatterns> patternButtons_;
    juce::ComboBox barsCombo_;
    juce::Label pageLabel_;
    juce::TextButton prevBarButton_ { "<" };
    juce::TextButton nextBarButton_ { ">" };

    juce::Label swingLabel_;
    juce::Slider swingSlider_;

    juce::TextButton undoButton_ { "Undo" };
    juce::TextButton redoButton_ { "Redo" };
    juce::TextButton countInButton_ { "COUNT-IN" };
    juce::TextButton clearPatternButton_ { "Clear" };
    juce::TextButton copyNextButton_ { "Copy ->" };
    juce::TextButton bounceButton_ { "Bounce" };

    // Song Mode bar controls
    juce::TextButton songModeButton_ { "SONG MODE" };
    juce::TextButton addChainButton_ { "+ Add P" };
    juce::TextButton clearChainButton_ { "Clear Chain" };
};

} // namespace rokaj::ui
