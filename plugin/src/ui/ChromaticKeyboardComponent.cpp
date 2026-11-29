#include "ChromaticKeyboardComponent.h"
#include "RokajLookAndFeel.h"

#include <array>

namespace rokaj::ui
{

namespace
{
// 3 full octaves: -12 .. +24 semitones (22 white keys, 15 black keys)
constexpr std::array<int, 22> kWhiteSemitones {
    -12, -10, -8, -7, -5, -3, -1,
      0,   2,  4,  5,  7,  9, 11,
     12,  14, 16, 17, 19, 21, 23,
     24
};

struct BlackKeyPos
{
    int semitone;
    float whiteSlotOffset;
};

constexpr std::array<BlackKeyPos, 15> kBlackKeys { {
    { -11, 0.64f }, { -9, 1.64f },
    { -6, 3.64f },  { -4, 4.64f },  { -2, 5.64f },
    { 1, 7.64f },   { 3, 8.64f },
    { 6, 10.64f },  { 8, 11.64f },  { 10, 12.64f },
    { 13, 14.64f }, { 15, 15.64f },
    { 18, 17.64f }, { 20, 18.64f }, { 22, 19.64f }
} };
} // namespace

ChromaticKeyboardComponent::ChromaticKeyboardComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
}

int ChromaticKeyboardComponent::getSemitoneAtPosition(juce::Point<int> pos) const noexcept
{
    const auto area = getLocalBounds().toFloat().reduced(1.0f);
    const float whiteW = area.getWidth() / static_cast<float>(kWhiteSemitones.size());
    const float blackH = area.getHeight() * 0.62f;
    const float blackW = whiteW * 0.66f;
    const auto p = pos.toFloat();

    for (const auto& bk : kBlackKeys)
    {
        const juce::Rectangle<float> r(area.getX() + bk.whiteSlotOffset * whiteW, area.getY(), blackW, blackH);
        if (r.contains(p))
            return bk.semitone;
    }

    for (std::size_t i = 0; i < kWhiteSemitones.size(); ++i)
    {
        const juce::Rectangle<float> r(area.getX() + static_cast<float>(i) * whiteW, area.getY(), whiteW, area.getHeight());
        if (r.contains(p))
            return kWhiteSemitones[i];
    }

    return 999;
}

void ChromaticKeyboardComponent::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced(1.0f);
    g.setColour(colours::bezelInner);
    g.fillRect(getLocalBounds());

    const float whiteW = area.getWidth() / static_cast<float>(kWhiteSemitones.size());
    const float blackH = area.getHeight() * 0.62f;
    const float blackW = whiteW * 0.66f;

    // Realistic ivory-shaded white keys matching Structure 2
    for (std::size_t i = 0; i < kWhiteSemitones.size(); ++i)
    {
        const int semi = kWhiteSemitones[i];
        const juce::Rectangle<float> r(
            area.getX() + static_cast<float>(i) * whiteW + 0.4f,
            area.getY(),
            whiteW - 0.8f,
            area.getHeight());

        const bool active = (semi == activeSemitone_);
        if (active)
        {
            const juce::ColourGradient grad(colours::accentBright, r.getX(), r.getY(), colours::accent, r.getX(), r.getBottom(), false);
            g.setGradientFill(grad);
        }
        else
        {
            const juce::Colour topCol = (semi == 0) ? juce::Colour(0xffe8eef6) : juce::Colour(0xffd7dce2);
            const juce::Colour botCol = (semi == 0) ? juce::Colour(0xffffffff) : juce::Colour(0xfff7f9fc);
            const juce::ColourGradient grad(topCol, r.getX(), r.getY(), botCol, r.getX(), r.getBottom(), false);
            g.setGradientFill(grad);
        }
        g.fillRoundedRectangle(r, 2.0f);

        // Top shadow underneath knob deck overhang
        g.setColour(juce::Colours::black.withAlpha(0.28f));
        g.fillRect(r.getX(), r.getY(), r.getWidth(), 4.0f);

        g.setColour(juce::Colour(0xff232830));
        g.drawRoundedRectangle(r, 2.0f, 0.8f);

        // Octave markers on C keys (1, 2, 3, 4) like Structure 2
        if (semi == -12 || semi == 0 || semi == 12 || semi == 24)
        {
            const int oct = (semi / 12) + 3;
            g.setColour(active ? colours::textDark : juce::Colour(0xff475569));
            g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
            g.drawText(
                semi == 0 ? "C3" : ("C" + juce::String(oct)),
                r.withTrimmedTop(r.getHeight() - 16.0f),
                juce::Justification::centred);
        }
    }

    // Glossy 3D beveled black keys
    for (const auto& bk : kBlackKeys)
    {
        const juce::Rectangle<float> r(area.getX() + bk.whiteSlotOffset * whiteW, area.getY(), blackW, blackH);
        const bool active = (bk.semitone == activeSemitone_);

        // Drop shadow
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRoundedRectangle(r.translated(1.5f, 2.0f), 2.0f);

        if (active)
        {
            g.setColour(colours::accentBright);
            g.fillRoundedRectangle(r, 2.0f);
        }
        else
        {
            const juce::ColourGradient grad(juce::Colour(0xff383f4a), r.getX(), r.getY(), juce::Colour(0xff0b0e12), r.getX(), r.getBottom(), false);
            g.setGradientFill(grad);
            g.fillRoundedRectangle(r, 2.0f);

            // Glossy front facet highlight
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.fillRect(r.getX() + 2.0f, r.getY() + 2.0f, r.getWidth() - 4.0f, r.getHeight() * 0.72f);
        }

        g.setColour(juce::Colour(0xff080a0d));
        g.drawRoundedRectangle(r, 2.0f, 0.9f);
    }
}

void ChromaticKeyboardComponent::triggerSemitone(int semitone)
{
    if (semitone < kMinSemitone || semitone > kMaxSemitone || semitone == activeSemitone_)
        return;

    releaseActiveSemitone();
    activeSemitone_ = semitone;
    processor_.triggerPadFromUi(processor_.getSelectedPad(), 0.95f, semitone, true);
    repaint();
}

void ChromaticKeyboardComponent::releaseActiveSemitone()
{
    if (activeSemitone_ >= kMinSemitone && activeSemitone_ <= kMaxSemitone)
    {
        processor_.releasePadFromUi(processor_.getSelectedPad(), activeSemitone_);
        activeSemitone_ = 999;
        repaint();
    }
}

void ChromaticKeyboardComponent::mouseDown(const juce::MouseEvent& event)
{
    triggerSemitone(getSemitoneAtPosition(event.getPosition()));
}

void ChromaticKeyboardComponent::mouseDrag(const juce::MouseEvent& event)
{
    const int semi = getSemitoneAtPosition(event.getPosition());
    if (semi != 999)
        triggerSemitone(semi);
}

void ChromaticKeyboardComponent::mouseUp(const juce::MouseEvent&)
{
    releaseActiveSemitone();
}

} // namespace rokaj::ui
