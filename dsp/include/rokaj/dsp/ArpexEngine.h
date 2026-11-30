#pragma once

#include "rokaj/dsp/ArpexTypes.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rokaj::dsp
{

class ArpexEngine
{
public:
    ArpexEngine();

    void prepare(double sampleRate, std::size_t maxBlockSize = 512);
    void reset() noexcept;

    void setBpm(double bpm) noexcept;
    [[nodiscard]] double getBpm() const noexcept { return bpm_; }

    void setParams(const ArpexParams& params) noexcept;
    [[nodiscard]] const ArpexParams& getParams() const noexcept { return params_; }

    void noteOn(int midiNote, float velocity) noexcept;
    void noteOff(int midiNote) noexcept;
    void allNotesOff() noexcept;

    void process(float* outL, float* outR, std::size_t numSamples) noexcept;

    [[nodiscard]] int getCurrentArpStep() const noexcept
    {
        return currentArpStepAtomic_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] bool isArpRunning() const noexcept
    {
        return arpRunningAtomic_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] int getLastTriggeredMidiNote() const noexcept
    {
        return lastTriggeredMidiAtomic_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] int getActiveVoiceCount() const noexcept;

private:
    enum class EnvStage : int
    {
        Idle = 0,
        Attack = 1,
        Decay = 2,
        Sustain = 3,
        Release = 4
    };

    struct AdsrState
    {
        EnvStage stage = EnvStage::Idle;
        float level = 0.0f;

        void trigger() noexcept
        {
            stage = EnvStage::Attack;
        }

        void release() noexcept
        {
            if (stage != EnvStage::Idle)
                stage = EnvStage::Release;
        }

        void reset() noexcept
        {
            stage = EnvStage::Idle;
            level = 0.0f;
        }

        float next(const ArpexAdsr& cfg, double sampleRate) noexcept;
        [[nodiscard]] bool isActive() const noexcept { return stage != EnvStage::Idle; }
    };

    struct SvfStage
    {
        float ic1eq = 0.0f;
        float ic2eq = 0.0f;

        void reset() noexcept
        {
            ic1eq = 0.0f;
            ic2eq = 0.0f;
        }
    };

    struct Voice
    {
        bool active = false;
        bool held = false;
        bool fromArp = false;
        int midiNote = 60;
        float velocity = 0.85f;
        float currentMidiPitch = 60.0f;
        float targetMidiPitch = 60.0f;
        float glideCoeff = 1.0f;
        std::uint64_t age = 0;

        std::array<double, kArpexMaxUnison> osc1Phase {};
        std::array<double, kArpexMaxUnison> osc1ModPhase {};
        std::array<double, kArpexMaxUnison> osc2Phase {};
        std::array<double, kArpexMaxUnison> osc2ModPhase {};
        double subPhase = 0.0;
        float fmDecayEnv = 1.0f;

        AdsrState ampEnv {};
        AdsrState filterEnv {};

        SvfStage svf1L {}, svf1R {};
        SvfStage svf2L {}, svf2R {};
    };

    struct HeldNote
    {
        int midiNote = 60;
        float velocity = 0.85f;
    };

    // Real-time safe deterministic PRNG
    [[nodiscard]] std::uint32_t nextRandU32() noexcept;
    [[nodiscard]] float nextRandFloat() noexcept;     // [0, 1)
    [[nodiscard]] float nextRandBipolar() noexcept;   // [-1, 1)

    // Voice management
    void triggerSynthNote(int midiNote, float velocity, bool fromArp, bool legatoNoRetrig, float slideMs) noexcept;
    void releaseSynthNote(int midiNote, bool fromArp) noexcept;
    void releaseAllArpVoices() noexcept;
    void glideActiveArpVoices(int newMidiNote, float newVelocity, float slideMs) noexcept;
    [[nodiscard]] std::size_t allocateVoice(int midiNote, bool mono) noexcept;
    void renderVoiceSample(Voice& v, float& outL, float& outR) noexcept;

    // Arpeggiator
    void advanceArpSample() noexcept;
    void fireArpStep(int stepIdx) noexcept;
    [[nodiscard]] double computeStepDurationSamples(int stepIdx) const noexcept;
    void buildArpNotePool(std::array<HeldNote, 64>& outPool, std::size_t& outCount) const noexcept;
    [[nodiscard]] const std::array<HeldNote, 16>& activeArpSourceNotes(std::size_t& outCount) const noexcept;

    // Master FX processing (per sample, zero alloc)
    void processFxSample(float& l, float& r) noexcept;

    // Static oscillator helper
    [[nodiscard]] static float polyBlep(double t, double dt) noexcept;
    [[nodiscard]] static float renderOscWave(
        ArpexOscWave wave,
        double phase,
        double dt,
        double modPhase,
        float fmAmount,
        float fmEnv) noexcept;

    double sampleRate_ = 48000.0;
    double bpm_ = 120.0;
    ArpexParams params_ {};

    std::array<Voice, kArpexMaxVoices> voices_ {};
    std::uint64_t voiceAgeCounter_ = 0;
    int lastNotePlayed_ = 60;
    bool hasLastNotePlayed_ = false;

    // Arpeggiator state
    std::array<HeldNote, 16> heldNotes_ {};
    std::size_t heldCount_ = 0;
    std::array<HeldNote, 16> latchedNotes_ {};
    std::size_t latchedCount_ = 0;
    bool latchNewChordReady_ = false;

    int arpStepIndex_ = 0;
    int arpNoteCursor_ = 0;
    double arpSamplesUntilNextStep_ = 0.0;
    double arpSamplesUntilGateOff_ = -1.0;
    bool arpGateOpen_ = false;
    bool arpPrevStepTied_ = false;
    int arpLastNote_ = 60;
    bool arpHasLastNote_ = false;

    std::atomic<int> currentArpStepAtomic_ { -1 };
    std::atomic<bool> arpRunningAtomic_ { false };
    std::atomic<int> lastTriggeredMidiAtomic_ { 60 };

    // FX Buffers (allocated only in prepare())
    std::vector<float> chorusBufL_;
    std::vector<float> chorusBufR_;
    std::size_t chorusWrite_ = 0;
    double chorusLfoPhase_ = 0.0;

    std::vector<float> delayBufL_;
    std::vector<float> delayBufR_;
    std::size_t delayWrite_ = 0;
    float delayDampL_ = 0.0f;
    float delayDampR_ = 0.0f;

    static constexpr std::size_t kNumCombs = 4;
    static constexpr std::size_t kNumAllpasses = 2;
    std::array<std::vector<float>, kNumCombs> revCombL_ {};
    std::array<std::vector<float>, kNumCombs> revCombR_ {};
    std::array<std::size_t, kNumCombs> revCombPosL_ {};
    std::array<std::size_t, kNumCombs> revCombPosR_ {};
    std::array<float, kNumCombs> revCombStoreL_ {};
    std::array<float, kNumCombs> revCombStoreR_ {};

    std::array<std::vector<float>, kNumAllpasses> revApL_ {};
    std::array<std::vector<float>, kNumAllpasses> revApR_ {};
    std::array<std::size_t, kNumAllpasses> revApPosL_ {};
    std::array<std::size_t, kNumAllpasses> revApPosR_ {};

    // Tone shelf filter state
    float lowShelfL_ = 0.0f;
    float lowShelfR_ = 0.0f;
    float highShelfL_ = 0.0f;
    float highShelfR_ = 0.0f;

    std::uint32_t rngState_ = 0x9E3779B9U;
};

} // namespace rokaj::dsp
