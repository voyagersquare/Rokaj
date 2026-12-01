#pragma once

#include "rokaj/dsp/ArpexTypes.h"

#include <cstddef>
#include <string>
#include <vector>

namespace rokaj::dsp
{

struct ArpexArpPatternPreset
{
    std::string name;
    ArpexArpParams arp;
};

[[nodiscard]] const std::vector<ArpexParams>& getArpexFactoryPresets();
[[nodiscard]] std::size_t getArpexFactoryPresetCount();
[[nodiscard]] ArpexParams getArpexFactoryPreset(std::size_t index);
[[nodiscard]] ArpexParams getArpexDefaultSawtoothPreset();
[[nodiscard]] ArpexParams getArpexEmptyPatch();

[[nodiscard]] const std::vector<ArpexArpPatternPreset>& getArpexArpPatternPresets();
[[nodiscard]] std::size_t getArpexArpPatternCount();
[[nodiscard]] ArpexArpParams getArpexArpPattern(std::size_t index);

} // namespace rokaj::dsp
