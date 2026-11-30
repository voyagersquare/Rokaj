#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace rokaj::dsp
{

inline constexpr std::size_t kFxSlotsPerPad = 7;

enum class BuiltInFxType : int
{
    None = 0,
    Chorus = 1,
    Flanger = 2,
    TapeDrive = 3,
    StereoDelay = 4,
    RoomReverb = 5,
    AutoPan = 6
};

[[nodiscard]] inline std::string_view getBuiltInFxName(BuiltInFxType type) noexcept
{
    switch (type)
    {
        case BuiltInFxType::Chorus:      return "Rokaj Chorus";
        case BuiltInFxType::Flanger:     return "Rokaj Flanger";
        case BuiltInFxType::TapeDrive:   return "Rokaj Tape Drive";
        case BuiltInFxType::StereoDelay: return "Rokaj Stereo Delay";
        case BuiltInFxType::RoomReverb:  return "Rokaj Room Reverb";
        case BuiltInFxType::AutoPan:     return "Rokaj Auto-Pan";
        case BuiltInFxType::None:
        default:                         return "Empty";
    }
}

class PadInsertFx
{
public:
    PadInsertFx() = default;

    void prepare(double sampleRate);
    void reset() noexcept;

    void setType(BuiltInFxType type) noexcept;
    void setMix(float mix) noexcept;
    void setBypassed(bool bypassed) noexcept { bypassed_ = bypassed; }
    void setBpm(double bpm) noexcept;

    [[nodiscard]] BuiltInFxType getType() const noexcept { return type_; }
    [[nodiscard]] float getMix() const noexcept { return mix_; }
    [[nodiscard]] bool isBypassed() const noexcept { return bypassed_; }

    void process(float* left, float* right, std::size_t numSamples) noexcept;

private:
    double sampleRate_ = 44100.0;
    double bpm_ = 120.0;
    BuiltInFxType type_ = BuiltInFxType::None;
    float mix_ = 0.6f;
    bool bypassed_ = false;

    std::vector<float> bufL_;
    std::vector<float> bufR_;
    std::size_t writePos_ = 0;
    double lfoPhase_ = 0.0;
    float lpL_ = 0.0f;
    float lpR_ = 0.0f;
};

} // namespace rokaj::dsp
