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
    std::array<juce::var, rokaj::dsp::kTotalPads> padArpexStates {};
    std::array<rokaj::dsp::Pattern, rokaj::dsp::kNumPatterns> patterns {};
    rokaj::dsp::PerformFxParams fxParams {};
    rokaj::dsp::SendBusParams sendBusParams {};
};

enum class ExportFormat : int
{
    Wav = 0,
    Mp3 = 1
};

enum class ExportSource : int
{
    ActivePattern = 0,
    FullSong = 1,
    SelectedPad = 2
};

enum class Mp3ChannelMode : int
{
    JointStereo = 0,
    Stereo = 1,
    Mono = 2
};

struct ExportOptions
{
    ExportSource source = ExportSource::ActivePattern;
    ExportFormat format = ExportFormat::Wav;
    double sampleRate = 48000.0;        // 44100, 48000, 96000 (WAV)
    int wavBitDepth = 24;               // 16, 24, 32 (32 = IEEE float)
    bool wavDither = false;             // TPDF triangular dither (for 16-bit WAV)
    int mp3BitrateKbps = 320;           // 128, 192, 256, 320
    Mp3ChannelMode mp3Mode = Mp3ChannelMode::JointStereo;
    bool mono = false;                  // Sum stereo to mono
    bool normalize = false;             // Peak normalize to -0.3 dBFS
    double tailSeconds = 0.0;           // Extra reverb/delay release tail
};

class AudioFileIO
{
public:
    AudioFileIO();

    [[nodiscard]] juce::String getWildcardForAllFormats() const;
    [[nodiscard]] rokaj::dsp::SampleBufferPtr loadAudioFile(const juce::File& file) const;

    static bool exportWavFile(const juce::File& file, const rokaj::dsp::SampleBuffer& buffer);
    static bool exportAudioFile(
        const juce::File& file,
        const rokaj::dsp::SampleBuffer& buffer,
        const ExportOptions& options,
        juce::String& outError);
    static bool saveProjectFile(const juce::File& file, const ProjectSnapshot& snapshot);
    static bool loadProjectFile(const juce::File& file, ProjectSnapshot& outSnapshot);

    static std::array<rokaj::dsp::SampleBufferPtr, 8> createDemoKit(double sampleRate = 48000.0);

private:
    static bool writeWavToStream(
        juce::OutputStream& stream,
        const rokaj::dsp::SampleBuffer& buffer,
        int bitDepth = 24,
        bool mono = false,
        bool applyDither = false);
    static bool writeMp3ToStream(
        juce::OutputStream& stream,
        const rokaj::dsp::SampleBuffer& buffer,
        int bitrateKbps,
        Mp3ChannelMode mode,
        juce::String& outError);
    static rokaj::dsp::SampleBufferPtr readWavFromMemory(const void* data, std::size_t numBytes, const std::string& name);

    mutable juce::AudioFormatManager formatManager_;
};

} // namespace rokaj::io
