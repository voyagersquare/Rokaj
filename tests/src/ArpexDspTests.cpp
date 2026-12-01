#include "rokaj/dsp/ArpexEngine.h"
#include "rokaj/dsp/ArpexPresets.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

using namespace rokaj::dsp;

namespace
{

struct RenderStats
{
    float peakL = 0.0f;
    float peakR = 0.0f;
    float rmsL = 0.0f;
    float rmsR = 0.0f;
    float stereoDiff = 0.0f;
    bool allFinite = true;
};

RenderStats renderEngine(ArpexEngine& engine, std::size_t totalSamples, std::size_t blockSize = 256)
{
    RenderStats stats {};
    std::vector<float> bufL(blockSize, 0.0f);
    std::vector<float> bufR(blockSize, 0.0f);

    double sumSqL = 0.0;
    double sumSqR = 0.0;
    double sumDiff = 0.0;

    std::size_t done = 0;
    while (done < totalSamples)
    {
        const std::size_t n = std::min(blockSize, totalSamples - done);
        engine.process(bufL.data(), bufR.data(), n);
        for (std::size_t i = 0; i < n; ++i)
        {
            const float l = bufL[i];
            const float r = bufR[i];
            if (!std::isfinite(l) || !std::isfinite(r))
                stats.allFinite = false;
            stats.peakL = std::max(stats.peakL, std::abs(l));
            stats.peakR = std::max(stats.peakR, std::abs(r));
            sumSqL += static_cast<double>(l) * static_cast<double>(l);
            sumSqR += static_cast<double>(r) * static_cast<double>(r);
            sumDiff += std::abs(static_cast<double>(l) - static_cast<double>(r));
        }
        done += n;
    }

    const double invN = 1.0 / static_cast<double>(std::max<std::size_t>(1, totalSamples));
    stats.rmsL = static_cast<float>(std::sqrt(sumSqL * invN));
    stats.rmsR = static_cast<float>(std::sqrt(sumSqR * invN));
    stats.stereoDiff = static_cast<float>(sumDiff * invN);
    return stats;
}

} // namespace

TEST_CASE("Arpex factory presets and arp patterns render clean finite stereo audio", "[arpex]")
{
    const auto& presets = getArpexFactoryPresets();
    REQUIRE(presets.size() == 65);
    REQUIRE(getArpexArpPatternCount() == 10);

    // Preset 0 is Default Sawtooth (pure single-voice sawtooth, Arp off, ready for custom sound design)
    REQUIRE(presets[0].presetName == "Default Sawtooth");
    REQUIRE(presets[0].osc1.enabled);
    REQUIRE(presets[0].osc1.wave == ArpexOscWave::Saw);
    REQUIRE(presets[0].osc1.unisonVoices == 1);
    REQUIRE_FALSE(presets[0].osc2.enabled);
    REQUIRE_FALSE(presets[0].arp.enabled);

    ArpexEngine engine;
    engine.prepare(48000.0, 256);
    engine.setBpm(132.0);

    for (std::size_t i = 0; i < presets.size(); ++i)
    {
        engine.reset();
        engine.setParams(presets[i]);
        engine.noteOn(60, 0.9f);
        engine.noteOn(63, 0.85f);
        engine.noteOn(67, 0.88f);

        const auto stats = renderEngine(engine, 12000);
        REQUIRE(stats.allFinite);
        REQUIRE(stats.peakL > 0.01f);
        REQUIRE(stats.peakR > 0.01f);
        REQUIRE(stats.peakL <= 1.05f);
        REQUIRE(stats.peakR <= 1.05f);
    }
}

TEST_CASE("Arpex supersaw unison creates genuine stereo width", "[arpex]")
{
    ArpexEngine engine;
    engine.prepare(48000.0, 256);

    auto p = getArpexFactoryPreset(1);
    p.arp.enabled = false;
    p.chorusMix = 0.0f;
    p.delayMix = 0.0f;
    p.reverbMix = 0.0f;
    p.osc1.unisonVoices = 7;
    p.osc1.detune = 0.5f;
    p.osc1.stereoSpread = 0.95f;
    engine.setParams(p);

    engine.noteOn(60, 0.9f);
    const auto stats = renderEngine(engine, 8192);
    REQUIRE(stats.allFinite);
    REQUIRE(stats.rmsL > 0.02f);
    REQUIRE(stats.rmsR > 0.02f);
    REQUIRE(stats.stereoDiff > 0.01f);
}

TEST_CASE("Arpex step arpeggiator handles Up, Down, Octaves, Semitone, Tie, Slide, and Latch", "[arpex]")
{
    ArpexEngine engine;
    engine.prepare(48000.0, 256);
    engine.setBpm(120.0); // 1/16 step = 0.125s = 6000 samples

    auto p = getArpexFactoryPreset(1);
    p.arp.enabled = true;
    p.arp.mode = ArpexArpMode::Up;
    p.arp.rate = ArpexArpRate::Rate1_16;
    p.arp.length = 4;
    p.arp.octaves = 1;
    p.arp.swing = 0.0f;
    p.arp.latch = true;

    for (auto& s : p.arp.steps)
        s = ArpexStep {};

    // Step 0: active + tie, +0st; Step 1: active + slide, +1 oct; Step 2: rest; Step 3: active, +7st
    p.arp.steps[0].active = true;
    p.arp.steps[0].tie = true;
    p.arp.steps[1].active = true;
    p.arp.steps[1].slide = true;
    p.arp.steps[1].octaveOffset = 1;
    p.arp.steps[2].active = false;
    p.arp.steps[3].active = true;
    p.arp.steps[3].semitoneOffset = 7;

    engine.setParams(p);

    // Hold a single C4 (MIDI 60), then release immediately (Latch keeps it running!)
    engine.noteOn(60, 0.95f);
    (void) renderEngine(engine, 64);
    REQUIRE(engine.isArpRunning());
    REQUIRE(engine.getCurrentArpStep() == 0);
    REQUIRE(engine.getLastTriggeredMidiNote() == 60);

    engine.noteOff(60); // Latch should keep it running!

    // Advance into step 1 (after 6000 samples total)
    (void) renderEngine(engine, 6100);
    REQUIRE(engine.isArpRunning());
    REQUIRE(engine.getCurrentArpStep() == 1);
    REQUIRE(engine.getLastTriggeredMidiNote() == 72); // +1 octave

    // Advance into step 2 (rest)
    (void) renderEngine(engine, 6000);
    REQUIRE(engine.getCurrentArpStep() == 2);

    // Advance into step 3 (+7 semitones)
    (void) renderEngine(engine, 6000);
    REQUIRE(engine.getCurrentArpStep() == 3);
    REQUIRE(engine.getLastTriggeredMidiNote() == 67);

    // AllNotesOff stops latched arpeggio cleanly
    engine.allNotesOff();
    REQUIRE_FALSE(engine.isArpRunning());
}

TEST_CASE("Arpex Chord Gate mode triggers multiple voices simultaneously", "[arpex]")
{
    ArpexEngine engine;
    engine.prepare(48000.0, 256);
    engine.setBpm(128.0);

    auto p = getArpexFactoryPreset(6); // Cyber Gate Supersaw (Chord mode)
    p.monoMode = false;
    p.arp.enabled = true;
    p.arp.mode = ArpexArpMode::Chord;
    p.arp.octaves = 1;
    p.arp.steps[0].active = true;
    engine.setParams(p);

    engine.noteOn(60, 0.9f);
    engine.noteOn(64, 0.9f);
    engine.noteOn(67, 0.9f);

    const auto stats = renderEngine(engine, 256);
    REQUIRE(stats.allFinite);
    REQUIRE(engine.getActiveVoiceCount() >= 3);
}

TEST_CASE("Arpex defaults to Default Sawtooth and Empty patch remains completely silent", "[arpex]")
{
    ArpexEngine engine;
    engine.prepare(48000.0, 256);
    engine.setBpm(128.0);

    // Default engine state is Default Sawtooth (presetLoaded = true, pure Sawtooth)
    REQUIRE(engine.getParams().presetLoaded);
    REQUIRE(engine.getParams().presetName == "Default Sawtooth");
    REQUIRE(engine.getParams().osc1.wave == ArpexOscWave::Saw);

    // Switching to Empty patch silences output completely even if MIDI arrives
    engine.setParams(getArpexEmptyPatch());
    REQUIRE_FALSE(engine.getParams().presetLoaded);
    engine.noteOn(60, 0.95f);
    engine.noteOn(64, 0.90f);
    const auto silentStats = renderEngine(engine, 4096);
    REQUIRE(silentStats.allFinite);
    REQUIRE(silentStats.peakL == 0.0f);
    REQUIRE(silentStats.peakR == 0.0f);
    REQUIRE_FALSE(engine.isArpRunning());

    // Restoring Default Sawtooth plays clean Sawtooth sound immediately on noteOn
    engine.setParams(getArpexDefaultSawtoothPreset());
    engine.noteOn(60, 0.95f);
    const auto activeStats = renderEngine(engine, 4096);
    REQUIRE(activeStats.allFinite);
    REQUIRE(activeStats.peakL > 0.01f);
    REQUIRE(activeStats.peakR > 0.01f);
}
