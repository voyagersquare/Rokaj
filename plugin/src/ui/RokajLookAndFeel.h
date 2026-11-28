#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace rokaj::ui
{

namespace colours
{
inline const juce::Colour bgDark      { 0xff0d1117 };
inline const juce::Colour bgPanel     { 0xff161b22 };
inline const juce::Colour bgCard      { 0xff1f2633 };
inline const juce::Colour border      { 0xff2f3a4c };
inline const juce::Colour textPrimary { 0xfff0f6fc };
inline const juce::Colour textMuted   { 0xff8b949e };
inline const juce::Colour accent      { 0xfff97316 };
inline const juce::Colour accentCyan  { 0xff06b6d4 };
inline const juce::Colour accentGreen { 0xff10b981 };
inline const juce::Colour accentRed   { 0xffef4444 };
inline const juce::Colour accentAmber { 0xfff59e0b };
} // namespace colours

class RokajLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    RokajLookAndFeel()
    {
        setColour(juce::ResizableWindow::backgroundColourId, colours::bgDark);
        setColour(juce::TextButton::buttonColourId, colours::bgCard);
        setColour(juce::TextButton::buttonOnColourId, colours::accent);
        setColour(juce::TextButton::textColourOffId, colours::textPrimary);
        setColour(juce::TextButton::textColourOnId, juce::Colours::white);
        setColour(juce::ComboBox::backgroundColourId, colours::bgCard);
        setColour(juce::ComboBox::outlineColourId, colours::border);
        setColour(juce::ComboBox::textColourId, colours::textPrimary);
        setColour(juce::PopupMenu::backgroundColourId, colours::bgPanel);
        setColour(juce::PopupMenu::textColourId, colours::textPrimary);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, colours::accent);
        setColour(juce::Slider::textBoxTextColourId, colours::textPrimary);
        setColour(juce::Slider::textBoxOutlineColourId, colours::border);
        setColour(juce::Slider::textBoxBackgroundColourId, colours::bgDark);
        setColour(juce::Label::textColourId, colours::textPrimary);
    }

    void drawButtonBackground(
        juce::Graphics& g,
        juce::Button& button,
        const juce::Colour& backgroundColour,
        bool shouldDrawButtonAsHighlighted,
        bool shouldDrawButtonAsDown) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        auto col = backgroundColour;
        if (shouldDrawButtonAsDown)
            col = col.brighter(0.2f);
        else if (shouldDrawButtonAsHighlighted)
            col = col.brighter(0.1f);

        g.setColour(col);
        g.fillRoundedRectangle(bounds, 6.0f);

        g.setColour(button.getToggleState() ? col.brighter(0.35f) : colours::border);
        g.drawRoundedRectangle(bounds, 6.0f, 1.0f);
    }

    void drawRotarySlider(
        juce::Graphics& g,
        int x,
        int y,
        int width,
        int height,
        float sliderPos,
        float rotaryStartAngle,
        float rotaryEndAngle,
        juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float>(
            static_cast<float>(x),
            static_cast<float>(y),
            static_cast<float>(width),
            static_cast<float>(height)).reduced(4.0f);

        const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const float cx = bounds.getCentreX();
        const float cy = bounds.getCentreY();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

        // Background track arc
        juce::Path bgArc;
        bgArc.addCentredArc(cx, cy, radius - 2.0f, radius - 2.0f, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(colours::border);
        g.strokePath(bgArc, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Active value arc
        const auto accentCol = slider.findColour(juce::Slider::rotarySliderFillColourId).isOpaque()
            ? slider.findColour(juce::Slider::rotarySliderFillColourId)
            : colours::accent;

        juce::Path valArc;
        valArc.addCentredArc(cx, cy, radius - 2.0f, radius - 2.0f, 0.0f, rotaryStartAngle, angle, true);
        g.setColour(accentCol);
        g.strokePath(valArc, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Inner dial body
        const float dialR = radius * 0.72f;
        g.setColour(colours::bgCard);
        g.fillEllipse(cx - dialR, cy - dialR, dialR * 2.0f, dialR * 2.0f);
        g.setColour(colours::border.brighter(0.15f));
        g.drawEllipse(cx - dialR, cy - dialR, dialR * 2.0f, dialR * 2.0f, 1.0f);

        // Pointer tick
        juce::Path pointer;
        pointer.addRoundedRectangle(-1.5f, -dialR + 2.0f, 3.0f, dialR * 0.45f, 1.2f);
        g.setColour(colours::textPrimary);
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(cx, cy));
    }
};

} // namespace rokaj::ui
