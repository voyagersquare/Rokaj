#pragma once

#include <algorithm>
#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>

namespace rokaj::ui
{

namespace colours
{
// Structure 2 inspired metallic hardware & steel-blue LCD palette
inline const juce::Colour chassisLight  { 0xffeef1f5 };
inline const juce::Colour chassisMid    { 0xffcfd5dd };
inline const juce::Colour chassisDark   { 0xff9fa7b3 };
inline const juce::Colour bezelOuter    { 0xff2b3038 };
inline const juce::Colour bezelInner    { 0xff11151b };

inline const juce::Colour bgDark        { 0xff171e27 };
inline const juce::Colour bgPanel       { 0xff24303e };
inline const juce::Colour bgCard        { 0xff2d3b4c };
inline const juce::Colour steelTop      { 0xff5a6f86 };
inline const juce::Colour steelBot      { 0xff3b4c5e };
inline const juce::Colour rackSilverTop { 0xffe6e9ee };
inline const juce::Colour rackSilverBot { 0xffbac0c9 };
inline const juce::Colour knobDeckTop   { 0xff161a20 };
inline const juce::Colour knobDeckBot   { 0xff2b313b };

inline const juce::Colour border        { 0xff3f4f63 };
inline const juce::Colour borderDark    { 0xff11161d };
inline const juce::Colour textPrimary   { 0xfff1f5f9 };
inline const juce::Colour textDark      { 0xff181c22 };
inline const juce::Colour textMuted     { 0xff9fb0c3 };

inline const juce::Colour accent        { 0xfff5a600 }; // Signature Structure 2 amber-gold
inline const juce::Colour accentBright  { 0xffffcb24 }; // Bright yellow-gold highlight
inline const juce::Colour accentCyan    { 0xff38bdf8 };
inline const juce::Colour accentGreen   { 0xff22c55e };
inline const juce::Colour accentRed     { 0xffef4444 };
inline const juce::Colour accentAmber   { 0xfff5b800 };
} // namespace colours

class RokajLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    RokajLookAndFeel()
    {
        setColour(juce::ResizableWindow::backgroundColourId, colours::bezelInner);
        setColour(juce::TextButton::buttonColourId, juce::Colour(0xff343c47));
        setColour(juce::TextButton::buttonOnColourId, colours::accent);
        setColour(juce::TextButton::textColourOffId, colours::textPrimary);
        setColour(juce::TextButton::textColourOnId, colours::textDark);
        setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xffdce0e6));
        setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff6b7380));
        setColour(juce::ComboBox::textColourId, colours::textDark);
        setColour(juce::ComboBox::arrowColourId, colours::textDark);
        setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff263140));
        setColour(juce::PopupMenu::textColourId, colours::textPrimary);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, colours::accent);
        setColour(juce::PopupMenu::highlightedTextColourId, colours::textDark);
        setColour(juce::Slider::textBoxTextColourId, colours::textPrimary);
        setColour(juce::Slider::textBoxOutlineColourId, colours::border);
        setColour(juce::Slider::textBoxBackgroundColourId, colours::bgDark);
        setColour(juce::Label::textColourId, colours::textPrimary);
        setColour(juce::ScrollBar::thumbColourId, colours::accent.withAlpha(0.85f));
        setColour(juce::ScrollBar::trackColourId, colours::bgDark);
    }

    void drawButtonBackground(
        juce::Graphics& g,
        juce::Button& button,
        const juce::Colour& backgroundColour,
        bool shouldDrawButtonAsHighlighted,
        bool shouldDrawButtonAsDown) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const bool isOn = button.getToggleState();

        juce::Colour topCol = backgroundColour.brighter(isOn ? 0.25f : 0.16f);
        juce::Colour botCol = backgroundColour.darker(isOn ? 0.15f : 0.22f);

        if (shouldDrawButtonAsDown)
        {
            topCol = backgroundColour.darker(0.15f);
            botCol = backgroundColour.brighter(0.05f);
        }
        else if (shouldDrawButtonAsHighlighted)
        {
            topCol = topCol.brighter(0.12f);
            botCol = botCol.brighter(0.08f);
        }

        const juce::ColourGradient grad(topCol, bounds.getX(), bounds.getY(), botCol, bounds.getX(), bounds.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(bounds, 4.0f);

        // Top metallic specular sheen
        g.setColour(juce::Colours::white.withAlpha(isOn ? 0.35f : 0.14f));
        g.drawHorizontalLine(static_cast<int>(bounds.getY() + 1.0f), bounds.getX() + 3.0f, bounds.getRight() - 3.0f);

        g.setColour(isOn ? backgroundColour.darker(0.45f) : colours::borderDark);
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
    }

    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override
    {
        return juce::Font(juce::FontOptions(std::clamp(static_cast<float>(buttonHeight) * 0.50f, 11.5f, 14.5f), juce::Font::bold));
    }

    juce::Font getComboBoxFont(juce::ComboBox& box) override
    {
        return juce::Font(juce::FontOptions(std::clamp(static_cast<float>(box.getHeight()) * 0.50f, 12.0f, 14.0f), juce::Font::bold));
    }

    juce::Font getPopupMenuFont() override
    {
        return juce::Font(juce::FontOptions(14.5f));
    }

    void drawComboBox(
        juce::Graphics& g,
        int width,
        int height,
        bool /*isButtonDown*/,
        int /*buttonX*/,
        int /*buttonY*/,
        int /*buttonW*/,
        int /*buttonH*/,
        juce::ComboBox& box) override
    {
        const auto bounds = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);
        g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle(bounds, 4.0f);
        g.setColour(box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

        // Compact sleek arrow zone (18 px) so ComboBox labels have maximum readable room
        const float arrowZoneX = static_cast<float>(width) - 18.0f;
        const float cx = arrowZoneX + 9.0f;
        const float cy = static_cast<float>(height) * 0.5f;
        juce::Path p;
        p.startNewSubPath(cx - 3.6f, cy - 1.8f);
        p.lineTo(cx, cy + 2.4f);
        p.lineTo(cx + 3.6f, cy - 1.8f);
        g.setColour(box.findColour(juce::ComboBox::arrowColourId).withAlpha(box.isEnabled() ? 0.9f : 0.35f));
        g.strokePath(p, juce::PathStrokeType(1.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    }

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds(5, 1, std::max(8, box.getWidth() - 22), box.getHeight() - 2);
        label.setFont(getComboBoxFont(box));
        label.setMinimumHorizontalScale(0.75f);
    }

    void drawButtonText(
        juce::Graphics& g,
        juce::TextButton& button,
        bool /*shouldDrawButtonAsHighlighted*/,
        bool /*shouldDrawButtonAsDown*/) override
    {
        auto font = getTextButtonFont(button, button.getHeight());
        g.setFont(font);

        const auto bg = button.findColour(button.getToggleState()
            ? juce::TextButton::buttonOnColourId
            : juce::TextButton::buttonColourId);

        // Automatically ensure dark text on bright amber/silver buttons, light text on dark buttons
        const bool brightBg = (bg.getPerceivedBrightness() > 0.60f);
        const auto textCol = brightBg ? colours::textDark : colours::textPrimary;

        g.setColour(textCol.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.45f));
        const int yIndent = juce::jmin(3, button.proportionOfHeight(0.20f));
        g.drawFittedText(
            button.getButtonText(),
            3,
            yIndent,
            button.getWidth() - 6,
            button.getHeight() - yIndent * 2,
            juce::Justification::centred,
            1,
            0.80f);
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
            static_cast<float>(height)).reduced(3.0f);

        const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const float cx = bounds.getCentreX();
        const float cy = bounds.getCentreY();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

        const auto haloCol = slider.findColour(juce::Slider::rotarySliderFillColourId).isOpaque()
            ? slider.findColour(juce::Slider::rotarySliderFillColourId)
            : colours::accentBright;

        // Deep recessed socket well
        const float wellR = radius;
        g.setColour(juce::Colour(0xff090c10));
        g.fillEllipse(cx - wellR, cy - wellR, wellR * 2.0f, wellR * 2.0f);
        g.setColour(juce::Colour(0xff3a424d));
        g.drawEllipse(cx - wellR, cy - wellR, wellR * 2.0f, wellR * 2.0f, 1.0f);

        // Background track ring
        const float arcR = radius - 3.5f;
        juce::Path bgArc;
        bgArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xff232932));
        g.strokePath(bgArc, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Glowing Structure 2 LED halo arc (soft outer bloom + crisp bright inner core)
        if (sliderPos > 0.005f)
        {
            juce::Path valArc;
            valArc.addCentredArc(cx, cy, arcR, arcR, 0.0f, rotaryStartAngle, angle, true);
            g.setColour(haloCol.withAlpha(0.28f));
            g.strokePath(valArc, juce::PathStrokeType(7.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(haloCol);
            g.strokePath(valArc, juce::PathStrokeType(3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Metallic anodized dark knob body with top light sheen
        const float capR = radius * 0.70f;
        const juce::ColourGradient capGrad(
            juce::Colour(0xff525a66), cx - capR * 0.35f, cy - capR * 0.65f,
            juce::Colour(0xff14181e), cx + capR * 0.35f, cy + capR * 0.75f,
            true);
        g.setGradientFill(capGrad);
        g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

        // Inner bevel rim
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.drawEllipse(cx - capR + 0.5f, cy - capR + 0.5f, (capR - 0.5f) * 2.0f, (capR - 0.5f) * 2.0f, 1.0f);

        // Pointer notch
        juce::Path pointer;
        pointer.addRoundedRectangle(-1.6f, -capR + 2.5f, 3.2f, capR * 0.48f, 1.4f);
        g.setColour(haloCol.brighter(0.35f));
        g.fillPath(pointer, juce::AffineTransform::rotation(angle).translated(cx, cy));
    }

    void drawLinearSlider(
        juce::Graphics& g,
        int x,
        int y,
        int width,
        int height,
        float sliderPos,
        float minSliderPos,
        float maxSliderPos,
        juce::Slider::SliderStyle style,
        juce::Slider& slider) override
    {
        if (style == juce::Slider::LinearBar)
        {
            auto b = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height));
            g.setColour(colours::bgDark);
            g.fillRoundedRectangle(b, 4.0f);
            g.setColour(colours::accent.withAlpha(0.35f));
            g.fillRoundedRectangle(b.withWidth(std::max(0.0f, sliderPos - static_cast<float>(x))), 4.0f);
            g.setColour(colours::border);
            g.drawRoundedRectangle(b.reduced(0.5f), 4.0f, 1.0f);
            return;
        }

        if (style == juce::Slider::LinearHorizontal)
        {
            const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
            const float trackX = static_cast<float>(x) + 4.0f;
            const float trackW = std::max(8.0f, static_cast<float>(width) - 8.0f);

            // Subtle ruler ticks like Structure 2 rack sliders
            g.setColour(juce::Colour(0xff6b7280).withAlpha(0.45f));
            for (int t = 0; t <= 10; ++t)
            {
                const float tx = trackX + (static_cast<float>(t) / 10.0f) * trackW;
                g.drawVerticalLine(static_cast<int>(tx), cy - 6.0f, cy + 6.0f);
            }

            // Recessed groove
            g.setColour(juce::Colour(0xff14181f));
            g.fillRoundedRectangle(trackX, cy - 2.0f, trackW, 4.0f, 2.0f);

            const auto fillCol = slider.findColour(juce::Slider::trackColourId).isOpaque()
                ? slider.findColour(juce::Slider::trackColourId)
                : colours::accent;
            const float clampedThumbX = juce::jlimit(trackX, trackX + trackW, sliderPos);
            g.setColour(fillCol);
            g.fillRoundedRectangle(trackX, cy - 1.5f, clampedThumbX - trackX, 3.0f, 1.5f);

            // Brushed silver fader cap
            const juce::Rectangle<float> cap(clampedThumbX - 5.5f, cy - 7.5f, 11.0f, 15.0f);
            const juce::ColourGradient capGrad(colours::chassisLight, cap.getX(), cap.getY(), colours::chassisDark, cap.getX(), cap.getBottom(), false);
            g.setGradientFill(capGrad);
            g.fillRoundedRectangle(cap, 2.5f);
            g.setColour(colours::borderDark);
            g.drawRoundedRectangle(cap, 2.5f, 1.0f);
            g.drawVerticalLine(static_cast<int>(cap.getCentreX()), cap.getY() + 3.0f, cap.getBottom() - 3.0f);
            return;
        }

        LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
    }

    void drawMenuBarBackground(juce::Graphics& g, int width, int height, bool, juce::MenuBarComponent&) override
    {
        const juce::ColourGradient grad(juce::Colour(0xff202630), 0.0f, 0.0f, juce::Colour(0xff151a22), 0.0f, static_cast<float>(height), false);
        g.setGradientFill(grad);
        g.fillRect(0, 0, width, height);
        g.setColour(colours::borderDark);
        g.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));
    }

    juce::Font getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&) override
    {
        return juce::Font(juce::FontOptions(13.5f, juce::Font::bold));
    }

    void drawMenuBarItem(
        juce::Graphics& g,
        int width,
        int height,
        int itemIndex,
        const juce::String& itemText,
        bool isMouseOverItem,
        bool isMenuOpen,
        bool,
        juce::MenuBarComponent& menuBar) override
    {
        if (isMouseOverItem || isMenuOpen)
        {
            g.setColour(isMenuOpen ? colours::accent : juce::Colour(0xff2f3a4a));
            g.fillRoundedRectangle(2.0f, 2.0f, static_cast<float>(width) - 4.0f, static_cast<float>(height) - 4.0f, 3.0f);
        }

        g.setColour(isMenuOpen ? colours::textDark : colours::textPrimary);
        g.setFont(getMenuBarFont(menuBar, itemIndex, itemText));
        g.drawFittedText(itemText, 0, 0, width, height, juce::Justification::centred, 1);
    }

    void setTitleBarWordmark(juce::Image wordmark)
    {
        titleBarWordmark_ = std::move(wordmark);
    }

    void drawDocumentWindowTitleBar(
        juce::DocumentWindow& window,
        juce::Graphics& g,
        int w,
        int h,
        int titleSpaceX,
        int titleSpaceW,
        const juce::Image* icon,
        bool drawTitleTextOnLeft) override
    {
        if (w * h == 0)
            return;

        const bool isActive = window.isActiveWindow();
        const juce::ColourGradient barGrad(
            isActive ? juce::Colour(0xff232a36) : juce::Colour(0xff1b212b), 0.0f, 0.0f,
            isActive ? juce::Colour(0xff151a23) : juce::Colour(0xff12161d), 0.0f, static_cast<float>(h),
            false);
        g.setGradientFill(barGrad);
        g.fillRect(0, 0, w, h);

        g.setColour(colours::borderDark);
        g.drawHorizontalLine(h - 1, 0.0f, static_cast<float>(w));

        // Crisp circular ROKAJ icon in the top-left corner of the window
        int iconRight = 8;
        if (icon != nullptr && icon->isValid())
        {
            const float iconSize = std::max(16.0f, static_cast<float>(h) - 6.0f);
            const juce::Rectangle<float> iconRect(8.0f, (static_cast<float>(h) - iconSize) * 0.5f, iconSize, iconSize);
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g.drawImage(*icon, iconRect, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
            iconRight = static_cast<int>(iconRect.getRight()) + 8;
        }

        const int contentLeft = std::max(titleSpaceX, iconRight);
        const int contentRight = std::min(w - 8, titleSpaceX + titleSpaceW);
        const int contentW = std::max(0, contentRight - contentLeft);

        // Use the extracted ROKAJ comic wordmark as the main window title
        if (window.getName() == "Rokaj" && titleBarWordmark_.isValid() && contentW > 20)
        {
            const float targetH = std::max(16.0f, static_cast<float>(h) - 4.0f);
            const float aspect = static_cast<float>(titleBarWordmark_.getWidth())
                / std::max(1.0f, static_cast<float>(titleBarWordmark_.getHeight()));
            const float targetW = std::min(static_cast<float>(contentW), targetH * aspect);
            const float x = drawTitleTextOnLeft
                ? static_cast<float>(contentLeft)
                : (static_cast<float>(w) - targetW) * 0.5f;
            const float y = (static_cast<float>(h) - targetH) * 0.5f;
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g.drawImage(
                titleBarWordmark_,
                juce::Rectangle<float>(x, y, targetW, targetH),
                juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
            return;
        }

        // Fallback text title for secondary dialogs (Audio Settings, MIDI Settings, Export, etc.)
        g.setColour(colours::textPrimary.withAlpha(isActive ? 0.95f : 0.65f));
        g.setFont(juce::Font(juce::FontOptions(static_cast<float>(h) * 0.56f, juce::Font::bold)));
        g.drawFittedText(
            window.getName(),
            contentLeft,
            0,
            contentW,
            h,
            drawTitleTextOnLeft ? juce::Justification::centredLeft : juce::Justification::centred,
            1);
    }

private:
    juce::Image titleBarWordmark_;
};

} // namespace rokaj::ui
