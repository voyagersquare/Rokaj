#include "ArpexEditorComponent.h"

#include "rokaj/dsp/ArpexPresets.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace rokaj::ui
{

namespace
{

const juce::Colour kSynthBg        { 0xff0d1118 };
const juce::Colour kSynthPanelBg   { 0xff141b26 };
const juce::Colour kSynthPanelTop  { 0xff1d2736 };
const juce::Colour kSynthLcdBg     { 0xff081320 };
const juce::Colour kSynthCyan      { 0xff38bdf8 };
const juce::Colour kSynthViolet    { 0xffa855f7 };
const juce::Colour kSynthAmber     { 0xfff5a600 };
const juce::Colour kSynthEmerald   { 0xff22c55e };
const juce::Colour kSynthCoral     { 0xfff97316 };
const juce::Colour kSynthBorder    { 0xff2c3a4f };

void styleComboDark(juce::ComboBox& box)
{
    box.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff0b131e));
    box.setColour(juce::ComboBox::outlineColourId, kSynthBorder);
    box.setColour(juce::ComboBox::textColourId, colours::textPrimary);
    box.setColour(juce::ComboBox::arrowColourId, kSynthCyan);
}

void styleTogglePill(juce::TextButton& btn, juce::Colour onCol)
{
    btn.setClickingTogglesState(true);
    btn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e2736));
    btn.setColour(juce::TextButton::buttonOnColourId, onCol);
    btn.setColour(juce::TextButton::textColourOffId, colours::textMuted);
    btn.setColour(juce::TextButton::textColourOnId, colours::textDark);
}

void populateWaveCombo(juce::ComboBox& box)
{
    box.clear(juce::dontSendNotification);
    for (int i = 0; i <= static_cast<int>(rokaj::dsp::ArpexOscWave::AcidSaw); ++i)
    {
        box.addItem(
            rokaj::dsp::getArpexOscWaveName(static_cast<rokaj::dsp::ArpexOscWave>(i)),
            i + 1);
    }
}

} // namespace

// =============================================================================
// Interactive 16/32-Step Arpeggiator Grid (Nexus-inspired multi-lane editor)
// =============================================================================
class ArpexEditorComponent::ArpStepGrid final : public juce::Component
{
public:
    ArpStepGrid(rokaj::dsp::ArpexParams& paramsRef, std::function<void()> onChanged)
        : params_(paramsRef)
        , onChanged_(std::move(onChanged))
    {
    }

    void setPage(int page) noexcept
    {
        page_ = std::clamp(page, 0, 1);
        repaint();
    }

    void setPlayheadStep(int step) noexcept
    {
        if (playheadStep_ != step)
        {
            playheadStep_ = step;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds();
        g.setColour(juce::Colour(0xff090e16));
        g.fillRoundedRectangle(bounds.toFloat(), 6.0f);
        g.setColour(kSynthBorder);
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), 6.0f, 1.0f);

        const auto layout = computeLayout();
        const int baseStep = page_ * 16;
        const int activeLen = std::clamp(params_.arp.length, 1, static_cast<int>(rokaj::dsp::kArpexMaxSteps));

        // Left lane labels
        static constexpr std::array<const char*, 7> kLaneLabels {
            "STEP", "VEL", "GATE", "OCT", "SEMI", "TIE", "SLIDE"
        };
        static const std::array<juce::Colour, 7> kLaneCols {
            kSynthCyan, kSynthAmber, kSynthViolet, juce::Colour(0xff60a5fa), juce::Colour(0xfff472b6), kSynthEmerald, kSynthCoral
        };

        g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::bold)));
        for (int r = 0; r < 7; ++r)
        {
            const auto lr = juce::Rectangle<int>(bounds.getX() + 4, layout.rowY[static_cast<std::size_t>(r)], layout.labelW - 8, layout.rowH[static_cast<std::size_t>(r)]);
            g.setColour(kLaneCols[static_cast<std::size_t>(r)].withAlpha(0.88f));
            g.drawText(kLaneLabels[static_cast<std::size_t>(r)], lr, juce::Justification::centredRight);
        }

        // 16 step columns
        for (int c = 0; c < 16; ++c)
        {
            const int stepIdx = baseStep + c;
            const bool inRange = (stepIdx < activeLen);
            const auto& step = params_.arp.steps[static_cast<std::size_t>(stepIdx)];
            const bool isPlayhead = (playheadStep_ == stepIdx && params_.arp.enabled);
            const int x = layout.colX(c);
            const int w = layout.colW(c);

            // Alternating 4-step beat shading
            const bool beatGroupAlt = ((c / 4) % 2) == 1;
            const juce::Rectangle<float> colBg(static_cast<float>(x), static_cast<float>(bounds.getY() + 3), static_cast<float>(w), static_cast<float>(bounds.getHeight() - 6));
            g.setColour(beatGroupAlt ? juce::Colour(0xff101826) : juce::Colour(0xff0d131e));
            g.fillRoundedRectangle(colBg, 3.0f);

            if (isPlayhead)
            {
                g.setColour(kSynthCyan.withAlpha(0.14f));
                g.fillRoundedRectangle(colBg, 3.0f);
                g.setColour(kSynthCyan.withAlpha(0.65f));
                g.drawRoundedRectangle(colBg.reduced(0.5f), 3.0f, 1.2f);
            }

            const float alphaMult = inRange ? (step.active ? 1.0f : 0.34f) : 0.14f;

            // Row 0: STEP LED & Number
            {
                const auto r = layout.cell(0, c).toFloat().reduced(2.0f, 2.0f);
                juce::Colour fill = step.active && inRange ? kSynthCyan.withAlpha(0.24f) : juce::Colour(0xff161f2e);
                if (isPlayhead)
                    fill = kSynthAmber;
                g.setColour(fill.withMultipliedAlpha(inRange ? 1.0f : 0.35f));
                g.fillRoundedRectangle(r, 3.0f);

                g.setColour((isPlayhead ? colours::textDark : (step.active && inRange ? kSynthCyan.brighter(0.2f) : colours::textMuted))
                    .withMultipliedAlpha(inRange ? 1.0f : 0.35f));
                g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
                g.drawText(juce::String(stepIdx + 1), r, juce::Justification::centred);
            }

            // Row 1: VELOCITY vertical bar
            {
                const auto r = layout.cell(1, c).toFloat().reduced(3.0f, 2.0f);
                g.setColour(juce::Colour(0xff141d2b));
                g.fillRoundedRectangle(r, 2.5f);

                const float barH = std::max(3.0f, r.getHeight() * std::clamp(step.velocity, 0.1f, 1.0f));
                const auto fillR = r.withTop(r.getBottom() - barH);
                const juce::Colour barCol = isPlayhead ? kSynthCyan.brighter(0.2f) : kSynthAmber;
                g.setColour(barCol.withMultipliedAlpha(alphaMult * 0.92f));
                g.fillRoundedRectangle(fillR, 2.5f);

                g.setColour(kSynthBorder.withAlpha(0.55f));
                g.drawRoundedRectangle(r, 2.5f, 0.8f);
            }

            // Row 2: GATE vertical bar
            {
                const auto r = layout.cell(2, c).toFloat().reduced(3.0f, 2.0f);
                g.setColour(juce::Colour(0xff141d2b));
                g.fillRoundedRectangle(r, 2.5f);

                const float gateVal = step.tie ? 1.0f : std::clamp(step.gate, 0.1f, 1.0f);
                const float barH = std::max(3.0f, r.getHeight() * gateVal);
                const auto fillR = r.withTop(r.getBottom() - barH);
                const juce::Colour barCol = step.tie ? kSynthEmerald : kSynthViolet;
                g.setColour(barCol.withMultipliedAlpha(alphaMult * 0.90f));
                g.fillRoundedRectangle(fillR, 2.5f);

                g.setColour(kSynthBorder.withAlpha(0.55f));
                g.drawRoundedRectangle(r, 2.5f, 0.8f);
            }

            // Row 3: OCTAVE pill (-2..+2)
            {
                const auto r = layout.cell(3, c).toFloat().reduced(2.0f, 2.0f);
                const bool nonZero = (step.octaveOffset != 0);
                g.setColour((nonZero ? juce::Colour(0xff1d385c) : juce::Colour(0xff141c28)).withMultipliedAlpha(inRange ? 1.0f : 0.35f));
                g.fillRoundedRectangle(r, 3.0f);
                g.setColour((nonZero ? juce::Colour(0xff60a5fa) : colours::textMuted).withMultipliedAlpha(alphaMult));
                g.setFont(juce::Font(juce::FontOptions(11.0f, nonZero ? juce::Font::bold : juce::Font::plain)));
                const juce::String txt = step.octaveOffset > 0 ? ("+" + juce::String(step.octaveOffset)) : juce::String(step.octaveOffset);
                g.drawText(txt, r, juce::Justification::centred);
            }

            // Row 4: SEMITONE pill (-12..+12)
            {
                const auto r = layout.cell(4, c).toFloat().reduced(2.0f, 2.0f);
                const bool nonZero = (step.semitoneOffset != 0);
                g.setColour((nonZero ? juce::Colour(0xff3e1f3a) : juce::Colour(0xff141c28)).withMultipliedAlpha(inRange ? 1.0f : 0.35f));
                g.fillRoundedRectangle(r, 3.0f);
                g.setColour((nonZero ? juce::Colour(0xfff472b6) : colours::textMuted).withMultipliedAlpha(alphaMult));
                g.setFont(juce::Font(juce::FontOptions(11.0f, nonZero ? juce::Font::bold : juce::Font::plain)));
                const juce::String txt = step.semitoneOffset > 0 ? ("+" + juce::String(step.semitoneOffset)) : juce::String(step.semitoneOffset);
                g.drawText(txt, r, juce::Justification::centred);
            }

            // Row 5: TIE legato pill
            {
                const auto r = layout.cell(5, c).toFloat().reduced(2.0f, 2.0f);
                g.setColour((step.tie && inRange ? kSynthEmerald.withAlpha(0.85f) : juce::Colour(0xff141c28)).withMultipliedAlpha(inRange ? 1.0f : 0.35f));
                g.fillRoundedRectangle(r, 3.0f);
                g.setColour((step.tie && inRange ? colours::textDark : colours::textMuted.withAlpha(0.55f)).withMultipliedAlpha(alphaMult));
                g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
                g.drawText(step.tie ? "TIE" : "-", r, juce::Justification::centred);
            }

            // Row 6: SLIDE portamento pill
            {
                const auto r = layout.cell(6, c).toFloat().reduced(2.0f, 2.0f);
                g.setColour((step.slide && inRange ? kSynthCoral.withAlpha(0.88f) : juce::Colour(0xff141c28)).withMultipliedAlpha(inRange ? 1.0f : 0.35f));
                g.fillRoundedRectangle(r, 3.0f);
                g.setColour((step.slide && inRange ? colours::textDark : colours::textMuted.withAlpha(0.55f)).withMultipliedAlpha(alphaMult));
                g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
                g.drawText(step.slide ? "SLD" : "-", r, juce::Justification::centred);
            }
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto hit = hitTestCell(e.getPosition());
        if (hit.col < 0 || hit.row < 0)
            return;

        const int stepIdx = page_ * 16 + hit.col;
        auto& step = params_.arp.steps[static_cast<std::size_t>(stepIdx)];

        dragRow_ = hit.row;
        dragStartCol_ = hit.col;
        dragStartY_ = e.y;
        dragStartSemi_ = step.semitoneOffset;

        switch (hit.row)
        {
            case 0: // Toggle active
                dragPaintValue_ = !step.active;
                step.active = dragPaintValue_;
                break;

            case 1: // Velocity bar
                applyVerticalBar(hit.row, hit.col, e.y);
                break;

            case 2: // Gate bar
                applyVerticalBar(hit.row, hit.col, e.y);
                break;

            case 3: // Octave cycle (+1 on left click, -1 on right click)
                if (e.mods.isRightButtonDown())
                    step.octaveOffset = (step.octaveOffset <= -2) ? 2 : (step.octaveOffset - 1);
                else
                    step.octaveOffset = (step.octaveOffset >= 2) ? -2 : (step.octaveOffset + 1);
                break;

            case 4: // Semitone drag (or right-click reset to 0)
                if (e.mods.isRightButtonDown())
                    step.semitoneOffset = 0;
                break;

            case 5: // Tie toggle
                dragPaintValue_ = !step.tie;
                step.tie = dragPaintValue_;
                break;

            case 6: // Slide toggle
                dragPaintValue_ = !step.slide;
                step.slide = dragPaintValue_;
                break;

            default:
                break;
        }

        notifyChanged();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragRow_ < 0)
            return;

        const auto layout = computeLayout();
        const int col = std::clamp(layout.colAtX(e.x), 0, 15);

        if (dragRow_ == 0)
        {
            params_.arp.steps[static_cast<std::size_t>(page_ * 16 + col)].active = dragPaintValue_;
            notifyChanged();
        }
        else if (dragRow_ == 1 || dragRow_ == 2)
        {
            applyVerticalBar(dragRow_, col, e.y);
            notifyChanged();
        }
        else if (dragRow_ == 4 && dragStartCol_ >= 0)
        {
            const int delta = (dragStartY_ - e.y) / 6;
            auto& step = params_.arp.steps[static_cast<std::size_t>(page_ * 16 + dragStartCol_)];
            step.semitoneOffset = std::clamp(dragStartSemi_ + delta, -12, 12);
            notifyChanged();
        }
        else if (dragRow_ == 5)
        {
            params_.arp.steps[static_cast<std::size_t>(page_ * 16 + col)].tie = dragPaintValue_;
            notifyChanged();
        }
        else if (dragRow_ == 6)
        {
            params_.arp.steps[static_cast<std::size_t>(page_ * 16 + col)].slide = dragPaintValue_;
            notifyChanged();
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const auto hit = hitTestCell(e.getPosition());
        if (hit.col < 0 || hit.row < 0)
            return;

        auto& step = params_.arp.steps[static_cast<std::size_t>(page_ * 16 + hit.col)];
        if (hit.row == 3)
        {
            step.octaveOffset = 0;
            notifyChanged();
        }
        else if (hit.row == 4)
        {
            step.semitoneOffset = 0;
            notifyChanged();
        }
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const auto hit = hitTestCell(e.getPosition());
        if (hit.col < 0 || hit.row < 0)
            return;

        auto& step = params_.arp.steps[static_cast<std::size_t>(page_ * 16 + hit.col)];
        const int dir = wheel.deltaY > 0.0f ? 1 : -1;
        if (hit.row == 3)
        {
            step.octaveOffset = std::clamp(step.octaveOffset + dir, -2, 2);
            notifyChanged();
        }
        else if (hit.row == 4)
        {
            step.semitoneOffset = std::clamp(step.semitoneOffset + dir, -12, 12);
            notifyChanged();
        }
        else if (hit.row == 1)
        {
            step.velocity = std::clamp(step.velocity + static_cast<float>(dir) * 0.08f, 0.1f, 1.0f);
            notifyChanged();
        }
        else if (hit.row == 2)
        {
            step.gate = std::clamp(step.gate + static_cast<float>(dir) * 0.08f, 0.1f, 1.0f);
            notifyChanged();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        dragRow_ = -1;
        dragStartCol_ = -1;
    }

private:
    struct GridLayout
    {
        int x0 = 0;
        int gridW = 100;
        int labelW = 48;
        std::array<int, 7> rowY {};
        std::array<int, 7> rowH {};

        [[nodiscard]] int colX(int c) const noexcept
        {
            return x0 + (c * gridW) / 16;
        }

        [[nodiscard]] int colW(int c) const noexcept
        {
            return colX(c + 1) - colX(c);
        }

        [[nodiscard]] int colAtX(int x) const noexcept
        {
            if (gridW <= 0) return 0;
            return ((x - x0) * 16) / gridW;
        }

        [[nodiscard]] juce::Rectangle<int> cell(int row, int col) const noexcept
        {
            return { colX(col), rowY[static_cast<std::size_t>(row)], colW(col), rowH[static_cast<std::size_t>(row)] };
        }
    };

    struct CellHit
    {
        int row = -1;
        int col = -1;
    };

    [[nodiscard]] GridLayout computeLayout() const noexcept
    {
        GridLayout l {};
        const auto b = getLocalBounds().reduced(4, 4);
        l.labelW = 48;
        l.x0 = b.getX() + l.labelW;
        l.gridW = std::max(64, b.getWidth() - l.labelW);

        // Weights: STEP(24), VEL(56), GATE(48), OCT(24), SEMI(24), TIE(22), SLIDE(22)
        constexpr std::array<int, 7> kWeights { 24, 56, 48, 24, 24, 22, 22 };
        constexpr int kSum = 24 + 56 + 48 + 24 + 24 + 22 + 22;

        int y = b.getY();
        for (std::size_t r = 0; r < 7; ++r)
        {
            l.rowY[r] = y;
            l.rowH[r] = (r == 6) ? (b.getBottom() - y) : (b.getHeight() * kWeights[r]) / kSum;
            y += l.rowH[r];
        }
        return l;
    }

    [[nodiscard]] CellHit hitTestCell(juce::Point<int> p) const noexcept
    {
        const auto l = computeLayout();
        if (p.x < l.x0 || p.x >= l.x0 + l.gridW)
            return {};

        const int col = std::clamp(l.colAtX(p.x), 0, 15);
        for (int r = 0; r < 7; ++r)
        {
            const int ry = l.rowY[static_cast<std::size_t>(r)];
            const int rh = l.rowH[static_cast<std::size_t>(r)];
            if (p.y >= ry && p.y < ry + rh)
                return { r, col };
        }
        return {};
    }

    void applyVerticalBar(int row, int col, int mouseY)
    {
        const auto l = computeLayout();
        const auto r = l.cell(row, col).toFloat().reduced(3.0f, 2.0f);
        const float norm = std::clamp((r.getBottom() - static_cast<float>(mouseY)) / std::max(1.0f, r.getHeight()), 0.1f, 1.0f);
        auto& step = params_.arp.steps[static_cast<std::size_t>(page_ * 16 + col)];
        if (row == 1)
            step.velocity = norm;
        else if (row == 2)
            step.gate = norm;
    }

    void notifyChanged()
    {
        repaint();
        if (onChanged_)
            onChanged_();
    }

    rokaj::dsp::ArpexParams& params_;
    std::function<void()> onChanged_;
    int page_ = 0;
    int playheadStep_ = -1;
    int dragRow_ = -1;
    int dragStartCol_ = -1;
    int dragStartY_ = 0;
    int dragStartSemi_ = 0;
    bool dragPaintValue_ = true;
};

// =============================================================================
// Compact 2-Octave Audition Mini-Keyboard (C3..B4)
// =============================================================================
class ArpexEditorComponent::MiniAuditionKeyboard final : public juce::Component
{
public:
    explicit MiniAuditionKeyboard(rokaj::host::ArpexAudioPlugin& plugin)
        : plugin_(plugin)
    {
    }

    ~MiniAuditionKeyboard() override
    {
        releaseCurrentKey();
    }

    void setHighlightMidiNote(int midiNote) noexcept
    {
        if (highlightNote_ != midiNote)
        {
            highlightNote_ = midiNote;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat().reduced(1.0f);
        constexpr int kNumWhite = 14; // 2 octaves: C3..B4
        const float whiteW = b.getWidth() / static_cast<float>(kNumWhite);

        static constexpr std::array<int, 14> kWhiteOffsets {
            0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23
        };

        // Draw white keys
        for (int i = 0; i < kNumWhite; ++i)
        {
            const int midi = kBaseMidi + kWhiteOffsets[static_cast<std::size_t>(i)];
            const juce::Rectangle<float> kr(b.getX() + static_cast<float>(i) * whiteW, b.getY(), whiteW - 1.0f, b.getHeight());
            const bool isPressed = (midi == activeMouseNote_);
            const bool isPlaying = (midi == highlightNote_);

            juce::Colour col = juce::Colour(0xffdce3ec);
            if (isPressed)
                col = kSynthCyan;
            else if (isPlaying)
                col = kSynthAmber.brighter(0.25f);

            g.setColour(col);
            g.fillRoundedRectangle(kr, 2.5f);
            g.setColour(juce::Colour(0xff1e293b));
            g.drawRoundedRectangle(kr, 2.5f, 0.9f);

            if (kWhiteOffsets[static_cast<std::size_t>(i)] % 12 == 0)
            {
                g.setColour(juce::Colour(0xff334155));
                g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
                const int oct = (midi / 12) - 1;
                g.drawText("C" + juce::String(oct), kr.withTop(kr.getBottom() - 14.0f), juce::Justification::centred);
            }
        }

        // Draw black keys
        static constexpr std::array<std::pair<int, int>, 10> kBlackSpecs {{
            { 0, 1 }, { 1, 3 }, { 3, 6 }, { 4, 8 }, { 5, 10 },
            { 7, 13 }, { 8, 15 }, { 10, 18 }, { 11, 20 }, { 12, 22 }
        }};

        const float blackW = whiteW * 0.62f;
        const float blackH = b.getHeight() * 0.60f;
        for (const auto& [whiteIdx, semi] : kBlackSpecs)
        {
            const int midi = kBaseMidi + semi;
            const float x = b.getX() + (static_cast<float>(whiteIdx) + 1.0f) * whiteW - blackW * 0.5f - 0.5f;
            const juce::Rectangle<float> kr(x, b.getY(), blackW, blackH);
            const bool isPressed = (midi == activeMouseNote_);
            const bool isPlaying = (midi == highlightNote_);

            juce::Colour col = juce::Colour(0xff121822);
            if (isPressed)
                col = kSynthCyan.darker(0.1f);
            else if (isPlaying)
                col = kSynthAmber;

            g.setColour(col);
            g.fillRoundedRectangle(kr, 2.0f);
            g.setColour(juce::Colour(0xff020617));
            g.drawRoundedRectangle(kr, 2.0f, 1.0f);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        pressKeyAt(e.getPosition());
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        pressKeyAt(e.getPosition());
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        releaseCurrentKey();
    }

private:
    static constexpr int kBaseMidi = 48; // C3

    [[nodiscard]] int hitTestKey(juce::Point<int> p) const noexcept
    {
        const auto b = getLocalBounds().toFloat().reduced(1.0f);
        if (!b.contains(p.toFloat()))
            return -1;

        constexpr int kNumWhite = 14;
        const float whiteW = b.getWidth() / static_cast<float>(kNumWhite);
        const float blackW = whiteW * 0.62f;
        const float blackH = b.getHeight() * 0.60f;

        static constexpr std::array<std::pair<int, int>, 10> kBlackSpecs {{
            { 0, 1 }, { 1, 3 }, { 3, 6 }, { 4, 8 }, { 5, 10 },
            { 7, 13 }, { 8, 15 }, { 10, 18 }, { 11, 20 }, { 12, 22 }
        }};

        if (static_cast<float>(p.y) <= b.getY() + blackH)
        {
            for (const auto& [whiteIdx, semi] : kBlackSpecs)
            {
                const float x = b.getX() + (static_cast<float>(whiteIdx) + 1.0f) * whiteW - blackW * 0.5f - 0.5f;
                if (static_cast<float>(p.x) >= x && static_cast<float>(p.x) <= x + blackW)
                    return kBaseMidi + semi;
            }
        }

        static constexpr std::array<int, 14> kWhiteOffsets {
            0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23
        };
        const int idx = std::clamp(static_cast<int>((static_cast<float>(p.x) - b.getX()) / whiteW), 0, kNumWhite - 1);
        return kBaseMidi + kWhiteOffsets[static_cast<std::size_t>(idx)];
    }

    void pressKeyAt(juce::Point<int> p)
    {
        const int note = hitTestKey(p);
        if (note < 0 || note == activeMouseNote_)
            return;

        releaseCurrentKey();
        activeMouseNote_ = note;
        plugin_.enqueueUiNote(true, note, 0.92f);
        repaint();
    }

    void releaseCurrentKey()
    {
        if (activeMouseNote_ >= 0)
        {
            plugin_.enqueueUiNote(false, activeMouseNote_, 0.0f);
            activeMouseNote_ = -1;
            repaint();
        }
    }

    rokaj::host::ArpexAudioPlugin& plugin_;
    int activeMouseNote_ = -1;
    int highlightNote_ = -1;
};

// =============================================================================
// Custom Floppy Disk Icon Button (Save User Preset)
// =============================================================================
class ArpexEditorComponent::FloppySaveButton final : public juce::Button
{
public:
    FloppySaveButton() : juce::Button("SaveUserPreset")
    {
        setTooltip("Save current sound as User Preset");
    }

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override
    {
        const auto b = getLocalBounds().toFloat().reduced(0.5f);
        const juce::Colour bgCol = shouldDrawButtonAsDown
            ? juce::Colour(0xff10263a)
            : (shouldDrawButtonAsHighlighted ? juce::Colour(0xff1c354c) : juce::Colour(0xff162231));
        const juce::Colour borderCol = shouldDrawButtonAsHighlighted ? kSynthCyan : kSynthCyan.withAlpha(0.55f);

        g.setColour(bgCol);
        g.fillRoundedRectangle(b, 4.0f);
        g.setColour(borderCol);
        g.drawRoundedRectangle(b, 4.0f, 1.1f);

        // Vector 3.5" floppy disk icon centered inside button
        const float side = std::min(b.getWidth(), b.getHeight()) * 0.64f;
        const float fx = b.getCentreX() - side * 0.5f;
        const float fy = b.getCentreY() - side * 0.5f;
        const float bevel = side * 0.22f;

        juce::Path diskBody;
        diskBody.startNewSubPath(fx, fy);
        diskBody.lineTo(fx + side - bevel, fy);
        diskBody.lineTo(fx + side, fy + bevel);
        diskBody.lineTo(fx + side, fy + side);
        diskBody.lineTo(fx, fy + side);
        diskBody.closeSubPath();

        const juce::Colour iconCol = shouldDrawButtonAsHighlighted ? kSynthCyan.brighter(0.25f) : kSynthCyan;
        g.setColour(iconCol.withAlpha(0.24f));
        g.fillPath(diskBody);
        g.setColour(iconCol);
        g.strokePath(diskBody, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

        // Top metallic shutter window
        const juce::Rectangle<float> shutter(fx + side * 0.20f, fy + 1.0f, side * 0.52f, side * 0.34f);
        g.setColour(colours::textPrimary.withAlpha(0.90f));
        g.fillRect(shutter);
        // Shutter slot
        g.setColour(bgCol);
        g.fillRect(shutter.getRight() - side * 0.16f, shutter.getY() + 1.5f, side * 0.10f, shutter.getHeight() - 3.0f);

        // Bottom write-label card with lines
        const juce::Rectangle<float> labelR(fx + side * 0.16f, fy + side * 0.54f, side * 0.68f, side * 0.40f);
        g.setColour(colours::textPrimary.withAlpha(0.92f));
        g.fillRoundedRectangle(labelR, 1.0f);
        g.setColour(kSynthLcdBg.withAlpha(0.65f));
        g.drawHorizontalLine(static_cast<int>(labelR.getY() + labelR.getHeight() * 0.38f), labelR.getX() + 2.0f, labelR.getRight() - 2.0f);
        g.drawHorizontalLine(static_cast<int>(labelR.getY() + labelR.getHeight() * 0.68f), labelR.getX() + 2.0f, labelR.getRight() - 2.0f);
    }
};

// =============================================================================
// ArpexEditorComponent Main Editor
// =============================================================================
ArpexEditorComponent::ArpexEditorComponent(rokaj::host::ArpexAudioPlugin& plugin)
    : juce::AudioProcessorEditor(&plugin)
    , plugin_(plugin)
{
    setLookAndFeel(&lookAndFeel_);

    // --- Header controls ---
    initSawBtn_.setTooltip("Load Default Sawtooth init preset");
    initSawBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e2736));
    initSawBtn_.onClick = [this] {
        plugin_.loadDefaultSawtooth();
        syncUiFromPlugin();
    };
    addAndMakeVisible(initSawBtn_);

    prevPresetBtn_.setTooltip("Previous Factory Preset");
    prevPresetBtn_.onClick = [this] {
        const int count = static_cast<int>(rokaj::dsp::getArpexFactoryPresetCount());
        if (count <= 0) return;
        const int cur = plugin_.getCurrentProgram();
        const int target = (cur < 0) ? (count - 1) : ((cur - 1 + count) % count);
        plugin_.loadFactoryPreset(static_cast<std::size_t>(target));
        syncUiFromPlugin();
    };
    nextPresetBtn_.setTooltip("Next Factory Preset");
    nextPresetBtn_.onClick = [this] {
        const int count = static_cast<int>(rokaj::dsp::getArpexFactoryPresetCount());
        if (count <= 0) return;
        const int cur = plugin_.getCurrentProgram();
        const int target = (cur < 0) ? 0 : ((cur + 1) % count);
        plugin_.loadFactoryPreset(static_cast<std::size_t>(target));
        syncUiFromPlugin();
    };
    addAndMakeVisible(prevPresetBtn_);
    addAndMakeVisible(nextPresetBtn_);

    presetMenuBtn_.setColour(juce::TextButton::buttonColourId, kSynthLcdBg);
    presetMenuBtn_.setColour(juce::TextButton::textColourOffId, kSynthCyan.brighter(0.25f));
    presetMenuBtn_.setTooltip("Browse Factory Presets & User Presets");
    presetMenuBtn_.onClick = [this] { showPresetPopupMenu(); };
    addAndMakeVisible(presetMenuBtn_);

    savePresetBtn_ = std::make_unique<FloppySaveButton>();
    savePresetBtn_->onClick = [this] {
        if (saveOverlayVisible_)
            closeSavePresetOverlay();
        else
            openSavePresetOverlay();
    };
    addAndMakeVisible(*savePresetBtn_);

    // Inline Save User Preset overlay (shown inside header when Floppy Disk icon is clicked)
    saveNameEditor_.setTextToShowWhenEmpty("Enter User Preset name...", colours::textMuted);
    saveNameEditor_.setColour(juce::TextEditor::backgroundColourId, kSynthLcdBg);
    saveNameEditor_.setColour(juce::TextEditor::outlineColourId, kSynthCyan);
    saveNameEditor_.setColour(juce::TextEditor::focusedOutlineColourId, kSynthAmber);
    saveNameEditor_.setColour(juce::TextEditor::textColourId, colours::textPrimary);
    saveNameEditor_.setFont(juce::Font(juce::FontOptions(13.5f, juce::Font::bold)));
    saveNameEditor_.onReturnKey = [this] { commitSaveUserPreset(); };
    saveNameEditor_.onEscapeKey = [this] { closeSavePresetOverlay(); };
    addChildComponent(saveNameEditor_);

    saveConfirmBtn_.setColour(juce::TextButton::buttonColourId, kSynthEmerald);
    saveConfirmBtn_.onClick = [this] { commitSaveUserPreset(); };
    addChildComponent(saveConfirmBtn_);

    saveCancelBtn_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff334155));
    saveCancelBtn_.onClick = [this] { closeSavePresetOverlay(); };
    addChildComponent(saveCancelBtn_);

    styleTogglePill(arpPowerBtn_, kSynthCyan);
    arpPowerBtn_.onClick = [this] {
        if (suppressCallbacks_) return;
        params_.arp.enabled = arpPowerBtn_.getToggleState();
        pushParamsToPlugin();
    };
    addAndMakeVisible(arpPowerBtn_);

    styleTogglePill(latchBtn_, kSynthAmber);
    latchBtn_.onClick = [this] {
        if (suppressCallbacks_) return;
        params_.arp.latch = latchBtn_.getToggleState();
        pushParamsToPlugin();
    };
    addAndMakeVisible(latchBtn_);

    panicBtn_.setColour(juce::TextButton::buttonColourId, colours::accentRed.withAlpha(0.75f));
    panicBtn_.setColour(juce::TextButton::textColourOffId, colours::textPrimary);
    panicBtn_.setTooltip("All Notes Off / Stop Latched Arp");
    panicBtn_.onClick = [this] { plugin_.enqueueUiAllNotesOff(); };
    addAndMakeVisible(panicBtn_);

    // --- Panel 1: Oscillators & Voicing ---
    populateWaveCombo(osc1WaveCombo_);
    styleComboDark(osc1WaveCombo_);
    osc1WaveCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        params_.osc1.wave = static_cast<rokaj::dsp::ArpexOscWave>(std::max(0, osc1WaveCombo_.getSelectedId() - 1));
        pushParamsToPlugin();
    };
    addAndMakeVisible(osc1WaveCombo_);

    setupRotaryKnob(osc1Unison_, "UNISON", 1.0, 7.0, 1.0, 1.0, "v", kSynthCyan, [this](double v) { params_.osc1.unisonVoices = static_cast<int>(v); pushParamsToPlugin(); });
    setupRotaryKnob(osc1Detune_, "DETUNE", 0.0, 100.0, 1.0, 1.0, "%", kSynthCyan, [this](double v) { params_.osc1.detune = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(osc1Spread_, "SPREAD", 0.0, 100.0, 1.0, 1.0, "%", kSynthCyan, [this](double v) { params_.osc1.stereoSpread = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(osc1Semi_, "SEMI", -24.0, 24.0, 1.0, 1.0, "st", kSynthCyan, [this](double v) { params_.osc1.semitone = static_cast<int>(v); pushParamsToPlugin(); });
    setupRotaryKnob(osc1Level_, "LEVEL", 0.0, 100.0, 1.0, 1.0, "%", kSynthCyan, [this](double v) { params_.osc1.level = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(osc1Fm_, "FM", 0.0, 100.0, 1.0, 1.0, "%", kSynthViolet, [this](double v) { params_.osc1.fmAmount = static_cast<float>(v * 0.01); pushParamsToPlugin(); });

    styleTogglePill(osc2EnableBtn_, kSynthViolet);
    osc2EnableBtn_.onClick = [this] {
        if (suppressCallbacks_) return;
        params_.osc2.enabled = osc2EnableBtn_.getToggleState();
        pushParamsToPlugin();
    };
    addAndMakeVisible(osc2EnableBtn_);

    populateWaveCombo(osc2WaveCombo_);
    styleComboDark(osc2WaveCombo_);
    osc2WaveCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        params_.osc2.wave = static_cast<rokaj::dsp::ArpexOscWave>(std::max(0, osc2WaveCombo_.getSelectedId() - 1));
        pushParamsToPlugin();
    };
    addAndMakeVisible(osc2WaveCombo_);

    setupRotaryKnob(osc2Unison_, "UNI 2", 1.0, 7.0, 1.0, 1.0, "v", kSynthViolet, [this](double v) { params_.osc2.unisonVoices = static_cast<int>(v); pushParamsToPlugin(); });
    setupRotaryKnob(osc2Detune_, "DET 2", 0.0, 100.0, 1.0, 1.0, "%", kSynthViolet, [this](double v) { params_.osc2.detune = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(osc2Semi_, "SEMI 2", -24.0, 24.0, 1.0, 1.0, "st", kSynthViolet, [this](double v) { params_.osc2.semitone = static_cast<int>(v); pushParamsToPlugin(); });
    setupRotaryKnob(osc2Level_, "LVL 2", 0.0, 100.0, 1.0, 1.0, "%", kSynthViolet, [this](double v) { params_.osc2.level = static_cast<float>(v * 0.01); pushParamsToPlugin(); });

    setupRotaryKnob(subLevel_, "SUB", 0.0, 100.0, 1.0, 1.0, "%", kSynthAmber, [this](double v) { params_.subLevel = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(noiseLevel_, "NOISE", 0.0, 50.0, 1.0, 1.0, "%", kSynthAmber, [this](double v) { params_.noiseLevel = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(glideMs_, "GLIDE", 0.0, 300.0, 1.0, 0.55, "ms", kSynthCoral, [this](double v) { params_.glideMs = static_cast<float>(v); pushParamsToPlugin(); });

    styleTogglePill(monoBtn_, kSynthCoral);
    monoBtn_.onClick = [this] {
        if (suppressCallbacks_) return;
        params_.monoMode = monoBtn_.getToggleState();
        pushParamsToPlugin();
    };
    addAndMakeVisible(monoBtn_);

    // --- Panel 2: Filter & Envelopes ---
    for (int i = 0; i <= static_cast<int>(rokaj::dsp::ArpexFilterType::HighPass12); ++i)
        filterTypeCombo_.addItem(rokaj::dsp::getArpexFilterTypeName(static_cast<rokaj::dsp::ArpexFilterType>(i)), i + 1);
    styleComboDark(filterTypeCombo_);
    filterTypeCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        params_.filterType = static_cast<rokaj::dsp::ArpexFilterType>(std::max(0, filterTypeCombo_.getSelectedId() - 1));
        pushParamsToPlugin();
    };
    addAndMakeVisible(filterTypeCombo_);

    setupRotaryKnob(fltCutoff_, "CUTOFF", 80.0, 18000.0, 1.0, 0.30, "Hz", kSynthAmber, [this](double v) { params_.filterCutoffHz = static_cast<float>(v); pushParamsToPlugin(); });
    setupRotaryKnob(fltRes_, "RESO", 0.0, 92.0, 1.0, 1.0, "%", kSynthAmber, [this](double v) { params_.filterResonance = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(fltEnvAmt_, "ENV AMT", -100.0, 100.0, 1.0, 1.0, "%", kSynthAmber, [this](double v) { params_.filterEnvAmount = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(fltDrive_, "DRIVE", 0.0, 100.0, 1.0, 1.0, "%", kSynthCoral, [this](double v) { params_.filterDrive = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(fltKeyTrack_, "KEYTRK", 0.0, 100.0, 1.0, 1.0, "%", kSynthAmber, [this](double v) { params_.filterKeyTrack = static_cast<float>(v * 0.01); pushParamsToPlugin(); });

    setupRotaryKnob(ampA_, "AMP A", 0.5, 1200.0, 0.5, 0.35, "ms", kSynthEmerald, [this](double v) { params_.ampEnv.attackMs = static_cast<float>(v); pushParamsToPlugin(); });
    setupRotaryKnob(ampD_, "AMP D", 10.0, 2500.0, 1.0, 0.40, "ms", kSynthEmerald, [this](double v) { params_.ampEnv.decayMs = static_cast<float>(v); pushParamsToPlugin(); });
    setupRotaryKnob(ampS_, "AMP S", 0.0, 100.0, 1.0, 1.0, "%", kSynthEmerald, [this](double v) { params_.ampEnv.sustain = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(ampR_, "AMP R", 10.0, 3000.0, 1.0, 0.40, "ms", kSynthEmerald, [this](double v) { params_.ampEnv.releaseMs = static_cast<float>(v); pushParamsToPlugin(); });

    setupRotaryKnob(fltA_, "FLT A", 0.5, 1200.0, 0.5, 0.35, "ms", kSynthCyan, [this](double v) { params_.filterEnv.attackMs = static_cast<float>(v); pushParamsToPlugin(); });
    setupRotaryKnob(fltD_, "FLT D", 10.0, 2500.0, 1.0, 0.40, "ms", kSynthCyan, [this](double v) { params_.filterEnv.decayMs = static_cast<float>(v); pushParamsToPlugin(); });
    setupRotaryKnob(fltS_, "FLT S", 0.0, 100.0, 1.0, 1.0, "%", kSynthCyan, [this](double v) { params_.filterEnv.sustain = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(fltR_, "FLT R", 10.0, 3000.0, 1.0, 0.40, "ms", kSynthCyan, [this](double v) { params_.filterEnv.releaseMs = static_cast<float>(v); pushParamsToPlugin(); });

    // --- Panel 3: Master FX & Tone ---
    setupRotaryKnob(chorusMix_, "CHORUS", 0.0, 100.0, 1.0, 1.0, "%", kSynthCyan, [this](double v) { params_.chorusMix = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(chorusDepth_, "DEPTH", 0.0, 100.0, 1.0, 1.0, "%", kSynthCyan, [this](double v) { params_.chorusDepth = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(delayMix_, "DELAY", 0.0, 100.0, 1.0, 1.0, "%", kSynthViolet, [this](double v) { params_.delayMix = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(delayFb_, "FEEDBK", 0.0, 85.0, 1.0, 1.0, "%", kSynthViolet, [this](double v) { params_.delayFeedback = static_cast<float>(v * 0.01); pushParamsToPlugin(); });

    delayDivCombo_.addItem("1/4", 4);
    delayDivCombo_.addItem("1/8 D", 6);
    delayDivCombo_.addItem("1/8", 8);
    delayDivCombo_.addItem("1/16", 16);
    styleComboDark(delayDivCombo_);
    delayDivCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        const int id = delayDivCombo_.getSelectedId();
        if (id > 0)
        {
            params_.delayDivision = id;
            pushParamsToPlugin();
        }
    };
    addAndMakeVisible(delayDivCombo_);

    setupRotaryKnob(reverbMix_, "REVERB", 0.0, 100.0, 1.0, 1.0, "%", kSynthEmerald, [this](double v) { params_.reverbMix = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(reverbDecay_, "DECAY", 20.0, 95.0, 1.0, 1.0, "%", kSynthEmerald, [this](double v) { params_.reverbDecay = static_cast<float>(v * 0.01); pushParamsToPlugin(); });
    setupRotaryKnob(bassEq_, "BASS", -9.0, 9.0, 0.5, 1.0, "dB", kSynthAmber, [this](double v) { params_.bassBoostDb = static_cast<float>(v); pushParamsToPlugin(); });
    setupRotaryKnob(airEq_, "AIR", -9.0, 9.0, 0.5, 1.0, "dB", kSynthAmber, [this](double v) { params_.airBoostDb = static_cast<float>(v); pushParamsToPlugin(); });
    setupRotaryKnob(masterGain_, "MASTER", -24.0, 6.0, 0.5, 1.0, "dB", kSynthCoral, [this](double v) { params_.masterGainDb = static_cast<float>(v); pushParamsToPlugin(); });

    // --- Arpeggiator Toolbar ---
    for (int i = 0; i <= static_cast<int>(rokaj::dsp::ArpexArpMode::Chord); ++i)
        arpModeCombo_.addItem(rokaj::dsp::getArpexArpModeName(static_cast<rokaj::dsp::ArpexArpMode>(i)), i + 1);
    styleComboDark(arpModeCombo_);
    arpModeCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        params_.arp.mode = static_cast<rokaj::dsp::ArpexArpMode>(std::max(0, arpModeCombo_.getSelectedId() - 1));
        pushParamsToPlugin();
    };
    addAndMakeVisible(arpModeCombo_);

    for (int i = 0; i <= static_cast<int>(rokaj::dsp::ArpexArpRate::Rate1_32); ++i)
        arpRateCombo_.addItem(rokaj::dsp::getArpexArpRateName(static_cast<rokaj::dsp::ArpexArpRate>(i)), i + 1);
    styleComboDark(arpRateCombo_);
    arpRateCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        params_.arp.rate = static_cast<rokaj::dsp::ArpexArpRate>(std::max(0, arpRateCombo_.getSelectedId() - 1));
        pushParamsToPlugin();
    };
    addAndMakeVisible(arpRateCombo_);

    for (const int len : { 4, 8, 12, 16, 24, 32 })
        arpLenCombo_.addItem(juce::String(len) + " Stp", len);
    styleComboDark(arpLenCombo_);
    arpLenCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        const int len = arpLenCombo_.getSelectedId();
        if (len >= 1)
        {
            params_.arp.length = len;
            if (len <= 16)
            {
                arpPage_ = 0;
                arpPageBtn_.setButtonText("1-16");
                stepGrid_->setPage(0);
            }
            arpPageBtn_.setEnabled(len > 16);
            pushParamsToPlugin();
            stepGrid_->repaint();
        }
    };
    addAndMakeVisible(arpLenCombo_);

    for (int o = 1; o <= 4; ++o)
        arpOctCombo_.addItem(juce::String(o) + " Oct", o);
    styleComboDark(arpOctCombo_);
    arpOctCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        const int o = arpOctCombo_.getSelectedId();
        if (o >= 1)
        {
            params_.arp.octaves = o;
            pushParamsToPlugin();
        }
    };
    addAndMakeVisible(arpOctCombo_);

    arpPatternCombo_.addItem("Arp Pattern...", 1000);
    const auto& arpPats = rokaj::dsp::getArpexArpPatternPresets();
    for (std::size_t i = 0; i < arpPats.size(); ++i)
        arpPatternCombo_.addItem(juce::String(arpPats[i].name), static_cast<int>(i + 1));
    styleComboDark(arpPatternCombo_);
    arpPatternCombo_.setSelectedId(1000, juce::dontSendNotification);
    arpPatternCombo_.onChange = [this] {
        if (suppressCallbacks_) return;
        const int id = arpPatternCombo_.getSelectedId();
        if (id >= 1 && id < 1000)
        {
            const bool keepEnabled = params_.arp.enabled;
            const bool keepLatch = params_.arp.latch;
            params_.arp = rokaj::dsp::getArpexArpPattern(static_cast<std::size_t>(id - 1));
            params_.arp.enabled = keepEnabled;
            params_.arp.latch = keepLatch;
            pushParamsToPlugin();
            syncUiFromPlugin();
            suppressCallbacks_ = true;
            arpPatternCombo_.setSelectedId(1000, juce::dontSendNotification);
            suppressCallbacks_ = false;
        }
    };
    addAndMakeVisible(arpPatternCombo_);

    auto setupMiniBar = [this](juce::Slider& s, juce::Label& lbl, const juce::String& name, double lo, double hi, double step, juce::Colour col, std::function<void(double)> fn) {
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setRange(lo, hi, step);
        s.setColour(juce::Slider::trackColourId, col);
        s.onValueChange = [this, &s, cb = std::move(fn)] {
            if (!suppressCallbacks_)
                cb(s.getValue());
        };
        addAndMakeVisible(s);

        lbl.setText(name, juce::dontSendNotification);
        lbl.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
        lbl.setColour(juce::Label::textColourId, colours::textMuted);
        lbl.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(lbl);
    };

    setupMiniBar(arpSwingSlider_, arpSwingLabel_, "SWING", 0.0, 50.0, 1.0, kSynthAmber, [this](double v) {
        params_.arp.swing = static_cast<float>(v * 0.01);
        pushParamsToPlugin();
    });
    setupMiniBar(arpGateSlider_, arpGateLabel_, "GATE", 10.0, 100.0, 1.0, kSynthViolet, [this](double v) {
        params_.arp.globalGate = static_cast<float>(v * 0.01);
        pushParamsToPlugin();
    });
    setupMiniBar(arpSlideSlider_, arpSlideLabel_, "SLIDE", 5.0, 220.0, 1.0, kSynthCoral, [this](double v) {
        params_.arp.slideMs = static_cast<float>(v);
        pushParamsToPlugin();
    });

    styleTogglePill(arpRetrigBtn_, kSynthEmerald);
    arpRetrigBtn_.onClick = [this] {
        if (suppressCallbacks_) return;
        params_.arp.retrigger = arpRetrigBtn_.getToggleState();
        pushParamsToPlugin();
    };
    addAndMakeVisible(arpRetrigBtn_);

    arpPageBtn_.onClick = [this] {
        if (params_.arp.length <= 16)
            return;
        arpPage_ = 1 - arpPage_;
        arpPageBtn_.setButtonText(arpPage_ == 0 ? "1-16" : "17-32");
        stepGrid_->setPage(arpPage_);
    };
    addAndMakeVisible(arpPageBtn_);

    arpRandBtn_.setTooltip("Generate a musical random arpeggio pattern");
    arpRandBtn_.onClick = [this] { randomizeArpSteps(); };
    addAndMakeVisible(arpRandBtn_);

    arpResetBtn_.setTooltip("Reset all steps to clean 16th pattern");
    arpResetBtn_.onClick = [this] { resetArpSteps(); };
    addAndMakeVisible(arpResetBtn_);

    // --- Step Grid ---
    stepGrid_ = std::make_unique<ArpStepGrid>(params_, [this] { pushParamsToPlugin(); });
    addAndMakeVisible(*stepGrid_);

    // --- Footer Audition Chord Buttons & Mini Keyboard ---
    for (auto* b : { &chordAmBtn_, &chordCmBtn_, &chordFmBtn_, &chordCMajBtn_, &chordG5Btn_, &chordStopBtn_ })
    {
        b->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e293b));
        addAndMakeVisible(*b);
    }
    chordStopBtn_.setColour(juce::TextButton::buttonColourId, colours::accentRed.withAlpha(0.75f));

    chordAmBtn_.onClick   = [this] { triggerAuditionChord({ 57, 60, 64, 69 }); };
    chordCmBtn_.onClick   = [this] { triggerAuditionChord({ 48, 51, 55, 60 }); };
    chordFmBtn_.onClick   = [this] { triggerAuditionChord({ 53, 56, 60, 65 }); };
    chordCMajBtn_.onClick = [this] { triggerAuditionChord({ 48, 52, 55, 60 }); };
    chordG5Btn_.onClick   = [this] { triggerAuditionChord({ 55, 62, 67 }); };
    chordStopBtn_.onClick = [this] { plugin_.enqueueUiAllNotesOff(); };

    miniKeyboard_ = std::make_unique<MiniAuditionKeyboard>(plugin_);
    addAndMakeVisible(*miniKeyboard_);

    syncUiFromPlugin();
    setSize(980, 676);
    startTimerHz(30);
}

ArpexEditorComponent::~ArpexEditorComponent()
{
    stopTimer();
    setLookAndFeel(nullptr);
    plugin_.editorBeingDeleted(this);
}

void ArpexEditorComponent::setupRotaryKnob(
    KnobControl& ctrl,
    const juce::String& name,
    double minVal,
    double maxVal,
    double step,
    double skew,
    const juce::String& suffix,
    juce::Colour accentCol,
    std::function<void(double)> onChange)
{
    ctrl.slider.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    ctrl.slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    ctrl.slider.setRange(minVal, maxVal, step);
    if (std::abs(skew - 1.0) > 0.001)
        ctrl.slider.setSkewFactor(skew);
    ctrl.slider.setPopupDisplayEnabled(true, false, this);
    if (suffix.isNotEmpty())
        ctrl.slider.setTextValueSuffix(" " + suffix);
    ctrl.slider.setColour(juce::Slider::rotarySliderFillColourId, accentCol);
    ctrl.slider.onValueChange = [this, &ctrl, cb = std::move(onChange)] {
        if (!suppressCallbacks_)
            cb(ctrl.slider.getValue());
    };
    addAndMakeVisible(ctrl.slider);

    ctrl.label.setText(name, juce::dontSendNotification);
    ctrl.label.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    ctrl.label.setColour(juce::Label::textColourId, colours::textMuted);
    ctrl.label.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(ctrl.label);
}

void ArpexEditorComponent::updatePresetDisplayText()
{
    const juce::String name = params_.presetName.empty() ? "Default Sawtooth" : juce::String(params_.presetName);
    juce::String badge;
    if (!params_.presetLoaded)
        badge = "[EMPTY] ";
    else if (plugin_.isCurrentPresetUser())
        badge = "[USER] ";
    else if (params_.category != "Default" && !params_.category.empty())
        badge = "[" + juce::String(params_.category).upToFirstOccurrenceOf(" ", false, false).toUpperCase() + "] ";

    presetMenuBtn_.setButtonText(badge + name + juce::String::fromUTF8("  \xe2\x96\xbe"));
    presetMenuBtn_.setColour(
        juce::TextButton::textColourOffId,
        plugin_.isCurrentPresetUser() ? kSynthAmber.brighter(0.15f) : kSynthCyan.brighter(0.25f));
    presetMenuBtn_.repaint();
}

void ArpexEditorComponent::showPresetPopupMenu()
{
    juce::PopupMenu menu;
    const auto& factoryPresets = rokaj::dsp::getArpexFactoryPresets();
    const auto userPresets = rokaj::host::ArpexAudioPlugin::listUserPresets();

    // Quick Init at top
    menu.addItem(1, "Default Sawtooth (Init Saw)");
    menu.addSeparator();

    // 1. Factory Presets submenu (grouped cleanly by style)
    {
        juce::PopupMenu factoryMenu;
        static constexpr std::array<const char*, 7> kCategories {
            "EDM / Trance",
            "Trap / Hip-Hop",
            "Synthwave / 80s",
            "House / Techno",
            "Cinematic / Ambient",
            "DnB / Bass",
            "Pop / Club"
        };

        for (const char* cat : kCategories)
        {
            juce::PopupMenu catMenu;
            int countInCat = 0;
            for (std::size_t i = 0; i < factoryPresets.size(); ++i)
            {
                if (factoryPresets[i].category == cat)
                {
                    const bool isCur = (!plugin_.isCurrentPresetUser() && plugin_.getCurrentProgram() == static_cast<int>(i));
                    catMenu.addItem(static_cast<int>(i + 1), juce::String(factoryPresets[i].presetName), true, isCur);
                    ++countInCat;
                }
            }
            if (countInCat > 0)
                factoryMenu.addSubMenu(juce::String(cat) + " (" + juce::String(countInCat) + ")", catMenu);
        }

        menu.addSubMenu("Factory Presets (" + juce::String(static_cast<int>(factoryPresets.size())) + ")", factoryMenu);
    }

    // 2. User Presets submenu
    {
        juce::PopupMenu userMenu;
        if (userPresets.empty())
        {
            userMenu.addItem(99999, "(No User Presets saved yet — click Floppy icon)", false, false);
        }
        else
        {
            const auto curUserFile = plugin_.getCurrentUserPresetFile();
            for (std::size_t i = 0; i < userPresets.size() && i < 500; ++i)
            {
                const bool isCur = (plugin_.isCurrentPresetUser() && userPresets[i].file == curUserFile);
                userMenu.addItem(5000 + static_cast<int>(i), userPresets[i].name, true, isCur);
            }
        }
        userMenu.addSeparator();
        userMenu.addItem(9001, "Save Current Preset...");
        if (plugin_.isCurrentPresetUser() && plugin_.getCurrentUserPresetFile().existsAsFile())
            userMenu.addItem(9002, "Delete Current User Preset");

        menu.addSubMenu("User Presets (" + juce::String(static_cast<int>(userPresets.size())) + ")", userMenu);
    }

    menu.showMenuAsync(
        juce::PopupMenu::Options {}.withTargetComponent(&presetMenuBtn_),
        [this, userPresets](int choice) {
            if (choice <= 0)
                return;

            if (choice == 9001)
            {
                openSavePresetOverlay();
                return;
            }
            if (choice == 9002)
            {
                const auto f = plugin_.getCurrentUserPresetFile();
                if (rokaj::host::ArpexAudioPlugin::deleteUserPreset(f))
                {
                    plugin_.loadDefaultSawtooth();
                    syncUiFromPlugin();
                }
                return;
            }
            if (choice >= 5000 && (choice - 5000) < static_cast<int>(userPresets.size()))
            {
                if (plugin_.loadUserPreset(userPresets[static_cast<std::size_t>(choice - 5000)].file))
                    syncUiFromPlugin();
                return;
            }
            if (choice >= 1 && choice <= static_cast<int>(rokaj::dsp::getArpexFactoryPresetCount()))
            {
                plugin_.loadFactoryPreset(static_cast<std::size_t>(choice - 1));
                syncUiFromPlugin();
            }
        });
}

void ArpexEditorComponent::openSavePresetOverlay()
{
    saveOverlayVisible_ = true;
    juce::String initialName = juce::String(params_.presetName).trim();
    if (initialName.isEmpty() || initialName == "Default Sawtooth" || initialName.startsWith("--"))
        initialName = "My Arp Lead";
    saveNameEditor_.setText(initialName, juce::dontSendNotification);
    saveNameEditor_.selectAll();

    initSawBtn_.setVisible(false);
    prevPresetBtn_.setVisible(false);
    presetMenuBtn_.setVisible(false);
    nextPresetBtn_.setVisible(false);

    saveNameEditor_.setVisible(true);
    saveConfirmBtn_.setVisible(true);
    saveCancelBtn_.setVisible(true);
    resized();
    saveNameEditor_.grabKeyboardFocus();
}

void ArpexEditorComponent::closeSavePresetOverlay()
{
    saveOverlayVisible_ = false;
    saveNameEditor_.setVisible(false);
    saveConfirmBtn_.setVisible(false);
    saveCancelBtn_.setVisible(false);

    initSawBtn_.setVisible(true);
    prevPresetBtn_.setVisible(true);
    presetMenuBtn_.setVisible(true);
    nextPresetBtn_.setVisible(true);
    resized();
}

void ArpexEditorComponent::commitSaveUserPreset()
{
    const juce::String name = saveNameEditor_.getText().trim();
    if (name.isEmpty())
    {
        closeSavePresetOverlay();
        return;
    }

    if (plugin_.saveCurrentAsUserPreset(name))
    {
        closeSavePresetOverlay();
        syncUiFromPlugin();
    }
    else
    {
        closeSavePresetOverlay();
    }
}

void ArpexEditorComponent::syncUiFromPlugin()
{
    suppressCallbacks_ = true;
    params_ = plugin_.getParamsCopy();
    updatePresetDisplayText();

    arpPowerBtn_.setToggleState(params_.arp.enabled, juce::dontSendNotification);
    latchBtn_.setToggleState(params_.arp.latch, juce::dontSendNotification);

    osc1WaveCombo_.setSelectedId(static_cast<int>(params_.osc1.wave) + 1, juce::dontSendNotification);
    osc1Unison_.slider.setValue(params_.osc1.unisonVoices, juce::dontSendNotification);
    osc1Detune_.slider.setValue(params_.osc1.detune * 100.0, juce::dontSendNotification);
    osc1Spread_.slider.setValue(params_.osc1.stereoSpread * 100.0, juce::dontSendNotification);
    osc1Semi_.slider.setValue(params_.osc1.semitone, juce::dontSendNotification);
    osc1Level_.slider.setValue(params_.osc1.level * 100.0, juce::dontSendNotification);
    osc1Fm_.slider.setValue(params_.osc1.fmAmount * 100.0, juce::dontSendNotification);

    osc2EnableBtn_.setToggleState(params_.osc2.enabled, juce::dontSendNotification);
    osc2WaveCombo_.setSelectedId(static_cast<int>(params_.osc2.wave) + 1, juce::dontSendNotification);
    osc2Unison_.slider.setValue(params_.osc2.unisonVoices, juce::dontSendNotification);
    osc2Detune_.slider.setValue(params_.osc2.detune * 100.0, juce::dontSendNotification);
    osc2Semi_.slider.setValue(params_.osc2.semitone, juce::dontSendNotification);
    osc2Level_.slider.setValue(params_.osc2.level * 100.0, juce::dontSendNotification);

    subLevel_.slider.setValue(params_.subLevel * 100.0, juce::dontSendNotification);
    noiseLevel_.slider.setValue(params_.noiseLevel * 100.0, juce::dontSendNotification);
    glideMs_.slider.setValue(params_.glideMs, juce::dontSendNotification);
    monoBtn_.setToggleState(params_.monoMode, juce::dontSendNotification);

    filterTypeCombo_.setSelectedId(static_cast<int>(params_.filterType) + 1, juce::dontSendNotification);
    fltCutoff_.slider.setValue(params_.filterCutoffHz, juce::dontSendNotification);
    fltRes_.slider.setValue(params_.filterResonance * 100.0, juce::dontSendNotification);
    fltEnvAmt_.slider.setValue(params_.filterEnvAmount * 100.0, juce::dontSendNotification);
    fltDrive_.slider.setValue(params_.filterDrive * 100.0, juce::dontSendNotification);
    fltKeyTrack_.slider.setValue(params_.filterKeyTrack * 100.0, juce::dontSendNotification);

    ampA_.slider.setValue(params_.ampEnv.attackMs, juce::dontSendNotification);
    ampD_.slider.setValue(params_.ampEnv.decayMs, juce::dontSendNotification);
    ampS_.slider.setValue(params_.ampEnv.sustain * 100.0, juce::dontSendNotification);
    ampR_.slider.setValue(params_.ampEnv.releaseMs, juce::dontSendNotification);

    fltA_.slider.setValue(params_.filterEnv.attackMs, juce::dontSendNotification);
    fltD_.slider.setValue(params_.filterEnv.decayMs, juce::dontSendNotification);
    fltS_.slider.setValue(params_.filterEnv.sustain * 100.0, juce::dontSendNotification);
    fltR_.slider.setValue(params_.filterEnv.releaseMs, juce::dontSendNotification);

    chorusMix_.slider.setValue(params_.chorusMix * 100.0, juce::dontSendNotification);
    chorusDepth_.slider.setValue(params_.chorusDepth * 100.0, juce::dontSendNotification);
    delayMix_.slider.setValue(params_.delayMix * 100.0, juce::dontSendNotification);
    delayFb_.slider.setValue(params_.delayFeedback * 100.0, juce::dontSendNotification);
    delayDivCombo_.setSelectedId(params_.delayDivision, juce::dontSendNotification);
    reverbMix_.slider.setValue(params_.reverbMix * 100.0, juce::dontSendNotification);
    reverbDecay_.slider.setValue(params_.reverbDecay * 100.0, juce::dontSendNotification);
    bassEq_.slider.setValue(params_.bassBoostDb, juce::dontSendNotification);
    airEq_.slider.setValue(params_.airBoostDb, juce::dontSendNotification);
    masterGain_.slider.setValue(params_.masterGainDb, juce::dontSendNotification);

    arpModeCombo_.setSelectedId(static_cast<int>(params_.arp.mode) + 1, juce::dontSendNotification);
    arpRateCombo_.setSelectedId(static_cast<int>(params_.arp.rate) + 1, juce::dontSendNotification);
    arpLenCombo_.setSelectedId(params_.arp.length, juce::dontSendNotification);
    if (arpLenCombo_.getSelectedId() == 0)
        arpLenCombo_.setSelectedId(16, juce::dontSendNotification);
    arpOctCombo_.setSelectedId(params_.arp.octaves, juce::dontSendNotification);
    arpSwingSlider_.setValue(params_.arp.swing * 100.0, juce::dontSendNotification);
    arpGateSlider_.setValue(params_.arp.globalGate * 100.0, juce::dontSendNotification);
    arpSlideSlider_.setValue(params_.arp.slideMs, juce::dontSendNotification);
    arpRetrigBtn_.setToggleState(params_.arp.retrigger, juce::dontSendNotification);

    if (params_.arp.length <= 16)
        arpPage_ = 0;
    arpPageBtn_.setEnabled(params_.arp.length > 16);
    arpPageBtn_.setButtonText(arpPage_ == 0 ? "1-16" : "17-32");
    if (stepGrid_)
    {
        stepGrid_->setPage(arpPage_);
        stepGrid_->repaint();
    }

    suppressCallbacks_ = false;
    repaint();
}

void ArpexEditorComponent::pushParamsToPlugin()
{
    plugin_.setParams(params_);
}

void ArpexEditorComponent::randomizeArpSteps()
{
    auto& rng = juce::Random::getSystemRandom();
    static constexpr std::array<int, 6> kMusicalSemis { 0, 0, 0, 3, 7, 12 };

    for (std::size_t i = 0; i < rokaj::dsp::kArpexMaxSteps; ++i)
    {
        auto& s = params_.arp.steps[i];
        s.active = (i == 0) || (rng.nextFloat() < 0.78f);
        s.velocity = 0.62f + rng.nextFloat() * 0.38f;
        s.gate = 0.45f + rng.nextFloat() * 0.45f;
        s.octaveOffset = (rng.nextFloat() < 0.28f) ? (rng.nextBool() ? 1 : -1) : 0;
        s.semitoneOffset = (rng.nextFloat() < 0.18f) ? kMusicalSemis[static_cast<std::size_t>(rng.nextInt(6))] : 0;
        s.tie = (rng.nextFloat() < 0.16f);
        s.slide = (rng.nextFloat() < 0.20f);
    }
    pushParamsToPlugin();
    stepGrid_->repaint();
}

void ArpexEditorComponent::resetArpSteps()
{
    for (std::size_t i = 0; i < rokaj::dsp::kArpexMaxSteps; ++i)
        params_.arp.steps[i] = rokaj::dsp::ArpexStep {};
    pushParamsToPlugin();
    stepGrid_->repaint();
}

void ArpexEditorComponent::triggerAuditionChord(const std::initializer_list<int>& notes)
{
    if (!params_.presetLoaded)
        return;

    // Auto-enable Latch so clicking a chord immediately plays a live Nexus-style audition loop!
    if (!params_.arp.latch)
    {
        params_.arp.latch = true;
        latchBtn_.setToggleState(true, juce::dontSendNotification);
        pushParamsToPlugin();
    }

    plugin_.enqueueUiAllNotesOff();
    for (const int n : notes)
        plugin_.enqueueUiNote(true, n, 0.90f);
    for (const int n : notes)
        plugin_.enqueueUiNote(false, n, 0.0f);
}

void ArpexEditorComponent::timerCallback()
{
    const int step = plugin_.getCurrentArpStep();
    if (step != lastPlayheadStep_)
    {
        lastPlayheadStep_ = step;
        if (stepGrid_)
            stepGrid_->setPlayheadStep(step);
    }

    if (miniKeyboard_)
    {
        miniKeyboard_->setHighlightMidiNote(plugin_.isArpRunning() ? plugin_.getLastTriggeredMidiNote() : -1);
    }
}

void ArpexEditorComponent::paint(juce::Graphics& g)
{
    g.fillAll(kSynthBg);

    auto drawPanel = [&](const juce::Rectangle<int>& r, const juce::String& title, juce::Colour accent) {
        if (r.isEmpty()) return;
        const auto rf = r.toFloat();
        const juce::ColourGradient grad(kSynthPanelTop, rf.getX(), rf.getY(), kSynthPanelBg, rf.getX(), rf.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(rf, 6.0f);

        g.setColour(kSynthBorder);
        g.drawRoundedRectangle(rf.reduced(0.5f), 6.0f, 1.0f);

        // Glowing top accent strip
        g.setColour(accent.withAlpha(0.75f));
        g.fillRoundedRectangle(rf.getX() + 8.0f, rf.getY() + 1.0f, 44.0f, 2.5f, 1.2f);

        g.setColour(accent.brighter(0.25f));
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(title, r.getX() + 10, r.getY() + 5, r.getWidth() - 20, 16, juce::Justification::centredLeft);
    };

    // Header metallic chassis
    if (!headerRect_.isEmpty())
    {
        const auto hr = headerRect_.toFloat();
        const juce::ColourGradient hGrad(juce::Colour(0xff1e293b), hr.getX(), hr.getY(), juce::Colour(0xff0f172a), hr.getX(), hr.getBottom(), false);
        g.setGradientFill(hGrad);
        g.fillRoundedRectangle(hr, 6.0f);
        g.setColour(kSynthCyan.withAlpha(0.45f));
        g.drawRoundedRectangle(hr.reduced(0.5f), 6.0f, 1.0f);

        // ARPEX brand badge
        g.setColour(kSynthCyan);
        g.setFont(juce::Font(juce::FontOptions(20.0f, juce::Font::bold)));
        g.drawText("ARPEX", headerRect_.getX() + 12, headerRect_.getY() + 4, 108, 24, juce::Justification::centredLeft);
        g.setColour(colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(9.5f, juce::Font::bold)));
        g.drawText("ARPEGGIO LEAD SYNTH", headerRect_.getX() + 13, headerRect_.getY() + 27, 132, 14, juce::Justification::centredLeft);
    }

    drawPanel(oscPanelRect_, "OSCILLATORS & UNISON LAYERS", kSynthCyan);
    drawPanel(fltPanelRect_, "RESONANT FILTER & ENVELOPES", kSynthAmber);
    drawPanel(fxPanelRect_, "NEXUS-STYLE MASTER FX & TONE", kSynthViolet);
    drawPanel(arpPanelRect_, "ADVANCED STEP ARPEGGIATOR  (CLICK / DRAG LANES · RIGHT-CLICK OCT / SEMI)", kSynthCyan);

    if (!footerRect_.isEmpty())
    {
        const auto fr = footerRect_.toFloat();
        g.setColour(juce::Colour(0xff101722));
        g.fillRoundedRectangle(fr, 6.0f);
        g.setColour(kSynthBorder);
        g.drawRoundedRectangle(fr.reduced(0.5f), 6.0f, 1.0f);
    }
}

void ArpexEditorComponent::resized()
{
    auto area = getLocalBounds().reduced(8);

    // 1. Header Bar (48px)
    headerRect_ = area.removeFromTop(48);
    {
        auto h = headerRect_.reduced(8, 8);
        h.removeFromLeft(142); // Brand logo space

        panicBtn_.setBounds(h.removeFromRight(66));
        h.removeFromRight(6);
        latchBtn_.setBounds(h.removeFromRight(68));
        h.removeFromRight(6);
        arpPowerBtn_.setBounds(h.removeFromRight(76));
        h.removeFromRight(10);

        if (savePresetBtn_)
        {
            savePresetBtn_->setBounds(h.removeFromRight(36));
            h.removeFromRight(6);
        }

        if (saveOverlayVisible_)
        {
            saveCancelBtn_.setBounds(h.removeFromRight(62));
            h.removeFromRight(4);
            saveConfirmBtn_.setBounds(h.removeFromRight(62));
            h.removeFromRight(6);
            saveNameEditor_.setBounds(h);
        }
        else
        {
            initSawBtn_.setBounds(h.removeFromLeft(50));
            h.removeFromLeft(6);
            prevPresetBtn_.setBounds(h.removeFromLeft(28));
            h.removeFromLeft(3);
            nextPresetBtn_.setBounds(h.removeFromRight(28));
            h.removeFromRight(3);
            presetMenuBtn_.setBounds(h);
        }
    }

    area.removeFromTop(6);

    // 2. Upper Synth & FX Deck (230px, 3 panels)
    auto upperDeck = area.removeFromTop(230);
    const int oscW = 342;
    const int fltW = 346;
    oscPanelRect_ = upperDeck.removeFromLeft(oscW);
    upperDeck.removeFromLeft(6);
    fltPanelRect_ = upperDeck.removeFromLeft(fltW);
    upperDeck.removeFromLeft(6);
    fxPanelRect_ = upperDeck;

    auto layoutKnob = [](KnobControl& k, juce::Rectangle<int> cell) {
        const int lblH = 14;
        k.label.setBounds(cell.removeFromBottom(lblH));
        k.slider.setBounds(cell);
    };

    // Panel 1: Oscillators
    {
        auto p = oscPanelRect_.reduced(8, 8);
        p.removeFromTop(18); // title

        // OSC 1 Row
        auto r1 = p.removeFromTop(62);
        auto r1Left = r1.removeFromLeft(94);
        osc1WaveCombo_.setBounds(r1Left.withSizeKeepingCentre(90, 24));
        const int kw1 = r1.getWidth() / 6;
        layoutKnob(osc1Unison_, r1.removeFromLeft(kw1));
        layoutKnob(osc1Detune_, r1.removeFromLeft(kw1));
        layoutKnob(osc1Spread_, r1.removeFromLeft(kw1));
        layoutKnob(osc1Semi_,   r1.removeFromLeft(kw1));
        layoutKnob(osc1Level_,  r1.removeFromLeft(kw1));
        layoutKnob(osc1Fm_,     r1);

        p.removeFromTop(4);

        // OSC 2 Row
        auto r2 = p.removeFromTop(62);
        auto r2Left = r2.removeFromLeft(94);
        osc2EnableBtn_.setBounds(r2Left.removeFromTop(24).reduced(2, 1));
        r2Left.removeFromTop(4);
        osc2WaveCombo_.setBounds(r2Left.removeFromTop(24).reduced(2, 0));
        const int kw2 = r2.getWidth() / 4;
        layoutKnob(osc2Unison_, r2.removeFromLeft(kw2));
        layoutKnob(osc2Detune_, r2.removeFromLeft(kw2));
        layoutKnob(osc2Semi_,   r2.removeFromLeft(kw2));
        layoutKnob(osc2Level_,  r2);

        p.removeFromTop(4);

        // Sub / Noise / Mono / Glide Row
        auto r3 = p;
        auto monoArea = r3.removeFromLeft(88);
        monoBtn_.setBounds(monoArea.withSizeKeepingCentre(74, 26));
        const int kw3 = r3.getWidth() / 3;
        layoutKnob(subLevel_,   r3.removeFromLeft(kw3));
        layoutKnob(noiseLevel_, r3.removeFromLeft(kw3));
        layoutKnob(glideMs_,    r3);
    }

    // Panel 2: Filter & Envelopes
    {
        auto p = fltPanelRect_.reduced(8, 8);
        p.removeFromTop(18);

        // Filter row
        auto r1 = p.removeFromTop(66);
        auto ftLeft = r1.removeFromLeft(82);
        filterTypeCombo_.setBounds(ftLeft.withSizeKeepingCentre(78, 24));
        const int kw1 = r1.getWidth() / 5;
        layoutKnob(fltCutoff_,   r1.removeFromLeft(kw1));
        layoutKnob(fltRes_,      r1.removeFromLeft(kw1));
        layoutKnob(fltEnvAmt_,   r1.removeFromLeft(kw1));
        layoutKnob(fltDrive_,    r1.removeFromLeft(kw1));
        layoutKnob(fltKeyTrack_, r1);

        p.removeFromTop(4);

        // Amp ADSR row
        auto r2 = p.removeFromTop(62);
        const int kw2 = r2.getWidth() / 4;
        layoutKnob(ampA_, r2.removeFromLeft(kw2));
        layoutKnob(ampD_, r2.removeFromLeft(kw2));
        layoutKnob(ampS_, r2.removeFromLeft(kw2));
        layoutKnob(ampR_, r2);

        p.removeFromTop(4);

        // Filter ADSR row
        auto r3 = p;
        const int kw3 = r3.getWidth() / 4;
        layoutKnob(fltA_, r3.removeFromLeft(kw3));
        layoutKnob(fltD_, r3.removeFromLeft(kw3));
        layoutKnob(fltS_, r3.removeFromLeft(kw3));
        layoutKnob(fltR_, r3);
    }

    // Panel 3: Master FX & Tone
    {
        auto p = fxPanelRect_.reduced(8, 8);
        p.removeFromTop(18);

        // Row 1: Chorus & Delay
        auto r1 = p.removeFromTop(64);
        const int kw1 = r1.getWidth() / 4;
        layoutKnob(chorusMix_,   r1.removeFromLeft(kw1));
        layoutKnob(chorusDepth_, r1.removeFromLeft(kw1));
        layoutKnob(delayMix_,    r1.removeFromLeft(kw1));
        layoutKnob(delayFb_,     r1);

        p.removeFromTop(4);

        // Row 2: Delay Sync + Reverb
        auto r2 = p.removeFromTop(62);
        auto divArea = r2.removeFromLeft(80);
        delayDivCombo_.setBounds(divArea.withSizeKeepingCentre(74, 24));
        const int kw2 = r2.getWidth() / 2;
        layoutKnob(reverbMix_,   r2.removeFromLeft(kw2));
        layoutKnob(reverbDecay_, r2);

        p.removeFromTop(4);

        // Row 3: Tone & Master
        auto r3 = p;
        const int kw3 = r3.getWidth() / 3;
        layoutKnob(bassEq_,     r3.removeFromLeft(kw3));
        layoutKnob(airEq_,      r3.removeFromLeft(kw3));
        layoutKnob(masterGain_, r3);
    }

    area.removeFromTop(6);

    // 4. Footer Audition Strip (56px at bottom)
    footerRect_ = area.removeFromBottom(56);
    {
        auto f = footerRect_.reduced(8, 7);
        auto chordStrip = f.removeFromLeft(316);
        const int bw = 48;
        chordAmBtn_.setBounds(chordStrip.removeFromLeft(bw));
        chordStrip.removeFromLeft(4);
        chordCmBtn_.setBounds(chordStrip.removeFromLeft(bw));
        chordStrip.removeFromLeft(4);
        chordFmBtn_.setBounds(chordStrip.removeFromLeft(bw));
        chordStrip.removeFromLeft(4);
        chordCMajBtn_.setBounds(chordStrip.removeFromLeft(54));
        chordStrip.removeFromLeft(4);
        chordG5Btn_.setBounds(chordStrip.removeFromLeft(44));
        chordStrip.removeFromLeft(4);
        chordStopBtn_.setBounds(chordStrip.removeFromLeft(52));

        f.removeFromLeft(8);
        if (miniKeyboard_)
            miniKeyboard_->setBounds(f);
    }

    area.removeFromBottom(6);

    // 3. Lower Main Stage: Advanced Step Arpeggiator
    arpPanelRect_ = area;
    {
        auto p = arpPanelRect_.reduced(8, 8);
        p.removeFromTop(18);

        auto tb = p.removeFromTop(28);
        arpModeCombo_.setBounds(tb.removeFromLeft(94));
        tb.removeFromLeft(4);
        arpRateCombo_.setBounds(tb.removeFromLeft(66));
        tb.removeFromLeft(4);
        arpLenCombo_.setBounds(tb.removeFromLeft(70));
        tb.removeFromLeft(4);
        arpOctCombo_.setBounds(tb.removeFromLeft(64));
        tb.removeFromLeft(6);

        auto placeMini = [&](juce::Label& l, juce::Slider& s, int w) {
            auto block = tb.removeFromLeft(w);
            l.setBounds(block.removeFromTop(11));
            s.setBounds(block);
            tb.removeFromLeft(4);
        };
        placeMini(arpSwingLabel_, arpSwingSlider_, 64);
        placeMini(arpGateLabel_,  arpGateSlider_,  64);
        placeMini(arpSlideLabel_, arpSlideSlider_, 64);

        arpRetrigBtn_.setBounds(tb.removeFromLeft(58));
        tb.removeFromLeft(4);
        arpPatternCombo_.setBounds(tb.removeFromLeft(138));
        tb.removeFromLeft(4);
        arpPageBtn_.setBounds(tb.removeFromLeft(52));
        tb.removeFromLeft(4);
        arpRandBtn_.setBounds(tb.removeFromLeft(50));
        tb.removeFromLeft(4);
        arpResetBtn_.setBounds(tb);

        p.removeFromTop(6);
        if (stepGrid_)
            stepGrid_->setBounds(p);
    }
}

} // namespace rokaj::ui
