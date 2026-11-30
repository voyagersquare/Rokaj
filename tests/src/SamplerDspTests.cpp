#include "rokaj/dsp/MixerBus.h"
#include "rokaj/dsp/PadInsertFx.h"
#include "rokaj/dsp/PatternSequencer.h"
#include "rokaj/dsp/PerformFx.h"
#include "rokaj/dsp/RokajEngine.h"
#include "rokaj/dsp/SampleSlicer.h"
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

TEST_CASE("SampleSlicer slices equally and detects transient drum hits", "[dsp][slicer]")
{
    const auto eq = SampleSlicer::sliceEqual(0.2f, 0.8f, 4);
    REQUIRE(eq.size() == 4);
    REQUIRE(eq.front().startNormalized == Approx(0.2f).margin(1e-5f));
    REQUIRE(eq.back().endNormalized == Approx(0.8f).margin(1e-5f));
    for (std::size_t i = 0; i + 1 < eq.size(); ++i)
        REQUIRE(eq[i].endNormalized == Approx(eq[i + 1].startNormalized).margin(1e-5f));

    // Create a 1.0s synthetic drum loop with 4 distinct hits at 0.0s, 0.25s, 0.50s, 0.75s
    SampleBuffer loop {};
    loop.sampleRate = 48000.0;
    loop.left.assign(48000, 0.0f);
    loop.right.assign(48000, 0.0f);
    for (int hit = 0; hit < 4; ++hit)
    {
        const std::size_t start = static_cast<std::size_t>(hit) * 12000;
        for (std::size_t i = 0; i < 3000; ++i)
        {
            const float env = std::exp(-static_cast<float>(i) / 400.0f);
            const float s = env * 0.9f;
            loop.left[start + i] = s;
            loop.right[start + i] = s;
        }
    }

    const auto slices = SampleSlicer::sliceByTransients(loop, 0.0f, 1.0f, 0.6f, 16, 80.0);
    REQUIRE(slices.size() == 4);
    REQUIRE(slices[1].startNormalized == Approx(0.25f).margin(0.03f));
    REQUIRE(slices[2].startNormalized == Approx(0.50f).margin(0.03f));
    REQUIRE(slices[3].startNormalized == Approx(0.75f).margin(0.03f));
}

TEST_CASE("SamplerEngine Time-Stretch locks sample duration to BPM beats (Beats & Melodic)", "[dsp][stretch]")
{
    SamplerEngine engine;
    engine.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 512, .numChannels = 2 });
    engine.setBpm(120.0); // 4 beats = 2.0 seconds = 96000 samples

    // 1. Melodic mode: 1.0s 220 Hz sine stretched to 2.0s (4 beats @ 120 BPM) with phase-coherent WSOLA
    engine.setPadSample(0, makeSineSample(48000, 220.0, 48000.0));
    PadSettings melodic {};
    melodic.attackMs = 0.0f;
    melodic.stretchEnabled = true;
    melodic.stretchBeats = 4;
    melodic.stretchMode = StretchMode::Melodic;
    engine.setPadSettings(0, melodic);

    engine.triggerPad(0, 1.0f);

    std::vector<float> outL(72000, 0.0f);
    std::vector<float> outR(72000, 0.0f);
    engine.renderBlock(outL.data(), outR.data(), outL.size());
    REQUIRE(engine.isPadPlaying(0));
    // Phase-locked WSOLA should preserve strong RMS without phase-cancellation dropouts
    REQUIRE(computeRms(std::vector<float>(outL.begin() + 48000, outL.end())) > 0.5f);

    std::vector<float> tailL(28800, 0.0f);
    std::vector<float> tailR(28800, 0.0f);
    engine.renderBlock(tailL.data(), tailR.data(), tailL.size());
    REQUIRE_FALSE(engine.isPadPlaying(0));

    // 2. Beats mode: 1.0s 4-hit drum loop stretched to 2.0s (4 beats @ 120 BPM) preserving sharp transients
    auto drumLoop = std::make_shared<SampleBuffer>();
    drumLoop->sampleRate = 48000.0;
    drumLoop->name = "DrumLoop";
    drumLoop->left.assign(48000, 0.0f);
    drumLoop->right.assign(48000, 0.0f);
    for (int hit = 0; hit < 4; ++hit)
    {
        const std::size_t base = static_cast<std::size_t>(hit) * 12000;
        for (std::size_t k = 0; k < 4000; ++k)
        {
            const float env = std::exp(-static_cast<float>(k) / 700.0f);
            const float s = env * std::sin(2.0f * 3.14159265f * 110.0f * static_cast<float>(k) / 48000.0f);
            drumLoop->left[base + k] = s;
            drumLoop->right[base + k] = s;
        }
    }

    engine.setPadSample(1, drumLoop);
    PadSettings beats {};
    beats.attackMs = 0.0f;
    beats.stretchEnabled = true;
    beats.stretchBeats = 4;
    beats.stretchMode = StretchMode::Beats;
    engine.setPadSettings(1, beats);

    engine.triggerPad(1, 1.0f);
    std::vector<float> bL(72000, 0.0f);
    std::vector<float> bR(72000, 0.0f);
    engine.renderBlock(bL.data(), bR.data(), bL.size());
    REQUIRE(engine.isPadPlaying(1));
    // Third drum hit should land near 1.0s (sample 48000) with strong transient peak preserved
    float peakAroundHit3 = 0.0f;
    for (std::size_t i = 45000; i < 54000; ++i)
        peakAroundHit3 = std::max(peakAroundHit3, std::abs(bL[i]));
    REQUIRE(peakAroundHit3 > 0.6f);

    std::vector<float> bTailL(28800, 0.0f);
    std::vector<float> bTailR(28800, 0.0f);
    engine.renderBlock(bTailL.data(), bTailR.data(), bTailL.size());
    REQUIRE_FALSE(engine.isPadPlaying(1));

    // 3. Moving S/E markers must NOT change warp tempo (Ableton Live Clip Warp behavior):
    // Trimming a 4-beat (2.0s @ 120 BPM) loop to half (0.0 -> 0.5) must finish in 2 beats (1.0s = 48000 samples), NOT 2.0s!
    PadSettings trimmed = beats;
    trimmed.startNormalized = 0.0f;
    trimmed.endNormalized = 0.5f;
    engine.setPadSettings(1, trimmed);
    engine.triggerPad(1, 1.0f);

    // At 0.8s (38400 samples), must still be playing
    std::vector<float> t1L(38400, 0.0f);
    std::vector<float> t1R(38400, 0.0f);
    engine.renderBlock(t1L.data(), t1R.data(), t1L.size());
    REQUIRE(engine.isPadPlaying(1));

    // By 1.1s (+14400 samples = 52800 total), half-clip must have finished cleanly at exact same BPM!
    std::vector<float> t2L(14400, 0.0f);
    std::vector<float> t2R(14400, 0.0f);
    engine.renderBlock(t2L.data(), t2R.data(), t2L.size());
    REQUIRE_FALSE(engine.isPadPlaying(1));
}

TEST_CASE("MixerBus processes EQ, Mute/Solo, Compressor, and Delay/Reverb sends", "[dsp][mixer]")
{
    MixerBus mixer;
    mixer.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 1024, .numChannels = 2 });
    SendBusParams bus {};
    bus.bpm = 120.0;
    bus.delayDivision = 16; // 1/16 note = 0.125s = 6000 samples
    bus.delayReturn = 0.8f;
    bus.reverbReturn = 0.8f;
    mixer.setSendBusParams(bus);

    // Mute silences output
    PadSettings muted {};
    muted.mute = true;
    std::vector<float> padL(512, 0.5f);
    std::vector<float> padR(512, 0.5f);
    std::vector<float> masterL(512, 0.0f);
    std::vector<float> masterR(512, 0.0f);
    mixer.clearSendAccumulators(512);
    mixer.processPadStrip(0, muted, false, padL.data(), padR.data(), masterL.data(), masterR.data(), 512);
    REQUIRE(computeRms(masterL) == Approx(0.0f).margin(1e-6f));

    // High-shelf boost increases 8kHz sine amplitude
    auto highSine = makeSineSample(1024, 8000.0, 48000.0);
    PadSettings eqPad {};
    eqPad.eqHighDb = 9.0f;
    std::vector<float> eqMasterL(1024, 0.0f);
    std::vector<float> eqMasterR(1024, 0.0f);
    std::vector<float> inL = highSine->left;
    std::vector<float> inR = highSine->right;
    mixer.clearSendAccumulators(1024);
    mixer.processPadStrip(1, eqPad, false, inL.data(), inR.data(), eqMasterL.data(), eqMasterR.data(), 1024);
    REQUIRE(computeRms(eqMasterL) > computeRms(highSine->left) * 1.5f);

    // Delay & Reverb send produces delayed echo after 6000 samples
    mixer.reset();
    PadSettings sendPad {};
    sendPad.delaySend = 1.0f;
    sendPad.reverbSend = 0.8f;
    float lateEnergy = 0.0f;
    for (int blk = 0; blk < 20; ++blk)
    {
        std::vector<float> bPadL(512, blk == 0 ? 0.8f : 0.0f);
        std::vector<float> bPadR(512, blk == 0 ? 0.8f : 0.0f);
        std::vector<float> bMasL(512, 0.0f);
        std::vector<float> bMasR(512, 0.0f);
        mixer.clearSendAccumulators(512);
        mixer.processPadStrip(2, sendPad, false, bPadL.data(), bPadR.data(), bMasL.data(), bMasR.data(), 512);
        mixer.processSendReturns(bMasL.data(), bMasR.data(), 512);
        if (blk >= 10)
            lateEnergy += computeRms(bMasL);
    }
    REQUIRE(lateEnergy > 0.2f);
}

TEST_CASE("PatternSequencer supports Count-In, Song Mode chaining, and step velocity", "[dsp][sequencer]")
{
    PatternSequencer seq;
    seq.prepare(48000.0);
    seq.setBpm(120.0); // 24000 samples/beat
    seq.setPatternLengthBars(0, 1); // 4 beats
    seq.setPatternLengthBars(1, 1); // 4 beats
    seq.toggleStepEvent(0, 0.0, 0, 1.0f, 0);
    seq.setStepVelocity(0, 0.0, 0, 0.42f);
    seq.toggleStepEvent(1, 0.0, 1, 0.9f, 0);

    // Count-in delays pattern start by 4 beats (96000 samples)
    seq.setCountInEnabled(true);
    seq.setRecording(true);
    seq.setPlaying(true);
    REQUIRE(seq.isCountingIn());

    std::vector<SequencerTrigger> trigs;
    std::vector<float> outL(48000, 0.0f);
    std::vector<float> outR(48000, 0.0f);
    seq.process(48000, outL.data(), outR.data(), [&](const SequencerTrigger& t) { trigs.push_back(t); });
    REQUIRE(seq.isCountingIn());
    REQUIRE(trigs.empty());
    REQUIRE(computeRms(outL) > 0.01f); // Count-in metronome clicks are audible

    // Finish remaining 2 beats of count-in + 1 beat of pattern 0
    std::vector<float> outL2(72000, 0.0f);
    std::vector<float> outR2(72000, 0.0f);
    seq.process(72000, outL2.data(), outR2.data(), [&](const SequencerTrigger& t) { trigs.push_back(t); });
    REQUIRE_FALSE(seq.isCountingIn());
    REQUIRE(trigs.size() == 1);
    REQUIRE(trigs[0].padIndex == 0);
    REQUIRE(trigs[0].velocity == Approx(0.42f).margin(1e-4f));

    // Song Mode transitions automatically from Pattern 0 -> Pattern 1 after 1 bar (96000 samples)
    seq.setPlaying(false);
    seq.setRecording(false);
    seq.setCountInEnabled(false);
    seq.setSongChain({ 0, 1 });
    seq.setSongModeEnabled(true);
    seq.setPlaying(true);

    trigs.clear();
    std::vector<float> songL(120000, 0.0f);
    std::vector<float> songR(120000, 0.0f);
    seq.process(120000, songL.data(), songR.data(), [&](const SequencerTrigger& t) { trigs.push_back(t); });
    REQUIRE(trigs.size() == 2);
    REQUIRE(trigs[0].padIndex == 0);
    REQUIRE(trigs[1].padIndex == 1);
    REQUIRE(seq.getActivePatternIndex() == 1);

    // Batch multi-note deletion removes only targeted events
    seq.toggleStepEvent(0, 1.0, 2, 0.8f, 0);
    seq.toggleStepEvent(0, 2.0, 3, 0.7f, 0);
    REQUIRE(seq.getPattern(0).events.size() == 3);
    const std::size_t removed = seq.removeStepEvents(0, { { 0, 0.0 }, { 2, 1.0 } });
    REQUIRE(removed == 2);
    REQUIRE(seq.getPattern(0).events.size() == 1);
    REQUIRE(seq.getPattern(0).events[0].padIndex == 3);
}

TEST_CASE("RokajEngine renders multi-pattern Song Mode offline", "[dsp][engine]")
{
    RokajEngine engine;
    engine.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 512, .numChannels = 2 });
    engine.setPadSample(0, makeConstantSample(1000, 0.5f, 48000.0));
    PadSettings s {};
    s.attackMs = 0.0f;
    engine.setPadSettingsImmediate(0, s);

    Pattern p0 {};
    p0.lengthBars = 1;
    p0.events.push_back({ 0.0, 0, 1.0f, 0 });
    Pattern p1 {};
    p1.lengthBars = 1;
    p1.events.push_back({ 0.0, 0, 0.5f, 0 });
    engine.setPatternImmediate(0, p0);
    engine.setPatternImmediate(1, p1);

    const SampleBuffer song = engine.renderSongOffline({ 0, 1 }, 48000.0);
    REQUIRE(song.numSamples() == 192000); // 2 bars @ 120 BPM = 4.0s
    REQUIRE(song.left[10] == Approx(0.5f).margin(1e-2f));
    REQUIRE(song.left[96010] == Approx(0.25f).margin(1e-2f));
}

TEST_CASE("Per-pad Cutoff filter and Dirt are completely isolated between pads", "[dsp][mixer][isolation]")
{
    RokajEngine engine;
    engine.prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 1024, .numChannels = 2 });

    // Load identical 4 kHz sine onto Pad 0 (Kick slot) and Pad 1 (Snare slot)
    auto sine = makeSineSample(4096, 4000.0, 48000.0);
    engine.setPadSample(0, sine);
    engine.setPadSample(1, sine);

    // Heavy LPF Cutoff ONLY on Pad 0; Pad 1 remains completely clean
    PadSettings pad0 {};
    pad0.attackMs = 0.0f;
    pad0.filterCutoff = -0.95f;
    pad0.dirtAmount = 0.0f;
    engine.setPadSettingsImmediate(0, pad0);

    PadSettings pad1 {};
    pad1.attackMs = 0.0f;
    pad1.filterCutoff = 0.0f;
    pad1.dirtAmount = 0.0f;
    engine.setPadSettingsImmediate(1, pad1);

    // Trigger Pad 0 alone: heavy LPF should strongly attenuate the 4 kHz sine
    REQUIRE(engine.enqueueCommand(EngineCommand { .type = EngineCommand::Type::TriggerPad, .padIndex = 0, .velocity = 0.5f }));
    std::vector<float> p0L(2048, 0.0f);
    std::vector<float> p0R(2048, 0.0f);
    engine.process(nullptr, nullptr, p0L.data(), p0R.data(), p0L.size());
    const float pad0FilterRms = computeRms(p0L);

    engine.reset();

    // Now engage heavy Dirt ONLY on Pad 0 and verify it distorts Pad 0 cleanly
    pad0.filterCutoff = 0.0f;
    pad0.dirtAmount = 0.85f;
    engine.setPadSettingsImmediate(0, pad0);
    REQUIRE(engine.enqueueCommand(EngineCommand { .type = EngineCommand::Type::TriggerPad, .padIndex = 0, .velocity = 0.5f }));
    std::vector<float> p0DirtL(2048, 0.0f);
    std::vector<float> p0DirtR(2048, 0.0f);
    engine.process(nullptr, nullptr, p0DirtL.data(), p0DirtR.data(), p0DirtL.size());
    float maxDirtDiff = 0.0f;
    for (std::size_t i = 0; i < p0DirtL.size(); ++i)
        maxDirtDiff = std::max(maxDirtDiff, std::abs(p0DirtL[i] - sine->left[i] * 0.5f));

    engine.reset();

    // Trigger Pad 1 alone: must remain exact clean sine, completely unaffected by Pad 0's Cutoff & Dirt!
    REQUIRE(engine.enqueueCommand(EngineCommand { .type = EngineCommand::Type::TriggerPad, .padIndex = 1, .velocity = 0.5f }));
    std::vector<float> p1L(2048, 0.0f);
    std::vector<float> p1R(2048, 0.0f);
    engine.process(nullptr, nullptr, p1L.data(), p1R.data(), p1L.size());
    const float pad1Rms = computeRms(p1L);

    const float dryRms = computeRms(std::vector<float>(sine->left.begin(), sine->left.begin() + 2048)) * 0.5f;
    REQUIRE(pad0FilterRms < dryRms * 0.25f);
    REQUIRE(maxDirtDiff > 0.1f);
    REQUIRE(pad1Rms == Approx(dryRms).margin(1e-3f));
}

TEST_CASE("PadInsertFx built-in per-pad effects process cleanly and respect bypass", "[dsp][insertfx]")
{
    PadInsertFx fx;
    fx.prepare(48000.0);
    fx.setBpm(120.0);
    fx.setMix(0.8f);
    fx.setType(BuiltInFxType::TapeDrive);

    auto sine = makeSineSample(1024, 440.0, 48000.0);
    std::vector<float> l = sine->left;
    std::vector<float> r = sine->right;
    fx.process(l.data(), r.data(), l.size());

    float maxDiff = 0.0f;
    for (std::size_t i = 0; i < l.size(); ++i)
        maxDiff = std::max(maxDiff, std::abs(l[i] - sine->left[i]));
    REQUIRE(maxDiff > 0.05f);

    // Bypass passes dry signal untouched
    fx.setBypassed(true);
    l = sine->left;
    r = sine->right;
    fx.process(l.data(), r.data(), l.size());
    for (std::size_t i = 0; i < l.size(); ++i)
        REQUIRE(l[i] == Approx(sine->left[i]).margin(1e-6f));
}

TEST_CASE("PatternSequencer emits gated Note-On and timed Note-Off for Piano Roll durations", "[dsp][pianoroll]")
{
    PatternSequencer seq;
    seq.prepare(48000.0);
    seq.setBpm(120.0); // 1 beat = 0.5s = 24000 samples

    Pattern pat {};
    pat.lengthBars = 1; // 4 beats
    // Piano Roll chord at beat 0.0 lasting 1.0 beat (24000 samples)
    pat.events.push_back(SeqEvent { .beatPosition = 0.0, .padIndex = 0, .velocity = 0.9f, .semitoneOffset = 0, .durationBeats = 1.0 });
    pat.events.push_back(SeqEvent { .beatPosition = 0.0, .padIndex = 0, .velocity = 0.9f, .semitoneOffset = 4, .durationBeats = 1.0 });
    pat.events.push_back(SeqEvent { .beatPosition = 0.0, .padIndex = 0, .velocity = 0.9f, .semitoneOffset = 7, .durationBeats = 1.0 });
    seq.setPattern(0, pat);
    seq.setActivePatternIndex(0);
    seq.setPlaying(true);

    int noteOnCount = 0;
    int noteOffCount = 0;
    for (int block = 0; block < 100; ++block) // 100 * 512 = 51200 samples (> 2 beats)
    {
        seq.process(512, nullptr, nullptr, [&](const SequencerTrigger& trig) {
            if (trig.isNoteOff)
                ++noteOffCount;
            else
            {
                REQUIRE(trig.useGate);
                ++noteOnCount;
            }
        });
    }

    REQUIRE(noteOnCount == 3);
    REQUIRE(noteOffCount == 3);
}

extern "C"
{
#include "layer3.h"
}

TEST_CASE("Offline render supports reverb tail and Shine encodes valid 320kbps MP3", "[dsp][export][mp3]")
{
    auto engine = std::make_unique<RokajEngine>();
    engine->prepare(ProcessSpec { .sampleRate = 48000.0, .maxBlockSize = 512, .numChannels = 2 });
    engine->setPadSample(0, makeSineSample(24000, 440.0, 48000.0));
    PadSettings ps {};
    ps.reverbSend = 0.6f;
    engine->setPadSettingsImmediate(0, ps);

    Pattern pat {};
    pat.lengthBars = 1; // 4 beats at 120 BPM = 2.0 s = 96000 samples
    pat.events.push_back(SeqEvent { .beatPosition = 0.0, .padIndex = 0, .velocity = 0.9f, .semitoneOffset = 0 });
    engine->setPatternImmediate(0, pat);
    engine->sequencer().setBpm(120.0);

    const auto rendered = engine->renderPatternOffline(0, 48000.0, 1.0); // +1.0s tail = 144000 samples
    REQUIRE(rendered.numSamples() == 144000);

    // Encode with shine_mp3 at 48000 Hz, 320 kbps Joint Stereo
    REQUIRE(shine_check_config(48000, 320) >= 0);
    shine_config_t cfg {};
    shine_set_config_mpeg_defaults(&cfg.mpeg);
    cfg.wave.channels = PCM_STEREO;
    cfg.wave.samplerate = 48000;
    cfg.mpeg.bitr = 320;
    cfg.mpeg.mode = JOINT_STEREO;

    shine_t enc = shine_initialise(&cfg);
    REQUIRE(enc != nullptr);

    const int sp = shine_samples_per_pass(enc);
    std::vector<int16_t> pcm(static_cast<std::size_t>(sp * 2), 0);
    std::vector<unsigned char> mp3Bytes;

    for (std::size_t pos = 0; pos < rendered.numSamples(); pos += static_cast<std::size_t>(sp))
    {
        std::fill(pcm.begin(), pcm.end(), static_cast<int16_t>(0));
        const std::size_t avail = std::min<std::size_t>(static_cast<std::size_t>(sp), rendered.numSamples() - pos);
        for (std::size_t i = 0; i < avail; ++i)
        {
            pcm[i * 2] = static_cast<int16_t>(std::clamp(rendered.left[pos + i], -1.0f, 1.0f) * 32767.0f);
            pcm[i * 2 + 1] = static_cast<int16_t>(std::clamp(rendered.right[pos + i], -1.0f, 1.0f) * 32767.0f);
        }
        int written = 0;
        unsigned char* out = shine_encode_buffer_interleaved(enc, pcm.data(), &written);
        if (written > 0 && out != nullptr)
            mp3Bytes.insert(mp3Bytes.end(), out, out + written);
    }

    int flushed = 0;
    unsigned char* tail = shine_flush(enc, &flushed);
    if (flushed > 0 && tail != nullptr)
        mp3Bytes.insert(mp3Bytes.end(), tail, tail + flushed);
    shine_close(enc);

    // 3 seconds at 320 kbps ~= 120 KB; verify valid MPEG-1 Layer 3 frame sync header (0xFF 0xFB)
    REQUIRE(mp3Bytes.size() > 80000);
    REQUIRE(mp3Bytes[0] == 0xFF);
    REQUIRE((mp3Bytes[1] & 0xE0) == 0xE0);
}


