#include "rokaj/dsp/SampleSlicer.h"

#include <algorithm>
#include <cmath>

namespace rokaj::dsp
{

std::vector<SliceRange> SampleSlicer::sliceEqual(
    float startNormalized,
    float endNormalized,
    std::size_t numSlices)
{
    const float s = std::clamp(startNormalized, 0.0f, 0.999f);
    const float e = std::clamp(endNormalized, s + 0.001f, 1.0f);
    const std::size_t count = std::clamp<std::size_t>(numSlices, 1, kPadsPerBank);

    std::vector<SliceRange> slices;
    slices.reserve(count);
    const float step = (e - s) / static_cast<float>(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const float sliceStart = s + static_cast<float>(i) * step;
        const float sliceEnd = (i + 1 == count) ? e : (s + static_cast<float>(i + 1) * step);
        slices.push_back(SliceRange { .startNormalized = sliceStart, .endNormalized = sliceEnd });
    }
    return slices;
}

std::vector<SliceRange> SampleSlicer::sliceByTransients(
    const SampleBuffer& sample,
    float startNormalized,
    float endNormalized,
    float sensitivity,
    std::size_t maxSlices,
    double minSliceGapMs)
{
    const float sNorm = std::clamp(startNormalized, 0.0f, 0.999f);
    const float eNorm = std::clamp(endNormalized, sNorm + 0.001f, 1.0f);
    const std::size_t limit = std::clamp<std::size_t>(maxSlices, 1, kPadsPerBank);

    if (sample.empty() || sample.numSamples() < 256)
        return { SliceRange { .startNormalized = sNorm, .endNormalized = eNorm } };

    const double sr = sample.sampleRate > 0.0 ? sample.sampleRate : 44100.0;
    const std::size_t total = sample.numSamples();
    const auto startIdx = static_cast<std::size_t>(static_cast<double>(sNorm) * static_cast<double>(total));
    const auto endIdx = std::min(total, std::max(startIdx + 1, static_cast<std::size_t>(static_cast<double>(eNorm) * static_cast<double>(total))));
    const std::size_t regionLen = endIdx - startIdx;

    // Short-time energy envelope with ~5 ms hop
    const auto hop = static_cast<std::size_t>(std::max(32.0, sr * 0.005));
    const std::size_t numFrames = regionLen / hop;
    if (numFrames < 4)
        return { SliceRange { .startNormalized = sNorm, .endNormalized = eNorm } };

    std::vector<float> energy(numFrames, 0.0f);
    float globalMaxEnergy = 0.0f;
    for (std::size_t f = 0; f < numFrames; ++f)
    {
        const std::size_t base = startIdx + f * hop;
        double sumSq = 0.0;
        for (std::size_t i = 0; i < hop && (base + i) < endIdx; ++i)
        {
            const float mono = 0.5f * (sample.left[base + i] + sample.right[base + i]);
            sumSq += static_cast<double>(mono) * static_cast<double>(mono);
        }
        const float rms = static_cast<float>(std::sqrt(sumSq / static_cast<double>(hop)));
        energy[f] = rms;
        globalMaxEnergy = std::max(globalMaxEnergy, rms);
    }

    if (globalMaxEnergy < 1e-5f)
        return { SliceRange { .startNormalized = sNorm, .endNormalized = eNorm } };

    // Positive onset flux (half-wave rectified energy rise)
    std::vector<float> flux(numFrames, 0.0f);
    for (std::size_t f = 1; f < numFrames; ++f)
        flux[f] = std::max(0.0f, energy[f] - energy[f - 1]);

    // Adaptive threshold from sensitivity [0..1]
    const float sens = std::clamp(sensitivity, 0.0f, 1.0f);
    const float thresholdMultiplier = 2.6f - sens * 1.85f; // 2.6 (low sens) -> 0.75 (high sens)
    const float minAbsFlux = globalMaxEnergy * (0.18f - sens * 0.14f);
    const auto minGapFrames = static_cast<std::size_t>(std::max(1.0, (minSliceGapMs * 0.001 * sr) / static_cast<double>(hop)));
    const auto lookbackSamples = static_cast<std::size_t>(sr * 0.002); // 2ms pre-roll before transient peak

    struct Candidate
    {
        std::size_t samplePos;
        float strength;
    };

    std::vector<Candidate> candidates;
    std::size_t lastAcceptedFrame = 0;

    for (std::size_t f = 2; f + 1 < numFrames; ++f)
    {
        if (f < lastAcceptedFrame + minGapFrames)
            continue;

        // Local peak check
        if (flux[f] < flux[f - 1] || flux[f] < flux[f + 1])
            continue;

        // Local moving average over +-8 frames
        const std::size_t winStart = f > 8 ? (f - 8) : 0;
        const std::size_t winEnd = std::min(numFrames, f + 9);
        float localMean = 0.0f;
        for (std::size_t k = winStart; k < winEnd; ++k)
            localMean += flux[k];
        localMean /= static_cast<float>(winEnd - winStart);

        if (flux[f] > std::max(minAbsFlux, localMean * thresholdMultiplier))
        {
            const std::size_t rawPos = startIdx + f * hop;
            const std::size_t onsetPos = rawPos > (startIdx + lookbackSamples) ? (rawPos - lookbackSamples) : startIdx;
            candidates.push_back(Candidate { .samplePos = onsetPos, .strength = flux[f] });
            lastAcceptedFrame = f;
        }
    }

    // Keep strongest transients if more than maxSlices - 1
    if (candidates.size() > limit - 1)
    {
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
            return a.strength > b.strength;
        });
        candidates.resize(limit - 1);
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
            return a.samplePos < b.samplePos;
        });
    }

    std::vector<std::size_t> boundaries;
    boundaries.reserve(candidates.size() + 2);
    boundaries.push_back(startIdx);
    for (const auto& c : candidates)
    {
        if (c.samplePos > boundaries.back() + hop)
            boundaries.push_back(c.samplePos);
    }
    boundaries.push_back(endIdx);

    std::vector<SliceRange> result;
    result.reserve(boundaries.size() - 1);
    for (std::size_t i = 0; i + 1 < boundaries.size(); ++i)
    {
        const float a = static_cast<float>(static_cast<double>(boundaries[i]) / static_cast<double>(total));
        const float b = static_cast<float>(static_cast<double>(boundaries[i + 1]) / static_cast<double>(total));
        if (b > a + 0.0005f)
            result.push_back(SliceRange { .startNormalized = a, .endNormalized = b });
    }

    if (result.empty())
        result.push_back(SliceRange { .startNormalized = sNorm, .endNormalized = eNorm });

    return result;
}

} // namespace rokaj::dsp
