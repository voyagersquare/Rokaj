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
            visibleBarPage_ = 0;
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
            if (visibleBarPage_ >= bars)
                visibleBarPage_ = bars - 1;
            syncFromProcessor();
        }
    };
    addAndMakeVisible(barsCombo_);

    pageLabel_.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    pageLabel_.setColour(juce::Label::textColourId, colours::textPrimary);
    pageLabel_.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(pageLabel_);

    prevBarButton_.onClick = [this] {
        clearSelection();
        visibleBarPage_ = std::max(0, visibleBarPage_ - 1);
        syncFromProcessor();
    };
    nextBarButton_.onClick = [this] {
        clearSelection();
        const int bars = processor_.getPatternCopy(processor_.getActivePattern()).lengthBars;
        visibleBarPage_ = std::min(std::max(0, bars - 1), visibleBarPage_ + 1);
        syncFromProcessor();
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

    for (auto* b : { &undoButton_, &redoButton_, &countInButton_, &clearPatternButton_,
                     &copyNextButton_, &bounceButton_, &songModeButton_, &addChainButton_, &clearChainButton_ })
        addAndMakeVisible(*b);

    syncFromProcessor();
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
    if (visibleBarPage_ >= pat.lengthBars)
        visibleBarPage_ = std::max(0, pat.lengthBars - 1);

    pageLabel_.setText("Bar " + juce::String(visibleBarPage_ + 1) + "/" + juce::String(pat.lengthBars), juce::dontSendNotification);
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
    const double pageStart = static_cast<double>(visibleBarPage_) * 4.0;
    const double pageEnd = pageStart + 4.0;

    const auto pat = processor_.getPatternCopy(processor_.getActivePattern());
    for (const auto& ev : pat.events)
    {
        if (ev.padIndex >= bankStart && ev.padIndex < bankEnd
            && ev.beatPosition >= pageStart - 0.01 && ev.beatPosition < pageEnd - 0.01)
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

    const auto marquee = getMarqueeRect();
    const float cellW = stepsArea.getWidth() / static_cast<float>(kStepsPerBar);
    const float rowH = stepsArea.getHeight() / static_cast<float>(rokaj::dsp::kPadsPerBank);
    const std::size_t bank = processor_.getActiveBank();
    const double pageStartBeat = static_cast<double>(visibleBarPage_) * 4.0;
    const auto pat = processor_.getPatternCopy(processor_.getActivePattern());

    for (std::size_t row = 0; row < rokaj::dsp::kPadsPerBank; ++row)
    {
        const std::size_t padIdx = bank * rokaj::dsp::kPadsPerBank + row;
        const float y = stepsArea.getY() + static_cast<float>(row) * rowH;

        for (int s = 0; s < kStepsPerBar; ++s)
        {
            const float x = stepsArea.getX() + static_cast<float>(s) * cellW;
            const juce::Rectangle<float> cell(x + 1.5f, y + 1.5f, cellW - 3.0f, rowH - 3.0f);
            if (!marquee.intersects(cell))
                continue;

            const double stepBeat = pageStartBeat + static_cast<double>(s) * 0.25;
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
    const auto stepsArea = grid.withTrimmedLeft(labelColW).withTrimmedTop(headerH);

    const float cellW = stepsArea.getWidth() / static_cast<float>(kStepsPerBar);
    const float rowH = stepsArea.getHeight() / static_cast<float>(rokaj::dsp::kPadsPerBank);

    const std::size_t bank = processor_.getActiveBank();
    const char bankChar = static_cast<char>('A' + bank);
    const std::size_t displayPattern = (processor_.isSongModeEnabled() && processor_.getEngine().isSequencerPlaying())
        ? processor_.getEngine().getActivePatternTelemetry()
        : processor_.getActivePattern();
    const auto pat = processor_.getPatternCopy(displayPattern);
    const double currentBeat = processor_.getEngine().getCurrentBeat();
    const bool isPlaying = processor_.getEngine().isSequencerPlaying() && !processor_.getEngine().isCountingIn();
    const double pageStartBeat = static_cast<double>(visibleBarPage_) * 4.0;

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
        g.setFont(juce::Font(juce::FontOptions(9.5f)));
        g.drawText(
            "Ctrl+RDrag=Sel | Del",
            juce::Rectangle<float>(grid.getX(), grid.getY(), labelColW, headerH),
            juce::Justification::centredLeft);
    }

    for (int s = 0; s < kStepsPerBar; ++s)
    {
        const float x = stepsArea.getX() + static_cast<float>(s) * cellW;
        const bool isBeatStart = (s % 4 == 0);
        g.setColour(isBeatStart ? colours::textPrimary : colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(10.5f, isBeatStart ? juce::Font::bold : juce::Font::plain)));
        const juce::String label = isBeatStart
            ? (juce::String(visibleBarPage_ + 1) + "." + juce::String((s / 4) + 1))
            : juce::String(s + 1);
        g.drawText(label, juce::Rectangle<float>(x, grid.getY(), cellW, headerH), juce::Justification::centred);
    }

    // 16 pad rows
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

        for (int s = 0; s < kStepsPerBar; ++s)
        {
            const float x = stepsArea.getX() + static_cast<float>(s) * cellW;
            const juce::Rectangle<float> cell(x + 1.5f, y + 1.5f, cellW - 3.0f, rowH - 3.0f);
            const double stepBeat = pageStartBeat + static_cast<double>(s) * 0.25;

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
                g.fillRoundedRectangle(cell, 4.0f);

                const float barH = std::max(4.0f, cell.getHeight() * std::clamp(hitVelocity, 0.1f, 1.0f));
                const juce::Rectangle<float> velBar(cell.getX(), cell.getBottom() - barH, cell.getWidth(), barH);
                g.setColour(selectedNote ? padCol.brighter(0.35f) : padCol);
                g.fillRoundedRectangle(velBar, 3.0f);

                if (selectedNote)
                {
                    g.setColour(juce::Colours::white);
                    g.drawRoundedRectangle(cell.reduced(0.5f), 4.0f, 2.0f);
                    g.setColour(colours::accentCyan);
                    g.drawRoundedRectangle(cell.expanded(0.5f), 4.5f, 1.2f);
                }
            }
            else
            {
                const bool altBeat = ((s / 4) % 2 == 1);
                g.setColour(altBeat ? colours::bgDark.brighter(0.05f) : colours::bgDark);
                g.fillRoundedRectangle(cell, 4.0f);
                g.setColour(colours::border.withAlpha(0.45f));
                g.drawRoundedRectangle(cell, 4.0f, 0.7f);
            }
        }
    }

    // Live playhead
    if (isPlaying && currentBeat >= pageStartBeat && currentBeat < pageStartBeat + 4.0)
    {
        const float rel = static_cast<float>((currentBeat - pageStartBeat) / 4.0);
        const float px = stepsArea.getX() + rel * stepsArea.getWidth();
        g.setColour(colours::accentCyan.withAlpha(0.28f));
        g.fillRect(px - 2.0f, stepsArea.getY(), 5.0f, stepsArea.getHeight());
        g.setColour(juce::Colours::white);
        g.fillRect(px - 0.75f, stepsArea.getY(), 1.5f, stepsArea.getHeight());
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
    auto area = getLocalBounds().reduced(10);

    auto topBar = area.removeFromTop(28);
    for (std::size_t i = 0; i < rokaj::dsp::kNumPatterns; ++i)
    {
        patternButtons_[i].setBounds(topBar.removeFromLeft(32));
        topBar.removeFromLeft(3);
    }

    topBar.removeFromLeft(6);
    barsCombo_.setBounds(topBar.removeFromLeft(68));
    topBar.removeFromLeft(6);
    prevBarButton_.setBounds(topBar.removeFromLeft(22));
    pageLabel_.setBounds(topBar.removeFromLeft(56));
    nextBarButton_.setBounds(topBar.removeFromLeft(22));

    bounceButton_.setBounds(topBar.removeFromRight(62));
    topBar.removeFromRight(4);
    copyNextButton_.setBounds(topBar.removeFromRight(58));
    topBar.removeFromRight(4);
    clearPatternButton_.setBounds(topBar.removeFromRight(46));
    topBar.removeFromRight(6);
    countInButton_.setBounds(topBar.removeFromRight(68));
    topBar.removeFromRight(4);
    redoButton_.setBounds(topBar.removeFromRight(44));
    topBar.removeFromRight(3);
    undoButton_.setBounds(topBar.removeFromRight(44));
    topBar.removeFromRight(8);

    swingSlider_.setBounds(topBar.removeFromRight(std::min(104, std::max(60, topBar.getWidth() - 44))));
    swingLabel_.setBounds(topBar.removeFromRight(42));

    auto songBar = area.removeFromBottom(32);
    area.removeFromBottom(8);

    songModeButton_.setBounds(songBar.removeFromLeft(90));
    songBar.removeFromLeft(6);
    addChainButton_.setBounds(songBar.removeFromLeft(74));
    songBar.removeFromLeft(6);
    clearChainButton_.setBounds(songBar.removeFromRight(82));
    songBar.removeFromRight(6);
    songChainArea_ = songBar;

    area.removeFromTop(6);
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

    // Any normal click clears previous marquee selection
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

    const float cellW = stepsArea.getWidth() / static_cast<float>(kStepsPerBar);
    const int step = std::clamp(static_cast<int>((event.position.x - stepsArea.getX()) / std::max(1.0f, cellW)), 0, kStepsPerBar - 1);
    const double beatPos = static_cast<double>(visibleBarPage_) * 4.0 + static_cast<double>(step) * 0.25;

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
