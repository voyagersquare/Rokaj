#pragma once

#include "../PluginProcessor.h"

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace rokaj::ui
{

class ExportDialogComponent final : public juce::Component
{
public:
    explicit ExportDialogComponent(RokajAudioProcessor& processor);

    std::function<void()> onRequestClose;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void setFormat(rokaj::io::ExportFormat fmt);
    void updateOutputFileExtension();
    void updateControlStates();
    void openBrowseDialog();
    void runExport();

    RokajAudioProcessor& processor_;
    rokaj::io::ExportFormat selectedFormat_ = rokaj::io::ExportFormat::Wav;

    juce::Label headerLabel_;
    juce::Label sourceLabel_;
    juce::ComboBox sourceCombo_;

    juce::Label formatLabel_;
    juce::TextButton wavFormatBtn_ { "WAV (Uncompressed)" };
    juce::TextButton mp3FormatBtn_ { "MP3 (Compressed)" };

    juce::Label sampleRateLabel_;
    juce::ComboBox sampleRateCombo_;

    juce::Label channelsLabel_;
    juce::ComboBox channelsCombo_;

    // WAV specific
    juce::Label wavBitDepthLabel_;
    juce::ComboBox wavBitDepthCombo_;
    juce::Label wavDitherLabel_;
    juce::ComboBox wavDitherCombo_;

    // MP3 specific
    juce::Label mp3BitrateLabel_;
    juce::ComboBox mp3BitrateCombo_;
    juce::Label mp3ModeLabel_;
    juce::ComboBox mp3ModeCombo_;

    // Common render / mastering options
    juce::Label tailLabel_;
    juce::ComboBox tailCombo_;
    juce::TextButton normalizeBtn_ { "Normalize (-0.3 dBFS)" };

    // Output file row
    juce::Label outputLabel_;
    juce::TextEditor outputPathEdit_;
    juce::TextButton browseBtn_ { "Browse..." };

    juce::Label statusLabel_;
    juce::TextButton cancelBtn_ { "Cancel" };
    juce::TextButton exportBtn_ { "Export Audio" };

    juce::Rectangle<int> wavCardBounds_;
    juce::Rectangle<int> mp3CardBounds_;

    std::unique_ptr<juce::FileChooser> fileChooser_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExportDialogComponent)
};

} // namespace rokaj::ui
