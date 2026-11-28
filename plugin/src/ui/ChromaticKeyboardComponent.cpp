#include "ChromaticKeyboardComponent.h"
#include "RokajLookAndFeel.h"

#include <array>

namespace rokaj::ui
{

namespace
{
constexpr std::array<int, 15> kWhiteSemitones {
    -12, -10, -8, -7, -5, -3, -1, 0, 2, 4, 5, 7, 9, 11, 12
};

struct BlackKeyPos
{
    int semitone;
    float whiteSlotOffset; // position in white-key units from left
};

constexpr std::array<BlackKeyPos, 10> kBlackKeys { {
    { -11, 0.65f }, { -9, 1.65f },
    { -6, 3.65f },  { -4, 4.65f }, { -2, 5.65f },
    { 1, 7.65f },   { 3, 8.65f },
    { 6, 10.65f },  { 8, 11.65f }, { 10, 12.65f }
} };
} // namespace

ChromaticKeyboardComponent::ChromaticKeyboardComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
}

bool ChromaticKeyboardComponent::isBlackKey(int semitone) noexcept
{
    const int mod = ((semitone % 12) + 12) % 12;
    return mod == 1 || mod == 3 || mod == 6 || mod == 8 || mod == 10;
}

int ChromaticKeyboardComponent::getSemitoneAtPosition(juce::Point<int> pos) const noexcept
{
    const auto area = getLocalBounds().toFloat().reduced(2.0f);
    const float whiteW = area.getWidth() / static_cast<float>(kWhiteSemitones.size());
    const float blackH = area.getHeight() * 0.60f;
    const float blackW = whiteW * 0.64f;
    const auto p = pos.toFloat();

    // Check black keys first (on top)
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
    const auto area = getLocalBounds().toFloat().reduced(2.0f);
    const float whiteW = area.getWidth() / static_cast<float>(kWhiteSemitones.size());
    const float blackH = area.getHeight() * 0.60f;
    const float blackW = whiteW * 0.64f;

    // White keys
    for (std::size_t i = 0; i < kWhiteSemitones.size(); ++i)
    {
        const int semi = kWhiteSemitones[i];
        const juce::Rectangle<float> r(
            area.getX() + static_cast<float>(i) * whiteW + 0.5f,
            area.getY(),
            whiteW - 1.0f,
            area.getHeight());

        const bool active = (semi == activeSemitone_);
        const bool isRoot = (semi == 0);
        g.setColour(active ? colours::accent : (isRoot ? juce::Colour(0xffe2e8f0) : juce::Colour(0xffcbd5e1)));
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(colours::bgDark);
        g.drawRoundedRectangle(r, 3.0f, 1.0f);

        if (isRoot || semi == -12 || semi == 12)
        {
            g.setColour(active ? juce::Colours::white : colours::bgDark);
            g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
            const juce::String lbl = (semi == 0) ? "C0" : (semi < 0 ? "-12" : "+12");
            g.drawText(lbl, r.withTrimmedTop(r.getHeight() - 16.0f), juce::Justification::centred);
        }
    }

    // Black keys
    for (const auto& bk : kBlackKeys)
    {
        const juce::Rectangle<float> r(area.getX() + bk.whiteSlotOffset * whiteW, area.getY(), blackW, blackH);
        const bool active = (bk.semitone == activeSemitone_);
        g.setColour(active ? colours::accentCyan : juce::Colour(0xff111827));
        g.fillRoundedRectangle(r, 3.0f);
        g.setColour(colours::border);
        g.drawRoundedRectangle(r, 3.0f, 1.0f);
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
