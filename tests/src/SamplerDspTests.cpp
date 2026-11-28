#include "rokaj/dsp/PatternSequencer.h"
#include "rokaj/dsp/PerformFx.h"
#include "rokaj/dsp/RokajEngine.h"
#include "rokaj/dsp/SamplerEngine.h"
#include "rokaj/dsp/SmoothedValue.h"
#include "rokaj/dsp/SpscQueue.h"
#include "rokaj/dsp/Types.h"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

using Catch::Approx;
using namespace rokaj::dsp;

namespace
{
SampleBufferPtr makeRampSample(std::size_t length, double sampleRate = 48000.0)
{
    auto buf = std::make_shared<SampleBuffer>();
    buf->sampleRate = sampleRate;
    buf->name = "Ramp";
    buf->left.resize(length);
    buf->right.resize(length);
    for (std::size_t i = 0; i < length; ++i)
    {
        const float v = static_cast<float>(i + 1) / static_cast<float>(length);
        buf->left[i] = v;
        buf->right[i] = v;
    }
    return buf;
}

SampleBufferPtr makeConstantSample(std::size_t length, float value, double sampleRate = 48000.0)
{
    auto buf = std::make_shared<SampleBuffer>();
    buf->sampleRate = sampleRate;
    buf->name = "Const";
    buf->left.assign(length, value);
    buf->right.assign(length, value);
    return buf;
}

SampleBufferPtr makeSineSample(std::size_t length, double freqHz, double sampleRate = 48000.0)
{
    auto buf = std::make_shared<SampleBuffer>();
    buf->sampleRate = sampleRate;
    buf->name = "Sine";
    buf->left.resize(length);
    buf->right.resize(length);
    for (std::size_t i = 0; i < length; ++i)
    {
        const float s = static_cast<float>(std::sin(2.0 * std::numbers::pi * freqHz * static_cast<double>(i) / sampleRate));
        buf->left[i] = s;
        buf->right[i] = s;
    }
    return buf;
}

float computeRms(const std::vector<float>& data)
{
    double sum = 0.0;
    for (float v : data)
        sum += static_cast<double>(v) * static_cast<double>(v);
    return static_cast<float>(std::sqrt(sum / static_cast<double>(std::max<std::size_t>(1, data.size()))));
}
} // namespace

TEST_CASE("Utility conversions and SpscQueue work reliably", "[dsp][core]")
{
    REQUIRE(dbToGain(0.0f) == Approx(1.0f).margin(1e-6f));
    REQUIRE(dbToGain(6.0205999f) == Approx(2.0f).margin(1e-4f));
    REQUIRE(dbToGain(-96.0f) == 0.0f);
    REQUIRE(semitonesToRatio(12.0) == Approx(2.0).margin(1e-9));
    REQUIRE(semitonesToRatio(-12.0) == Approx(0.5).margin(1e-9));

    SpscQueue<int, 8> q;
    REQUIRE(q.empty());
    for (int i = 1; i <= 7; ++i)
        REQUIRE(q.push(i));
    REQUIRE_FALSE(q.push(8)); // full (capacity - 1)

    for (int i = 1; i <= 7; ++i)
    {
        int v = 0;
        REQUIRE(q.pop(v));
        REQUIRE(v == i);
    }
    REQUIRE(q.empty());
}

TEST_CASE("SamplerEngine plays one-shot, trims start/end, and reverses cleanly", "[dsp][sampler]")
{
    SamplerEngine engine;
    engine.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 256, .numChannels = 2 });

    auto ramp = makeRampSample(100, 48000.0);
    engine.setPadSample(0, ramp);

    PadSettings settings {};
    settings.attackMs = 0.0f;
    settings.releaseMs = 1.0f;
    settings.startNormalized = 0.5f;
    settings.endNormalized = 1.0f;
    settings.reverse = false;
    engine.setPadSettings(0, settings);

    engine.triggerPad(0, 1.0f);
    std::vector<float> outL(60, 0.0f);
    std::vector<float> outR(60, 0.0f);
    engine.renderBlock(outL.data(), outR.data(), outL.size());

    // First sample should match ramp[50] == 51/100 = 0.51
    REQUIRE(outL[0] == Approx(0.51f).margin(1e-3f));
    REQUIRE(outL[49] == Approx(1.0f).margin(1e-3f));
    // Past sample 50 the one-shot voice has ended
    REQUIRE(outL[55] == Approx(0.0f).margin(1e-6f));

    // Reverse mode starts from end (1.0) down toward start (0.51)
    settings.reverse = true;
    engine.setPadSettings(0, settings);
    engine.triggerPad(0, 1.0f);

    std::fill(outL.begin(), outL.end(), 0.0f);
    std::fill(outR.begin(), outR.end(), 0.0f);
    engine.renderBlock(outL.data(), outR.data(), outL.size());

    REQUIRE(outL[0] > outL[20]);
    REQUIRE(outL[0] == Approx(1.0f).margin(1e-2f));
}

TEST_CASE("SamplerEngine supports loop mode, gate release, and choke groups", "[dsp][sampler]")
{
    SamplerEngine engine;
    engine.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 256, .numChannels = 2 });

    engine.setPadSample(0, makeConstantSample(32, 0.5f, 48000.0));
    engine.setPadSample(1, makeConstantSample(32, -0.5f, 48000.0));

    PadSettings loopSettings {};
    loopSettings.attackMs = 0.0f;
    loopSettings.releaseMs = 2.0f;
    loopSettings.loop = true;
    loopSettings.oneShot = false;
    loopSettings.chokeGroup = 1;
    engine.setPadSettings(0, loopSettings);

    PadSettings chokeSettings {};
    chokeSettings.attackMs = 0.0f;
    chokeSettings.releaseMs = 2.0f;
    chokeSettings.oneShot = true;
    chokeSettings.chokeGroup = 1;
    engine.setPadSettings(1, chokeSettings);

    engine.triggerPad(0, 1.0f);
    std::vector<float> outL(128, 0.0f);
    std::vector<float> outR(128, 0.0f);
    engine.renderBlock(outL.data(), outR.data(), outL.size());

    // Looping voice stays active well past 32 samples
    REQUIRE(engine.isPadPlaying(0));
    REQUIRE(outL.back() == Approx(0.5f).margin(1e-3f));

    // Triggering pad 1 in choke group 1 fades out pad 0
    engine.triggerPad(1, 1.0f);
    std::vector<float> chokeOutL(512, 0.0f);
    std::vector<float> chokeOutR(512, 0.0f);
    engine.renderBlock(chokeOutL.data(), chokeOutR.data(), chokeOutL.size());

    REQUIRE_FALSE(engine.isPadPlaying(0));
    REQUIRE_FALSE(engine.isPadPlaying(1));
}

TEST_CASE("SamplerEngine chromatic semitone offset doubles playback rate at +12st", "[dsp][sampler]")
{
    SamplerEngine engine;
    engine.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 256, .numChannels = 2 });

    engine.setPadSample(0, makeRampSample(100, 48000.0));
    PadSettings s {};
    s.attackMs = 0.0f;
    engine.setPadSettings(0, s);

    engine.triggerPad(0, 1.0f, 12, false); // +1 octave => 2x speed => ends in 50 samples
    std::vector<float> outL(80, 0.0f);
    std::vector<float> outR(80, 0.0f);
    engine.renderBlock(outL.data(), outR.data(), outL.size());

    REQUIRE(outL[0] > 0.0f);
    REQUIRE(outL[49] > 0.9f);
    REQUIRE(outL[55] == Approx(0.0f).margin(1e-6f));
}

TEST_CASE("PatternSequencer quantizes beats, triggers accurately, and wraps loops", "[dsp][sequencer]")
{
    REQUIRE(PatternSequencer::quantizeBeat(0.23, 16, 8.0) == Approx(0.25).margin(1e-6));
    REQUIRE(PatternSequencer::quantizeBeat(7.98, 16, 8.0) == Approx(0.0).margin(1e-6));

    PatternSequencer seq;
    seq.prepare(48000.0);
    seq.setBpm(120.0); // 2 beats/sec => 24000 samples/beat
    seq.setPatternLengthBars(0, 1); // 4 beats = 96000 samples
    seq.toggleStepEvent(0, 0.0, 0, 1.0f, 0);
    seq.toggleStepEvent(0, 1.0, 1, 0.8f, 0);
    seq.setPlaying(true);

    std::vector<SequencerTrigger> captured;
    std::vector<float> dummyL(48000, 0.0f);
    std::vector<float> dummyR(48000, 0.0f);

    // Process 1 second (2 beats): should hit beat 0 (pad 0) and beat 1 (pad 1)
    seq.process(48000, dummyL.data(), dummyR.data(), [&](const SequencerTrigger& t) {
        captured.push_back(t);
    });

    REQUIRE(captured.size() == 2);
    REQUIRE(captured[0].padIndex == 0);
    REQUIRE(captured[0].sampleOffset == 0);
    REQUIRE(captured[1].padIndex == 1);
    REQUIRE(captured[1].sampleOffset == 24000);

    // Process another 1 second to wrap back to beat 0
    captured.clear();
    seq.process(48000, dummyL.data(), dummyR.data(), [&](const SequencerTrigger& t) {
        captured.push_back(t);
    });
    REQUIRE(seq.getCurrentBeat() == Approx(0.0).margin(1e-4));
}

TEST_CASE("PerformFx is transparent when neutral and shapes signal when engaged", "[dsp][fx]")
{
    PerformFx fx;
    fx.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 512, .numChannels = 2 });

    auto sine = makeSineSample(4096, 4000.0, 48000.0);
    std::vector<float> l = sine->left;
    std::vector<float> r = sine->right;
    const float dryRms = computeRms(l);

    // Neutral bypass
    fx.setParameters(PerformFxParams {});
    fx.process(l.data(), r.data(), l.size());
    REQUIRE(computeRms(l) == Approx(dryRms).margin(1e-3f));

    // Heavy low-pass filter attenuates 4 kHz sine significantly
    l = sine->left;
    r = sine->right;
    PerformFxParams lpParams {};
    lpParams.filterAmount = -0.95f;
    fx.setParameters(lpParams);
    fx.process(l.data(), r.data(), l.size());
    REQUIRE(computeRms(l) < dryRms * 0.4f);

    // Reverb creates a clear non-zero tail after a short burst
    PerformFxParams revParams {};
    revParams.reverbAmount = 0.85f;
    fx.setParameters(revParams);
    fx.reset();

    std::vector<float> impL(8192, 0.0f);
    std::vector<float> impR(8192, 0.0f);
    for (std::size_t i = 0; i < 64; ++i)
    {
        impL[i] = 0.8f;
        impR[i] = 0.8f;
    }
    fx.process(impL.data(), impR.data(), impL.size());

    std::vector<float> tail(impL.begin() + 2000, impL.end());
    REQUIRE(computeRms(tail) > 0.02f);

    // Bitcrush alters smooth sine wave noticeably
    PerformFxParams crushParams {};
    crushParams.crushAmount = 0.85f;
    fx.setParameters(crushParams);
    fx.reset();
    l = sine->left;
    r = sine->right;
    fx.process(l.data(), r.data(), l.size());
    float maxDiff = 0.0f;
    for (std::size_t i = 0; i < l.size(); ++i)
        maxDiff = std::max(maxDiff, std::abs(l[i] - sine->left[i]));
    REQUIRE(maxDiff > 0.05f);

    // Stutter repeats captured audio even when live input goes silent
    PerformFxParams stutterOff {};
    stutterOff.bpm = 120.0;
    stutterOff.stutterAmount = 0.0f;
    fx.setParameters(stutterOff);
    fx.reset();
    std::vector<float> feedL(12000, 0.6f);
    std::vector<float> feedR(12000, 0.6f);
    fx.process(feedL.data(), feedR.data(), feedL.size());

    PerformFxParams stutterOn = stutterOff;
    stutterOn.stutterAmount = 0.6f; // 1/16 repeat
    fx.setParameters(stutterOn);
    std::vector<float> silentL(4096, 0.0f);
    std::vector<float> silentR(4096, 0.0f);
    fx.process(silentL.data(), silentR.data(), silentL.size());
    REQUIRE(computeRms(silentL) > 0.4f);

    // Tape stop decelerates to silence when held
    PerformFxParams tapeParams {};
    tapeParams.tapeStopAmount = 1.0f;
    fx.setParameters(tapeParams);
    fx.reset();
    std::vector<float> tapeL(24000, 0.5f);
    std::vector<float> tapeR(24000, 0.5f);
    fx.process(tapeL.data(), tapeR.data(), tapeL.size());
    REQUIRE(std::abs(tapeL.back()) < 1e-4f);
}

TEST_CASE("RokajEngine integrates commands, resampling, and offline pattern render", "[dsp][engine]")
{
    RokajEngine engine;
    engine.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 512, .numChannels = 2 });
    engine.setPadSample(0, makeConstantSample(2000, 0.5f, 48000.0));

    PadSettings s {};
    s.attackMs = 0.0f;
    engine.setPadSettingsImmediate(0, s);

    // Resample master output onto capture FIFO
    engine.startRecording(RecordSource::ResampleMaster);
    REQUIRE(engine.enqueueCommand(EngineCommand {
        .type = EngineCommand::Type::TriggerPad,
        .padIndex = 0,
        .velocity = 1.0f
    }));

    std::vector<float> outL(512, 0.0f);
    std::vector<float> outR(512, 0.0f);
    engine.process(nullptr, nullptr, outL.data(), outR.data(), outL.size());
    engine.stopRecording();

    REQUIRE(engine.getOutputPeakLeft() > 0.4f);

    std::vector<float> capL;
    std::vector<float> capR;
    const std::size_t captured = engine.drainRecordedFrames(capL, capR);
    REQUIRE(captured == 512);
    REQUIRE(computeRms(capL) > 0.4f);

    // Offline pattern render produces exact 1-bar loop @ 120 BPM (2.0 seconds = 96000 samples)
    Pattern pat {};
    pat.lengthBars = 1;
    pat.events.push_back(SeqEvent { .beatPosition = 0.0, .padIndex = 0, .velocity = 1.0f, .semitoneOffset = 0 });
    engine.setPatternImmediate(0, pat);

    const SampleBuffer rendered = engine.renderPatternOffline(0, 48000.0);
    REQUIRE(rendered.numSamples() == 96000);
    REQUIRE(rendered.left[10] == Approx(0.5f).margin(1e-3f));
}
