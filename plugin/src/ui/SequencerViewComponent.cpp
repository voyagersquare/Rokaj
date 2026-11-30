#include "SequencerViewComponent.h"
#include "RokajLookAndFeel.h"

#include <algorithm>
#include <cmath>

namespace rokaj::ui
{

SequencerViewComponent::SequencerViewComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
    setWantsKeyboardFocus(true);

    for (std::size_t i = 0; i < rokaj::dsp::kNumPatterns; ++i)
    {
        auto& btn = patternButtons_[i];
        btn.setButtonText("P" + juce::String(static_cast<int>(i + 1)));
        btn.setClickingTogglesState(false);
        btn.onClick = [this, i] {
            clearSelection();
            processor_.setActivePattern(i);
            scrollOffsetSteps_ = 0.0;
            visibleSteps_ = kDefaultVisibleSteps;
            syncFromProcessor();
        };
        addAndMakeVisible(btn);
    }

    barsCombo_.addItem("1 Bar", 1);
    barsCombo_.addItem("2 Bars", 2);
    barsCombo_.addItem("4 Bars", 4);
    barsCombo_.addItem("8 Bars", 8);
    barsCombo_.onChange = [this] {
        const int bars = barsCombo_.getSelectedId();
        if (bars > 0)
        {
            clearSelection();
            processor_.setPatternLengthBars(processor_.getActivePattern(), bars);
            if (bars == 1)
                visibleSteps_ = kDefaultVisibleSteps;
            syncFromProcessor();
            resized();
        }
    };
    addAndMakeVisible(barsCombo_);

    pageLabel_.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    pageLabel_.setColour(juce::Label::textColourId, colours::textPrimary);
    pageLabel_.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(pageLabel_);

    prevBarButton_.onClick = [this] {
        const double currentBar = std::floor(scrollOffsetSteps_ / static_cast<double>(kStepsPerBar));
        const double targetBar = (std::fmod(scrollOffsetSteps_, static_cast<double>(kStepsPerBar)) > 0.01)
            ? currentBar
            : std::max(0.0, currentBar - 1.0);
        setScrollOffsetSteps(targetBar * static_cast<double>(kStepsPerBar));
    };
    nextBarButton_.onClick = [this] {
        const double nextBar = std::floor(scrollOffsetSteps_ / static_cast<double>(kStepsPerBar)) + 1.0;
        setScrollOffsetSteps(nextBar * static_cast<double>(kStepsPerBar));
    };
    addAndMakeVisible(prevBarButton_);
    addAndMakeVisible(nextBarButton_);

    swingLabel_.setText("SWING", juce::dontSendNotification);
    swingLabel_.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
    swingLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    swingLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(swingLabel_);

    swingSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    swingSlider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 36, 20);
    swingSlider_.setRange(0.0, 50.0, 1.0);
    swingSlider_.setTextValueSuffix("%");
    swingSlider_.onValueChange = [this] {
        processor_.setSwing(static_cast<float>(swingSlider_.getValue() * 0.01));
    };
    addAndMakeVisible(swingSlider_);

    undoButton_.onClick = [this] {
        clearSelection();
        processor_.undoPatternEdit();
        syncFromProcessor();
    };
    redoButton_.onClick = [this] {
        clearSelection();
        processor_.redoPatternEdit();
        syncFromProcessor();
    };

    countInButton_.setClickingTogglesState(true);
    countInButton_.setColour(juce::TextButton::buttonOnColourId, colours::accentAmber);
    countInButton_.onClick = [this] {
        processor_.setCountInEnabled(countInButton_.getToggleState());
    };

    clearPatternButton_.onClick = [this] {
        clearSelection();
        processor_.clearPattern(processor_.getActivePattern());
        syncFromProcessor();
        if (onPatternModified)
            onPatternModified();
    };
    copyNextButton_.onClick = [this] {
        clearSelection();
        const std::size_t src = processor_.getActivePattern();
        const std::size_t dst = (src + 1) % rokaj::dsp::kNumPatterns;
        processor_.copyPattern(src, dst);
        processor_.setActivePattern(dst);
        scrollOffsetSteps_ = 0.0;
        syncFromProcessor();
    };
    bounceButton_.setColour(juce::TextButton::buttonColourId, colours::accentCyan.darker(0.35f));
    bounceButton_.onClick = [this] {
        processor_.bounceActivePatternToPad(processor_.getSelectedPad());
        if (onPatternModified)
            onPatternModified();
        repaint();
    };

    songModeButton_.setClickingTogglesState(true);
    songModeButton_.setColour(juce::TextButton::buttonOnColourId, colours::accentGreen);
    songModeButton_.onClick = [this] {
        processor_.setSongModeEnabled(songModeButton_.getToggleState());
        repaint();
    };

    addChainButton_.onClick = [this] {
        processor_.addPatternToSongChain(processor_.getActivePattern());
        repaint();
    };
    clearChainButton_.onClick = [this] {
        processor_.clearSongChain();
        repaint();
    };

    horizontalScrollBar_.setAutoHide(false);
    horizontalScrollBar_.setSingleStepSize(4.0);
    horizontalScrollBar_.setColour(juce::ScrollBar::thumbColourId, colours::accentCyan.withAlpha(0.75f));
    horizontalScrollBar_.setColour(juce::ScrollBar::trackColourId, colours::bgDark);
    horizontalScrollBar_.setColour(juce::ScrollBar::backgroundColourId, colours::bgDark);
    horizontalScrollBar_.addListener(this);
    addChildComponent(horizontalScrollBar_);

    for (auto* b : { &undoButton_, &redoButton_, &countInButton_, &clearPatternButton_,
                     &copyNextButton_, &bounceButton_, &songModeButton_, &addChainButton_, &clearChainButton_ })
        addAndMakeVisible(*b);

    syncFromProcessor();
}

SequencerViewComponent::~SequencerViewComponent()
{
    horizontalScrollBar_.removeListener(this);
}

int SequencerViewComponent::getTotalSteps() const noexcept
{
    const int bars = std::clamp(processor_.getPatternCopy(processor_.getActivePattern()).lengthBars, 1, 8);
    return bars * kStepsPerBar;
}

void SequencerViewComponent::updatePageLabel()
{
    const int bars = std::clamp(processor_.getPatternCopy(processor_.getActivePattern()).lengthBars, 1, 8);
    const int firstBar = std::clamp(static_cast<int>(std::floor(scrollOffsetSteps_ / static_cast<double>(kStepsPerBar))) + 1, 1, bars);
    const int lastBar = std::clamp(static_cast<int>(std::floor((scrollOffsetSteps_ + visibleSteps_ - 0.01) / static_cast<double>(kStepsPerBar))) + 1, 1, bars);

    if (firstBar == lastBar)
        pageLabel_.setText("Bar " + juce::String(firstBar) + "/" + juce::String(bars), juce::dontSendNotification);
    else
        pageLabel_.setText("Bar " + juce::String(firstBar) + "-" + juce::String(lastBar) + "/" + juce::String(bars), juce::dontSendNotification);
}

void SequencerViewComponent::updateScrollBarMetrics()
{
    const int totalSteps = getTotalSteps();
    const bool multiBar = totalSteps > kStepsPerBar;

    if (!multiBar)
        visibleSteps_ = kDefaultVisibleSteps;
    else
        visibleSteps_ = std::clamp(visibleSteps_, kMinVisibleSteps, static_cast<double>(totalSteps));

    const double maxOffset = std::max(0.0, static_cast<double>(totalSteps) - visibleSteps_);
    scrollOffsetSteps_ = std::clamp(scrollOffsetSteps_, 0.0, maxOffset);

    // Keep scrollbar visible whenever 2+ bars are selected so Ctrl+Wheel zoom never shifts layout height
    const bool visibilityChanged = (horizontalScrollBar_.isVisible() != multiBar);
    horizontalScrollBar_.setVisible(multiBar);

    if (multiBar)
    {
        horizontalScrollBar_.setRangeLimits(0.0, static_cast<double>(totalSteps), juce::dontSendNotification);
        horizontalScrollBar_.setCurrentRange(scrollOffsetSteps_, visibleSteps_, juce::dontSendNotification);
    }

    updatePageLabel();
    if (visibilityChanged)
        resized();
}

void SequencerViewComponent::setScrollOffsetSteps(double newOffset)
{
    const int totalSteps = getTotalSteps();
    const double maxOffset = std::max(0.0, static_cast<double>(totalSteps) - visibleSteps_);
    const double clamped = std::clamp(newOffset, 0.0, maxOffset);

    if (std::abs(clamped - scrollOffsetSteps_) < 1e-4)
        return;

    scrollOffsetSteps_ = clamped;
    if (horizontalScrollBar_.isVisible())
        horizontalScrollBar_.setCurrentRange(scrollOffsetSteps_, visibleSteps_, juce::dontSendNotification);

    updatePageLabel();
    repaint();
}

void SequencerViewComponent::setVisibleStepsZoom(double newVisibleSteps, double anchorNormalizedX)
{
    const int totalSteps = getTotalSteps();
    if (totalSteps <= kStepsPerBar)
        return;

    const double clampedVisible = std::clamp(newVisibleSteps, kMinVisibleSteps, static_cast<double>(totalSteps));
    if (std::abs(clampedVisible - visibleSteps_) < 1e-4)
        return;

    // Keep the musical step under the cursor stationary while zooming
    const double relX = std::clamp(anchorNormalizedX, 0.0, 1.0);
    const double anchorStep = scrollOffsetSteps_ + relX * visibleSteps_;

    visibleSteps_ = clampedVisible;
    const double maxOffset = std::max(0.0, static_cast<double>(totalSteps) - visibleSteps_);
    scrollOffsetSteps_ = std::clamp(anchorStep - relX * visibleSteps_, 0.0, maxOffset);

    if (horizontalScrollBar_.isVisible())
    {
        horizontalScrollBar_.setRangeLimits(0.0, static_cast<double>(totalSteps), juce::dontSendNotification);
        horizontalScrollBar_.setCurrentRange(scrollOffsetSteps_, visibleSteps_, juce::dontSendNotification);
    }

    updatePageLabel();
    repaint();
}

void SequencerViewComponent::scrollBarMoved(juce::ScrollBar* scrollBarThatHasMoved, double newRangeStart)
{
    if (scrollBarThatHasMoved != &horizontalScrollBar_)
        return;

    const int totalSteps = getTotalSteps();
    const double maxOffset = std::max(0.0, static_cast<double>(totalSteps) - visibleSteps_);
    scrollOffsetSteps_ = std::clamp(newRangeStart, 0.0, maxOffset);
    updatePageLabel();
    repaint();
}

void SequencerViewComponent::syncFromProcessor()
{
    const std::size_t active = processor_.getActivePattern();
    const auto pat = processor_.getPatternCopy(active);

    for (std::size_t i = 0; i < rokaj::dsp::kNumPatterns; ++i)
    {
        const bool isAct = (i == active);
        const bool hasEvents = !processor_.getPatternCopy(i).events.empty();
        patternButtons_[i].setToggleState(isAct, juce::dontSendNotification);
        patternButtons_[i].setColour(
            juce::TextButton::buttonColourId,
            isAct ? colours::accent : (hasEvents ? colours::bgCard.brighter(0.15f) : colours::bgCard));
    }

    barsCombo_.setSelectedId(pat.lengthBars, juce::dontSendNotification);
    updateScrollBarMetrics();

    swingSlider_.setValue(static_cast<double>(processor_.getSwing()) * 100.0, juce::dontSendNotification);
    undoButton_.setEnabled(processor_.canUndo());
    redoButton_.setEnabled(processor_.canRedo());
    countInButton_.setToggleState(processor_.isCountInEnabled(), juce::dontSendNotification);
    songModeButton_.setToggleState(processor_.isSongModeEnabled(), juce::dontSendNotification);
    addChainButton_.setButtonText("+ Add P" + juce::String(static_cast<int>(active + 1)));
    repaint();
}

void SequencerViewComponent::clearSelection()
{
    marqueeActive_ = false;
    selectedSteps_.clear();
    repaint();
}

bool SequencerViewComponent::deleteSelectedSteps()
{
    if (selectedSteps_.empty())
        return false;

    processor_.deletePatternSteps(processor_.getActivePattern(), selectedSteps_);
    selectedSteps_.clear();
    marqueeActive_ = false;
    syncFromProcessor();
    if (onPatternModified)
        onPatternModified();
    return true;
}

void SequencerViewComponent::selectAllVisibleSteps()
{
    selectedSteps_.clear();
    const std::size_t bank = processor_.getActiveBank();
    const std::size_t bankStart = bank * rokaj::dsp::kPadsPerBank;
    const std::size_t bankEnd = bankStart + rokaj::dsp::kPadsPerBank;
    const double viewStartBeat = scrollOffsetSteps_ * 0.25;
    const double viewEndBeat = (scrollOffsetSteps_ + visibleSteps_) * 0.25;

    const auto pat = processor_.getPatternCopy(processor_.getActivePattern());
    for (const auto& ev : pat.events)
    {
        if (ev.padIndex >= bankStart && ev.padIndex < bankEnd
            && ev.beatPosition >= viewStartBeat - 0.01 && ev.beatPosition < viewEndBeat - 0.01)
        {
            selectedSteps_.emplace_back(ev.padIndex, ev.beatPosition);
        }
    }
    repaint();
}

juce::Rectangle<float> SequencerViewComponent::getMarqueeRect() const noexcept
{
    const float x1 = std::min(marqueeStart_.x, marqueeEnd_.x);
    const float y1 = std::min(marqueeStart_.y, marqueeEnd_.y);
    const float x2 = std::max(marqueeStart_.x, marqueeEnd_.x);
    const float y2 = std::max(marqueeStart_.y, marqueeEnd_.y);
    return juce::Rectangle<float>(x1, y1, std::max(2.0f, x2 - x1), std::max(2.0f, y2 - y1));
}

bool SequencerViewComponent::isStepSelected(std::size_t padIdx, double beatPos) const noexcept
{
    constexpr double kEps = 0.08;
    for (const auto& [selPad, selBeat] : selectedSteps_)
    {
        if (selPad == padIdx && std::abs(selBeat - beatPos) < kEps)
            return true;
    }
    return false;
}

void SequencerViewComponent::updateSelectionFromMarquee()
{
    selectedSteps_.clear();

    const auto grid = gridBounds_.toFloat();
    constexpr float labelColW = 128.0f;
    constexpr float headerH = 22.0f;
    const auto stepsArea = grid.withTrimmedLeft(labelColW).withTrimmedTop(headerH);
    if (stepsArea.getWidth() <= 1.0f || stepsArea.getHeight() <= 1.0f)
        return;

    const auto marquee = getMarqueeRect().getIntersection(stepsArea);
    if (marquee.isEmpty())
        return;

    const float cellW = stepsArea.getWidth() / static_cast<float>(visibleSteps_);
    const float rowH = stepsArea.getHeight() / static_cast<float>(rokaj::dsp::kPadsPerBank);
    const float padX = cellW >= 14.0f ? 1.5f : 0.5f;
    const std::size_t bank = processor_.getActiveBank();
    const int totalSteps = getTotalSteps();
    const int firstStep = std::max(0, static_cast<int>(std::floor(scrollOffsetSteps_)));
    const int lastStep = std::min(totalSteps - 1, static_cast<int>(std::ceil(scrollOffsetSteps_ + visibleSteps_)));
    const auto pat = processor_.getPatternCopy(processor_.getActivePattern());

    for (std::size_t row = 0; row < rokaj::dsp::kPadsPerBank; ++row)
    {
        const std::size_t padIdx = bank * rokaj::dsp::kPadsPerBank + row;
        const float y = stepsArea.getY() + static_cast<float>(row) * rowH;

        for (int s = firstStep; s <= lastStep; ++s)
        {
            const float x = stepsArea.getX() + static_cast<float>(static_cast<double>(s) - scrollOffsetSteps_) * cellW;
            const juce::Rectangle<float> cell(x + padX, y + 1.5f, std::max(2.0f, cellW - padX * 2.0f), rowH - 3.0f);
            if (!marquee.intersects(cell))
                continue;

            const double stepBeat = static_cast<double>(s) * 0.25;
            for (const auto& ev : pat.events)
            {
                if (ev.padIndex == padIdx && std::abs(ev.beatPosition - stepBeat) < 0.08)
                {
                    selectedSteps_.emplace_back(padIdx, ev.beatPosition);
                    break;
                }
            }
        }
    }
}

juce::Rectangle<float> SequencerViewComponent::getSongChipBounds(std::size_t idx) const noexcept
{
    const auto area = songChainArea_.toFloat();
    constexpr float chipW = 36.0f;
    constexpr float gap = 5.0f;
    return { area.getX() + static_cast<float>(idx) * (chipW + gap), area.getY() + 2.0f, chipW, area.getHeight() - 4.0f };
}

void SequencerViewComponent::paint(juce::Graphics& g)
{
    g.setColour(colours::bgPanel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 10.0f);
    g.setColour(colours::border);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 10.0f, 1.0f);

    const auto grid = gridBounds_.toFloat();
    if (grid.getWidth() < 40.0f || grid.getHeight() < 40.0f)
        return;

    constexpr float labelColW = 128.0f;
    constexpr float headerH = 22.0f;
    const auto headerStepsArea = juce::Rectangle<float>(grid.getX() + labelColW, grid.getY(), grid.getWidth() - labelColW, headerH);
    const auto stepsArea = grid.withTrimmedLeft(labelColW).withTrimmedTop(headerH);

    const float cellW = stepsArea.getWidth() / static_cast<float>(visibleSteps_);
    const float rowH = stepsArea.getHeight() / static_cast<float>(rokaj::dsp::kPadsPerBank);
    const float padX = cellW >= 14.0f ? 1.5f : 0.5f;

    const std::size_t bank = processor_.getActiveBank();
    const char bankChar = static_cast<char>('A' + bank);
    const std::size_t displayPattern = (processor_.isSongModeEnabled() && processor_.getEngine().isSequencerPlaying())
        ? processor_.getEngine().getActivePatternTelemetry()
        : processor_.getActivePattern();
    const auto pat = processor_.getPatternCopy(displayPattern);
    const int totalSteps = std::clamp(pat.lengthBars, 1, 8) * kStepsPerBar;
    const double currentBeat = processor_.getEngine().getCurrentBeat();
    const bool isPlaying = processor_.getEngine().isSequencerPlaying() && !processor_.getEngine().isCountingIn();

    const int firstStep = std::max(0, static_cast<int>(std::floor(scrollOffsetSteps_)));
    const int lastStep = std::min(totalSteps - 1, static_cast<int>(std::ceil(scrollOffsetSteps_ + visibleSteps_)));

    // Header hint or active selection counter
    if (!selectedSteps_.empty())
    {
        g.setColour(colours::accentCyan);
        g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        g.drawText(
            "Sel: " + juce::String(static_cast<int>(selectedSteps_.size())) + " (Del)",
            juce::Rectangle<float>(grid.getX(), grid.getY(), labelColW, headerH),
            juce::Justification::centredLeft);
    }
    else
    {
        g.setColour(colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(9.0f)));
        g.drawText(
            totalSteps > kStepsPerBar ? "Wheel=Scroll | Ctrl=Zoom" : "Ctrl+RDrag=Sel | Del",
            juce::Rectangle<float>(grid.getX(), grid.getY(), labelColW, headerH),
            juce::Justification::centredLeft);
    }

    // Clipped step numbers header (adapts density cleanly at all zoom levels)
    {
        g.saveState();
        g.reduceClipRegion(headerStepsArea.toNearestInt());

        for (int s = firstStep; s <= lastStep; ++s)
        {
            const float x = stepsArea.getX() + static_cast<float>(static_cast<double>(s) - scrollOffsetSteps_) * cellW;
            const int barNum = (s / kStepsPerBar) + 1;
            const int stepInBar = s % kStepsPerBar;
            const bool isBarStart = (stepInBar == 0);
            const bool isBeatStart = (stepInBar % 4 == 0);

            if (cellW < 12.0f && !isBarStart)
                continue;
            if (cellW < 24.0f && !isBeatStart)
                continue;

            g.setColour(isBarStart ? colours::accent : (isBeatStart ? colours::textPrimary : colours::textMuted));
            g.setFont(juce::Font(juce::FontOptions(10.5f, isBeatStart ? juce::Font::bold : juce::Font::plain)));

            const juce::String label = isBeatStart
                ? (juce::String(barNum) + "." + juce::String((stepInBar / 4) + 1))
                : juce::String(stepInBar + 1);
            const float labelW = std::max(cellW, isBeatStart ? 28.0f : cellW);
            const auto justify = (cellW < 24.0f) ? juce::Justification::centredLeft : juce::Justification::centred;
            g.drawText(label, juce::Rectangle<float>(x + (cellW < 24.0f ? 2.0f : 0.0f), grid.getY(), labelW, headerH), justify);
        }

        g.restoreState();
    }

    // Left pinned pad labels (16 rows)
    for (std::size_t row = 0; row < rokaj::dsp::kPadsPerBank; ++row)
    {
        const std::size_t padIdx = bank * rokaj::dsp::kPadsPerBank + row;
        const float y = stepsArea.getY() + static_cast<float>(row) * rowH;
        const auto sample = processor_.getPadSampleCopy(padIdx);
        const auto settings = processor_.getPadSettingsCopy(padIdx);
        const juce::Colour padCol(settings.colourArgb);
        const bool isSel = (padIdx == processor_.getSelectedPad());

        const juce::Rectangle<float> lblRect(grid.getX(), y + 1.0f, labelColW - 6.0f, rowH - 2.0f);
        g.setColour(isSel ? padCol.withAlpha(0.32f) : colours::bgCard);
        g.fillRoundedRectangle(lblRect, 4.0f);
        g.setColour(sample ? padCol : colours::border);
        g.fillRect(lblRect.getX(), lblRect.getY(), 4.0f, lblRect.getHeight());

        const juce::String padName = juce::String::charToString(static_cast<juce::juce_wchar>(bankChar))
            + juce::String(static_cast<int>(row + 1))
            + " " + (sample ? juce::String(sample->name) : juce::String("---"));
        g.setColour(sample ? colours::textPrimary : colours::textMuted.withAlpha(0.55f));
        g.setFont(juce::Font(juce::FontOptions(10.5f, isSel ? juce::Font::bold : juce::Font::plain)));
        g.drawText(padName, lblRect.withTrimmedLeft(8.0f), juce::Justification::centredLeft, true);
    }

    // Clipped scrollable & zoomable step cells, bar dividers, playhead, and marquee box
    {
        g.saveState();
        g.reduceClipRegion(stepsArea.toNearestInt());

        const float cornerR = cellW >= 14.0f ? 4.0f : 2.0f;

        for (std::size_t row = 0; row < rokaj::dsp::kPadsPerBank; ++row)
        {
            const std::size_t padIdx = bank * rokaj::dsp::kPadsPerBank + row;
            const float y = stepsArea.getY() + static_cast<float>(row) * rowH;
            const auto settings = processor_.getPadSettingsCopy(padIdx);
            const juce::Colour padCol(settings.colourArgb);

            for (int s = firstStep; s <= lastStep; ++s)
            {
                const float x = stepsArea.getX() + static_cast<float>(static_cast<double>(s) - scrollOffsetSteps_) * cellW;
                const juce::Rectangle<float> cell(x + padX, y + 1.5f, std::max(2.0f, cellW - padX * 2.0f), rowH - 3.0f);
                const double stepBeat = static_cast<double>(s) * 0.25;

                float hitVelocity = -1.0f;
                for (const auto& ev : pat.events)
                {
                    if (ev.padIndex == padIdx && std::abs(ev.beatPosition - stepBeat) < 0.08)
                    {
                        hitVelocity = ev.velocity;
                        break;
                    }
                }

                if (hitVelocity > 0.0f)
                {
                    const bool selectedNote = isStepSelected(padIdx, stepBeat);

                    g.setColour(padCol.withAlpha(selectedNote ? 0.50f : 0.25f));
                    g.fillRoundedRectangle(cell, cornerR);

                    const float barH = std::max(4.0f, cell.getHeight() * std::clamp(hitVelocity, 0.1f, 1.0f));
                    const juce::Rectangle<float> velBar(cell.getX(), cell.getBottom() - barH, cell.getWidth(), barH);
                    g.setColour(selectedNote ? padCol.brighter(0.35f) : padCol);
                    g.fillRoundedRectangle(velBar, std::max(1.5f, cornerR - 1.0f));

                    if (selectedNote)
                    {
                        g.setColour(juce::Colours::white);
                        g.drawRoundedRectangle(cell.reduced(0.5f), cornerR, 1.8f);
                        g.setColour(colours::accentCyan);
                        g.drawRoundedRectangle(cell.expanded(0.5f), cornerR + 0.5f, 1.1f);
                    }
                }
                else
                {
                    const bool altBeat = (((s % kStepsPerBar) / 4) % 2 == 1);
                    g.setColour(altBeat ? colours::bgDark.brighter(0.05f) : colours::bgDark);
                    g.fillRoundedRectangle(cell, cornerR);
                    if (cellW >= 10.0f)
                    {
                        g.setColour(colours::border.withAlpha(0.45f));
                        g.drawRoundedRectangle(cell, cornerR, 0.7f);
                    }
                }
            }
        }

        // Vertical beat lines when heavily zoomed out, and orange bar dividers
        for (int s = firstStep; s <= lastStep + 1; ++s)
        {
            if (s > 0 && (s % kStepsPerBar == 0))
            {
                const float x = stepsArea.getX() + static_cast<float>(static_cast<double>(s) - scrollOffsetSteps_) * cellW;
                g.setColour(colours::accent.withAlpha(0.75f));
                g.fillRect(x - 0.75f, stepsArea.getY(), 1.5f, stepsArea.getHeight());
            }
        }

        // Live playhead
        if (isPlaying)
        {
            const double playheadStep = currentBeat * 4.0;
            const float px = stepsArea.getX() + static_cast<float>(playheadStep - scrollOffsetSteps_) * cellW;
            if (px >= stepsArea.getX() - 4.0f && px <= stepsArea.getRight() + 4.0f)
            {
                g.setColour(colours::accentCyan.withAlpha(0.28f));
                g.fillRect(px - 2.0f, stepsArea.getY(), 5.0f, stepsArea.getHeight());
                g.setColour(juce::Colours::white);
                g.fillRect(px - 0.75f, stepsArea.getY(), 1.5f, stepsArea.getHeight());
            }
        }

        // Marquee selection box overlay (Ctrl + Right-Click + Drag)
        if (marqueeActive_)
        {
            const auto m = getMarqueeRect().getIntersection(stepsArea);
            if (!m.isEmpty())
            {
                g.setColour(colours::accentCyan.withAlpha(0.22f));
                g.fillRoundedRectangle(m, 3.0f);
                g.setColour(colours::accentCyan);
                g.drawRoundedRectangle(m, 3.0f, 1.6f);
            }
        }

        g.restoreState();
    }

    // Song Mode Chain visual bar at bottom
    if (!songChainArea_.isEmpty())
    {
        g.setColour(colours::bgDark);
        g.fillRoundedRectangle(songChainArea_.toFloat(), 6.0f);
        g.setColour(colours::border);
        g.drawRoundedRectangle(songChainArea_.toFloat(), 6.0f, 1.0f);

        const auto chain = processor_.getSongChainCopy();
        const std::size_t activeStep = processor_.getEngine().getActiveSongStepTelemetry();
        const bool songPlaying = processor_.isSongModeEnabled() && processor_.getEngine().isSequencerPlaying();

        if (chain.empty())
        {
            g.setColour(colours::textMuted.withAlpha(0.7f));
            g.setFont(juce::Font(juce::FontOptions(11.0f)));
            g.drawText("Song Chain prazna — kliknite '+ Add P#' za nizanje patterna", songChainArea_, juce::Justification::centred);
        }
        else
        {
            for (std::size_t i = 0; i < chain.size(); ++i)
            {
                const auto chip = getSongChipBounds(i);
                if (chip.getRight() > static_cast<float>(songChainArea_.getRight()) - 4.0f)
                    break;

                const bool cur = songPlaying && (i == activeStep);
                g.setColour(cur ? colours::accentGreen : colours::bgCard);
                g.fillRoundedRectangle(chip, 5.0f);
                g.setColour(cur ? juce::Colours::white : colours::border);
                g.drawRoundedRectangle(chip, 5.0f, cur ? 1.5f : 1.0f);
                g.setColour(cur ? juce::Colours::black : colours::textPrimary);
                g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
                g.drawText("P" + juce::String(static_cast<int>(chain[i] + 1)), chip, juce::Justification::centred);
            }
        }
    }
}

void SequencerViewComponent::resized()
{
    auto area = getLocalBounds().reduced(8);

    // Row 1: Pattern selectors P1..P8 (left) + Edit actions (right)
    auto topRow1 = area.removeFromTop(28);
    for (std::size_t i = 0; i < rokaj::dsp::kNumPatterns; ++i)
    {
        patternButtons_[i].setBounds(topRow1.removeFromLeft(38));
        topRow1.removeFromLeft(3);
    }

    bounceButton_.setBounds(topRow1.removeFromRight(78));
    topRow1.removeFromRight(4);
    copyNextButton_.setBounds(topRow1.removeFromRight(76));
    topRow1.removeFromRight(4);
    clearPatternButton_.setBounds(topRow1.removeFromRight(60));
    topRow1.removeFromRight(6);
    countInButton_.setBounds(topRow1.removeFromRight(86));
    topRow1.removeFromRight(6);
    redoButton_.setBounds(topRow1.removeFromRight(58));
    topRow1.removeFromRight(3);
    undoButton_.setBounds(topRow1.removeFromRight(58));

    area.removeFromTop(5);

    // Row 2: Pattern bar length & scroll navigation (left) + Swing (right)
    auto topRow2 = area.removeFromTop(28);
    barsCombo_.setBounds(topRow2.removeFromLeft(94));
    topRow2.removeFromLeft(8);
    prevBarButton_.setBounds(topRow2.removeFromLeft(30));
    pageLabel_.setBounds(topRow2.removeFromLeft(94));
    nextBarButton_.setBounds(topRow2.removeFromLeft(30));

    swingSlider_.setBounds(topRow2.removeFromRight(156));
    topRow2.removeFromRight(5);
    swingLabel_.setBounds(topRow2.removeFromRight(56));

    auto songBar = area.removeFromBottom(32);
    area.removeFromBottom(6);

    songModeButton_.setBounds(songBar.removeFromLeft(106));
    songBar.removeFromLeft(6);
    addChainButton_.setBounds(songBar.removeFromLeft(88));
    songBar.removeFromLeft(6);
    clearChainButton_.setBounds(songBar.removeFromRight(96));
    songBar.removeFromRight(6);
    songChainArea_ = songBar;

    if (horizontalScrollBar_.isVisible())
    {
        auto sbArea = area.removeFromBottom(14);
        sbArea.removeFromLeft(128);
        horizontalScrollBar_.setBounds(sbArea);
        area.removeFromBottom(4);
    }

    area.removeFromTop(5);
    gridBounds_ = area;
}

void SequencerViewComponent::mouseDown(const juce::MouseEvent& event)
{
    grabKeyboardFocus();

    if (songChainArea_.contains(event.getPosition()))
    {
        const auto chain = processor_.getSongChainCopy();
        for (std::size_t i = 0; i < chain.size(); ++i)
        {
            if (getSongChipBounds(i).contains(event.position))
            {
                processor_.removeSongChainStep(i);
                repaint();
                return;
            }
        }
        return;
    }

    const auto grid = gridBounds_.toFloat();
    constexpr float labelColW = 128.0f;
    constexpr float headerH = 22.0f;

    if (!grid.contains(event.position) || event.position.y < grid.getY() + headerH)
        return;

    const auto stepsArea = grid.withTrimmedLeft(labelColW).withTrimmedTop(headerH);

    // Ctrl + Right-Click starts marquee multi-note selection across the step grid
    if ((event.mods.isCtrlDown() || event.mods.isCommandDown()) && event.mods.isRightButtonDown())
    {
        if (stepsArea.contains(event.position))
        {
            marqueeActive_ = true;
            marqueeStart_ = event.position;
            marqueeEnd_ = event.position;
            updateSelectionFromMarquee();
            repaint();
        }
        return;
    }

    if (!selectedSteps_.empty())
        selectedSteps_.clear();

    const float rowH = stepsArea.getHeight() / static_cast<float>(rokaj::dsp::kPadsPerBank);
    const int row = std::clamp(static_cast<int>((event.position.y - stepsArea.getY()) / std::max(1.0f, rowH)), 0, static_cast<int>(rokaj::dsp::kPadsPerBank - 1));
    const std::size_t padIdx = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(row);

    if (event.position.x < stepsArea.getX())
    {
        processor_.setSelectedPad(padIdx);
        processor_.triggerPadFromUi(padIdx, 0.95f, 0, false);
        repaint();
        return;
    }

    const float cellW = stepsArea.getWidth() / static_cast<float>(visibleSteps_);
    const int totalSteps = getTotalSteps();
    const double rawStep = scrollOffsetSteps_ + static_cast<double>((event.position.x - stepsArea.getX()) / std::max(1.0f, cellW));
    const int step = std::clamp(static_cast<int>(std::floor(rawStep)), 0, totalSteps - 1);
    const double beatPos = static_cast<double>(step) * 0.25;

    const auto pat = processor_.getPatternCopy(processor_.getActivePattern());
    float existingVel = -1.0f;
    for (const auto& ev : pat.events)
    {
        if (ev.padIndex == padIdx && std::abs(ev.beatPosition - beatPos) < 0.08)
        {
            existingVel = ev.velocity;
            break;
        }
    }

    if (existingVel > 0.0f)
    {
        draggingVelocity_ = true;
        velocityUndoPushed_ = false;
        dragMovedEnough_ = false;
        dragPadIdx_ = padIdx;
        dragBeatPos_ = beatPos;
        dragStartY_ = event.position.y;
        dragStartVelocity_ = existingVel;
    }
    else
    {
        processor_.togglePatternStep(processor_.getActivePattern(), beatPos, padIdx);
        draggingVelocity_ = true;
        velocityUndoPushed_ = true;
        dragMovedEnough_ = true;
        dragPadIdx_ = padIdx;
        dragBeatPos_ = beatPos;
        dragStartY_ = event.position.y;
        dragStartVelocity_ = 0.9f;
        syncFromProcessor();
        if (onPatternModified)
            onPatternModified();
    }
}

void SequencerViewComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (marqueeActive_)
    {
        marqueeEnd_ = event.position;
        updateSelectionFromMarquee();
        repaint();
        return;
    }

    if (!draggingVelocity_)
        return;

    const float dy = dragStartY_ - event.position.y;
    if (std::abs(dy) > 4.0f)
    {
        dragMovedEnough_ = true;
        const float newVel = std::clamp(dragStartVelocity_ + dy * 0.01f, 0.1f, 1.0f);
        processor_.setPatternStepVelocity(processor_.getActivePattern(), dragBeatPos_, dragPadIdx_, newVel, !velocityUndoPushed_);
        velocityUndoPushed_ = true;
        repaint();
    }
}

void SequencerViewComponent::mouseUp(const juce::MouseEvent&)
{
    if (marqueeActive_)
    {
        marqueeActive_ = false;
        repaint();
        return;
    }

    if (draggingVelocity_ && !dragMovedEnough_)
    {
        processor_.togglePatternStep(processor_.getActivePattern(), dragBeatPos_, dragPadIdx_);
        syncFromProcessor();
        if (onPatternModified)
            onPatternModified();
    }
    draggingVelocity_ = false;
    dragMovedEnough_ = false;
}

void SequencerViewComponent::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (getTotalSteps() <= kStepsPerBar)
        return;

    if (!gridBounds_.contains(event.getPosition()) && !horizontalScrollBar_.getBounds().contains(event.getPosition()))
        return;

    // Ctrl + Mouse Wheel: horizontal zoom anchored under mouse cursor
    if (event.mods.isCtrlDown() || event.mods.isCommandDown())
    {
        if (std::abs(wheel.deltaY) < 1e-4f)
            return;

        const auto grid = gridBounds_.toFloat();
        constexpr float labelColW = 128.0f;
        const float stepsX = grid.getX() + labelColW;
        const float stepsW = std::max(1.0f, grid.getWidth() - labelColW);
        const double anchorNorm = std::clamp(static_cast<double>((event.position.x - stepsX) / stepsW), 0.0, 1.0);

        // Wheel up (deltaY > 0) zooms IN (fewer visible steps); wheel down zooms OUT (more visible steps)
        const double factor = std::pow(0.75, static_cast<double>(wheel.deltaY) * 4.0);
        setVisibleStepsZoom(visibleSteps_ * factor, anchorNorm);
        return;
    }

    // Plain Mouse Wheel: smooth horizontal scroll proportional to current zoom window
    const float delta = (std::abs(wheel.deltaX) > std::abs(wheel.deltaY)) ? -wheel.deltaX : -wheel.deltaY;
    if (std::abs(delta) < 1e-4f)
        return;

    const double stepDelta = static_cast<double>(delta) * visibleSteps_;
    setScrollOffsetSteps(scrollOffsetSteps_ + stepDelta);
}

bool SequencerViewComponent::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        return deleteSelectedSteps();

    if (key == juce::KeyPress::escapeKey && !selectedSteps_.empty())
    {
        clearSelection();
        return true;
    }

    if (key.getModifiers().isCommandDown())
    {
        const auto ch = juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(key.getKeyCode()));
        if (ch == 'A')
        {
            selectAllVisibleSteps();
            return true;
        }
    }

    return false;
}

} // namespace rokaj::ui
