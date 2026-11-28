#include "AudioFileIO.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>

namespace rokaj::io
{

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

    // Limit to 10 minutes max to protect memory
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

bool AudioFileIO::writeWavToStream(juce::OutputStream& stream, const rokaj::dsp::SampleBuffer& buffer)
{
    if (buffer.empty())
        return false;

    const auto numSamples = static_cast<int>(buffer.numSamples());
    juce::AudioBuffer<float> audio(2, numSamples);
    std::copy_n(buffer.left.data(), static_cast<std::size_t>(numSamples), audio.getWritePointer(0));
    std::copy_n(buffer.right.data(), static_cast<std::size_t>(numSamples), audio.getWritePointer(1));

    juce::WavAudioFormat wavFormat;
    // Wrap stream with non-owning dummy if needed — createWriterFor takes ownership,
    // so write to a MemoryOutputStream first when embedding inside ZipFile, or FileOutputStream directly.
    juce::MemoryBlock memBlock;
    {
        auto* memStream = new juce::MemoryOutputStream(memBlock, false);
        const double sr = buffer.sampleRate > 0.0 ? buffer.sampleRate : 44100.0;
        std::unique_ptr<juce::AudioFormatWriter> writer(
            wavFormat.createWriterFor(memStream, sr, 2U, 24, {}, 0));
        if (!writer)
            return false;

        if (!writer->writeFromAudioSampleBuffer(audio, 0, numSamples))
            return false;
    }

    return stream.write(memBlock.getData(), memBlock.getSize());
}

bool AudioFileIO::exportWavFile(const juce::File& file, const rokaj::dsp::SampleBuffer& buffer)
{
    if (buffer.empty())
        return false;

    if (file.existsAsFile())
        file.deleteFile();

    juce::FileOutputStream outStream(file);
    if (!outStream.openedOk())
        return false;

    return writeWavToStream(outStream, buffer);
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
    root->setProperty("version", 1);
    root->setProperty("bpm", snapshot.bpm);
    root->setProperty("swing", static_cast<double>(snapshot.swing));
    root->setProperty("quantizeDivision", snapshot.quantizeDivision);
    root->setProperty("masterGainDb", static_cast<double>(snapshot.masterGainDb));
    root->setProperty("activeBank", static_cast<int>(snapshot.activeBank));
    root->setProperty("activePattern", static_cast<int>(snapshot.activePattern));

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

    // Deterministic LCG noise generator
    std::uint32_t seed = 0x12345678U;
    auto nextNoise = [&]() -> float {
        seed = seed * 1664525U + 1013904223U;
        return (static_cast<float>((seed >> 8) & 0x00FFFFFFU) / 8388608.0f) - 1.0f;
    };

    // 0: Punchy Kick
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

    // 1: Crisp Snare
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

    // 2: Closed Hi-Hat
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

    // 3: Open Hi-Hat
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

    // 4: Clap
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

    // 5: Rim / Perc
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

    // 6: Sub Bass C2 (playable chromatically!)
    {
        auto b = makeBuf("Bass C", 0.85);
        for (std::size_t i = 0; i < b->left.size(); ++i)
        {
            const double t = static_cast<double>(i) / sr;
            const double f = 65.406; // C2
            const double env = std::min(1.0, t / 0.008) * std::exp(-t * 2.6);
            const float s = static_cast<float>(std::tanh((std::sin(2.0 * std::numbers::pi * f * t)
                + 0.35 * std::sin(4.0 * std::numbers::pi * f * t)) * env * 1.3));
            b->left[i] = s;
            b->right[i] = s;
        }
        kit[6] = b;
    }

    // 7: Lo-Fi Rhodes Minor9 Chord Stab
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
