#include "PerformViewComponent.h"
#include "RokajLookAndFeel.h"

#include <algorithm>
#include <cmath>

namespace rokaj::ui
{

namespace
{
struct FxStripMeta
{
    const char* name;
    const char* subtitle;
    juce::uint32 colour;
    bool bipolar;
};

constexpr std::array<FxStripMeta, 5> kStripMeta { {
    { "DJ FILTER",   "LPF  <->  HPF",   0xff06b6d4U, true },
    { "STUTTER",     "1/4  ..  1/32",   0xfff97316U, false },
    { "LO-FI CRUSH", "BIT + SR REDUX",  0xfff59e0bU, false },
    { "REVERB",      "STEREO SPACE",    0xff8b5cf6U, false },
    { "TAPE STOP",   "VINYL BRAKE",     0xffef4444U, false }
} };
} // namespace

PerformViewComponent::PerformViewComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
    holdLatchButton_.setClickingTogglesState(true);
    holdLatchButton_.setColour(juce::TextButton::buttonOnColourId, colours::accentAmber);
    holdLatchButton_.onClick = [this] {
        latchMode_ = holdLatchButton_.getToggleState();
        holdLatchButton_.setButtonText(latchMode_ ? "MODE: LATCH" : "MODE: HOLD");
    };
    addAndMakeVisible(holdLatchButton_);

    resetFxButton_.onClick = [this] { resetAllFx(); };
    addAndMakeVisible(resetFxButton_);

    resampleButton_.setColour(juce::TextButton::buttonColourId, colours::accentRed.darker(0.3f));
    resampleButton_.onClick = [this] {
        if (onRequestResampleToggle)
            onRequestResampleToggle();
    };
    addAndMakeVisible(resampleButton_);

    resoLabel_.setText("FILTER RES", juce::dontSendNotification);
    resoLabel_.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    resoLabel_.setColour(juce::Label::textColourId, colours::textMuted);
    resoLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(resoLabel_);

    resoSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    resoSlider_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 20);
    resoSlider_.setRange(0.0, 0.9, 0.01);
    resoSlider_.setValue(0.25, juce::dontSendNotification);
    resoSlider_.onValueChange = [this] {
        auto fx = processor_.getPerformFxCopy();
        fx.filterResonance = static_cast<float>(resoSlider_.getValue());
        processor_.setPerformFx(fx);
    };
    addAndMakeVisible(resoSlider_);

    for (std::size_t i = 0; i < rokaj::dsp::kNumPatterns; ++i)
    {
        auto& btn = patternButtons_[i];
        btn.setButtonText("P" + juce::String(static_cast<int>(i + 1)));
        btn.onClick = [this, i] {
            processor_.setActivePattern(i);
            syncFromProcessor();
        };
        addAndMakeVisible(btn);
    }

    syncFromProcessor();
}

void PerformViewComponent::syncFromProcessor()
{
    const std::size_t active = processor_.getActivePattern();
    for (std::size_t i = 0; i < rokaj::dsp::kNumPatterns; ++i)
    {
        const bool isAct = (i == active);
        patternButtons_[i].setToggleState(isAct, juce::dontSendNotification);
        patternButtons_[i].setColour(juce::TextButton::buttonColourId, isAct ? colours::accent : colours::bgCard);
    }

    const bool isRec = processor_.isRecordingToPad();
    resampleButton_.setButtonText(isRec ? "STOP RESAMPLE" : "Resample Live");
    resampleButton_.setColour(
        juce::TextButton::buttonColourId,
        isRec ? colours::accentRed : colours::accentRed.darker(0.45f));

    repaint();
}

juce::Rectangle<float> PerformViewComponent::getStripBounds(std::size_t idx) const noexcept
{
    const auto area = stripsArea_.toFloat();
    constexpr float gap = 12.0f;
    const float w = (area.getWidth() - gap * static_cast<float>(kNumFxStrips - 1)) / static_cast<float>(kNumFxStrips);
    return {
        area.getX() + static_cast<float>(idx) * (w + gap),
        area.getY(),
        w,
        area.getHeight()
    };
}

int PerformViewComponent::getStripAtPosition(juce::Point<int> pos) const noexcept
{
    const auto p = pos.toFloat();
    for (std::size_t i = 0; i < kNumFxStrips; ++i)
    {
        if (getStripBounds(i).contains(p))
            return static_cast<int>(i);
    }
    return -1;
}

void PerformViewComponent::paint(juce::Graphics& g)
{
    g.setColour(colours::bgPanel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 10.0f);
    g.setColour(colours::border);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 10.0f, 1.0f);

    const auto fx = processor_.getPerformFxCopy();
    const std::array<float, kNumFxStrips> values {
        fx.filterAmount,
        fx.stutterAmount,
        fx.crushAmount,
        fx.reverbAmount,
        fx.tapeStopAmount
    };

    for (std::size_t i = 0; i < kNumFxStrips; ++i)
    {
        const auto rect = getStripBounds(i);
        const auto& meta = kStripMeta[i];
        const juce::Colour col(meta.colour);
        const float val = values[i];
        const bool engaged = meta.bipolar ? (std::abs(val) > 0.02f) : (val > 0.02f);

        // Card container
        g.setColour(colours::bgDark);
        g.fillRoundedRectangle(rect, 10.0f);

        const auto track = rect.reduced(12.0f, 44.0f);
        g.setColour(colours::bgCard);
        g.fillRoundedRectangle(track, 7.0f);

        // Active fill bar
        if (meta.bipolar)
        {
            const float midY = track.getCentreY();
            g.setColour(colours::border);
            g.drawHorizontalLine(static_cast<int>(midY), track.getX() + 4.0f, track.getRight() - 4.0f);

            const float h = std::abs(val) * (track.getHeight() * 0.5f);
            const float fillY = (val >= 0.0f) ? (midY - h) : midY;
            g.setColour(col.withAlpha(0.75f));
            g.fillRoundedRectangle(track.getX() + 3.0f, fillY, track.getWidth() - 6.0f, h, 4.0f);

            // Handle thumb
            const float thumbY = midY - val * (track.getHeight() * 0.5f);
            g.setColour(juce::Colours::white);
            g.fillRoundedRectangle(track.getX() + 2.0f, thumbY - 3.0f, track.getWidth() - 4.0f, 6.0f, 3.0f);
        }
        else
        {
            const float h = val * track.getHeight();
            const float fillY = track.getBottom() - h;
            g.setColour(col.withAlpha(0.78f));
            g.fillRoundedRectangle(track.getX() + 3.0f, fillY, track.getWidth() - 6.0f, h, 4.0f);

            const float thumbY = std::clamp(fillY, track.getY() + 3.0f, track.getBottom() - 3.0f);
            g.setColour(juce::Colours::white);
            g.fillRoundedRectangle(track.getX() + 2.0f, thumbY - 3.0f, track.getWidth() - 4.0f, 6.0f, 3.0f);
        }

        // Title at top
        g.setColour(engaged ? col : colours::textPrimary);
        g.setFont(juce::Font(juce::FontOptions(13.5f, juce::Font::bold)));
        g.drawText(meta.name, rect.withTrimmedTop(8.0f).removeFromTop(20.0f), juce::Justification::centred);

        g.setColour(colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(10.0f)));
        g.drawText(meta.subtitle, rect.withTrimmedTop(24.0f).removeFromTop(16.0f), juce::Justification::centred);

        // Live value readout at bottom
        juce::String readout;
        if (i == 0)
            readout = std::abs(val) < 0.02f ? "OFF" : (val < 0.0f ? ("LPF " + juce::String(static_cast<int>(-val * 100.0f)) + "%") : ("HPF " + juce::String(static_cast<int>(val * 100.0f)) + "%"));
        else if (i == 1)
            readout = val < 0.02f ? "OFF" : (val < 0.25f ? "1/4" : (val < 0.5f ? "1/8" : (val < 0.75f ? "1/16" : "1/32")));
        else if (i == 4)
            readout = val < 0.05f ? "RUN" : ("BRAKE " + juce::String(static_cast<int>(val * 100.0f)) + "%");
        else
            readout = juce::String(static_cast<int>(val * 100.0f)) + "%";

        g.setColour(engaged ? juce::Colours::white : colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::bold)));
        g.drawText(readout, rect.withTrimmedBottom(8.0f).removeFromBottom(24.0f), juce::Justification::centred);

        g.setColour(engaged ? col : colours::border);
        g.drawRoundedRectangle(rect, 10.0f, engaged ? 2.0f : 1.0f);
    }
}

void PerformViewComponent::resized()
{
    auto area = getLocalBounds().reduced(12);

    auto topBar = area.removeFromTop(30);
    holdLatchButton_.setBounds(topBar.removeFromLeft(112));
    topBar.removeFromLeft(8);
    resetFxButton_.setBounds(topBar.removeFromLeft(82));
    topBar.removeFromLeft(8);
    resampleButton_.setBounds(topBar.removeFromLeft(120));
    topBar.removeFromLeft(14);
    resoLabel_.setBounds(topBar.removeFromLeft(74));
    topBar.removeFromLeft(4);
    resoSlider_.setBounds(topBar.removeFromLeft(130));

    // Quick pattern buttons on the right
    for (int i = static_cast<int>(rokaj::dsp::kNumPatterns) - 1; i >= 0; --i)
    {
        patternButtons_[static_cast<std::size_t>(i)].setBounds(topBar.removeFromRight(32));
        topBar.removeFromRight(3);
    }

    area.removeFromTop(12);
    stripsArea_ = area;
}

void PerformViewComponent::applyStripDrag(std::size_t idx, float yPos)
{
    const auto track = getStripBounds(idx).reduced(12.0f, 44.0f);
    const float norm = 1.0f - std::clamp((yPos - track.getY()) / std::max(1.0f, track.getHeight()), 0.0f, 1.0f);

    auto fx = processor_.getPerformFxCopy();
    switch (idx)
    {
        case 0:
            fx.filterAmount = (norm * 2.0f) - 1.0f;
            if (std::abs(fx.filterAmount) < 0.04f)
                fx.filterAmount = 0.0f;
            break;
        case 1:
            fx.stutterAmount = norm;
            break;
        case 2:
            fx.crushAmount = norm;
            break;
        case 3:
            fx.reverbAmount = norm;
            break;
        case 4:
            fx.tapeStopAmount = norm;
            break;
        default:
            break;
    }

    processor_.setPerformFx(fx);
    repaint();
}

void PerformViewComponent::resetAllFx()
{
    auto fx = processor_.getPerformFxCopy();
    fx.filterAmount = 0.0f;
    fx.stutterAmount = 0.0f;
    fx.crushAmount = 0.0f;
    fx.reverbAmount = 0.0f;
    fx.tapeStopAmount = 0.0f;
    processor_.setPerformFx(fx);
    repaint();
}

void PerformViewComponent::mouseDown(const juce::MouseEvent& event)
{
    activeDragStrip_ = getStripAtPosition(event.getPosition());
    if (activeDragStrip_ >= 0)
        applyStripDrag(static_cast<std::size_t>(activeDragStrip_), event.position.y);
}

void PerformViewComponent::mouseDrag(const juce::MouseEvent& event)
{
    if (activeDragStrip_ >= 0)
        applyStripDrag(static_cast<std::size_t>(activeDragStrip_), event.position.y);
}

void PerformViewComponent::mouseUp(const juce::MouseEvent&)
{
    if (activeDragStrip_ >= 0 && !latchMode_)
    {
        auto fx = processor_.getPerformFxCopy();
        switch (activeDragStrip_)
        {
            case 0: fx.filterAmount = 0.0f; break;
            case 1: fx.stutterAmount = 0.0f; break;
            case 2: fx.crushAmount = 0.0f; break;
            case 3: fx.reverbAmount = 0.0f; break;
            case 4: fx.tapeStopAmount = 0.0f; break;
            default: break;
        }
        processor_.setPerformFx(fx);
        repaint();
    }
    activeDragStrip_ = -1;
}

} // namespace rokaj::ui
