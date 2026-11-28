#include "rokaj/dsp/Parameters.h"
#include "rokaj/dsp/ProcessorDsp.h"
#include "rokaj/dsp/SmoothedValue.h"

#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <vector>

using Catch::Approx;
using namespace rokaj::dsp;

TEST_CASE("Decibel and linear gain conversions are consistent", "[dsp][params]")
{
    REQUIRE(dbToGain(0.0f) == Approx(1.0f).margin(1e-6f));
    REQUIRE(dbToGain(6.0205999f) == Approx(2.0f).margin(1e-4f));
    REQUIRE(dbToGain(-6.0205999f) == Approx(0.5f).margin(1e-4f));
    REQUIRE(dbToGain(-20.0f) == Approx(0.1f).margin(1e-6f));

    REQUIRE(gainToDb(1.0f) == Approx(0.0f).margin(1e-6f));
    REQUIRE(gainToDb(2.0f) == Approx(6.0205999f).margin(1e-4f));
    REQUIRE(gainToDb(0.0f) == Approx(-100.0f));
    REQUIRE(gainToDb(-1.0f) == Approx(-100.0f));
}

TEST_CASE("SmoothedValue ramps smoothly to target value", "[dsp][smoother]")
{
    SmoothedValue<float> smoother(0.0f);
    smoother.reset(1000.0, 0.01); // 10 samples
    smoother.setTargetValue(1.0f);

    REQUIRE(smoother.isSmoothing());

    float previous = 0.0f;
    for (int i = 0; i < 10; ++i)
    {
        const float value = smoother.getNextValue();
        REQUIRE(value > previous);
        previous = value;
    }

    REQUIRE_FALSE(smoother.isSmoothing());
    REQUIRE(smoother.getCurrentValue() == Approx(1.0f).margin(1e-6f));
    REQUIRE(smoother.getNextValue() == Approx(1.0f).margin(1e-6f));
}

TEST_CASE("SmoothedValue snaps immediately when ramp length is zero", "[dsp][smoother]")
{
    SmoothedValue<float> smoother(0.25f);
    smoother.reset(48000.0, 0.0);
    smoother.setTargetValue(0.75f);

    REQUIRE_FALSE(smoother.isSmoothing());
    REQUIRE(smoother.getNextValue() == Approx(0.75f).margin(1e-6f));
}

TEST_CASE("ProcessorDsp is transparent at default parameters", "[dsp][processor]")
{
    ProcessorDsp dsp;
    dsp.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 64, .numChannels = 2 }, 0.0);

    std::vector<float> left { -0.75f, -0.25f, 0.0f, 0.25f, 0.75f };
    std::vector<float> right { 0.5f, 0.1f, -0.1f, -0.5f, 0.9f };
    const auto expectedLeft = left;
    const auto expectedRight = right;

    std::array<float*, 2> channels { left.data(), right.data() };
    dsp.process(channels, left.size());

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        REQUIRE(left[i] == Approx(expectedLeft[i]).margin(1e-6f));
        REQUIRE(right[i] == Approx(expectedRight[i]).margin(1e-6f));
    }
}

TEST_CASE("ProcessorDsp applies input and output gain accurately", "[dsp][processor]")
{
    ProcessorDsp dsp;
    dsp.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 64, .numChannels = 1 }, 0.0);

    ParameterValues params {};
    params.inputGainDb = 6.0205999f;  // ~2x
    params.outputGainDb = -6.0205999f; // ~0.5x
    params.drive = 0.0f;
    params.mix = 1.0f;
    dsp.snapParameters(params);

    std::vector<float> mono { -0.5f, 0.25f, 0.8f };
    std::array<float*, 1> channels { mono.data() };
    dsp.process(channels, mono.size());

    REQUIRE(mono[0] == Approx(-0.5f).margin(1e-4f));
    REQUIRE(mono[1] == Approx(0.25f).margin(1e-4f));
    REQUIRE(mono[2] == Approx(0.8f).margin(1e-4f));

    params.outputGainDb = 0.0f;
    dsp.snapParameters(params);

    mono = { -0.25f, 0.25f, 0.5f };
    dsp.process(channels, mono.size());

    REQUIRE(mono[0] == Approx(-0.5f).margin(1e-4f));
    REQUIRE(mono[1] == Approx(0.5f).margin(1e-4f));
    REQUIRE(mono[2] == Approx(1.0f).margin(1e-4f));
}

TEST_CASE("ProcessorDsp drive applies bounded odd-symmetric soft clipping", "[dsp][processor]")
{
    const float posSmall = ProcessorDsp::processSample(0.2f, 1.0f, 1.0f, 1.0f, 1.0f);
    const float negSmall = ProcessorDsp::processSample(-0.2f, 1.0f, 1.0f, 1.0f, 1.0f);
    REQUIRE(posSmall == Approx(-negSmall).margin(1e-6f));

    const float loud = ProcessorDsp::processSample(5.0f, 1.0f, 1.0f, 1.0f, 1.0f);
    REQUIRE(loud > 0.99f);
    REQUIRE(loud <= 1.0f);

    const float negLoud = ProcessorDsp::processSample(-5.0f, 1.0f, 1.0f, 1.0f, 1.0f);
    REQUIRE(negLoud < -0.99f);
    REQUIRE(negLoud >= -1.0f);
}

TEST_CASE("ProcessorDsp dry/wet mix blends linearly between dry and driven signal", "[dsp][processor]")
{
    const float dry = ProcessorDsp::processSample(0.4f, 1.0f, 1.0f, 0.0f, 1.0f);
    const float wet = ProcessorDsp::processSample(0.4f, 1.0f, 1.0f, 1.0f, 1.0f);
    const float half = ProcessorDsp::processSample(0.4f, 1.0f, 1.0f, 0.5f, 1.0f);

    REQUIRE(dry == Approx(0.4f).margin(1e-6f));
    REQUIRE(wet != Approx(dry).margin(1e-3f));
    REQUIRE(half == Approx(0.5f * (dry + wet)).margin(1e-6f));
}

TEST_CASE("ProcessorDsp bypass passes audio through untouched", "[dsp][processor]")
{
    ProcessorDsp dsp;
    dsp.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 64, .numChannels = 2 }, 0.0);

    ParameterValues params {};
    params.inputGainDb = 18.0f;
    params.drive = 1.0f;
    params.outputGainDb = -18.0f;
    params.bypass = true;
    dsp.snapParameters(params);

    std::vector<float> left { -0.6f, 0.0f, 0.4f, 0.9f };
    std::vector<float> right { 0.3f, -0.2f, 0.7f, -0.8f };
    const auto originalLeft = left;
    const auto originalRight = right;

    std::array<float*, 2> channels { left.data(), right.data() };
    dsp.process(channels, left.size());

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        REQUIRE(left[i] == originalLeft[i]);
        REQUIRE(right[i] == originalRight[i]);
    }
}

TEST_CASE("ProcessorDsp keeps stereo channels coherent during parameter smoothing", "[dsp][processor]")
{
    ProcessorDsp dsp;
    dsp.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 64, .numChannels = 2 }, 0.01);

    ParameterValues params {};
    params.inputGainDb = 12.0f;
    params.drive = 0.8f;
    dsp.setParameters(params);

    std::vector<float> left(64, 0.25f);
    std::vector<float> right(64, 0.25f);
    std::array<float*, 2> channels { left.data(), right.data() };

    dsp.process(channels, left.size());

    for (std::size_t i = 0; i < left.size(); ++i)
        REQUIRE(left[i] == Approx(right[i]).margin(1e-7f));

    REQUIRE(left.back() > left.front());
}

TEST_CASE("ProcessorDsp handles empty and null buffers safely", "[dsp][processor]")
{
    ProcessorDsp dsp;
    dsp.prepare(ProcessSpec { .sampleRate = 0.0, .maxBlockSize = 0, .numChannels = 0 });

    std::array<float*, 2> nullChannels { nullptr, nullptr };
    dsp.process(nullChannels, 16);
    dsp.process({}, 16);

    std::vector<float> buffer { 0.5f, -0.5f };
    std::array<float*, 1> validChannels { buffer.data() };
    dsp.process(validChannels, 0);

    REQUIRE(buffer[0] == 0.5f);
    REQUIRE(buffer[1] == -0.5f);
}
