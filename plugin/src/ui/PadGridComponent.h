#pragma once

#include "../PluginProcessor.h"

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <set>

namespace rokaj::ui
{

class PadGridComponent final : public juce::Component,
                               public juce::FileDragAndDropTarget,
                               public juce::DragAndDropTarget
{
public:
    explicit PadGridComponent(RokajAudioProcessor& processor);

    std::function<void(std::size_t)> onPadSelected;
    std::function<void()> onSamplesChanged;
    std::function<void(std::size_t, rokaj::dsp::RecordSource)> onRequestRecordToPad;

    void setSwapMode(bool enabled) noexcept { swapMode_ = enabled; repaint(); }
    [[nodiscard]] bool isSwapMode() const noexcept { return swapMode_; }

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

    // FileDragAndDropTarget (OS Explorer drag-and-drop)
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // DragAndDropTarget (Internal File & Plugin Browser drag-and-drop)
    bool isInterestedInDragSource(const SourceDetails& dragSourceDetails) override;
    void itemDragMove(const SourceDetails& dragSourceDetails) override;
    void itemDragExit(const SourceDetails& dragSourceDetails) override;
    void itemDropped(const SourceDetails& dragSourceDetails) override;

    static const char* getShortcutLabel(std::size_t localIndex) noexcept;

private:
    [[nodiscard]] juce::Rectangle<float> getPadBounds(std::size_t localIndex) const noexcept;
    [[nodiscard]] int getLocalPadAtPosition(juce::Point<int> pos) const noexcept;
    void showPadContextMenu(std::size_t padIndex);
    void openFileChooserForPad(std::size_t padIndex);

    RokajAudioProcessor& processor_;
    bool swapMode_ = false;
    int dragHoverLocalPad_ = -1;
    int heldPadIndex_ = -1;
    int swapSourcePad_ = -1;
    int swapTargetLocalPad_ = -1;
    std::size_t anchorPad_ = 0;
    std::set<std::size_t> multiSelectedPads_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
};

} // namespace rokaj::ui
