#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace rokaj::dsp
{

inline constexpr std::size_t kArpexMaxSteps = 32;
inline constexpr std::size_t kArpexMaxVoices = 16;
inline constexpr std::size_t kArpexMaxUnison = 7;

enum class ArpexOscWave : int
{
    Saw = 0,
    SuperSaw = 1,
    Square = 2,
    Pulse = 3,
    Triangle = 4,
    Sine = 5,
    FmBell = 6,
    PluckWave = 7,
    AcidSaw = 8
};

[[nodiscard]] inline const char* getArpexOscWaveName(ArpexOscWave wave) noexcept
{
    switch (wave)
    {
        case ArpexOscWave::Saw:       return "Saw";
        case ArpexOscWave::SuperSaw:  return "SuperSaw";
        case ArpexOscWave::Square:    return "Square";
        case ArpexOscWave::Pulse:     return "Pulse 25%";
        case ArpexOscWave::Triangle:  return "Triangle";
        case ArpexOscWave::Sine:      return "Sine";
        case ArpexOscWave::FmBell:    return "FM Bell";
        case ArpexOscWave::PluckWave: return "HyperPluck";
        case ArpexOscWave::AcidSaw:   return "Acid 303";
    }
    return "Saw";
}

enum class ArpexFilterType : int
{
    LowPass24 = 0,
    LowPass12 = 1,
    BandPass12 = 2,
    HighPass12 = 3
};

[[nodiscard]] inline const char* getArpexFilterTypeName(ArpexFilterType type) noexcept
{
    switch (type)
    {
        case ArpexFilterType::LowPass24:  return "LP 24dB";
        case ArpexFilterType::LowPass12:  return "LP 12dB";
        case ArpexFilterType::BandPass12: return "BP 12dB";
        case ArpexFilterType::HighPass12: return "HP 12dB";
    }
    return "LP 24dB";
}

enum class ArpexArpMode : int
{
    Up = 0,
    Down = 1,
    UpDown = 2,
    DownUp = 3,
    Order = 4,
    Random = 5,
    Chord = 6
};

[[nodiscard]] inline const char* getArpexArpModeName(ArpexArpMode mode) noexcept
{
    switch (mode)
    {
        case ArpexArpMode::Up:     return "Up";
        case ArpexArpMode::Down:   return "Down";
        case ArpexArpMode::UpDown: return "Up/Down";
        case ArpexArpMode::DownUp: return "Down/Up";
        case ArpexArpMode::Order:  return "As Played";
        case ArpexArpMode::Random: return "Random";
        case ArpexArpMode::Chord:  return "Chord Gate";
    }
    return "Up";
}

enum class ArpexArpRate : int
{
    Rate1_4 = 0,
    Rate1_8 = 1,
    Rate1_8D = 2,
    Rate1_8T = 3,
    Rate1_16 = 4,
    Rate1_16D = 5,
    Rate1_16T = 6,
    Rate1_32 = 7
};

[[nodiscard]] inline const char* getArpexArpRateName(ArpexArpRate rate) noexcept
{
    switch (rate)
    {
        case ArpexArpRate::Rate1_4:   return "1/4";
        case ArpexArpRate::Rate1_8:   return "1/8";
        case ArpexArpRate::Rate1_8D:  return "1/8 D";
        case ArpexArpRate::Rate1_8T:  return "1/8 T";
        case ArpexArpRate::Rate1_16:  return "1/16";
        case ArpexArpRate::Rate1_16D: return "1/16 D";
        case ArpexArpRate::Rate1_16T: return "1/16 T";
        case ArpexArpRate::Rate1_32:  return "1/32";
    }
    return "1/16";
}

[[nodiscard]] inline double getArpexRateBeats(ArpexArpRate rate) noexcept
{
    switch (rate)
    {
        case ArpexArpRate::Rate1_4:   return 1.0;
        case ArpexArpRate::Rate1_8:   return 0.5;
        case ArpexArpRate::Rate1_8D:  return 0.75;
        case ArpexArpRate::Rate1_8T:  return 1.0 / 3.0;
        case ArpexArpRate::Rate1_16:  return 0.25;
        case ArpexArpRate::Rate1_16D: return 0.375;
        case ArpexArpRate::Rate1_16T: return 1.0 / 6.0;
        case ArpexArpRate::Rate1_32:  return 0.125;
    }
    return 0.25;
}

struct ArpexStep
{
    bool active = true;
    bool tie = false;           // Legato tie into next active step (no envelope retrigger)
    bool slide = false;         // Portamento glide into this step's target pitch
    int semitoneOffset = 0;     // [-12, +12] melodic step offset
    int octaveOffset = 0;       // [-2, +2] per-step octave jump
    float velocity = 0.85f;     // [0.1, 1.0] per-step velocity / accent
    float gate = 0.72f;         // [0.1, 1.0] per-step gate length fraction

    void sanitize() noexcept
    {
        semitoneOffset = std::clamp(semitoneOffset, -12, 12);
        octaveOffset = std::clamp(octaveOffset, -2, 2);
        velocity = std::clamp(velocity, 0.1f, 1.0f);
        gate = std::clamp(gate, 0.1f, 1.0f);
    }
};

struct ArpexArpParams
{
    bool enabled = true;
    ArpexArpMode mode = ArpexArpMode::Up;
    ArpexArpRate rate = ArpexArpRate::Rate1_16;
    int length = 16;            // [1, 32]
    int octaves = 2;            // [1, 4]
    float swing = 0.0f;         // [0.0, 0.5]
    float globalGate = 0.85f;   // [0.1, 1.0] master scale over step gate
    float slideMs = 45.0f;      // [5.0, 250.0] portamento glide time on slide steps
    bool latch = false;         // Hold arpeggio after releasing keys
    bool retrigger = true;      // Reset sequence on first new key down
    std::array<ArpexStep, kArpexMaxSteps> steps {};

    void sanitize() noexcept
    {
        const int modeInt = std::clamp(static_cast<int>(mode), 0, static_cast<int>(ArpexArpMode::Chord));
        mode = static_cast<ArpexArpMode>(modeInt);
        const int rateInt = std::clamp(static_cast<int>(rate), 0, static_cast<int>(ArpexArpRate::Rate1_32));
        rate = static_cast<ArpexArpRate>(rateInt);
        length = std::clamp(length, 1, static_cast<int>(kArpexMaxSteps));
        octaves = std::clamp(octaves, 1, 4);
        swing = std::clamp(swing, 0.0f, 0.5f);
        globalGate = std::clamp(globalGate, 0.1f, 1.0f);
        slideMs = std::clamp(slideMs, 5.0f, 250.0f);
        for (auto& s : steps)
            s.sanitize();
    }
};

struct ArpexOscLayer
{
    bool enabled = true;
    ArpexOscWave wave = ArpexOscWave::SuperSaw;
    int unisonVoices = 5;       // [1, 7]
    float detune = 0.35f;       // [0.0, 1.0]
    float stereoSpread = 0.78f; // [0.0, 1.0]
    int semitone = 0;           // [-24, +24]
    float fineCents = 0.0f;     // [-50.0, +50.0]
    float level = 0.85f;        // [0.0, 1.0]
    float fmAmount = 0.0f;      // [0.0, 1.0]
    float fmRatio = 2.0f;       // [0.5, 8.0]

    void sanitize() noexcept
    {
        const int waveInt = std::clamp(static_cast<int>(wave), 0, static_cast<int>(ArpexOscWave::AcidSaw));
        wave = static_cast<ArpexOscWave>(waveInt);
        unisonVoices = std::clamp(unisonVoices, 1, static_cast<int>(kArpexMaxUnison));
        detune = std::clamp(detune, 0.0f, 1.0f);
        stereoSpread = std::clamp(stereoSpread, 0.0f, 1.0f);
        semitone = std::clamp(semitone, -24, 24);
        fineCents = std::clamp(fineCents, -50.0f, 50.0f);
        level = std::clamp(level, 0.0f, 1.0f);
        fmAmount = std::clamp(fmAmount, 0.0f, 1.0f);
        fmRatio = std::clamp(fmRatio, 0.5f, 8.0f);
    }
};

struct ArpexAdsr
{
    float attackMs = 4.0f;      // [0.5, 2000.0]
    float decayMs = 260.0f;     // [5.0, 4000.0]
    float sustain = 0.55f;      // [0.0, 1.0]
    float releaseMs = 220.0f;   // [5.0, 5000.0]

    void sanitize() noexcept
    {
        attackMs = std::clamp(attackMs, 0.5f, 2000.0f);
        decayMs = std::clamp(decayMs, 5.0f, 4000.0f);
        sustain = std::clamp(sustain, 0.0f, 1.0f);
        releaseMs = std::clamp(releaseMs, 5.0f, 5000.0f);
    }
};

struct ArpexParams
{
    bool presetLoaded = true;
    std::string presetName = "Euphoric Supersaw Arp";
    std::string category = "EDM / Trance";

    // Dual layered oscillators + sub + transient noise
    ArpexOscLayer osc1 {};
    ArpexOscLayer osc2 {
        .enabled = true,
        .wave = ArpexOscWave::Saw,
        .unisonVoices = 3,
        .detune = 0.22f,
        .stereoSpread = 0.65f,
        .semitone = 12,
        .fineCents = 4.0f,
        .level = 0.42f,
        .fmAmount = 0.0f,
        .fmRatio = 2.0f
    };
    float subLevel = 0.25f;     // [0.0, 1.0]
    int subOctave = -1;         // -2 or -1
    float noiseLevel = 0.04f;   // [0.0, 0.5]

    // Resonant Filter
    ArpexFilterType filterType = ArpexFilterType::LowPass24;
    float filterCutoffHz = 2600.0f; // [80.0, 18000.0]
    float filterResonance = 0.22f;  // [0.0, 0.92]
    float filterEnvAmount = 0.55f;  // [-1.0, +1.0]
    float filterKeyTrack = 0.45f;   // [0.0, 1.0]
    float filterDrive = 0.18f;      // [0.0, 1.0]

    // Envelopes
    ArpexAdsr ampEnv { .attackMs = 3.0f, .decayMs = 240.0f, .sustain = 0.65f, .releaseMs = 240.0f };
    ArpexAdsr filterEnv { .attackMs = 2.0f, .decayMs = 220.0f, .sustain = 0.20f, .releaseMs = 200.0f };

    // Voicing / Glide
    bool monoMode = false;
    float glideMs = 35.0f;          // [0.0, 400.0]

    // Built-In Nexus-Style Master FX Rack
    float chorusMix = 0.28f;        // [0.0, 1.0]
    float chorusDepth = 0.45f;      // [0.0, 1.0]
    float delayMix = 0.28f;         // [0.0, 1.0]
    float delayFeedback = 0.42f;    // [0.0, 0.85]
    int delayDivision = 6;          // 4 = 1/4, 6 = 1/8D, 8 = 1/8, 16 = 1/16
    float reverbMix = 0.32f;        // [0.0, 1.0]
    float reverbDecay = 0.72f;      // [0.2, 0.95]

    // Tone & Output
    float bassBoostDb = 1.5f;       // [-9.0, +9.0]
    float airBoostDb = 2.0f;        // [-9.0, +9.0]
    float masterGainDb = -3.0f;     // [-24.0, +6.0]

    // Advanced Step Arpeggiator
    ArpexArpParams arp {};

    void sanitize() noexcept
    {
        osc1.sanitize();
        osc2.sanitize();
        subLevel = std::clamp(subLevel, 0.0f, 1.0f);
        subOctave = std::clamp(subOctave, -2, -1);
        noiseLevel = std::clamp(noiseLevel, 0.0f, 0.5f);

        const int filtInt = std::clamp(static_cast<int>(filterType), 0, static_cast<int>(ArpexFilterType::HighPass12));
        filterType = static_cast<ArpexFilterType>(filtInt);
        filterCutoffHz = std::clamp(filterCutoffHz, 80.0f, 18000.0f);
        filterResonance = std::clamp(filterResonance, 0.0f, 0.92f);
        filterEnvAmount = std::clamp(filterEnvAmount, -1.0f, 1.0f);
        filterKeyTrack = std::clamp(filterKeyTrack, 0.0f, 1.0f);
        filterDrive = std::clamp(filterDrive, 0.0f, 1.0f);

        ampEnv.sanitize();
        filterEnv.sanitize();

        glideMs = std::clamp(glideMs, 0.0f, 400.0f);

        chorusMix = std::clamp(chorusMix, 0.0f, 1.0f);
        chorusDepth = std::clamp(chorusDepth, 0.0f, 1.0f);
        delayMix = std::clamp(delayMix, 0.0f, 1.0f);
        delayFeedback = std::clamp(delayFeedback, 0.0f, 0.85f);
        if (delayDivision != 4 && delayDivision != 6 && delayDivision != 8 && delayDivision != 16)
            delayDivision = 6;
        reverbMix = std::clamp(reverbMix, 0.0f, 1.0f);
        reverbDecay = std::clamp(reverbDecay, 0.2f, 0.95f);

        bassBoostDb = std::clamp(bassBoostDb, -9.0f, 9.0f);
        airBoostDb = std::clamp(airBoostDb, -9.0f, 9.0f);
        masterGainDb = std::clamp(masterGainDb, -24.0f, 6.0f);

        arp.sanitize();
    }
};

} // namespace rokaj::dsp
