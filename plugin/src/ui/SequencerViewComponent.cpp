#include "SequencerViewComponent.h"
#include "RokajLookAndFeel.h"

#include <algorithm>
#include <cmath>

namespace rokaj::ui
{

SequencerViewComponent::SequencerViewComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
    for (std::size_t i = 0; i < rokaj::dsp::kNumPatterns; ++i)
    {
        auto& btn = patternButtons_[i];
        btn.setButtonText("P" + juce::String(static_cast<int>(i + 1)));
        btn.setClickingTogglesState(false);
        btn.onClick = [this, i] {
            processor_.setActivePattern(i);
            visibleBarPage_ = 0;
            syncFromProcessor();
        };
        addAndMakeVisible(btn);
    }

    barsLabel_.setText("BARS", juce::dontSendNotification);
    barsLabel_.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    barsLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    barsLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(barsLabel_);

    barsCombo_.addItem("1 Bar", 1);
    barsCombo_.addItem("2 Bars", 2);
    barsCombo_.addItem("4 Bars", 4);
    barsCombo_.addItem("8 Bars", 8);
    barsCombo_.onChange = [this] {
        const int bars = barsCombo_.getSelectedId();
        if (bars > 0)
        {
            processor_.setPatternLengthBars(processor_.getActivePattern(), bars);
            if (visibleBarPage_ >= bars)
                visibleBarPage_ = bars - 1;
            repaint();
        }
    };
    addAndMakeVisible(barsCombo_);

    pageLabel_.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
    pageLabel_.setColour(juce::Label::textColourId, colours::textPrimary);
    pageLabel_.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(pageLabel_);

    prevBarButton_.onClick = [this] {
        visibleBarPage_ = std::max(0, visibleBarPage_ - 1);
        syncFromProcessor();
    };
    nextBarButton_.onClick = [this] {
        const int bars = processor_.getPatternCopy(processor_.getActivePattern()).lengthBars;
        visibleBarPage_ = std::min(std::max(0, bars - 1), visibleBarPage_ + 1);
        syncFromProcessor();
    };
    addAndMakeVisible(prevBarButton_);
    addAndMakeVisible(nextBarButton_);

    swingLabel_.setText("SWING", juce::dontSendNotification);
    swingLabel_.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    swingLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    swingLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(swingLabel_);

    swingSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    swingSlider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 20);
    swingSlider_.setRange(0.0, 50.0, 1.0);
    swingSlider_.setTextValueSuffix("%");
    swingSlider_.onValueChange = [this] {
        processor_.setSwing(static_cast<float>(swingSlider_.getValue() * 0.01));
    };
    addAndMakeVisible(swingSlider_);

    clearPatternButton_.onClick = [this] {
        processor_.clearPattern(processor_.getActivePattern());
        if (onPatternModified)
            onPatternModified();
        repaint();
    };
    copyNextButton_.onClick = [this] {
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

    addAndMakeVisible(clearPatternButton_);
    addAndMakeVisible(copyNextButton_);
    addAndMakeVisible(bounceButton_);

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
    repaint();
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
    const auto pat = processor_.getPatternCopy(processor_.getActivePattern());
    const double currentBeat = processor_.getEngine().getCurrentBeat();
    const bool isPlaying = processor_.getEngine().isSequencerPlaying();
    const double pageStartBeat = static_cast<double>(visibleBarPage_) * 4.0;

    // Step numbers header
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

    // Rows for the 16 pads of active bank
    for (std::size_t row = 0; row < rokaj::dsp::kPadsPerBank; ++row)
    {
        const std::size_t padIdx = bank * rokaj::dsp::kPadsPerBank + row;
        const float y = stepsArea.getY() + static_cast<float>(row) * rowH;
        const auto sample = processor_.getPadSampleCopy(padIdx);
        const auto settings = processor_.getPadSettingsCopy(padIdx);
        const juce::Colour padCol(settings.colourArgb);
        const bool isSel = (padIdx == processor_.getSelectedPad());

        // Left pad label cell (click to audition)
        const juce::Rectangle<float> lblRect(grid.getX(), y + 1.0f, labelColW - 6.0f, rowH - 2.0f);
        g.setColour(isSel ? padCol.withAlpha(0.32f) : colours::bgCard);
        g.fillRoundedRectangle(lblRect, 4.0f);
        g.setColour(sample ? padCol : colours::border);
        g.fillRect(lblRect.getX(), lblRect.getY(), 4.0f, lblRect.getHeight());

        const juce::String padName = juce::String::charToString(bankChar) + juce::String(static_cast<int>(row + 1))
            + " " + (sample ? juce::String(sample->name) : juce::String("---"));
        g.setColour(sample ? colours::textPrimary : colours::textMuted.withAlpha(0.55f));
        g.setFont(juce::Font(juce::FontOptions(11.0f, isSel ? juce::Font::bold : juce::Font::plain)));
        g.drawText(padName, lblRect.withTrimmedLeft(8.0f), juce::Justification::centredLeft, true);

        // 16 step cells for this bar page
        for (int s = 0; s < kStepsPerBar; ++s)
        {
            const float x = stepsArea.getX() + static_cast<float>(s) * cellW;
            const juce::Rectangle<float> cell(x + 1.5f, y + 1.5f, cellW - 3.0f, rowH - 3.0f);
            const double stepBeat = pageStartBeat + static_cast<double>(s) * 0.25;

            bool hasHit = false;
            for (const auto& ev : pat.events)
            {
                if (ev.padIndex == padIdx && std::abs(ev.beatPosition - stepBeat) < 0.08)
                {
                    hasHit = true;
                    break;
                }
            }

            if (hasHit)
            {
                g.setColour(padCol);
                g.fillRoundedRectangle(cell, 4.0f);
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

    // Live playhead vertical sweep if current beat is on this bar page
    if (isPlaying && currentBeat >= pageStartBeat && currentBeat < pageStartBeat + 4.0)
    {
        const float rel = static_cast<float>((currentBeat - pageStartBeat) / 4.0);
        const float px = stepsArea.getX() + rel * stepsArea.getWidth();
        g.setColour(colours::accentCyan.withAlpha(0.28f));
        g.fillRect(px - 2.0f, stepsArea.getY(), 5.0f, stepsArea.getHeight());
        g.setColour(juce::Colours::white);
        g.fillRect(px - 0.75f, stepsArea.getY(), 1.5f, stepsArea.getHeight());
    }
}

void SequencerViewComponent::resized()
{
    auto area = getLocalBounds().reduced(12);

    auto topBar = area.removeFromTop(30);
    for (std::size_t i = 0; i < rokaj::dsp::kNumPatterns; ++i)
    {
        patternButtons_[i].setBounds(topBar.removeFromLeft(36));
        topBar.removeFromLeft(4);
    }

    topBar.removeFromLeft(10);
    barsLabel_.setBounds(topBar.removeFromLeft(38));
    topBar.removeFromLeft(4);
    barsCombo_.setBounds(topBar.removeFromLeft(78));
    topBar.removeFromLeft(10);

    prevBarButton_.setBounds(topBar.removeFromLeft(26));
    pageLabel_.setBounds(topBar.removeFromLeft(66));
    nextBarButton_.setBounds(topBar.removeFromLeft(26));

    bounceButton_.setBounds(topBar.removeFromRight(108));
    topBar.removeFromRight(6);
    copyNextButton_.setBounds(topBar.removeFromRight(92));
    topBar.removeFromRight(6);
    clearPatternButton_.setBounds(topBar.removeFromRight(58));
    topBar.removeFromRight(10);

    swingSlider_.setBounds(topBar.removeFromRight(120));
    swingLabel_.setBounds(topBar.removeFromRight(46));

    area.removeFromTop(10);
    gridBounds_ = area;
}

void SequencerViewComponent::mouseDown(const juce::MouseEvent& event)
{
    const auto grid = gridBounds_.toFloat();
    constexpr float labelColW = 128.0f;
    constexpr float headerH = 22.0f;

    if (!grid.contains(event.position) || event.position.y < grid.getY() + headerH)
        return;

    const auto stepsArea = grid.withTrimmedLeft(labelColW).withTrimmedTop(headerH);
    const float rowH = stepsArea.getHeight() / static_cast<float>(rokaj::dsp::kPadsPerBank);
    const int row = std::clamp(static_cast<int>((event.position.y - stepsArea.getY()) / std::max(1.0f, rowH)), 0, static_cast<int>(rokaj::dsp::kPadsPerBank - 1));
    const std::size_t padIdx = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + static_cast<std::size_t>(row);

    // Click on left label column auditions and selects pad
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

    processor_.togglePatternStep(processor_.getActivePattern(), beatPos, padIdx);
    syncFromProcessor();
    if (onPatternModified)
        onPatternModified();
}

} // namespace rokaj::ui
