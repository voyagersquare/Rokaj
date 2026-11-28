#include "MixerViewComponent.h"
#include "RokajLookAndFeel.h"

namespace rokaj::ui
{

MixerViewComponent::MixerViewComponent(RokajAudioProcessor& processor)
    : processor_(processor)
{
    padsFirstHalfBtn_.onClick = [this] {
        secondHalfBank_ = false;
        syncFromProcessor();
    };
    padsSecondHalfBtn_.onClick = [this] {
        secondHalfBank_ = true;
        syncFromProcessor();
    };
    clearMsButton_.onClick = [this] {
        processor_.clearAllMutesAndSolos();
        syncFromProcessor();
        if (onMixerChanged)
            onMixerChanged();
    };

    for (auto* b : { &padsFirstHalfBtn_, &padsSecondHalfBtn_, &clearMsButton_ })
        addAndMakeVisible(*b);

    delLabel_.setText("DELAY BUS", juce::dontSendNotification);
    delLabel_.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    delLabel_.setColour(juce::Label::textColourId, colours::accentCyan);
    addAndMakeVisible(delLabel_);

    setupMiniSlider(delReturnSlider_, 0.0, 1.0, 0.01, "Delay Return Level", colours::accentCyan);
    setupMiniSlider(delFbSlider_, 0.0, 0.88, 0.01, "Delay Feedback", colours::accentCyan);
    delReturnSlider_.onValueChange = [this] { pushSendBusToProcessor(); };
    delFbSlider_.onValueChange = [this] { pushSendBusToProcessor(); };

    delDivCombo_.addItem("1/4", 4);
    delDivCombo_.addItem("1/8D", 6);
    delDivCombo_.addItem("1/8", 8);
    delDivCombo_.addItem("1/16", 16);
    delDivCombo_.onChange = [this] { pushSendBusToProcessor(); };
    addAndMakeVisible(delDivCombo_);

    revLabel_.setText("REVERB BUS", juce::dontSendNotification);
    revLabel_.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
    revLabel_.setColour(juce::Label::textColourId, juce::Colour(0xff8b5cf6));
    addAndMakeVisible(revLabel_);

    setupMiniSlider(revReturnSlider_, 0.0, 1.0, 0.01, "Reverb Return Level", juce::Colour(0xff8b5cf6));
    setupMiniSlider(revDecaySlider_, 0.2, 0.95, 0.01, "Reverb Decay", juce::Colour(0xff8b5cf6));
    revReturnSlider_.onValueChange = [this] { pushSendBusToProcessor(); };
    revDecaySlider_.onValueChange = [this] { pushSendBusToProcessor(); };

    for (std::size_t i = 0; i < kVisibleStrips; ++i)
    {
        auto& st = strips_[i];
        st.nameLabel.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        st.nameLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(st.nameLabel);

        setupMiniSlider(st.eqLow, -12.0, 12.0, 0.2, "Low EQ (dB)", colours::accentAmber);
        setupMiniSlider(st.eqMid, -12.0, 12.0, 0.2, "Mid EQ (dB)", colours::accentAmber);
        setupMiniSlider(st.eqHigh, -12.0, 12.0, 0.2, "High EQ (dB)", colours::accentAmber);
        setupMiniSlider(st.comp, 0.0, 1.0, 0.01, "Compressor", colours::accentGreen);
        setupMiniSlider(st.delSend, 0.0, 1.0, 0.01, "Delay Send", colours::accentCyan);
        setupMiniSlider(st.revSend, 0.0, 1.0, 0.01, "Reverb Send", juce::Colour(0xff8b5cf6));
        setupMiniSlider(st.pan, -1.0, 1.0, 0.02, "Pan", colours::textMuted);

        st.volume.setSliderStyle(juce::Slider::LinearVertical);
        st.volume.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 52, 16);
        st.volume.setRange(-48.0, 12.0, 0.2);
        st.volume.setTextValueSuffix(" dB");
        st.volume.setColour(juce::Slider::thumbColourId, colours::accent);
        addAndMakeVisible(st.volume);

        st.muteBtn.setClickingTogglesState(true);
        st.muteBtn.setColour(juce::TextButton::buttonOnColourId, colours::accentRed);
        st.soloBtn.setClickingTogglesState(true);
        st.soloBtn.setColour(juce::TextButton::buttonOnColourId, colours::accentAmber);
        addAndMakeVisible(st.muteBtn);
        addAndMakeVisible(st.soloBtn);

        auto bind = [this, i] { applyStripToProcessor(i); };
        st.eqLow.onValueChange = bind;
        st.eqMid.onValueChange = bind;
        st.eqHigh.onValueChange = bind;
        st.comp.onValueChange = bind;
        st.delSend.onValueChange = bind;
        st.revSend.onValueChange = bind;
        st.pan.onValueChange = bind;
        st.volume.onValueChange = bind;
        st.muteBtn.onClick = bind;
        st.soloBtn.onClick = bind;
    }

    syncFromProcessor();
}

void MixerViewComponent::setupMiniSlider(
    juce::Slider& s,
    double minV,
    double maxV,
    double step,
    const juce::String& tip,
    juce::Colour col)
{
    s.setSliderStyle(juce::Slider::LinearHorizontal);
    s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s.setRange(minV, maxV, step);
    s.setTooltip(tip);
    s.setColour(juce::Slider::trackColourId, col);
    s.setColour(juce::Slider::thumbColourId, col.brighter(0.25f));
    addAndMakeVisible(s);
}

void MixerViewComponent::syncFromProcessor()
{
    suppressCallbacks_ = true;

    padsFirstHalfBtn_.setColour(juce::TextButton::buttonColourId, !secondHalfBank_ ? colours::accent : colours::bgCard);
    padsSecondHalfBtn_.setColour(juce::TextButton::buttonColourId, secondHalfBank_ ? colours::accent : colours::bgCard);

    const auto bus = processor_.getSendBusParamsCopy();
    delReturnSlider_.setValue(bus.delayReturn, juce::dontSendNotification);
    delFbSlider_.setValue(bus.delayFeedback, juce::dontSendNotification);
    delDivCombo_.setSelectedId(bus.delayDivision, juce::dontSendNotification);
    revReturnSlider_.setValue(bus.reverbReturn, juce::dontSendNotification);
    revDecaySlider_.setValue(bus.reverbDecay, juce::dontSendNotification);

    const std::size_t bank = processor_.getActiveBank();
    const char bankChar = static_cast<char>('A' + bank);
    const std::size_t startOffset = secondHalfBank_ ? 8U : 0U;

    for (std::size_t i = 0; i < kVisibleStrips; ++i)
    {
        const std::size_t local = startOffset + i;
        const std::size_t padIdx = bank * rokaj::dsp::kPadsPerBank + local;
        const auto s = processor_.getPadSettingsCopy(padIdx);
        const auto sample = processor_.getPadSampleCopy(padIdx);
        auto& st = strips_[i];

        const juce::String title = juce::String::charToString(static_cast<juce::juce_wchar>(bankChar))
            + juce::String(static_cast<int>(local + 1)) + " "
            + (sample ? juce::String(sample->name) : juce::String("---"));
        st.nameLabel.setText(title, juce::dontSendNotification);
        st.nameLabel.setColour(juce::Label::textColourId, sample ? colours::textPrimary : colours::textMuted);

        st.eqLow.setValue(s.eqLowDb, juce::dontSendNotification);
        st.eqMid.setValue(s.eqMidDb, juce::dontSendNotification);
        st.eqHigh.setValue(s.eqHighDb, juce::dontSendNotification);
        st.comp.setValue(s.compAmount, juce::dontSendNotification);
        st.delSend.setValue(s.delaySend, juce::dontSendNotification);
        st.revSend.setValue(s.reverbSend, juce::dontSendNotification);
        st.pan.setValue(s.pan, juce::dontSendNotification);
        st.volume.setValue(s.gainDb, juce::dontSendNotification);
        st.muteBtn.setToggleState(s.mute, juce::dontSendNotification);
        st.soloBtn.setToggleState(s.solo, juce::dontSendNotification);
    }

    suppressCallbacks_ = false;
    repaint();
}

void MixerViewComponent::applyStripToProcessor(std::size_t stripIdx)
{
    if (suppressCallbacks_ || stripIdx >= kVisibleStrips)
        return;

    const std::size_t local = (secondHalfBank_ ? 8U : 0U) + stripIdx;
    const std::size_t padIdx = processor_.getActiveBank() * rokaj::dsp::kPadsPerBank + local;
    auto s = processor_.getPadSettingsCopy(padIdx);
    const auto& st = strips_[stripIdx];

    s.eqLowDb = static_cast<float>(st.eqLow.getValue());
    s.eqMidDb = static_cast<float>(st.eqMid.getValue());
    s.eqHighDb = static_cast<float>(st.eqHigh.getValue());
    s.compAmount = static_cast<float>(st.comp.getValue());
    s.delaySend = static_cast<float>(st.delSend.getValue());
    s.reverbSend = static_cast<float>(st.revSend.getValue());
    s.pan = static_cast<float>(st.pan.getValue());
    s.gainDb = static_cast<float>(st.volume.getValue());
    s.mute = st.muteBtn.getToggleState();
    s.solo = st.soloBtn.getToggleState();

    processor_.updatePadSettings(padIdx, s);
    if (onMixerChanged)
        onMixerChanged();
}

void MixerViewComponent::pushSendBusToProcessor()
{
    if (suppressCallbacks_)
        return;

    rokaj::dsp::SendBusParams p {};
    p.delayReturn = static_cast<float>(delReturnSlider_.getValue());
    p.delayFeedback = static_cast<float>(delFbSlider_.getValue());
    p.delayDivision = delDivCombo_.getSelectedId() > 0 ? delDivCombo_.getSelectedId() : 8;
    p.reverbReturn = static_cast<float>(revReturnSlider_.getValue());
    p.reverbDecay = static_cast<float>(revDecaySlider_.getValue());
    p.bpm = processor_.getBpm();
    processor_.setSendBusParams(p);
}

void MixerViewComponent::paint(juce::Graphics& g)
{
    g.setColour(colours::bgPanel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 10.0f);
    g.setColour(colours::border);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 10.0f, 1.0f);

    const std::size_t bank = processor_.getActiveBank();
    const std::size_t startOffset = secondHalfBank_ ? 8U : 0U;

    for (std::size_t i = 0; i < kVisibleStrips; ++i)
    {
        const auto r = stripRects_[i].toFloat();
        if (r.isEmpty())
            continue;

        const std::size_t padIdx = bank * rokaj::dsp::kPadsPerBank + startOffset + i;
        const auto s = processor_.getPadSettingsCopy(padIdx);
        const bool isPlaying = processor_.getEngine().isPadPlaying(padIdx);
        const juce::Colour padCol(s.colourArgb);

        g.setColour(colours::bgDark);
        g.fillRoundedRectangle(r, 8.0f);
        g.setColour(padCol);
        g.fillRoundedRectangle(r.getX() + 2.0f, r.getY() + 2.0f, r.getWidth() - 4.0f, 4.0f, 2.0f);

        g.setColour(isPlaying ? padCol : colours::border);
        g.drawRoundedRectangle(r, 8.0f, isPlaying ? 1.8f : 1.0f);

        // Mini row captions on left edge inside strip
        g.setColour(colours::textMuted);
        g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
        const auto drawLbl = [&](const juce::Slider& sl, const char* txt) {
            const auto b = sl.getBounds();
            g.drawText(txt, r.getX() + 6.0f, static_cast<float>(b.getY()), 30.0f, static_cast<float>(b.getHeight()), juce::Justification::centredLeft);
        };
        drawLbl(strips_[i].eqLow, "LO");
        drawLbl(strips_[i].eqMid, "MID");
        drawLbl(strips_[i].eqHigh, "HI");
        drawLbl(strips_[i].comp, "CMP");
        drawLbl(strips_[i].delSend, "DEL");
        drawLbl(strips_[i].revSend, "REV");
        drawLbl(strips_[i].pan, "PAN");
    }
}

void MixerViewComponent::resized()
{
    auto area = getLocalBounds().reduced(10);

    // Top bus controls bar
    auto topBar = area.removeFromTop(28);
    padsFirstHalfBtn_.setBounds(topBar.removeFromLeft(74));
    topBar.removeFromLeft(4);
    padsSecondHalfBtn_.setBounds(topBar.removeFromLeft(78));
    topBar.removeFromLeft(6);
    clearMsButton_.setBounds(topBar.removeFromLeft(76));
    topBar.removeFromLeft(14);

    delLabel_.setBounds(topBar.removeFromLeft(70));
    delReturnSlider_.setBounds(topBar.removeFromLeft(78));
    topBar.removeFromLeft(4);
    delFbSlider_.setBounds(topBar.removeFromLeft(72));
    topBar.removeFromLeft(4);
    delDivCombo_.setBounds(topBar.removeFromLeft(60));
    topBar.removeFromLeft(14);

    revLabel_.setBounds(topBar.removeFromLeft(76));
    revReturnSlider_.setBounds(topBar.removeFromLeft(78));
    topBar.removeFromLeft(4);
    revDecaySlider_.setBounds(topBar.removeFromLeft(78));

    area.removeFromTop(10);

    // 8 Channel Strips across width
    constexpr int gap = 8;
    const int stripW = (area.getWidth() - gap * static_cast<int>(kVisibleStrips - 1)) / static_cast<int>(kVisibleStrips);

    for (std::size_t i = 0; i < kVisibleStrips; ++i)
    {
        auto col = area.removeFromLeft(stripW);
        if (i + 1 < kVisibleStrips)
            area.removeFromLeft(gap);

        stripRects_[i] = col;
        auto inner = col.reduced(6, 10);
        auto& st = strips_[i];

        st.nameLabel.setBounds(inner.removeFromTop(20));
        inner.removeFromTop(4);

        auto placeRow = [&](juce::Slider& sl) {
            auto row = inner.removeFromTop(20);
            row.removeFromLeft(28); // space for LO/MID/HI/CMP/DEL/REV/PAN caption
            sl.setBounds(row);
            inner.removeFromTop(3);
        };

        placeRow(st.eqLow);
        placeRow(st.eqMid);
        placeRow(st.eqHigh);
        placeRow(st.comp);
        placeRow(st.delSend);
        placeRow(st.revSend);
        placeRow(st.pan);

        inner.removeFromTop(4);
        auto msRow = inner.removeFromBottom(24);
        const int halfW = (msRow.getWidth() - 4) / 2;
        st.muteBtn.setBounds(msRow.removeFromLeft(halfW));
        msRow.removeFromLeft(4);
        st.soloBtn.setBounds(msRow);

        inner.removeFromBottom(6);
        st.volume.setBounds(inner);
    }
}

} // namespace rokaj::ui
