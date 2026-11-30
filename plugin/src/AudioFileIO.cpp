#include "AudioFileIO.h"

extern "C"
{
#include "layer3.h"
}

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <random>

namespace rokaj::io
{

namespace
{
rokaj::dsp::SampleBuffer resampleLinear(const rokaj::dsp::SampleBuffer& src, double targetSampleRate)
{
    const double srcRate = src.sampleRate > 0.0 ? src.sampleRate : 44100.0;
    const double dstRate = targetSampleRate > 0.0 ? targetSampleRate : srcRate;
    if (src.empty() || std::abs(srcRate - dstRate) < 1.0)
        return src;

    const std::size_t srcLen = src.numSamples();
    const double ratio = srcRate / dstRate;
    const auto dstLen = static_cast<std::size_t>(std::max(1.0, std::round(static_cast<double>(srcLen) / ratio)));

    rokaj::dsp::SampleBuffer out {};
    out.sampleRate = dstRate;
    out.name = src.name;
    out.left.resize(dstLen);
    out.right.resize(dstLen);

    for (std::size_t i = 0; i < dstLen; ++i)
    {
        const double pos = static_cast<double>(i) * ratio;
        const auto i0 = std::min(srcLen - 1, static_cast<std::size_t>(pos));
        const auto i1 = std::min(srcLen - 1, i0 + 1);
        const float frac = static_cast<float>(pos - static_cast<double>(i0));
        out.left[i] = src.left[i0] + (src.left[i1] - src.left[i0]) * frac;
        out.right[i] = src.right[i0] + (src.right[i1] - src.right[i0]) * frac;
    }
    return out;
}
} // namespace

AudioFileIO::AudioFileIO()
{
    formatManager_.registerBasicFormats();
}

juce::String AudioFileIO::getWildcardForAllFormats() const
{
    return formatManager_.getWildcardForAllFormats();
}

rokaj::dsp::SampleBufferPtr AudioFileIO::loadAudioFile(const juce::File& file) const
{
    if (!file.existsAsFile())
        return nullptr;

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager_.createReaderFor(file));
    if (!reader || reader->lengthInSamples <= 0)
        return nullptr;

    const auto maxSamples = static_cast<juce::int64>(std::max(1.0, reader->sampleRate) * 600.0);
    const auto numSamples = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, maxSamples));
    const int numChannels = static_cast<int>(std::clamp<unsigned int>(reader->numChannels, 1U, 2U));

    juce::AudioBuffer<float> temp(numChannels, numSamples);
    if (!reader->read(&temp, 0, numSamples, 0, true, numChannels > 1))
        return nullptr;

    auto out = std::make_shared<rokaj::dsp::SampleBuffer>();
    out->sampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;
    out->name = file.getFileNameWithoutExtension().toStdString();
    out->left.resize(static_cast<std::size_t>(numSamples));
    out->right.resize(static_cast<std::size_t>(numSamples));

    const float* ch0 = temp.getReadPointer(0);
    const float* ch1 = numChannels > 1 ? temp.getReadPointer(1) : ch0;

    std::copy_n(ch0, static_cast<std::size_t>(numSamples), out->left.begin());
    std::copy_n(ch1, static_cast<std::size_t>(numSamples), out->right.begin());

    return out;
}

bool AudioFileIO::writeWavToStream(
    juce::OutputStream& stream,
    const rokaj::dsp::SampleBuffer& buffer,
    int bitDepth,
    bool mono,
    bool applyDither)
{
    if (buffer.empty())
        return false;

    const int bits = (bitDepth == 16 || bitDepth == 24 || bitDepth == 32) ? bitDepth : 24;
    const unsigned int numChannels = mono ? 1U : 2U;
    const auto numSamples = static_cast<int>(buffer.numSamples());
    juce::AudioBuffer<float> audio(static_cast<int>(numChannels), numSamples);

    if (mono)
    {
        float* dst = audio.getWritePointer(0);
        for (int i = 0; i < numSamples; ++i)
            dst[i] = 0.5f * (buffer.left[static_cast<std::size_t>(i)] + buffer.right[static_cast<std::size_t>(i)]);
    }
    else
    {
        std::copy_n(buffer.left.data(), static_cast<std::size_t>(numSamples), audio.getWritePointer(0));
        std::copy_n(buffer.right.data(), static_cast<std::size_t>(numSamples), audio.getWritePointer(1));
    }

    // Optional TPDF triangular dither for 16-bit PCM exports
    if (bits == 16 && applyDither)
    {
        std::mt19937 rng(0x524F4B4AU);
        std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
        constexpr float lsb = 1.0f / 32768.0f;
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            float* ptr = audio.getWritePointer(ch);
            for (int i = 0; i < numSamples; ++i)
            {
                const float dither = (dist(rng) + dist(rng)) * lsb;
                ptr[i] = std::clamp(ptr[i] + dither, -1.0f, 1.0f);
            }
        }
    }

    juce::WavAudioFormat wavFormat;
    juce::MemoryBlock memBlock;
    {
        auto* memStream = new juce::MemoryOutputStream(memBlock, false);
        const double sr = buffer.sampleRate > 0.0 ? buffer.sampleRate : 44100.0;
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(memStream, sr, numChannels, bits, {}, 0));
        if (!writer)
            return false;

        if (!writer->writeFromAudioSampleBuffer(audio, 0, numSamples))
            return false;
    }

    return stream.write(memBlock.getData(), memBlock.getSize());
}

bool AudioFileIO::writeMp3ToStream(
    juce::OutputStream& stream,
    const rokaj::dsp::SampleBuffer& buffer,
    int bitrateKbps,
    Mp3ChannelMode mode,
    juce::String& outError)
{
    if (buffer.empty())
    {
        outError = "Audio buffer is empty.";
        return false;
    }

    // MPEG-1 Layer 3 standard sample rates: 44100 Hz or 48000 Hz
    const int sr = (std::abs(buffer.sampleRate - 44100.0) < 500.0) ? 44100 : 48000;
    const rokaj::dsp::SampleBuffer encodedSrc = (std::abs(buffer.sampleRate - static_cast<double>(sr)) > 1.0)
        ? resampleLinear(buffer, static_cast<double>(sr))
        : buffer;

    int bitr = bitrateKbps;
    if (bitr != 128 && bitr != 160 && bitr != 192 && bitr != 256 && bitr != 320)
        bitr = 320;

    if (shine_check_config(sr, bitr) < 0)
    {
        outError = "Unsupported MP3 sample rate / bitrate combination.";
        return false;
    }

    const bool isMono = (mode == Mp3ChannelMode::Mono);
    shine_config_t config {};
    shine_set_config_mpeg_defaults(&config.mpeg);
    config.wave.channels = isMono ? PCM_MONO : PCM_STEREO;
    config.wave.samplerate = sr;
    config.mpeg.bitr = bitr;
    config.mpeg.original = 1;
    if (isMono)
        config.mpeg.mode = MONO;
    else if (mode == Mp3ChannelMode::Stereo)
        config.mpeg.mode = STEREO;
    else
        config.mpeg.mode = JOINT_STEREO;

    shine_t encoder = shine_initialise(&config);
    if (encoder == nullptr)
    {
        outError = "Failed to initialize MP3 encoder.";
        return false;
    }

    const int samplesPerPass = shine_samples_per_pass(encoder);
    const int channels = isMono ? 1 : 2;
    std::vector<int16_t> pcmChunk(static_cast<std::size_t>(samplesPerPass * channels), 0);

    auto floatToInt16 = [](float v) noexcept -> int16_t {
        const float clamped = std::clamp(v, -1.0f, 1.0f);
        const long scaled = std::lround(clamped * 32767.0f);
        return static_cast<int16_t>(std::clamp<long>(scaled, -32768L, 32767L));
    };

    const std::size_t total = encodedSrc.numSamples();
    bool ok = true;

    for (std::size_t pos = 0; pos < total; pos += static_cast<std::size_t>(samplesPerPass))
    {
        std::fill(pcmChunk.begin(), pcmChunk.end(), static_cast<int16_t>(0));
        const std::size_t avail = std::min<std::size_t>(static_cast<std::size_t>(samplesPerPass), total - pos);
        if (isMono)
        {
            for (std::size_t i = 0; i < avail; ++i)
                pcmChunk[i] = floatToInt16(0.5f * (encodedSrc.left[pos + i] + encodedSrc.right[pos + i]));
        }
        else
        {
            for (std::size_t i = 0; i < avail; ++i)
            {
                pcmChunk[i * 2] = floatToInt16(encodedSrc.left[pos + i]);
                pcmChunk[i * 2 + 1] = floatToInt16(encodedSrc.right[pos + i]);
            }
        }

        int written = 0;
        unsigned char* data = shine_encode_buffer_interleaved(encoder, pcmChunk.data(), &written);
        if (written > 0 && data != nullptr)
        {
            if (!stream.write(data, static_cast<std::size_t>(written)))
            {
                outError = "Failed to write MP3 data to disk.";
                ok = false;
                break;
            }
        }
    }

    if (ok)
    {
        int flushed = 0;
        unsigned char* tail = shine_flush(encoder, &flushed);
        if (flushed > 0 && tail != nullptr)
        {
            if (!stream.write(tail, static_cast<std::size_t>(flushed)))
            {
                outError = "Failed to flush MP3 data to disk.";
                ok = false;
            }
        }
    }

    shine_close(encoder);
    return ok;
}

bool AudioFileIO::exportAudioFile(
    const juce::File& file,
    const rokaj::dsp::SampleBuffer& rawBuffer,
    const ExportOptions& options,
    juce::String& outError)
{
    if (rawBuffer.empty())
    {
        outError = "Nothing to export (audio buffer is empty).";
        return false;
    }

    // Resample to target sample rate if requested
    double targetSr = options.sampleRate > 0.0 ? options.sampleRate : rawBuffer.sampleRate;
    if (options.format == ExportFormat::Mp3)
        targetSr = (std::abs(targetSr - 44100.0) < 500.0) ? 44100.0 : 48000.0;

    rokaj::dsp::SampleBuffer work = (std::abs(rawBuffer.sampleRate - targetSr) > 1.0)
        ? resampleLinear(rawBuffer, targetSr)
        : rawBuffer;

    // Optional Peak Normalization (-0.3 dBFS)
    if (options.normalize)
    {
        float peak = 0.0f;
        for (std::size_t i = 0; i < work.numSamples(); ++i)
            peak = std::max(peak, std::max(std::abs(work.left[i]), std::abs(work.right[i])));
        if (peak > 1e-6f)
        {
            const float gain = 0.96605f / peak; // -0.3 dBFS
            for (std::size_t i = 0; i < work.numSamples(); ++i)
            {
                work.left[i] = std::clamp(work.left[i] * gain, -1.0f, 1.0f);
                work.right[i] = std::clamp(work.right[i] * gain, -1.0f, 1.0f);
            }
        }
    }
    else if (options.format == ExportFormat::Mp3 || options.wavBitDepth < 32)
    {
        for (std::size_t i = 0; i < work.numSamples(); ++i)
        {
            work.left[i] = std::clamp(work.left[i], -1.0f, 1.0f);
            work.right[i] = std::clamp(work.right[i], -1.0f, 1.0f);
        }
    }

    if (file.existsAsFile() && !file.deleteFile())
    {
        outError = "Could not overwrite existing file: " + file.getFullPathName();
        return false;
    }

    juce::FileOutputStream outStream(file);
    if (!outStream.openedOk())
    {
        outError = "Could not open output file for writing.";
        return false;
    }

    if (options.format == ExportFormat::Mp3)
    {
        const auto effectiveMode = options.mono ? Mp3ChannelMode::Mono : options.mp3Mode;
        return writeMp3ToStream(outStream, work, options.mp3BitrateKbps, effectiveMode, outError);
    }

    if (!writeWavToStream(outStream, work, options.wavBitDepth, options.mono, options.wavDither))
    {
        outError = "Failed to encode WAV file.";
        return false;
    }
    return true;
}

bool AudioFileIO::exportWavFile(const juce::File& file, const rokaj::dsp::SampleBuffer& buffer)
{
    ExportOptions opts {};
    opts.format = ExportFormat::Wav;
    opts.sampleRate = buffer.sampleRate > 0.0 ? buffer.sampleRate : 48000.0;
    opts.wavBitDepth = 24;
    juce::String err;
    return exportAudioFile(file, buffer, opts, err);
}

rokaj::dsp::SampleBufferPtr AudioFileIO::readWavFromMemory(const void* data, std::size_t numBytes, const std::string& name)
{
    if (data == nullptr || numBytes == 0)
        return nullptr;

    juce::WavAudioFormat wavFormat;
    auto* memStream = new juce::MemoryInputStream(data, numBytes, false);
    std::unique_ptr<juce::AudioFormatReader> reader(wavFormat.createReaderFor(memStream, true));
    if (!reader || reader->lengthInSamples <= 0)
        return nullptr;

    const auto numSamples = static_cast<int>(reader->lengthInSamples);
    const int numChannels = static_cast<int>(std::clamp<unsigned int>(reader->numChannels, 1U, 2U));
    juce::AudioBuffer<float> temp(numChannels, numSamples);
    if (!reader->read(&temp, 0, numSamples, 0, true, numChannels > 1))
        return nullptr;

    auto out = std::make_shared<rokaj::dsp::SampleBuffer>();
    out->sampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;
    out->name = name;
    out->left.resize(static_cast<std::size_t>(numSamples));
    out->right.resize(static_cast<std::size_t>(numSamples));

    const float* ch0 = temp.getReadPointer(0);
    const float* ch1 = numChannels > 1 ? temp.getReadPointer(1) : ch0;
    std::copy_n(ch0, static_cast<std::size_t>(numSamples), out->left.begin());
    std::copy_n(ch1, static_cast<std::size_t>(numSamples), out->right.begin());

    return out;
}

bool AudioFileIO::saveProjectFile(const juce::File& file, const ProjectSnapshot& snapshot)
{
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty("format", "rokaj-project");
    root->setProperty("version", 2);
    root->setProperty("bpm", snapshot.bpm);
    root->setProperty("swing", static_cast<double>(snapshot.swing));
    root->setProperty("quantizeDivision", snapshot.quantizeDivision);
    root->setProperty("masterGainDb", static_cast<double>(snapshot.masterGainDb));
    root->setProperty("activeBank", static_cast<int>(snapshot.activeBank));
    root->setProperty("activePattern", static_cast<int>(snapshot.activePattern));
    root->setProperty("countInEnabled", snapshot.countInEnabled);
    root->setProperty("songMode", snapshot.songMode);

    juce::Array<juce::var> chainArr;
    for (std::size_t step : snapshot.songChain)
        chainArr.add(static_cast<int>(step));
    root->setProperty("songChain", chainArr);

    auto sendObj = std::make_unique<juce::DynamicObject>();
    sendObj->setProperty("delayReturn", static_cast<double>(snapshot.sendBusParams.delayReturn));
    sendObj->setProperty("delayFeedback", static_cast<double>(snapshot.sendBusParams.delayFeedback));
    sendObj->setProperty("delayDivision", snapshot.sendBusParams.delayDivision);
    sendObj->setProperty("reverbReturn", static_cast<double>(snapshot.sendBusParams.reverbReturn));
    sendObj->setProperty("reverbDecay", static_cast<double>(snapshot.sendBusParams.reverbDecay));
    root->setProperty("sendBus", juce::var(sendObj.release()));

    juce::ZipFile::Builder zipBuilder;
    std::vector<juce::MemoryBlock> ownedMemoryBlocks;
    ownedMemoryBlocks.reserve(rokaj::dsp::kTotalPads + 1);

    juce::Array<juce::var> padsArray;
    for (std::size_t i = 0; i < rokaj::dsp::kTotalPads; ++i)
    {
        auto padObj = std::make_unique<juce::DynamicObject>();
        const auto& s = snapshot.padSettings[i];
        padObj->setProperty("index", static_cast<int>(i));
        padObj->setProperty("startNormalized", static_cast<double>(s.startNormalized));
        padObj->setProperty("endNormalized", static_cast<double>(s.endNormalized));
        padObj->setProperty("gainDb", static_cast<double>(s.gainDb));
        padObj->setProperty("pan", static_cast<double>(s.pan));
        padObj->setProperty("pitchSemitones", static_cast<double>(s.pitchSemitones));
        padObj->setProperty("attackMs", static_cast<double>(s.attackMs));
        padObj->setProperty("releaseMs", static_cast<double>(s.releaseMs));
        padObj->setProperty("reverse", s.reverse);
        padObj->setProperty("loop", s.loop);
        padObj->setProperty("oneShot", s.oneShot);
        padObj->setProperty("chokeGroup", s.chokeGroup);
        padObj->setProperty("colourArgb", static_cast<juce::int64>(s.colourArgb));
        padObj->setProperty("stretchEnabled", s.stretchEnabled);
        padObj->setProperty("stretchBeats", s.stretchBeats);
        padObj->setProperty("stretchMode", static_cast<int>(s.stretchMode));
        padObj->setProperty("eqLowDb", static_cast<double>(s.eqLowDb));
        padObj->setProperty("eqMidDb", static_cast<double>(s.eqMidDb));
        padObj->setProperty("eqHighDb", static_cast<double>(s.eqHighDb));
        padObj->setProperty("filterCutoff", static_cast<double>(s.filterCutoff));
        padObj->setProperty("dirtAmount", static_cast<double>(s.dirtAmount));
        padObj->setProperty("compAmount", static_cast<double>(s.compAmount));
        padObj->setProperty("delaySend", static_cast<double>(s.delaySend));
        padObj->setProperty("reverbSend", static_cast<double>(s.reverbSend));
        padObj->setProperty("mute", s.mute);
        padObj->setProperty("solo", s.solo);

        if (snapshot.padSamples[i] && !snapshot.padSamples[i]->empty())
        {
            const juce::String entryName = "samples/pad_" + juce::String(static_cast<int>(i)).paddedLeft('0', 2) + ".wav";
            padObj->setProperty("sampleFile", entryName);
            padObj->setProperty("sampleName", juce::String(snapshot.padSamples[i]->name));

            juce::MemoryBlock wavBytes;
            juce::MemoryOutputStream wavStream(wavBytes, false);
            if (writeWavToStream(wavStream, *snapshot.padSamples[i]))
            {
                ownedMemoryBlocks.push_back(std::move(wavBytes));
                const auto& stored = ownedMemoryBlocks.back();
                zipBuilder.addEntry(
                    new juce::MemoryInputStream(stored.getData(), stored.getSize(), false),
                    0,
                    entryName,
                    juce::Time::getCurrentTime());
            }
        }

        if (!snapshot.padArpexStates[i].isVoid() && !snapshot.padArpexStates[i].isUndefined())
            padObj->setProperty("arpexState", snapshot.padArpexStates[i]);

        padsArray.add(juce::var(padObj.release()));
    }
    root->setProperty("pads", padsArray);

    juce::Array<juce::var> patternsArray;
    for (std::size_t p = 0; p < rokaj::dsp::kNumPatterns; ++p)
    {
        auto patObj = std::make_unique<juce::DynamicObject>();
        patObj->setProperty("lengthBars", snapshot.patterns[p].lengthBars);

        juce::Array<juce::var> eventsArray;
        for (const auto& ev : snapshot.patterns[p].events)
        {
            auto evObj = std::make_unique<juce::DynamicObject>();
            evObj->setProperty("beatPosition", ev.beatPosition);
            evObj->setProperty("padIndex", static_cast<int>(ev.padIndex));
            evObj->setProperty("velocity", static_cast<double>(ev.velocity));
            evObj->setProperty("semitoneOffset", ev.semitoneOffset);
            evObj->setProperty("durationBeats", ev.durationBeats);
            eventsArray.add(juce::var(evObj.release()));
        }
        patObj->setProperty("events", eventsArray);
        patternsArray.add(juce::var(patObj.release()));
    }
    root->setProperty("patterns", patternsArray);

    const juce::String jsonText = juce::JSON::toString(juce::var(root.release()), true);
    const auto utf8 = jsonText.toRawUTF8();
    const auto utf8Len = jsonText.getNumBytesAsUTF8();
    ownedMemoryBlocks.emplace_back(utf8, utf8Len);
    const auto& jsonBlock = ownedMemoryBlocks.back();
    zipBuilder.addEntry(
        new juce::MemoryInputStream(jsonBlock.getData(), jsonBlock.getSize(), false),
        5,
        "project.json",
        juce::Time::getCurrentTime());

    if (file.existsAsFile())
        file.deleteFile();

    juce::FileOutputStream outStream(file);
    if (!outStream.openedOk())
        return false;

    return zipBuilder.writeToStream(outStream, nullptr);
}

bool AudioFileIO::loadProjectFile(const juce::File& file, ProjectSnapshot& outSnapshot)
{
    if (!file.existsAsFile())
        return false;

    juce::ZipFile zip(file);
    const int jsonIdx = zip.getIndexOfFileName("project.json");
    if (jsonIdx < 0)
        return false;

    std::unique_ptr<juce::InputStream> jsonStream(zip.createStreamForEntry(jsonIdx));
    if (!jsonStream)
        return false;

    const juce::var parsed = juce::JSON::parse(jsonStream->readEntireStreamAsString());
    auto* root = parsed.getDynamicObject();
    if (root == nullptr)
        return false;

    outSnapshot = ProjectSnapshot {};
    outSnapshot.bpm = static_cast<double>(root->getProperty("bpm"));
    if (outSnapshot.bpm < 40.0 || outSnapshot.bpm > 240.0)
        outSnapshot.bpm = 120.0;
    outSnapshot.swing = static_cast<float>(static_cast<double>(root->getProperty("swing")));
    outSnapshot.quantizeDivision = static_cast<int>(root->getProperty("quantizeDivision"));
    outSnapshot.masterGainDb = static_cast<float>(static_cast<double>(root->getProperty("masterGainDb")));
    outSnapshot.activeBank = static_cast<std::size_t>(std::clamp(static_cast<int>(root->getProperty("activeBank")), 0, static_cast<int>(rokaj::dsp::kNumBanks - 1)));
    outSnapshot.activePattern = static_cast<std::size_t>(std::clamp(static_cast<int>(root->getProperty("activePattern")), 0, static_cast<int>(rokaj::dsp::kNumPatterns - 1)));
    if (root->hasProperty("countInEnabled"))
        outSnapshot.countInEnabled = static_cast<bool>(root->getProperty("countInEnabled"));
    if (root->hasProperty("songMode"))
        outSnapshot.songMode = static_cast<bool>(root->getProperty("songMode"));

    if (auto* chainArr = root->getProperty("songChain").getArray())
    {
        for (const auto& item : *chainArr)
            outSnapshot.songChain.push_back(static_cast<std::size_t>(std::clamp(static_cast<int>(item), 0, static_cast<int>(rokaj::dsp::kNumPatterns - 1))));
    }

    if (auto* sendObj = root->getProperty("sendBus").getDynamicObject())
    {
        if (sendObj->hasProperty("delayReturn"))
            outSnapshot.sendBusParams.delayReturn = static_cast<float>(static_cast<double>(sendObj->getProperty("delayReturn")));
        if (sendObj->hasProperty("delayFeedback"))
            outSnapshot.sendBusParams.delayFeedback = static_cast<float>(static_cast<double>(sendObj->getProperty("delayFeedback")));
        if (sendObj->hasProperty("delayDivision"))
            outSnapshot.sendBusParams.delayDivision = static_cast<int>(sendObj->getProperty("delayDivision"));
        if (sendObj->hasProperty("reverbReturn"))
            outSnapshot.sendBusParams.reverbReturn = static_cast<float>(static_cast<double>(sendObj->getProperty("reverbReturn")));
        if (sendObj->hasProperty("reverbDecay"))
            outSnapshot.sendBusParams.reverbDecay = static_cast<float>(static_cast<double>(sendObj->getProperty("reverbDecay")));
        outSnapshot.sendBusParams.bpm = outSnapshot.bpm;
        outSnapshot.sendBusParams.sanitize();
    }

    if (auto* pads = root->getProperty("pads").getArray())
    {
        for (const auto& item : *pads)
        {
            auto* obj = item.getDynamicObject();
            if (obj == nullptr)
                continue;

            const int idx = static_cast<int>(obj->getProperty("index"));
            if (idx < 0 || idx >= static_cast<int>(rokaj::dsp::kTotalPads))
                continue;

            auto& s = outSnapshot.padSettings[static_cast<std::size_t>(idx)];
            s.startNormalized = static_cast<float>(static_cast<double>(obj->getProperty("startNormalized")));
            s.endNormalized = static_cast<float>(static_cast<double>(obj->getProperty("endNormalized")));
            s.gainDb = static_cast<float>(static_cast<double>(obj->getProperty("gainDb")));
            s.pan = static_cast<float>(static_cast<double>(obj->getProperty("pan")));
            s.pitchSemitones = static_cast<float>(static_cast<double>(obj->getProperty("pitchSemitones")));
            s.attackMs = static_cast<float>(static_cast<double>(obj->getProperty("attackMs")));
            s.releaseMs = static_cast<float>(static_cast<double>(obj->getProperty("releaseMs")));
            s.reverse = static_cast<bool>(obj->getProperty("reverse"));
            s.loop = static_cast<bool>(obj->getProperty("loop"));
            s.oneShot = static_cast<bool>(obj->getProperty("oneShot"));
            s.chokeGroup = static_cast<int>(obj->getProperty("chokeGroup"));
            s.colourArgb = static_cast<std::uint32_t>(static_cast<juce::int64>(obj->getProperty("colourArgb")));

            if (obj->hasProperty("stretchEnabled"))
                s.stretchEnabled = static_cast<bool>(obj->getProperty("stretchEnabled"));
            if (obj->hasProperty("stretchBeats"))
                s.stretchBeats = static_cast<int>(obj->getProperty("stretchBeats"));
            if (obj->hasProperty("stretchMode"))
                s.stretchMode = static_cast<rokaj::dsp::StretchMode>(static_cast<int>(obj->getProperty("stretchMode")));
            if (obj->hasProperty("eqLowDb"))
                s.eqLowDb = static_cast<float>(static_cast<double>(obj->getProperty("eqLowDb")));
            if (obj->hasProperty("eqMidDb"))
                s.eqMidDb = static_cast<float>(static_cast<double>(obj->getProperty("eqMidDb")));
            if (obj->hasProperty("eqHighDb"))
                s.eqHighDb = static_cast<float>(static_cast<double>(obj->getProperty("eqHighDb")));
            if (obj->hasProperty("filterCutoff"))
                s.filterCutoff = static_cast<float>(static_cast<double>(obj->getProperty("filterCutoff")));
            if (obj->hasProperty("dirtAmount"))
                s.dirtAmount = static_cast<float>(static_cast<double>(obj->getProperty("dirtAmount")));
            if (obj->hasProperty("compAmount"))
                s.compAmount = static_cast<float>(static_cast<double>(obj->getProperty("compAmount")));
            if (obj->hasProperty("delaySend"))
                s.delaySend = static_cast<float>(static_cast<double>(obj->getProperty("delaySend")));
            if (obj->hasProperty("reverbSend"))
                s.reverbSend = static_cast<float>(static_cast<double>(obj->getProperty("reverbSend")));
            if (obj->hasProperty("mute"))
                s.mute = static_cast<bool>(obj->getProperty("mute"));
            if (obj->hasProperty("solo"))
                s.solo = static_cast<bool>(obj->getProperty("solo"));

            s.sanitize();

            const juce::String sampleFile = obj->getProperty("sampleFile").toString();
            const juce::String sampleName = obj->getProperty("sampleName").toString();
            if (sampleFile.isNotEmpty())
            {
                const int entryIdx = zip.getIndexOfFileName(sampleFile);
                if (entryIdx >= 0)
                {
                    std::unique_ptr<juce::InputStream> wavStream(zip.createStreamForEntry(entryIdx));
                    if (wavStream)
                    {
                        juce::MemoryBlock mem;
                        wavStream->readIntoMemoryBlock(mem);
                        outSnapshot.padSamples[static_cast<std::size_t>(idx)] = readWavFromMemory(
                            mem.getData(),
                            mem.getSize(),
                            sampleName.isNotEmpty() ? sampleName.toStdString() : ("Pad " + std::to_string(idx + 1)));
                    }
                }
            }

            if (obj->hasProperty("arpexState"))
                outSnapshot.padArpexStates[static_cast<std::size_t>(idx)] = obj->getProperty("arpexState");
        }
    }

    if (auto* patterns = root->getProperty("patterns").getArray())
    {
        for (int p = 0; p < std::min<int>(patterns->size(), static_cast<int>(rokaj::dsp::kNumPatterns)); ++p)
        {
            auto* obj = (*patterns)[p].getDynamicObject();
            if (obj == nullptr)
                continue;

            auto& pat = outSnapshot.patterns[static_cast<std::size_t>(p)];
            pat.lengthBars = std::clamp(static_cast<int>(obj->getProperty("lengthBars")), 1, 8);
            pat.events.clear();

            if (auto* events = obj->getProperty("events").getArray())
            {
                for (const auto& evVar : *events)
                {
                    auto* evObj = evVar.getDynamicObject();
                    if (evObj == nullptr)
                        continue;

                    rokaj::dsp::SeqEvent ev {};
                    ev.beatPosition = static_cast<double>(evObj->getProperty("beatPosition"));
                    ev.padIndex = static_cast<std::size_t>(std::clamp(static_cast<int>(evObj->getProperty("padIndex")), 0, static_cast<int>(rokaj::dsp::kTotalPads - 1)));
                    ev.velocity = static_cast<float>(static_cast<double>(evObj->getProperty("velocity")));
                    ev.semitoneOffset = static_cast<int>(evObj->getProperty("semitoneOffset"));
                    if (evObj->hasProperty("durationBeats"))
                        ev.durationBeats = std::max(0.0, static_cast<double>(evObj->getProperty("durationBeats")));
                    pat.events.push_back(ev);
                }
            }
        }
    }

    return true;
}

std::array<rokaj::dsp::SampleBufferPtr, 8> AudioFileIO::createDemoKit(double sampleRate)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    std::array<rokaj::dsp::SampleBufferPtr, 8> kit {};

    auto makeBuf = [&](const char* name, double durationSec) {
        auto b = std::make_shared<rokaj::dsp::SampleBuffer>();
        b->sampleRate = sr;
        b->name = name;
        const auto len = static_cast<std::size_t>(std::max(1.0, std::round(durationSec * sr)));
        b->left.assign(len, 0.0f);
        b->right.assign(len, 0.0f);
        return b;
    };

    std::uint32_t seed = 0x12345678U;
    auto nextNoise = [&]() -> float {
        seed = seed * 1664525U + 1013904223U;
        return (static_cast<float>((seed >> 8) & 0x00FFFFFFU) / 8388608.0f) - 1.0f;
    };

    {
        auto b = makeBuf("Kick 808", 0.45);
        double phase = 0.0;
        for (std::size_t i = 0; i < b->left.size(); ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const double freq = 48.0 + 135.0 * std::exp(-t * 32.0);
            phase += (2.0 * std::numbers::pi * freq) / sr;
            const double env = std::exp(-t * 7.5);
            const float s = static_cast<float>(std::tanh(std::sin(phase) * env * 1.6));
            b->left[i] = s;
            b->right[i] = s;
        }
        kit[0] = b;
    }

    {
        auto b = makeBuf("Snare", 0.26);
        double phase = 0.0;
        for (std::size_t i = 0; i < b->left.size(); ++i)
        {
            const double t = static_cast<double>(i) / sr;
            phase += (2.0 * std::numbers::pi * (185.0 + 70.0 * std::exp(-t * 45.0))) / sr;
            const float tone = static_cast<float>(std::sin(phase) * std::exp(-t * 22.0) * 0.65);
            const float noise = nextNoise() * static_cast<float>(std::exp(-t * 16.0) * 0.65);
            const float s = std::tanh(tone + noise);
            b->left[i] = s;
            b->right[i] = s;
        }
        kit[1] = b;
    }

    {
        auto b = makeBuf("Closed Hat", 0.09);
        float prev = 0.0f;
        for (std::size_t i = 0; i < b->left.size(); ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const float n = nextNoise();
            const float hp = n - prev * 0.88f;
            prev = n;
            const float s = hp * static_cast<float>(std::exp(-t * 58.0) * 0.65);
            b->left[i] = s;
            b->right[i] = s;
        }
        kit[2] = b;
    }

    {
        auto b = makeBuf("Open Hat", 0.42);
        float prev = 0.0f;
        for (std::size_t i = 0; i < b->left.size(); ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const float n = nextNoise();
            const float hp = n - prev * 0.9f;
            prev = n;
            const float s = hp * static_cast<float>(std::exp(-t * 9.5) * 0.55);
            b->left[i] = s;
            b->right[i] = s;
        }
        kit[3] = b;
    }

    {
        auto b = makeBuf("Clap", 0.24);
        for (std::size_t i = 0; i < b->left.size(); ++i)
        {
            const double t = static_cast<double>(i) / sr;
            double burst = 0.0;
            if (t < 0.036)
                burst = std::exp(-std::fmod(t, 0.012) * 260.0);
            const double tail = std::exp(-std::max(0.0, t - 0.03) * 18.0) * 0.7;
            const float s = nextNoise() * static_cast<float>((burst * 0.75 + tail) * 0.75);
            b->left[i] = s;
            b->right[i] = s;
        }
        kit[4] = b;
    }

    {
        auto b = makeBuf("Rimshot", 0.08);
        for (std::size_t i = 0; i < b->left.size(); ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const float s = static_cast<float>(
                (std::sin(2.0 * std::numbers::pi * 460.0 * t) * 0.7
                 + std::sin(2.0 * std::numbers::pi * 1650.0 * t) * 0.4)
                * std::exp(-t * 75.0));
            b->left[i] = s;
            b->right[i] = s;
        }
        kit[5] = b;
    }

    {
        auto b = makeBuf("Bass C", 0.85);
        for (std::size_t i = 0; i < b->left.size(); ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const double f = 65.406;
            const double env = std::min(1.0, t / 0.008) * std::exp(-t * 2.6);
            const float s = static_cast<float>(std::tanh((std::sin(2.0 * std::numbers::pi * f * t)
                + 0.35 * std::sin(4.0 * std::numbers::pi * f * t)) * env * 1.3));
            b->left[i] = s;
            b->right[i] = s;
        }
        kit[6] = b;
    }

    {
        auto b = makeBuf("LoFi Chord", 1.1);
        constexpr std::array<double, 5> freqs { 261.63, 311.13, 392.00, 466.16, 587.33 };
        for (std::size_t i = 0; i < b->left.size(); ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const double env = std::min(1.0, t / 0.015) * std::exp(-t * 2.4);
            double sumL = 0.0;
            double sumR = 0.0;
            for (std::size_t k = 0; k < freqs.size(); ++k)
            {
                const double detune = 1.0 + (static_cast<double>(k) - 2.0) * 0.0025;
                sumL += std::sin(2.0 * std::numbers::pi * freqs[k] * detune * t);
                sumR += std::sin(2.0 * std::numbers::pi * freqs[k] / detune * t);
            }
            b->left[i] = static_cast<float>(std::tanh(sumL * 0.22 * env));
            b->right[i] = static_cast<float>(std::tanh(sumR * 0.22 * env));
        }
        kit[7] = b;
    }

    return kit;
}

} // namespace rokaj::io
