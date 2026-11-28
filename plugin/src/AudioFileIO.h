#pragma once

#include "rokaj/dsp/PatternSequencer.h"
#include "rokaj/dsp/PerformFx.h"
#include "rokaj/dsp/Types.h"

#include <array>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <vector>

namespace rokaj::io
{

struct ProjectSnapshot
{
    double bpm = 120.0;
    float swing = 0.0f;
    int quantizeDivision = 16;
    float masterGainDb = 0.0f;
    std::size_t activeBank = 0;
    std::size_t activePattern = 0;
    bool countInEnabled = false;
    bool songMode = false;
    std::vector<std::size_t> songChain {};

    std::array<rokaj::dsp::SampleBufferPtr, rokaj::dsp::kTotalPads> padSamples {};
    std::array<rokaj::dsp::PadSettings, rokaj::dsp::kTotalPads> padSettings {};
    std::array<rokaj::dsp::Pattern, rokaj::dsp::kNumPatterns> patterns {};
    rokaj::dsp::PerformFxParams fxParams {};
    rokaj::dsp::SendBusParams sendBusParams {};
};

class AudioFileIO
{
public:
    AudioFileIO();

    [[nodiscard]] juce::String getWildcardForAllFormats() const;
    [[nodiscard]] rokaj::dsp::SampleBufferPtr loadAudioFile(const juce::File& file) const;

    static bool exportWavFile(const juce::File& file, const rokaj::dsp::SampleBuffer& buffer);
    static bool saveProjectFile(const juce::File& file, const ProjectSnapshot& snapshot);
    static bool loadProjectFile(const juce::File& file, ProjectSnapshot& outSnapshot);

    static std::array<rokaj::dsp::SampleBufferPtr, 8> createDemoKit(double sampleRate = 48000.0);

private:
    static bool writeWavToStream(juce::OutputStream& stream, const rokaj::dsp::SampleBuffer& buffer);
    static rokaj::dsp::SampleBufferPtr readWavFromMemory(const void* data, std::size_t numBytes, const std::string& name);

    mutable juce::AudioFormatManager formatManager_;
};

} // namespace rokaj::io
