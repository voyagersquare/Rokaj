#include "ArpexAudioPlugin.h"
#include "FavoritesManager.h"
#include "ui/ArpexEditorComponent.h"

#include <algorithm>
#include <array>

namespace rokaj::host
{

namespace
{

juce::var oscLayerToVar(const rokaj::dsp::ArpexOscLayer& l)
{
    auto* o = new juce::DynamicObject();
    o->setProperty("enabled", l.enabled);
    o->setProperty("wave", static_cast<int>(l.wave));
    o->setProperty("unisonVoices", l.unisonVoices);
    o->setProperty("detune", static_cast<double>(l.detune));
    o->setProperty("stereoSpread", static_cast<double>(l.stereoSpread));
    o->setProperty("semitone", l.semitone);
    o->setProperty("fineCents", static_cast<double>(l.fineCents));
    o->setProperty("level", static_cast<double>(l.level));
    o->setProperty("fmAmount", static_cast<double>(l.fmAmount));
    o->setProperty("fmRatio", static_cast<double>(l.fmRatio));
    return juce::var(o);
}

void varToOscLayer(const juce::var& v, rokaj::dsp::ArpexOscLayer& l)
{
    auto* o = v.getDynamicObject();
    if (o == nullptr)
        return;

    if (o->hasProperty("enabled"))      l.enabled = static_cast<bool>(o->getProperty("enabled"));
    if (o->hasProperty("wave"))         l.wave = static_cast<rokaj::dsp::ArpexOscWave>(static_cast<int>(o->getProperty("wave")));
    if (o->hasProperty("unisonVoices")) l.unisonVoices = static_cast<int>(o->getProperty("unisonVoices"));
    if (o->hasProperty("detune"))       l.detune = static_cast<float>(static_cast<double>(o->getProperty("detune")));
    if (o->hasProperty("stereoSpread")) l.stereoSpread = static_cast<float>(static_cast<double>(o->getProperty("stereoSpread")));
    if (o->hasProperty("semitone"))     l.semitone = static_cast<int>(o->getProperty("semitone"));
    if (o->hasProperty("fineCents"))    l.fineCents = static_cast<float>(static_cast<double>(o->getProperty("fineCents")));
    if (o->hasProperty("level"))        l.level = static_cast<float>(static_cast<double>(o->getProperty("level")));
    if (o->hasProperty("fmAmount"))     l.fmAmount = static_cast<float>(static_cast<double>(o->getProperty("fmAmount")));
    if (o->hasProperty("fmRatio"))      l.fmRatio = static_cast<float>(static_cast<double>(o->getProperty("fmRatio")));
}

juce::var adsrToVar(const rokaj::dsp::ArpexAdsr& env)
{
    auto* o = new juce::DynamicObject();
    o->setProperty("attackMs", static_cast<double>(env.attackMs));
    o->setProperty("decayMs", static_cast<double>(env.decayMs));
    o->setProperty("sustain", static_cast<double>(env.sustain));
    o->setProperty("releaseMs", static_cast<double>(env.releaseMs));
    return juce::var(o);
}

void varToAdsr(const juce::var& v, rokaj::dsp::ArpexAdsr& env)
{
    auto* o = v.getDynamicObject();
    if (o == nullptr)
        return;

    if (o->hasProperty("attackMs"))  env.attackMs = static_cast<float>(static_cast<double>(o->getProperty("attackMs")));
    if (o->hasProperty("decayMs"))   env.decayMs = static_cast<float>(static_cast<double>(o->getProperty("decayMs")));
    if (o->hasProperty("sustain"))   env.sustain = static_cast<float>(static_cast<double>(o->getProperty("sustain")));
    if (o->hasProperty("releaseMs")) env.releaseMs = static_cast<float>(static_cast<double>(o->getProperty("releaseMs")));
}

} // namespace

ArpexAudioPlugin::ArpexAudioPlugin(int initialPresetIndex)
    : juce::AudioPluginInstance(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    const std::size_t count = rokaj::dsp::getArpexFactoryPresetCount();
    if (initialPresetIndex >= 0 && count > 0)
    {
        const std::size_t clamped = static_cast<std::size_t>(initialPresetIndex) % count;
        currentProgram_ = static_cast<int>(clamped);
        uiParams_ = rokaj::dsp::getArpexFactoryPreset(clamped);
    }
    else
    {
        currentProgram_ = -1;
        uiParams_ = rokaj::dsp::getArpexEmptyPatch();
    }
    pendingParams_ = uiParams_;
    engine_.setParams(uiParams_);
}

void ArpexAudioPlugin::fillInPluginDescription(juce::PluginDescription& description) const
{
    description.name = "Arpex";
    description.descriptiveName = kArpexBuiltInName;
    description.pluginFormatName = "Rokaj Built-In";
    description.category = "Synth";
    description.manufacturerName = "VoyagerSquare";
    description.version = "1.0.0";
    description.fileOrIdentifier = kArpexBuiltInId;
    description.isInstrument = true;
    description.numInputChannels = 0;
    description.numOutputChannels = 2;
    description.uniqueId = 0x41525058; // 'ARPX'
}

void ArpexAudioPlugin::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine_.prepare(sampleRate > 0.0 ? sampleRate : 48000.0, samplesPerBlock > 0 ? static_cast<std::size_t>(samplesPerBlock) : 512U);
    engine_.setBpm(bpmAtomic_.load(std::memory_order_relaxed));

    const juce::SpinLock::ScopedLockType lock(paramsLock_);
    engine_.setParams(uiParams_);
    paramsDirty_ = false;
}

void ArpexAudioPlugin::releaseResources()
{
    engine_.reset();
}

void ArpexAudioPlugin::setBpm(double bpm) noexcept
{
    bpmAtomic_.store(std::clamp(bpm, 40.0, 240.0), std::memory_order_relaxed);
}

rokaj::dsp::ArpexParams ArpexAudioPlugin::getParamsCopy() const
{
    const juce::SpinLock::ScopedLockType lock(paramsLock_);
    return uiParams_;
}

void ArpexAudioPlugin::setParams(const rokaj::dsp::ArpexParams& params)
{
    rokaj::dsp::ArpexParams clean = params;
    clean.sanitize();
    const juce::SpinLock::ScopedLockType lock(paramsLock_);
    uiParams_ = clean;
    pendingParams_ = clean;
    paramsDirty_ = true;
}

void ArpexAudioPlugin::loadDefaultSawtooth()
{
    loadFactoryPreset(0);
}

void ArpexAudioPlugin::loadEmptyPatch()
{
    currentProgram_ = -1;
    currentIsUserPreset_ = false;
    currentUserPresetFile_ = juce::File {};
    setParams(rokaj::dsp::getArpexEmptyPatch());
    enqueueUiAllNotesOff();
}

void ArpexAudioPlugin::loadFactoryPreset(std::size_t presetIndex)
{
    const std::size_t count = rokaj::dsp::getArpexFactoryPresetCount();
    if (count == 0)
        return;
    const std::size_t idx = presetIndex % count;
    currentProgram_ = static_cast<int>(idx);
    currentIsUserPreset_ = false;
    currentUserPresetFile_ = juce::File {};
    auto preset = rokaj::dsp::getArpexFactoryPreset(idx);
    preset.presetLoaded = true;
    setParams(preset);
}

void ArpexAudioPlugin::applyArpPatternPreset(std::size_t patternIndex)
{
    auto p = getParamsCopy();
    p.arp = rokaj::dsp::getArpexArpPattern(patternIndex);
    setParams(p);
}

juce::File ArpexAudioPlugin::getUserPresetsDirectory()
{
    auto dir = rokaj::io::FavoritesManager::getAppDataDirectory().getChildFile("ArpexUserPresets");
    if (!dir.exists())
        (void) dir.createDirectory();
    return dir;
}

std::vector<ArpexUserPresetInfo> ArpexAudioPlugin::listUserPresets()
{
    std::vector<ArpexUserPresetInfo> out;
    const auto dir = getUserPresetsDirectory();
    if (!dir.isDirectory())
        return out;

    for (const auto& entry : juce::RangedDirectoryIterator(dir, false, "*.json", juce::File::findFiles))
    {
        const auto f = entry.getFile();
        if (!f.existsAsFile())
            continue;

        juce::String displayName = f.getFileNameWithoutExtension();
        const auto parsed = juce::JSON::parse(f.loadFileAsString());
        if (auto* obj = parsed.getDynamicObject())
        {
            const auto storedName = obj->getProperty("presetName").toString().trim();
            if (storedName.isNotEmpty())
                displayName = storedName;
        }
        out.push_back(ArpexUserPresetInfo { .name = displayName, .file = f });
    }

    std::sort(out.begin(), out.end(), [](const ArpexUserPresetInfo& a, const ArpexUserPresetInfo& b) {
        return a.name.compareIgnoreCase(b.name) < 0;
    });
    return out;
}

bool ArpexAudioPlugin::saveCurrentAsUserPreset(const juce::String& presetName)
{
    const juce::String trimmed = presetName.trim();
    if (trimmed.isEmpty())
        return false;

    const juce::String safeFileName = juce::File::createLegalFileName(trimmed);
    if (safeFileName.isEmpty())
        return false;

    auto p = getParamsCopy();
    p.presetLoaded = true;
    p.presetName = trimmed.toStdString();
    p.category = "User";
    setParams(p);

    const auto file = getUserPresetsDirectory().getChildFile(safeFileName + ".json");
    const juce::String json = juce::JSON::toString(toJsonVar(), true);
    if (!file.replaceWithText(json))
        return false;

    currentProgram_ = -1;
    currentIsUserPreset_ = true;
    currentUserPresetFile_ = file;
    return true;
}

bool ArpexAudioPlugin::loadUserPreset(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    const auto parsed = juce::JSON::parse(file.loadFileAsString());
    if (!fromJsonVar(parsed))
        return false;

    auto p = getParamsCopy();
    p.presetLoaded = true;
    if (p.presetName.empty())
        p.presetName = file.getFileNameWithoutExtension().toStdString();
    p.category = "User";
    setParams(p);

    currentProgram_ = -1;
    currentIsUserPreset_ = true;
    currentUserPresetFile_ = file;
    return true;
}

bool ArpexAudioPlugin::deleteUserPreset(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;
    return file.deleteFile();
}

void ArpexAudioPlugin::enqueueUiNote(bool isNoteOn, int midiNote, float velocity) noexcept
{
    (void) uiMidiQueue_.push(UiMidiMsg {
        .isNoteOn = isNoteOn,
        .noteNumber = std::clamp(midiNote, 0, 127),
        .velocity = std::clamp(velocity, 0.05f, 1.0f)
    });
}

void ArpexAudioPlugin::enqueueUiAllNotesOff() noexcept
{
    (void) uiMidiQueue_.push(UiMidiMsg { .isNoteOn = false, .noteNumber = -1, .velocity = 0.0f });
}

void ArpexAudioPlugin::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    // Pick up latest BPM & pending parameters without ever blocking the audio thread
    engine_.setBpm(bpmAtomic_.load(std::memory_order_relaxed));
    if (paramsLock_.tryEnter())
    {
        if (paramsDirty_)
        {
            engine_.setParams(pendingParams_);
            paramsDirty_ = false;
        }
        paramsLock_.exit();
    }

    // Drain GUI audition keyboard / chord buttons
    UiMidiMsg uiMsg {};
    while (uiMidiQueue_.pop(uiMsg))
    {
        if (uiMsg.noteNumber < 0)
            engine_.allNotesOff();
        else if (uiMsg.isNoteOn)
            engine_.noteOn(uiMsg.noteNumber, uiMsg.velocity);
        else
            engine_.noteOff(uiMsg.noteNumber);
    }

    // Process incoming MIDI from Pad / Keyboard / Sequencer / Piano Roll
    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
            engine_.noteOn(msg.getNoteNumber(), std::clamp(msg.getFloatVelocity(), 0.05f, 1.0f));
        else if (msg.isNoteOff())
            engine_.noteOff(msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            engine_.allNotesOff();
    }

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() == 0)
        return;

    float* outL = buffer.getWritePointer(0);
    std::array<float, 2048> monoScratchR {};
    float* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : monoScratchR.data();

    if (buffer.getNumChannels() == 1 && numSamples > static_cast<int>(monoScratchR.size()))
    {
        buffer.clear();
        return;
    }

    engine_.process(outL, outR, static_cast<std::size_t>(numSamples));

    for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
        buffer.clear(ch, 0, numSamples);
}

juce::AudioProcessorEditor* ArpexAudioPlugin::createEditor()
{
    return new rokaj::ui::ArpexEditorComponent(*this);
}

int ArpexAudioPlugin::getNumPrograms()
{
    return static_cast<int>(rokaj::dsp::getArpexFactoryPresetCount());
}

int ArpexAudioPlugin::getCurrentProgram()
{
    return currentProgram_;
}

void ArpexAudioPlugin::setCurrentProgram(int index)
{
    if (index >= 0)
        loadFactoryPreset(static_cast<std::size_t>(index));
}

const juce::String ArpexAudioPlugin::getProgramName(int index)
{
    const auto& all = rokaj::dsp::getArpexFactoryPresets();
    if (index >= 0 && static_cast<std::size_t>(index) < all.size())
        return juce::String(all[static_cast<std::size_t>(index)].presetName);
    return {};
}

juce::var ArpexAudioPlugin::toJsonVar() const
{
    const auto p = getParamsCopy();
    auto* root = new juce::DynamicObject();
    root->setProperty("version", 1);
    root->setProperty("presetLoaded", p.presetLoaded);
    root->setProperty("presetName", juce::String(p.presetName));
    root->setProperty("category", juce::String(p.category));
    root->setProperty("programIndex", currentProgram_);

    root->setProperty("osc1", oscLayerToVar(p.osc1));
    root->setProperty("osc2", oscLayerToVar(p.osc2));
    root->setProperty("subLevel", static_cast<double>(p.subLevel));
    root->setProperty("subOctave", p.subOctave);
    root->setProperty("noiseLevel", static_cast<double>(p.noiseLevel));

    root->setProperty("filterType", static_cast<int>(p.filterType));
    root->setProperty("filterCutoffHz", static_cast<double>(p.filterCutoffHz));
    root->setProperty("filterResonance", static_cast<double>(p.filterResonance));
    root->setProperty("filterEnvAmount", static_cast<double>(p.filterEnvAmount));
    root->setProperty("filterKeyTrack", static_cast<double>(p.filterKeyTrack));
    root->setProperty("filterDrive", static_cast<double>(p.filterDrive));

    root->setProperty("ampEnv", adsrToVar(p.ampEnv));
    root->setProperty("filterEnv", adsrToVar(p.filterEnv));

    root->setProperty("monoMode", p.monoMode);
    root->setProperty("glideMs", static_cast<double>(p.glideMs));

    root->setProperty("chorusMix", static_cast<double>(p.chorusMix));
    root->setProperty("chorusDepth", static_cast<double>(p.chorusDepth));
    root->setProperty("delayMix", static_cast<double>(p.delayMix));
    root->setProperty("delayFeedback", static_cast<double>(p.delayFeedback));
    root->setProperty("delayDivision", p.delayDivision);
    root->setProperty("reverbMix", static_cast<double>(p.reverbMix));
    root->setProperty("reverbDecay", static_cast<double>(p.reverbDecay));

    root->setProperty("bassBoostDb", static_cast<double>(p.bassBoostDb));
    root->setProperty("airBoostDb", static_cast<double>(p.airBoostDb));
    root->setProperty("masterGainDb", static_cast<double>(p.masterGainDb));

    auto* arpObj = new juce::DynamicObject();
    arpObj->setProperty("enabled", p.arp.enabled);
    arpObj->setProperty("mode", static_cast<int>(p.arp.mode));
    arpObj->setProperty("rate", static_cast<int>(p.arp.rate));
    arpObj->setProperty("length", p.arp.length);
    arpObj->setProperty("octaves", p.arp.octaves);
    arpObj->setProperty("swing", static_cast<double>(p.arp.swing));
    arpObj->setProperty("globalGate", static_cast<double>(p.arp.globalGate));
    arpObj->setProperty("slideMs", static_cast<double>(p.arp.slideMs));
    arpObj->setProperty("latch", p.arp.latch);
    arpObj->setProperty("retrigger", p.arp.retrigger);

    juce::Array<juce::var> stepsArr;
    for (std::size_t i = 0; i < rokaj::dsp::kArpexMaxSteps; ++i)
    {
        const auto& s = p.arp.steps[i];
        auto* so = new juce::DynamicObject();
        so->setProperty("a", s.active);
        so->setProperty("t", s.tie);
        so->setProperty("sl", s.slide);
        so->setProperty("sm", s.semitoneOffset);
        so->setProperty("o", s.octaveOffset);
        so->setProperty("v", static_cast<double>(s.velocity));
        so->setProperty("g", static_cast<double>(s.gate));
        stepsArr.add(juce::var(so));
    }
    arpObj->setProperty("steps", stepsArr);
    root->setProperty("arp", juce::var(arpObj));

    return juce::var(root);
}

bool ArpexAudioPlugin::fromJsonVar(const juce::var& v)
{
    auto* root = v.getDynamicObject();
    if (root == nullptr)
        return false;

    rokaj::dsp::ArpexParams p = rokaj::dsp::getArpexFactoryPreset(0);
    if (root->hasProperty("presetLoaded"))   p.presetLoaded = static_cast<bool>(root->getProperty("presetLoaded"));
    if (root->hasProperty("presetName"))     p.presetName = root->getProperty("presetName").toString().toStdString();
    if (root->hasProperty("category"))       p.category = root->getProperty("category").toString().toStdString();
    if (root->hasProperty("programIndex"))   currentProgram_ = static_cast<int>(root->getProperty("programIndex"));

    varToOscLayer(root->getProperty("osc1"), p.osc1);
    varToOscLayer(root->getProperty("osc2"), p.osc2);

    if (root->hasProperty("subLevel"))        p.subLevel = static_cast<float>(static_cast<double>(root->getProperty("subLevel")));
    if (root->hasProperty("subOctave"))       p.subOctave = static_cast<int>(root->getProperty("subOctave"));
    if (root->hasProperty("noiseLevel"))      p.noiseLevel = static_cast<float>(static_cast<double>(root->getProperty("noiseLevel")));

    if (root->hasProperty("filterType"))      p.filterType = static_cast<rokaj::dsp::ArpexFilterType>(static_cast<int>(root->getProperty("filterType")));
    if (root->hasProperty("filterCutoffHz"))  p.filterCutoffHz = static_cast<float>(static_cast<double>(root->getProperty("filterCutoffHz")));
    if (root->hasProperty("filterResonance")) p.filterResonance = static_cast<float>(static_cast<double>(root->getProperty("filterResonance")));
    if (root->hasProperty("filterEnvAmount")) p.filterEnvAmount = static_cast<float>(static_cast<double>(root->getProperty("filterEnvAmount")));
    if (root->hasProperty("filterKeyTrack"))  p.filterKeyTrack = static_cast<float>(static_cast<double>(root->getProperty("filterKeyTrack")));
    if (root->hasProperty("filterDrive"))     p.filterDrive = static_cast<float>(static_cast<double>(root->getProperty("filterDrive")));

    varToAdsr(root->getProperty("ampEnv"), p.ampEnv);
    varToAdsr(root->getProperty("filterEnv"), p.filterEnv);

    if (root->hasProperty("monoMode"))        p.monoMode = static_cast<bool>(root->getProperty("monoMode"));
    if (root->hasProperty("glideMs"))         p.glideMs = static_cast<float>(static_cast<double>(root->getProperty("glideMs")));

    if (root->hasProperty("chorusMix"))       p.chorusMix = static_cast<float>(static_cast<double>(root->getProperty("chorusMix")));
    if (root->hasProperty("chorusDepth"))     p.chorusDepth = static_cast<float>(static_cast<double>(root->getProperty("chorusDepth")));
    if (root->hasProperty("delayMix"))        p.delayMix = static_cast<float>(static_cast<double>(root->getProperty("delayMix")));
    if (root->hasProperty("delayFeedback"))   p.delayFeedback = static_cast<float>(static_cast<double>(root->getProperty("delayFeedback")));
    if (root->hasProperty("delayDivision"))   p.delayDivision = static_cast<int>(root->getProperty("delayDivision"));
    if (root->hasProperty("reverbMix"))       p.reverbMix = static_cast<float>(static_cast<double>(root->getProperty("reverbMix")));
    if (root->hasProperty("reverbDecay"))     p.reverbDecay = static_cast<float>(static_cast<double>(root->getProperty("reverbDecay")));

    if (root->hasProperty("bassBoostDb"))     p.bassBoostDb = static_cast<float>(static_cast<double>(root->getProperty("bassBoostDb")));
    if (root->hasProperty("airBoostDb"))      p.airBoostDb = static_cast<float>(static_cast<double>(root->getProperty("airBoostDb")));
    if (root->hasProperty("masterGainDb"))    p.masterGainDb = static_cast<float>(static_cast<double>(root->getProperty("masterGainDb")));

    if (auto* arpObj = root->getProperty("arp").getDynamicObject())
    {
        if (arpObj->hasProperty("enabled"))    p.arp.enabled = static_cast<bool>(arpObj->getProperty("enabled"));
        if (arpObj->hasProperty("mode"))       p.arp.mode = static_cast<rokaj::dsp::ArpexArpMode>(static_cast<int>(arpObj->getProperty("mode")));
        if (arpObj->hasProperty("rate"))       p.arp.rate = static_cast<rokaj::dsp::ArpexArpRate>(static_cast<int>(arpObj->getProperty("rate")));
        if (arpObj->hasProperty("length"))     p.arp.length = static_cast<int>(arpObj->getProperty("length"));
        if (arpObj->hasProperty("octaves"))    p.arp.octaves = static_cast<int>(arpObj->getProperty("octaves"));
        if (arpObj->hasProperty("swing"))      p.arp.swing = static_cast<float>(static_cast<double>(arpObj->getProperty("swing")));
        if (arpObj->hasProperty("globalGate")) p.arp.globalGate = static_cast<float>(static_cast<double>(arpObj->getProperty("globalGate")));
        if (arpObj->hasProperty("slideMs"))    p.arp.slideMs = static_cast<float>(static_cast<double>(arpObj->getProperty("slideMs")));
        if (arpObj->hasProperty("latch"))      p.arp.latch = static_cast<bool>(arpObj->getProperty("latch"));
        if (arpObj->hasProperty("retrigger"))  p.arp.retrigger = static_cast<bool>(arpObj->getProperty("retrigger"));

        if (auto* arr = arpObj->getProperty("steps").getArray())
        {
            const int n = std::min(arr->size(), static_cast<int>(rokaj::dsp::kArpexMaxSteps));
            for (int i = 0; i < n; ++i)
            {
                if (auto* so = (*arr)[i].getDynamicObject())
                {
                    auto& s = p.arp.steps[static_cast<std::size_t>(i)];
                    if (so->hasProperty("a"))  s.active = static_cast<bool>(so->getProperty("a"));
                    if (so->hasProperty("t"))  s.tie = static_cast<bool>(so->getProperty("t"));
                    if (so->hasProperty("sl")) s.slide = static_cast<bool>(so->getProperty("sl"));
                    if (so->hasProperty("sm")) s.semitoneOffset = static_cast<int>(so->getProperty("sm"));
                    if (so->hasProperty("o"))  s.octaveOffset = static_cast<int>(so->getProperty("o"));
                    if (so->hasProperty("v"))  s.velocity = static_cast<float>(static_cast<double>(so->getProperty("v")));
                    if (so->hasProperty("g"))  s.gate = static_cast<float>(static_cast<double>(so->getProperty("g")));
                }
            }
        }
    }

    setParams(p);
    return true;
}

void ArpexAudioPlugin::getStateInformation(juce::MemoryBlock& destData)
{
    const juce::String json = juce::JSON::toString(toJsonVar(), true);
    destData.replaceAll(json.toRawUTF8(), json.getNumBytesAsUTF8());
}

void ArpexAudioPlugin::setStateInformation(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;
    const juce::String json = juce::String::fromUTF8(static_cast<const char*>(data), sizeInBytes);
    const auto parsed = juce::JSON::parse(json);
    (void) fromJsonVar(parsed);
}

} // namespace rokaj::host
