#include "rokaj/dsp/ArpexPresets.h"

#include <initializer_list>

namespace rokaj::dsp
{

namespace
{

void applyStepMask(
    ArpexArpParams& arp,
    std::initializer_list<int> activeMask,
    std::initializer_list<int> octMask = {},
    std::initializer_list<int> semiMask = {},
    std::initializer_list<int> tieMask = {},
    std::initializer_list<int> slideMask = {},
    std::initializer_list<float> velMask = {},
    std::initializer_list<float> gateMask = {})
{
    for (auto& s : arp.steps)
        s = ArpexStep {};

    std::size_t idx = 0;
    for (const int a : activeMask)
    {
        if (idx >= kArpexMaxSteps) break;
        arp.steps[idx++].active = (a != 0);
    }

    idx = 0;
    for (const int o : octMask)
    {
        if (idx >= kArpexMaxSteps) break;
        arp.steps[idx++].octaveOffset = o;
    }

    idx = 0;
    for (const int sm : semiMask)
    {
        if (idx >= kArpexMaxSteps) break;
        arp.steps[idx++].semitoneOffset = sm;
    }

    idx = 0;
    for (const int t : tieMask)
    {
        if (idx >= kArpexMaxSteps) break;
        arp.steps[idx++].tie = (t != 0);
    }

    idx = 0;
    for (const int sl : slideMask)
    {
        if (idx >= kArpexMaxSteps) break;
        arp.steps[idx++].slide = (sl != 0);
    }

    idx = 0;
    for (const float v : velMask)
    {
        if (idx >= kArpexMaxSteps) break;
        arp.steps[idx++].velocity = v;
    }

    idx = 0;
    for (const float g : gateMask)
    {
        if (idx >= kArpexMaxSteps) break;
        arp.steps[idx++].gate = g;
    }
}

std::vector<ArpexArpPatternPreset> buildArpPatterns()
{
    std::vector<ArpexArpPatternPreset> list;
    list.reserve(10);

    // 0: Init 16th Straight
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::Up;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 16;
        a.octaves = 2;
        a.globalGate = 0.78f;
        applyStepMask(
            a,
            { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
            {},
            {},
            {},
            { 1.0f,0.72f,0.82f,0.70f, 0.96f,0.72f,0.82f,0.70f, 1.0f,0.72f,0.82f,0.70f, 0.96f,0.75f,0.88f,0.78f });
        a.sanitize();
        list.push_back({ "Init 16th Straight", a });
    }

    // 1: Trance Anthem 16
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::Up;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 16;
        a.octaves = 2;
        a.globalGate = 0.72f;
        applyStepMask(
            a,
            { 1,1,0,1, 1,0,1,1, 1,1,0,1, 1,0,1,1 },
            { 0,0,0,1, 0,0,1,0, 0,1,0,1, 0,0,1,1 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
            { 1.0f,0.75f,0.6f,0.95f, 0.80f,0.6f,0.92f,0.76f, 1.0f,0.78f,0.6f,0.95f, 0.82f,0.6f,0.94f,0.88f },
            { 0.65f,0.55f,0.5f,0.78f, 0.62f,0.5f,0.75f,0.58f, 0.65f,0.55f,0.5f,0.78f, 0.62f,0.5f,0.82f,0.68f });
        a.sanitize();
        list.push_back({ "Trance Anthem 16", a });
    }

    // 2: Eurodance Octaves
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::UpDown;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 16;
        a.octaves = 1;
        a.globalGate = 0.74f;
        applyStepMask(
            a,
            { 1,1,1,1, 0,1,1,1, 1,1,1,1, 0,1,1,1 },
            { 0,1,0,1, 0,0,1,0, 0,1,0,1, 0,1,0,1 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
            { 0,0,1,0, 0,0,0,0, 0,0,1,0, 0,0,0,0 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,1 },
            { 1.0f,0.85f,0.90f,0.82f, 0.7f,0.95f,0.84f,0.78f, 1.0f,0.85f,0.90f,0.82f, 0.7f,0.96f,0.88f,0.92f });
        a.sanitize();
        list.push_back({ "Eurodance Octaves", a });
    }

    // 3: Acid Slide Groove
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::Order;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 16;
        a.octaves = 1;
        a.swing = 0.08f;
        a.slideMs = 58.0f;
        a.globalGate = 0.75f;
        applyStepMask(
            a,
            { 1,1,1,0, 1,1,1,1, 1,0,1,1, 1,1,1,1 },
            { 0,0,1,0, 0,1,0,0, 0,0,1,0, -1,0,1,0 },
            { 0,0,0,0, 3,0,7,5, 0,0,0,3, 0,5,7,10 },
            { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,1,0,0 },
            { 0,1,1,0, 0,0,1,0, 0,0,0,1, 0,0,1,1 },
            { 1.0f,0.72f,0.98f,0.6f, 0.80f,0.96f,0.74f,0.82f, 0.98f,0.6f,0.90f,0.78f, 0.86f,0.96f,0.88f,0.76f },
            { 0.95f,0.52f,0.72f,0.5f, 0.58f,0.92f,0.55f,0.60f, 0.70f,0.5f,0.92f,0.58f, 0.65f,0.92f,0.68f,0.58f });
        a.sanitize();
        list.push_back({ "Acid Slide Groove", a });
    }

    // 4: Trap Dark Bounce
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::Down;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 16;
        a.octaves = 2;
        a.swing = 0.12f;
        a.globalGate = 0.68f;
        applyStepMask(
            a,
            { 1,0,1,1, 0,1,1,0, 1,0,1,1, 1,0,1,1 },
            { 0,0,0,1, 0,0,0,0, 0,0,1,0, 0,0,0,-1 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
            { 0,0,0,0, 0,0,1,0, 0,0,0,0, 0,0,1,0 },
            { 0.98f,0.6f,0.78f,0.88f, 0.6f,0.72f,0.94f,0.6f, 0.96f,0.6f,0.82f,0.74f, 0.92f,0.6f,0.80f,0.70f },
            { 0.75f,0.5f,0.55f,0.68f, 0.5f,0.58f,0.72f,0.5f, 0.75f,0.5f,0.60f,0.55f, 0.68f,0.5f,0.62f,0.55f });
        a.sanitize();
        list.push_back({ "Trap Dark Bounce", a });
    }

    // 5: Rolling 32-Step Epic
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::UpDown;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 32;
        a.octaves = 3;
        a.globalGate = 0.74f;
        applyStepMask(
            a,
            { 1,1,1,0, 1,1,0,1, 1,1,1,0, 1,0,1,1,  1,1,1,1, 0,1,1,1, 1,1,0,1, 1,1,1,1 },
            { 0,0,0,0, 0,1,0,0, 0,0,1,0, 1,0,0,0,  0,0,1,1, 0,0,1,0, 1,1,0,1, 0,1,1,2 },
            {},
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,1,0 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,1,  0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,1 });
        a.sanitize();
        list.push_back({ "Rolling 32-Step Epic", a });
    }

    // 6: Syncopated Pluck
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::Up;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 16;
        a.octaves = 2;
        a.globalGate = 0.60f;
        applyStepMask(
            a,
            { 1,0,0,1, 0,0,1,0, 1,0,0,1, 0,1,0,1 },
            { 0,0,0,0, 0,0,1,0, 0,0,0,1, 0,0,0,1 },
            {},
            {},
            {},
            { 1.0f,0.6f,0.6f,0.92f, 0.6f,0.6f,0.95f,0.6f, 0.98f,0.6f,0.6f,0.90f, 0.6f,0.82f,0.6f,0.88f },
            { 0.52f,0.5f,0.5f,0.55f, 0.5f,0.5f,0.60f,0.5f, 0.52f,0.5f,0.5f,0.58f, 0.5f,0.50f,0.5f,0.62f });
        a.sanitize();
        list.push_back({ "Syncopated Pluck", a });
    }

    // 7: Tie & Glide Lead
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::Up;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 16;
        a.octaves = 2;
        a.slideMs = 75.0f;
        a.globalGate = 0.88f;
        applyStepMask(
            a,
            { 1,1,1,1, 1,1,0,1, 1,1,1,1, 1,0,1,1 },
            { 0,0,0,1, 1,0,0,0, 0,0,1,1, 0,0,0,1 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
            { 1,0,1,0, 1,0,0,1, 1,0,1,0, 0,0,1,0 },
            { 0,1,0,1, 0,1,0,0, 0,1,0,1, 0,0,0,1 });
        a.sanitize();
        list.push_back({ "Tie & Glide Lead", a });
    }

    // 8: Staircase Up-Down
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::UpDown;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 16;
        a.octaves = 2;
        a.globalGate = 0.72f;
        applyStepMask(
            a,
            { 1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1 },
            { 0,0,0,1, 1,1,0,0, 0,1,1,2, 1,1,0,0 },
            {},
            {},
            {},
            { 0.95f,0.76f,0.82f,1.0f, 0.85f,0.78f,0.80f,0.72f, 0.95f,0.80f,0.88f,1.0f, 0.88f,0.80f,0.76f,0.70f });
        a.sanitize();
        list.push_back({ "Staircase Up-Down", a });
    }

    // 9: Chord Stabs Gate (Nexus TranceGate style)
    {
        ArpexArpParams a {};
        a.enabled = true;
        a.mode = ArpexArpMode::Chord;
        a.rate = ArpexArpRate::Rate1_16;
        a.length = 16;
        a.octaves = 1;
        a.globalGate = 0.72f;
        applyStepMask(
            a,
            { 1,1,0,1, 1,0,1,0, 1,1,0,1, 0,1,1,0 },
            { 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0 },
            {},
            { 1,0,0,0, 0,0,0,0, 1,0,0,0, 0,1,0,0 },
            {},
            { 1.0f,0.82f,0.5f,0.95f, 0.86f,0.5f,0.92f,0.5f, 1.0f,0.82f,0.5f,0.96f, 0.5f,0.88f,0.92f,0.5f },
            { 0.92f,0.55f,0.5f,0.68f, 0.62f,0.5f,0.72f,0.5f, 0.92f,0.55f,0.5f,0.74f, 0.5f,0.92f,0.65f,0.5f });
        a.sanitize();
        list.push_back({ "Chord Stabs Gate", a });
    }

    return list;
}

std::vector<ArpexParams> buildFactoryPresets()
{
    const auto& arpPats = getArpexArpPatternPresets();
    std::vector<ArpexParams> presets;
    presets.reserve(24);

    // =========================================================================
    // EDM / TRANCE / EURODANCE (12 Presets)
    // =========================================================================

    // 1. Euphoric Supersaw Arp
    {
        ArpexParams p {};
        p.presetName = "Euphoric Supersaw Arp";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 7, 0.42f, 0.88f, 0, 0.0f, 0.88f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::SuperSaw, 5, 0.30f, 0.75f, 12, 5.0f, 0.48f, 0.0f, 2.0f };
        p.subLevel = 0.30f;
        p.subOctave = -1;
        p.noiseLevel = 0.05f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 2400.0f;
        p.filterResonance = 0.24f;
        p.filterEnvAmount = 0.62f;
        p.filterKeyTrack = 0.50f;
        p.filterDrive = 0.16f;
        p.ampEnv = { 2.5f, 260.0f, 0.68f, 260.0f };
        p.filterEnv = { 2.0f, 240.0f, 0.22f, 220.0f };
        p.chorusMix = 0.30f;
        p.chorusDepth = 0.45f;
        p.delayMix = 0.30f;
        p.delayFeedback = 0.45f;
        p.delayDivision = 6;
        p.reverbMix = 0.36f;
        p.reverbDecay = 0.78f;
        p.bassBoostDb = 1.5f;
        p.airBoostDb = 2.5f;
        p.masterGainDb = -3.0f;
        p.arp = arpPats[1].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 2. Eurodance 99 Lead
    {
        ArpexParams p {};
        p.presetName = "Eurodance 99 Lead";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 5, 0.28f, 0.70f, 0, 0.0f, 0.86f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Pulse, 3, 0.20f, 0.60f, 0, -7.0f, 0.56f, 0.0f, 2.0f };
        p.subLevel = 0.22f;
        p.subOctave = -1;
        p.noiseLevel = 0.03f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 4200.0f;
        p.filterResonance = 0.30f;
        p.filterEnvAmount = 0.52f;
        p.filterKeyTrack = 0.55f;
        p.filterDrive = 0.26f;
        p.ampEnv = { 1.5f, 180.0f, 0.75f, 190.0f };
        p.filterEnv = { 1.0f, 160.0f, 0.32f, 160.0f };
        p.chorusMix = 0.36f;
        p.chorusDepth = 0.52f;
        p.delayMix = 0.28f;
        p.delayFeedback = 0.40f;
        p.delayDivision = 6;
        p.reverbMix = 0.28f;
        p.reverbDecay = 0.65f;
        p.bassBoostDb = 1.0f;
        p.airBoostDb = 3.0f;
        p.masterGainDb = -3.0f;
        p.arp = arpPats[2].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 3. Trance Pluck Anthem
    {
        ArpexParams p {};
        p.presetName = "Trance Pluck Anthem";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::PluckWave, 5, 0.26f, 0.82f, 0, 0.0f, 0.90f, 0.12f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Saw, 3, 0.18f, 0.65f, 12, 3.0f, 0.45f, 0.0f, 2.0f };
        p.subLevel = 0.18f;
        p.subOctave = -1;
        p.noiseLevel = 0.06f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 620.0f;
        p.filterResonance = 0.28f;
        p.filterEnvAmount = 0.84f;
        p.filterKeyTrack = 0.60f;
        p.filterDrive = 0.15f;
        p.ampEnv = { 1.0f, 190.0f, 0.10f, 240.0f };
        p.filterEnv = { 1.0f, 135.0f, 0.04f, 160.0f };
        p.chorusMix = 0.24f;
        p.chorusDepth = 0.40f;
        p.delayMix = 0.38f;
        p.delayFeedback = 0.52f;
        p.delayDivision = 6;
        p.reverbMix = 0.40f;
        p.reverbDecay = 0.80f;
        p.bassBoostDb = 0.5f;
        p.airBoostDb = 3.2f;
        p.masterGainDb = -2.5f;
        p.arp = arpPats[1].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 4. Big Room Festival Lead
    {
        ArpexParams p {};
        p.presetName = "Big Room Festival Lead";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 7, 0.52f, 0.95f, 0, 0.0f, 0.92f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Square, 5, 0.35f, 0.80f, 12, -4.0f, 0.52f, 0.0f, 2.0f };
        p.subLevel = 0.45f;
        p.subOctave = -1;
        p.noiseLevel = 0.08f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 5600.0f;
        p.filterResonance = 0.20f;
        p.filterEnvAmount = 0.46f;
        p.filterKeyTrack = 0.45f;
        p.filterDrive = 0.42f;
        p.ampEnv = { 2.0f, 220.0f, 0.80f, 220.0f };
        p.filterEnv = { 1.5f, 200.0f, 0.38f, 180.0f };
        p.chorusMix = 0.34f;
        p.chorusDepth = 0.55f;
        p.delayMix = 0.24f;
        p.delayFeedback = 0.38f;
        p.delayDivision = 8;
        p.reverbMix = 0.42f;
        p.reverbDecay = 0.84f;
        p.bassBoostDb = 2.5f;
        p.airBoostDb = 3.5f;
        p.masterGainDb = -3.5f;
        p.arp = arpPats[8].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 5. Acid 303 Squelch Arp
    {
        ArpexParams p {};
        p.presetName = "Acid 303 Squelch Arp";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::AcidSaw, 1, 0.0f, 0.15f, -12, 0.0f, 0.95f, 0.08f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Square, 1, 0.0f, 0.15f, -12, 2.0f, 0.25f, 0.0f, 2.0f };
        p.subLevel = 0.28f;
        p.subOctave = -1;
        p.noiseLevel = 0.0f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 420.0f;
        p.filterResonance = 0.78f;
        p.filterEnvAmount = 0.88f;
        p.filterKeyTrack = 0.35f;
        p.filterDrive = 0.58f;
        p.ampEnv = { 1.0f, 180.0f, 0.55f, 90.0f };
        p.filterEnv = { 1.0f, 155.0f, 0.05f, 110.0f };
        p.monoMode = true;
        p.glideMs = 55.0f;
        p.chorusMix = 0.12f;
        p.chorusDepth = 0.30f;
        p.delayMix = 0.28f;
        p.delayFeedback = 0.48f;
        p.delayDivision = 6;
        p.reverbMix = 0.16f;
        p.reverbDecay = 0.52f;
        p.bassBoostDb = 3.0f;
        p.airBoostDb = 1.0f;
        p.masterGainDb = -3.0f;
        p.arp = arpPats[3].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 6. Cyber Gate Supersaw
    {
        ArpexParams p {};
        p.presetName = "Cyber Gate Supersaw";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 7, 0.48f, 0.92f, 0, 0.0f, 0.90f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::SuperSaw, 5, 0.34f, 0.85f, 0, 8.0f, 0.58f, 0.0f, 2.0f };
        p.subLevel = 0.32f;
        p.subOctave = -1;
        p.noiseLevel = 0.04f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 3400.0f;
        p.filterResonance = 0.22f;
        p.filterEnvAmount = 0.50f;
        p.filterKeyTrack = 0.45f;
        p.filterDrive = 0.22f;
        p.ampEnv = { 2.0f, 200.0f, 0.78f, 140.0f };
        p.filterEnv = { 2.0f, 180.0f, 0.35f, 140.0f };
        p.chorusMix = 0.32f;
        p.chorusDepth = 0.50f;
        p.delayMix = 0.26f;
        p.delayFeedback = 0.42f;
        p.delayDivision = 6;
        p.reverbMix = 0.34f;
        p.reverbDecay = 0.74f;
        p.bassBoostDb = 1.5f;
        p.airBoostDb = 2.8f;
        p.masterGainDb = -3.5f;
        p.arp = arpPats[9].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 7. Hands-Up Octave Lead
    {
        ArpexParams p {};
        p.presetName = "Hands-Up Octave Lead";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 7, 0.38f, 0.84f, 0, 0.0f, 0.88f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Pulse, 5, 0.26f, 0.70f, 12, 6.0f, 0.55f, 0.0f, 2.0f };
        p.subLevel = 0.26f;
        p.subOctave = -1;
        p.noiseLevel = 0.05f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 3800.0f;
        p.filterResonance = 0.26f;
        p.filterEnvAmount = 0.58f;
        p.filterKeyTrack = 0.55f;
        p.filterDrive = 0.28f;
        p.ampEnv = { 1.5f, 160.0f, 0.72f, 200.0f };
        p.filterEnv = { 1.0f, 150.0f, 0.25f, 170.0f };
        p.chorusMix = 0.35f;
        p.chorusDepth = 0.52f;
        p.delayMix = 0.30f;
        p.delayFeedback = 0.44f;
        p.delayDivision = 8;
        p.reverbMix = 0.36f;
        p.reverbDecay = 0.76f;
        p.bassBoostDb = 1.0f;
        p.airBoostDb = 3.5f;
        p.masterGainDb = -3.0f;
        p.arp = arpPats[2].arp;
        p.arp.rate = ArpexArpRate::Rate1_16;
        p.arp.octaves = 2;
        p.sanitize();
        presets.push_back(p);
    }

    // 8. Progressive House Pluck
    {
        ArpexParams p {};
        p.presetName = "Progressive House Pluck";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::Saw, 5, 0.22f, 0.72f, 0, 0.0f, 0.85f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Triangle, 3, 0.14f, 0.55f, 12, 0.0f, 0.48f, 0.0f, 2.0f };
        p.subLevel = 0.22f;
        p.subOctave = -1;
        p.noiseLevel = 0.03f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 540.0f;
        p.filterResonance = 0.34f;
        p.filterEnvAmount = 0.78f;
        p.filterKeyTrack = 0.55f;
        p.filterDrive = 0.12f;
        p.ampEnv = { 1.5f, 220.0f, 0.12f, 280.0f };
        p.filterEnv = { 1.0f, 165.0f, 0.05f, 190.0f };
        p.chorusMix = 0.28f;
        p.chorusDepth = 0.42f;
        p.delayMix = 0.36f;
        p.delayFeedback = 0.50f;
        p.delayDivision = 6;
        p.reverbMix = 0.34f;
        p.reverbDecay = 0.72f;
        p.bassBoostDb = 1.5f;
        p.airBoostDb = 2.0f;
        p.masterGainDb = -2.5f;
        p.arp = arpPats[6].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 9. Future Rave Hooversaw
    {
        ArpexParams p {};
        p.presetName = "Future Rave Hooversaw";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 7, 0.62f, 0.92f, -12, 0.0f, 0.90f, 0.10f, 2.0f };
        p.osc2 = { true, ArpexOscWave::AcidSaw, 5, 0.44f, 0.80f, 0, -9.0f, 0.64f, 0.0f, 2.0f };
        p.subLevel = 0.42f;
        p.subOctave = -1;
        p.noiseLevel = 0.06f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 1800.0f;
        p.filterResonance = 0.36f;
        p.filterEnvAmount = 0.66f;
        p.filterKeyTrack = 0.40f;
        p.filterDrive = 0.55f;
        p.ampEnv = { 2.0f, 240.0f, 0.76f, 200.0f };
        p.filterEnv = { 2.0f, 210.0f, 0.26f, 180.0f };
        p.monoMode = true;
        p.glideMs = 68.0f;
        p.chorusMix = 0.38f;
        p.chorusDepth = 0.62f;
        p.delayMix = 0.24f;
        p.delayFeedback = 0.40f;
        p.delayDivision = 8;
        p.reverbMix = 0.36f;
        p.reverbDecay = 0.80f;
        p.bassBoostDb = 3.0f;
        p.airBoostDb = 2.0f;
        p.masterGainDb = -3.5f;
        p.arp = arpPats[7].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 10. Neon Laser Arp (32-step!)
    {
        ArpexParams p {};
        p.presetName = "Neon Laser Arp";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::PluckWave, 5, 0.24f, 0.78f, 0, 0.0f, 0.88f, 0.35f, 3.0f };
        p.osc2 = { true, ArpexOscWave::Pulse, 3, 0.16f, 0.65f, 12, 4.0f, 0.42f, 0.0f, 2.0f };
        p.subLevel = 0.16f;
        p.subOctave = -1;
        p.noiseLevel = 0.04f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 950.0f;
        p.filterResonance = 0.42f;
        p.filterEnvAmount = 0.82f;
        p.filterKeyTrack = 0.55f;
        p.filterDrive = 0.24f;
        p.ampEnv = { 1.0f, 170.0f, 0.25f, 180.0f };
        p.filterEnv = { 1.0f, 110.0f, 0.08f, 130.0f };
        p.chorusMix = 0.22f;
        p.chorusDepth = 0.38f;
        p.delayMix = 0.34f;
        p.delayFeedback = 0.50f;
        p.delayDivision = 6;
        p.reverbMix = 0.30f;
        p.reverbDecay = 0.72f;
        p.bassBoostDb = 0.0f;
        p.airBoostDb = 3.5f;
        p.masterGainDb = -2.5f;
        p.arp = arpPats[5].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 11. Sunset Ibiza Pluck
    {
        ArpexParams p {};
        p.presetName = "Sunset Ibiza Pluck";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 5, 0.26f, 0.82f, 0, 0.0f, 0.84f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::FmBell, 3, 0.12f, 0.65f, 12, 0.0f, 0.38f, 0.25f, 2.0f };
        p.subLevel = 0.18f;
        p.subOctave = -1;
        p.noiseLevel = 0.03f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 780.0f;
        p.filterResonance = 0.24f;
        p.filterEnvAmount = 0.76f;
        p.filterKeyTrack = 0.62f;
        p.filterDrive = 0.10f;
        p.ampEnv = { 1.5f, 250.0f, 0.14f, 360.0f };
        p.filterEnv = { 1.0f, 175.0f, 0.06f, 240.0f };
        p.chorusMix = 0.34f;
        p.chorusDepth = 0.48f;
        p.delayMix = 0.40f;
        p.delayFeedback = 0.56f;
        p.delayDivision = 6;
        p.reverbMix = 0.48f;
        p.reverbDecay = 0.86f;
        p.bassBoostDb = 0.5f;
        p.airBoostDb = 3.0f;
        p.masterGainDb = -2.5f;
        p.arp = arpPats[1].arp;
        p.arp.mode = ArpexArpMode::UpDown;
        p.sanitize();
        presets.push_back(p);
    }

    // 12. Hardstyle Screamer Arp
    {
        ArpexParams p {};
        p.presetName = "Hardstyle Screamer Arp";
        p.category = "EDM / Trance";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 7, 0.58f, 0.90f, 0, 0.0f, 0.94f, 0.12f, 2.0f };
        p.osc2 = { true, ArpexOscWave::AcidSaw, 5, 0.42f, 0.80f, 12, 9.0f, 0.62f, 0.0f, 2.0f };
        p.subLevel = 0.30f;
        p.subOctave = -1;
        p.noiseLevel = 0.08f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 4600.0f;
        p.filterResonance = 0.38f;
        p.filterEnvAmount = 0.55f;
        p.filterKeyTrack = 0.50f;
        p.filterDrive = 0.72f;
        p.ampEnv = { 1.5f, 180.0f, 0.82f, 240.0f };
        p.filterEnv = { 1.0f, 160.0f, 0.38f, 200.0f };
        p.monoMode = true;
        p.glideMs = 42.0f;
        p.chorusMix = 0.36f;
        p.chorusDepth = 0.55f;
        p.delayMix = 0.26f;
        p.delayFeedback = 0.44f;
        p.delayDivision = 8;
        p.reverbMix = 0.44f;
        p.reverbDecay = 0.85f;
        p.bassBoostDb = 1.5f;
        p.airBoostDb = 4.0f;
        p.masterGainDb = -4.0f;
        p.arp = arpPats[7].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // =========================================================================
    // TRAP / HIP-HOP / POP (12 Presets)
    // =========================================================================

    // 13. Dark Metro Pluck
    {
        ArpexParams p {};
        p.presetName = "Dark Metro Pluck";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::PluckWave, 3, 0.18f, 0.68f, 0, 0.0f, 0.88f, 0.18f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Triangle, 3, 0.14f, 0.55f, -12, -4.0f, 0.50f, 0.0f, 2.0f };
        p.subLevel = 0.20f;
        p.subOctave = -1;
        p.noiseLevel = 0.04f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 360.0f;
        p.filterResonance = 0.24f;
        p.filterEnvAmount = 0.72f;
        p.filterKeyTrack = 0.45f;
        p.filterDrive = 0.20f;
        p.ampEnv = { 1.5f, 240.0f, 0.08f, 320.0f };
        p.filterEnv = { 1.0f, 145.0f, 0.04f, 200.0f };
        p.chorusMix = 0.30f;
        p.chorusDepth = 0.45f;
        p.delayMix = 0.36f;
        p.delayFeedback = 0.52f;
        p.delayDivision = 6;
        p.reverbMix = 0.42f;
        p.reverbDecay = 0.82f;
        p.bassBoostDb = 2.0f;
        p.airBoostDb = -1.5f;
        p.masterGainDb = -2.0f;
        p.arp = arpPats[4].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 14. Midnight Bell Lead
    {
        ArpexParams p {};
        p.presetName = "Midnight Bell Lead";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::FmBell, 3, 0.14f, 0.72f, 0, 0.0f, 0.88f, 0.58f, 3.5f };
        p.osc2 = { true, ArpexOscWave::Sine, 3, 0.10f, 0.55f, 12, 3.0f, 0.42f, 0.20f, 2.0f };
        p.subLevel = 0.10f;
        p.subOctave = -1;
        p.noiseLevel = 0.02f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 2800.0f;
        p.filterResonance = 0.16f;
        p.filterEnvAmount = 0.52f;
        p.filterKeyTrack = 0.50f;
        p.filterDrive = 0.08f;
        p.ampEnv = { 1.0f, 480.0f, 0.06f, 520.0f };
        p.filterEnv = { 1.0f, 260.0f, 0.10f, 300.0f };
        p.chorusMix = 0.32f;
        p.chorusDepth = 0.46f;
        p.delayMix = 0.34f;
        p.delayFeedback = 0.48f;
        p.delayDivision = 6;
        p.reverbMix = 0.48f;
        p.reverbDecay = 0.86f;
        p.bassBoostDb = 0.0f;
        p.airBoostDb = 2.5f;
        p.masterGainDb = -2.0f;
        p.arp = arpPats[4].arp;
        p.arp.mode = ArpexArpMode::UpDown;
        p.sanitize();
        presets.push_back(p);
    }

    // 15. Detuned Trap Keys
    {
        ArpexParams p {};
        p.presetName = "Detuned Trap Keys";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::Triangle, 5, 0.32f, 0.78f, 0, 0.0f, 0.88f, 0.14f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Sine, 3, 0.24f, 0.64f, 0, -9.0f, 0.56f, 0.0f, 2.0f };
        p.subLevel = 0.22f;
        p.subOctave = -1;
        p.noiseLevel = 0.02f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 1400.0f;
        p.filterResonance = 0.18f;
        p.filterEnvAmount = 0.44f;
        p.filterKeyTrack = 0.45f;
        p.filterDrive = 0.18f;
        p.ampEnv = { 4.0f, 380.0f, 0.26f, 420.0f };
        p.filterEnv = { 2.0f, 240.0f, 0.14f, 260.0f };
        p.chorusMix = 0.46f;
        p.chorusDepth = 0.64f;
        p.delayMix = 0.28f;
        p.delayFeedback = 0.44f;
        p.delayDivision = 8;
        p.reverbMix = 0.40f;
        p.reverbDecay = 0.78f;
        p.bassBoostDb = 1.5f;
        p.airBoostDb = -1.0f;
        p.masterGainDb = -2.0f;
        p.arp = arpPats[6].arp;
        p.arp.swing = 0.14f;
        p.sanitize();
        presets.push_back(p);
    }

    // 16. 808 Glide Lead
    {
        ArpexParams p {};
        p.presetName = "808 Glide Lead";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::Saw, 3, 0.18f, 0.50f, 0, 0.0f, 0.85f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Sine, 1, 0.0f, 0.20f, -12, 0.0f, 0.65f, 0.0f, 2.0f };
        p.subLevel = 0.55f;
        p.subOctave = -1;
        p.noiseLevel = 0.0f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 1150.0f;
        p.filterResonance = 0.30f;
        p.filterEnvAmount = 0.56f;
        p.filterKeyTrack = 0.45f;
        p.filterDrive = 0.44f;
        p.ampEnv = { 2.0f, 220.0f, 0.72f, 180.0f };
        p.filterEnv = { 2.0f, 200.0f, 0.25f, 160.0f };
        p.monoMode = true;
        p.glideMs = 85.0f;
        p.chorusMix = 0.20f;
        p.chorusDepth = 0.38f;
        p.delayMix = 0.24f;
        p.delayFeedback = 0.38f;
        p.delayDivision = 6;
        p.reverbMix = 0.24f;
        p.reverbDecay = 0.62f;
        p.bassBoostDb = 3.5f;
        p.airBoostDb = 0.5f;
        p.masterGainDb = -3.0f;
        p.arp = arpPats[7].arp;
        p.arp.slideMs = 90.0f;
        p.sanitize();
        presets.push_back(p);
    }

    // 17. Atlanta Flute Arp
    {
        ArpexParams p {};
        p.presetName = "Atlanta Flute Arp";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::Triangle, 3, 0.12f, 0.45f, 0, 0.0f, 0.88f, 0.08f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Sine, 1, 0.0f, 0.30f, 12, 2.0f, 0.34f, 0.0f, 2.0f };
        p.subLevel = 0.0f;
        p.subOctave = -1;
        p.noiseLevel = 0.14f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 2200.0f;
        p.filterResonance = 0.26f;
        p.filterEnvAmount = 0.36f;
        p.filterKeyTrack = 0.60f;
        p.filterDrive = 0.12f;
        p.ampEnv = { 18.0f, 240.0f, 0.62f, 260.0f };
        p.filterEnv = { 14.0f, 200.0f, 0.35f, 220.0f };
        p.monoMode = true;
        p.glideMs = 48.0f;
        p.chorusMix = 0.26f;
        p.chorusDepth = 0.40f;
        p.delayMix = 0.32f;
        p.delayFeedback = 0.46f;
        p.delayDivision = 6;
        p.reverbMix = 0.42f;
        p.reverbDecay = 0.78f;
        p.bassBoostDb = -1.0f;
        p.airBoostDb = 2.0f;
        p.masterGainDb = -2.0f;
        p.arp = arpPats[4].arp;
        p.arp.rate = ArpexArpRate::Rate1_8;
        p.sanitize();
        presets.push_back(p);
    }

    // 18. Crystal Ice Bells
    {
        ArpexParams p {};
        p.presetName = "Crystal Ice Bells";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::FmBell, 5, 0.16f, 0.85f, 12, 0.0f, 0.86f, 0.72f, 4.0f };
        p.osc2 = { true, ArpexOscWave::FmBell, 3, 0.10f, 0.70f, 0, -3.0f, 0.54f, 0.42f, 2.5f };
        p.subLevel = 0.0f;
        p.subOctave = -1;
        p.noiseLevel = 0.02f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 5200.0f;
        p.filterResonance = 0.14f;
        p.filterEnvAmount = 0.45f;
        p.filterKeyTrack = 0.55f;
        p.filterDrive = 0.05f;
        p.ampEnv = { 1.0f, 520.0f, 0.05f, 640.0f };
        p.filterEnv = { 1.0f, 340.0f, 0.10f, 420.0f };
        p.chorusMix = 0.36f;
        p.chorusDepth = 0.50f;
        p.delayMix = 0.38f;
        p.delayFeedback = 0.54f;
        p.delayDivision = 6;
        p.reverbMix = 0.52f;
        p.reverbDecay = 0.88f;
        p.bassBoostDb = -2.0f;
        p.airBoostDb = 4.0f;
        p.masterGainDb = -2.5f;
        p.arp = arpPats[0].arp;
        p.arp.rate = ArpexArpRate::Rate1_16;
        p.arp.octaves = 2;
        p.sanitize();
        presets.push_back(p);
    }

    // 19. Phantom Music Box (32-step!)
    {
        ArpexParams p {};
        p.presetName = "Phantom Music Box";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::FmBell, 3, 0.12f, 0.70f, 12, 0.0f, 0.86f, 0.65f, 5.0f };
        p.osc2 = { true, ArpexOscWave::PluckWave, 3, 0.20f, 0.65f, 0, 5.0f, 0.44f, 0.22f, 3.0f };
        p.subLevel = 0.08f;
        p.subOctave = -1;
        p.noiseLevel = 0.03f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 3400.0f;
        p.filterResonance = 0.18f;
        p.filterEnvAmount = 0.54f;
        p.filterKeyTrack = 0.50f;
        p.filterDrive = 0.06f;
        p.ampEnv = { 1.0f, 360.0f, 0.04f, 450.0f };
        p.filterEnv = { 1.0f, 200.0f, 0.08f, 260.0f };
        p.chorusMix = 0.40f;
        p.chorusDepth = 0.58f;
        p.delayMix = 0.36f;
        p.delayFeedback = 0.52f;
        p.delayDivision = 8;
        p.reverbMix = 0.50f;
        p.reverbDecay = 0.88f;
        p.bassBoostDb = -1.0f;
        p.airBoostDb = 2.5f;
        p.masterGainDb = -2.0f;
        p.arp = arpPats[5].arp;
        p.arp.rate = ArpexArpRate::Rate1_8;
        p.sanitize();
        presets.push_back(p);
    }

    // 20. Pop Star Synth Lead
    {
        ArpexParams p {};
        p.presetName = "Pop Star Synth Lead";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 5, 0.24f, 0.74f, 0, 0.0f, 0.85f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Pulse, 3, 0.18f, 0.62f, 0, 5.0f, 0.54f, 0.0f, 2.0f };
        p.subLevel = 0.24f;
        p.subOctave = -1;
        p.noiseLevel = 0.03f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 2800.0f;
        p.filterResonance = 0.24f;
        p.filterEnvAmount = 0.54f;
        p.filterKeyTrack = 0.55f;
        p.filterDrive = 0.18f;
        p.ampEnv = { 2.0f, 210.0f, 0.64f, 240.0f };
        p.filterEnv = { 1.5f, 190.0f, 0.24f, 200.0f };
        p.chorusMix = 0.38f;
        p.chorusDepth = 0.50f;
        p.delayMix = 0.28f;
        p.delayFeedback = 0.40f;
        p.delayDivision = 8;
        p.reverbMix = 0.32f;
        p.reverbDecay = 0.70f;
        p.bassBoostDb = 1.5f;
        p.airBoostDb = 3.0f;
        p.masterGainDb = -2.5f;
        p.arp = arpPats[6].arp;
        p.sanitize();
        presets.push_back(p);
    }

    // 21. Rage Hyperpop Lead
    {
        ArpexParams p {};
        p.presetName = "Rage Hyperpop Lead";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::SuperSaw, 7, 0.56f, 0.94f, 0, 0.0f, 0.92f, 0.10f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Square, 5, 0.42f, 0.85f, 12, -8.0f, 0.62f, 0.0f, 2.0f };
        p.subLevel = 0.36f;
        p.subOctave = -1;
        p.noiseLevel = 0.06f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 4800.0f;
        p.filterResonance = 0.34f;
        p.filterEnvAmount = 0.50f;
        p.filterKeyTrack = 0.45f;
        p.filterDrive = 0.60f;
        p.ampEnv = { 1.5f, 190.0f, 0.78f, 180.0f };
        p.filterEnv = { 1.0f, 160.0f, 0.34f, 150.0f };
        p.chorusMix = 0.42f;
        p.chorusDepth = 0.60f;
        p.delayMix = 0.24f;
        p.delayFeedback = 0.42f;
        p.delayDivision = 16;
        p.reverbMix = 0.30f;
        p.reverbDecay = 0.72f;
        p.bassBoostDb = 2.5f;
        p.airBoostDb = 3.5f;
        p.masterGainDb = -3.8f;
        p.arp = arpPats[8].arp;
        p.arp.rate = ArpexArpRate::Rate1_16;
        p.sanitize();
        presets.push_back(p);
    }

    // 22. Nocturne Guitar Pluck
    {
        ArpexParams p {};
        p.presetName = "Nocturne Guitar Pluck";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::PluckWave, 3, 0.14f, 0.55f, 0, 0.0f, 0.88f, 0.28f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Triangle, 1, 0.0f, 0.40f, 0, 3.0f, 0.46f, 0.0f, 2.0f };
        p.subLevel = 0.14f;
        p.subOctave = -1;
        p.noiseLevel = 0.06f;
        p.filterType = ArpexFilterType::LowPass12;
        p.filterCutoffHz = 520.0f;
        p.filterResonance = 0.20f;
        p.filterEnvAmount = 0.74f;
        p.filterKeyTrack = 0.55f;
        p.filterDrive = 0.16f;
        p.ampEnv = { 1.0f, 340.0f, 0.06f, 380.0f };
        p.filterEnv = { 1.0f, 180.0f, 0.04f, 220.0f };
        p.chorusMix = 0.28f;
        p.chorusDepth = 0.42f;
        p.delayMix = 0.30f;
        p.delayFeedback = 0.44f;
        p.delayDivision = 6;
        p.reverbMix = 0.38f;
        p.reverbDecay = 0.76f;
        p.bassBoostDb = 1.5f;
        p.airBoostDb = 0.5f;
        p.masterGainDb = -2.0f;
        p.arp = arpPats[4].arp;
        p.arp.rate = ArpexArpRate::Rate1_8;
        p.sanitize();
        presets.push_back(p);
    }

    // 23. Velvet R&B Arp
    {
        ArpexParams p {};
        p.presetName = "Velvet R&B Arp";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::Saw, 5, 0.24f, 0.76f, 0, 0.0f, 0.78f, 0.0f, 2.0f };
        p.osc2 = { true, ArpexOscWave::Triangle, 3, 0.18f, 0.64f, 12, -5.0f, 0.52f, 0.0f, 2.0f };
        p.subLevel = 0.20f;
        p.subOctave = -1;
        p.noiseLevel = 0.02f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 680.0f;
        p.filterResonance = 0.20f;
        p.filterEnvAmount = 0.52f;
        p.filterKeyTrack = 0.50f;
        p.filterDrive = 0.12f;
        p.ampEnv = { 8.0f, 320.0f, 0.42f, 360.0f };
        p.filterEnv = { 6.0f, 240.0f, 0.18f, 260.0f };
        p.chorusMix = 0.48f;
        p.chorusDepth = 0.60f;
        p.delayMix = 0.28f;
        p.delayFeedback = 0.44f;
        p.delayDivision = 6;
        p.reverbMix = 0.42f;
        p.reverbDecay = 0.80f;
        p.bassBoostDb = 2.0f;
        p.airBoostDb = -0.5f;
        p.masterGainDb = -2.0f;
        p.arp = arpPats[0].arp;
        p.arp.rate = ArpexArpRate::Rate1_8;
        p.arp.swing = 0.18f;
        p.sanitize();
        presets.push_back(p);
    }

    // 24. Drill Haunt Lead
    {
        ArpexParams p {};
        p.presetName = "Drill Haunt Lead";
        p.category = "Trap / Hip-Hop";
        p.osc1 = { true, ArpexOscWave::FmBell, 3, 0.22f, 0.68f, 0, 0.0f, 0.86f, 0.46f, 3.0f };
        p.osc2 = { true, ArpexOscWave::AcidSaw, 3, 0.26f, 0.60f, -12, -6.0f, 0.52f, 0.0f, 2.0f };
        p.subLevel = 0.30f;
        p.subOctave = -1;
        p.noiseLevel = 0.03f;
        p.filterType = ArpexFilterType::LowPass24;
        p.filterCutoffHz = 1250.0f;
        p.filterResonance = 0.34f;
        p.filterEnvAmount = 0.62f;
        p.filterKeyTrack = 0.45f;
        p.filterDrive = 0.34f;
        p.ampEnv = { 2.0f, 280.0f, 0.48f, 340.0f };
        p.filterEnv = { 2.0f, 200.0f, 0.16f, 240.0f };
        p.monoMode = true;
        p.glideMs = 95.0f;
        p.chorusMix = 0.32f;
        p.chorusDepth = 0.48f;
        p.delayMix = 0.36f;
        p.delayFeedback = 0.54f;
        p.delayDivision = 6;
        p.reverbMix = 0.46f;
        p.reverbDecay = 0.86f;
        p.bassBoostDb = 2.0f;
        p.airBoostDb = 1.0f;
        p.masterGainDb = -2.5f;
        p.arp = arpPats[7].arp;
        p.arp.slideMs = 95.0f;
        p.arp.swing = 0.10f;
        p.sanitize();
        presets.push_back(p);
    }

    return presets;
}

} // namespace

const std::vector<ArpexArpPatternPreset>& getArpexArpPatternPresets()
{
    static const std::vector<ArpexArpPatternPreset> kPatterns = buildArpPatterns();
    return kPatterns;
}

std::size_t getArpexArpPatternCount()
{
    return getArpexArpPatternPresets().size();
}

ArpexArpParams getArpexArpPattern(std::size_t index)
{
    const auto& all = getArpexArpPatternPresets();
    if (all.empty())
        return ArpexArpParams {};
    return all[index % all.size()].arp;
}

const std::vector<ArpexParams>& getArpexFactoryPresets()
{
    static const std::vector<ArpexParams> kPresets = buildFactoryPresets();
    return kPresets;
}

std::size_t getArpexFactoryPresetCount()
{
    return getArpexFactoryPresets().size();
}

ArpexParams getArpexFactoryPreset(std::size_t index)
{
    const auto& all = getArpexFactoryPresets();
    if (all.empty())
        return ArpexParams {};
    return all[index % all.size()];
}

ArpexParams getArpexEmptyPatch()
{
    ArpexParams p {};
    p.presetLoaded = false;
    p.presetName = "-- Empty (Select Preset) --";
    p.category = "Empty";
    p.osc1.enabled = false;
    p.osc1.level = 0.0f;
    p.osc2.enabled = false;
    p.osc2.level = 0.0f;
    p.subLevel = 0.0f;
    p.noiseLevel = 0.0f;
    p.chorusMix = 0.0f;
    p.delayMix = 0.0f;
    p.reverbMix = 0.0f;
    p.arp.enabled = false;
    p.arp.latch = false;
    for (auto& s : p.arp.steps)
        s.active = false;
    p.sanitize();
    return p;
}

} // namespace rokaj::dsp
