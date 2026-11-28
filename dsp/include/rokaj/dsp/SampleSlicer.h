#pragma once

#include "rokaj/dsp/Types.h"

#include <cstddef>
#include <vector>

namespace rokaj::dsp
{

struct SliceRange
{
    float startNormalized = 0.0f;
    float endNormalized = 1.0f;
};

class SampleSlicer
{
public:
    [[nodiscard]] static std::vector<SliceRange> sliceEqual(
        float startNormalized,
        float endNormalized,
        std::size_t numSlices);

    // Transient onset detection auto-chopper (sensitivity in [0.0, 1.0], higher finds more hits)
    [[nodiscard]] static std::vector<SliceRange> sliceByTransients(
        const SampleBuffer& sample,
        float startNormalized = 0.0f,
        float endNormalized = 1.0f,
        float sensitivity = 0.55f,
        std::size_t maxSlices = 16,
        double minSliceGapMs = 60.0);
};

} // namespace rokaj::dsp
