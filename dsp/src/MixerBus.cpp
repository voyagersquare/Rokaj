#include "rokaj/dsp/MixerBus.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rokaj::dsp
{

void MixerBus::prepare(const ProcessSpec& spec)
{
    spec_ = spec;
    if (spec_.sampleRate <= 0.0)
        spec_.sampleRate = 44100.0;

    const std::size_t blockCap = std::max<std::size_t>(spec_.maxBlockSize, 2048);
    delaySendL_.assign(blockCap, 0.0f);
    delaySendR_.assign(blockCap, 0.0f);
    reverbSendL_.assign(blockCap, 0.0f);
    reverbSendR_.assign(blockCap, 0.0f);

    compAtkCoeff_ = static_cast<float>(std::exp(-1.0 / (spec_.sampleRate * 0.005)));
    compRelCoeff_ = static_cast<float>(std::exp(-1.0 / (spec_.sampleRate * 0.065)));

    const auto delayCap = static_cast<std::size_t>(std::max(4096.0, spec_.sampleRate * 2.5));
    delayLineL_.assign(delayCap, 0.0f);
    delayLineR_.assign(delayCap, 0.0f);

    const double scale = spec_.sampleRate / 44100.0;
    constexpr std::array<std::size_t, 4> kCL { 1422, 1491, 1557, 1617 };
    constexpr std::array<std::size_t, 4> kCR { 1445, 1514, 1580, 1640 };
    constexpr std::array<std::size_t, 2> kAL { 341, 225 };
    constexpr std::array<std::size_t, 2> kAR { 364, 248 };

    for (std::size_t i = 0; i < 4; ++i)
    {
        revCombL_[i].resize(static_cast<std::size_t>(std::max(16.0, static_cast<double>(kCL[i]) * scale)));
        revCombR_[i].resize(static_cast<std::size_t>(std::max(16.0, static_cast<double>(kCR[i]) * scale)));
    }
    for (std::size_t i = 0; i < 2; ++i)
    {
        revApL_[i].resize(static_cast<std::size_t>(std::max(16.0, static_cast<double>(kAL[i]) * scale)));
        revApR_[i].resize(static_cast<std::size_t>(std::max(16.0, static_cast<double>(kAR[i]) * scale)));
    }

    for (auto& s : strips_)
        s.coeffsDirty = true;

    reset();
}

void MixerBus::reset() noexcept
{
    for (auto& s : strips_)
        s.reset();

    std::fill(delayLineL_.begin(), delayLineL_.end(), 0.0f);
    std::fill(delayLineR_.begin(), delayLineR_.end(), 0.0f);
    delayWritePos_ = 0;
    delayLpL_ = 0.0f;
    delayLpR_ = 0.0f;

    for (auto& c : revCombL_) c.clear();
    for (auto& c : revCombR_) c.clear();
    for (auto& a : revApL_) a.clear();
    for (auto& a : revApR_) a.clear();
}

void MixerBus::setSendBusParams(const SendBusParams& params) noexcept
{
    sendParams_ = params;
    sendParams_.sanitize();
}

void MixerBus::clearSendAccumulators(std::size_t numSamples) noexcept
{
    const std::size_t n = std::min(numSamples, delaySendL_.size());
    std::fill_n(delaySendL_.data(), n, 0.0f);
    std::fill_n(delaySendR_.data(), n, 0.0f);
    std::fill_n(reverbSendL_.data(), n, 0.0f);
    std::fill_n(reverbSendR_.data(), n, 0.0f);
}

void MixerBus::computeLowShelf(Biquad& bq, double sr, double freq, float gainDb) noexcept
{
    if (std::abs(gainDb) < 0.05f)
    {
        bq.b0 = 1.0f; bq.b1 = 0.0f; bq.b2 = 0.0f; bq.a1 = 0.0f; bq.a2 = 0.0f;
        return;
    }
    const double A = std::pow(10.0, static_cast<double>(gainDb) / 40.0);
    const double w0 = 2.0 * std::numbers::pi * freq / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW * 0.5 * std::sqrt(2.0);
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

    const double b0 = A * ((A + 1.0) - (A - 1.0) * cosW + twoSqrtAAlpha);
    const double b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cosW);
    const double b2 = A * ((A + 1.0) - (A - 1.0) * cosW - twoSqrtAAlpha);
    const double a0 = (A + 1.0) + (A - 1.0) * cosW + twoSqrtAAlpha;
    const double a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cosW);
    const double a2 = (A + 1.0) + (A - 1.0) * cosW - twoSqrtAAlpha;

    bq.b0 = static_cast<float>(b0 / a0);
    bq.b1 = static_cast<float>(b1 / a0);
    bq.b2 = static_cast<float>(b2 / a0);
    bq.a1 = static_cast<float>(a1 / a0);
    bq.a2 = static_cast<float>(a2 / a0);
}

void MixerBus::computePeak(Biquad& bq, double sr, double freq, double q, float gainDb) noexcept
{
    if (std::abs(gainDb) < 0.05f)
    {
        bq.b0 = 1.0f; bq.b1 = 0.0f; bq.b2 = 0.0f; bq.a1 = 0.0f; bq.a2 = 0.0f;
        return;
    }
    const double A = std::pow(10.0, static_cast<double>(gainDb) / 40.0);
    const double w0 = 2.0 * std::numbers::pi * freq / sr;
    const double cosW = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);

    const double b0 = 1.0 + alpha * A;
    const double b1 = -2.0 * cosW;
    const double b2 = 1.0 - alpha * A;
    const double a0 = 1.0 + alpha / A;
    const double a1 = -2.0 * cosW;
    const double a2 = 1.0 - alpha / A;

    bq.b0 = static_cast<float>(b0 / a0);
    bq.b1 = static_cast<float>(b1 / a0);
    bq.b2 = static_cast<float>(b2 / a0);
    bq.a1 = static_cast<float>(a1 / a0);
    bq.a2 = static_cast<float>(a2 / a0);
}

void MixerBus::computeHighShelf(Biquad& bq, double sr, double freq, float gainDb) noexcept
{
    if (std::abs(gainDb) < 0.05f)
    {
        bq.b0 = 1.0f; bq.b1 = 0.0f; bq.b2 = 0.0f; bq.a1 = 0.0f; bq.a2 = 0.0f;
        return;
    }
    const double A = std::pow(10.0, static_cast<double>(gainDb) / 40.0);
    const double w0 = 2.0 * std::numbers::pi * freq / sr;
    const double cosW = std::cos(w0);
    const double sinW = std::sin(w0);
    const double alpha = sinW * 0.5 * std::sqrt(2.0);
    const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

    const double b0 = A * ((A + 1.0) + (A - 1.0) * cosW + twoSqrtAAlpha);
    const double b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cosW);
    const double b2 = A * ((A + 1.0) + (A - 1.0) * cosW - twoSqrtAAlpha);
    const double a0 = (A + 1.0) - (A - 1.0) * cosW + twoSqrtAAlpha;
    const double a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cosW);
    const double a2 = (A + 1.0) - (A - 1.0) * cosW - twoSqrtAAlpha;

    bq.b0 = static_cast<float>(b0 / a0);
    bq.b1 = static_cast<float>(b1 / a0);
    bq.b2 = static_cast<float>(b2 / a0);
    bq.a1 = static_cast<float>(a1 / a0);
    bq.a2 = static_cast<float>(a2 / a0);
}

void MixerBus::updateStripEq(PadStripState& strip, const PadSettings& settings) noexcept
{
    if (!strip.coeffsDirty
        && std::abs(strip.cachedLowDb - settings.eqLowDb) < 0.02f
        && std::abs(strip.cachedMidDb - settings.eqMidDb) < 0.02f
        && std::abs(strip.cachedHighDb - settings.eqHighDb) < 0.02f)
    {
        return;
    }

    computeLowShelf(strip.lowShelf, spec_.sampleRate, 180.0, settings.eqLowDb);
    computePeak(strip.midPeak, spec_.sampleRate, 1200.0, 0.85, settings.eqMidDb);
    computeHighShelf(strip.highShelf, spec_.sampleRate, 6000.0, settings.eqHighDb);

    strip.cachedLowDb = settings.eqLowDb;
    strip.cachedMidDb = settings.eqMidDb;
    strip.cachedHighDb = settings.eqHighDb;
    strip.coeffsDirty = false;
}

void MixerBus::processPadStrip(
    std::size_t padIndex,
    const PadSettings& settings,
    bool anyPadSoloed,
    float* padL,
    float* padR,
    float* masterL,
    float* masterR,
    std::size_t numSamples) noexcept
{
    if (padIndex >= kTotalPads || padL == nullptr || padR == nullptr || masterL == nullptr || masterR == nullptr || numSamples == 0)
        return;

    const bool audible = anyPadSoloed ? settings.solo : !settings.mute;
    if (!audible)
        return;

    auto& strip = strips_[padIndex];
    const bool eqActive = (std::abs(settings.eqLowDb) > 0.05f)
        || (std::abs(settings.eqMidDb) > 0.05f)
        || (std::abs(settings.eqHighDb) > 0.05f);

    if (eqActive)
        updateStripEq(strip, settings);

    const bool dirtActive = settings.dirtAmount > 0.005f;
    const float dirtAmt = settings.dirtAmount;
    const float dirtRateDiv = 1.0f + dirtAmt * dirtAmt * 18.0f;
    const float dirtLevels = std::pow(2.0f, 16.0f - dirtAmt * 12.0f) * 0.5f;
    const float dirtDrive = 1.0f + dirtAmt * 2.2f;

    const bool filterActive = std::abs(settings.filterCutoff) > 0.01f;
    const bool isLowPass = settings.filterCutoff < 0.0f;
    const float filterMag = std::abs(settings.filterCutoff);
    float svfA1 = 0.0f, svfA2 = 0.0f, svfA3 = 0.0f, svfK = 1.6f, filterBlend = 0.0f;
    if (filterActive)
    {
        const double cutoff = isLowPass
            ? 18000.0 * std::pow(160.0 / 18000.0, static_cast<double>(filterMag))
            : 30.0 * std::pow(9000.0 / 30.0, static_cast<double>(filterMag));
        const double clampedCutoff = std::clamp(cutoff, 25.0, spec_.sampleRate * 0.45);
        const float g = static_cast<float>(std::tan(std::numbers::pi * clampedCutoff / spec_.sampleRate));
        svfK = 1.55f; // Musical slight resonance
        svfA1 = 1.0f / (1.0f + g * (g + svfK));
        svfA2 = g * svfA1;
        svfA3 = g * svfA2;
        filterBlend = std::clamp((filterMag - 0.01f) / 0.08f, 0.0f, 1.0f);
    }

    const bool compActive = settings.compAmount > 0.01f;
    const float compThreshDb = -24.0f * settings.compAmount;
    const float compRatio = 1.0f + settings.compAmount * 5.0f; // up to 6:1
    const float compMakeup = dbToGain(settings.compAmount * 6.5f);

    const bool sendDel = settings.delaySend > 0.005f;
    const bool sendRev = settings.reverbSend > 0.005f;
    const std::size_t safeSendLen = std::min(numSamples, delaySendL_.size());

    for (std::size_t i = 0; i < numSamples; ++i)
    {
        float l = padL[i];
        float r = padR[i];

        if (dirtActive)
        {
            strip.dirtPhase += 1.0f;
            if (strip.dirtPhase >= dirtRateDiv)
            {
                strip.dirtPhase -= dirtRateDiv;
                strip.dirtHoldL = l;
                strip.dirtHoldR = r;
            }
            const float qL = std::round(strip.dirtHoldL * dirtLevels) / dirtLevels;
            const float qR = std::round(strip.dirtHoldR * dirtLevels) / dirtLevels;
            const float satL = std::tanh(qL * dirtDrive);
            const float satR = std::tanh(qR * dirtDrive);
            l = l + (satL - l) * dirtAmt;
            r = r + (satR - r) * dirtAmt;
        }

        if (filterActive)
        {
            auto stepSvf = [&](float in, SvfChannel& st) noexcept -> float {
                const float v3 = in - st.ic2eq;
                const float v1 = svfA1 * st.ic1eq + svfA2 * v3;
                const float v2 = st.ic2eq + svfA2 * st.ic1eq + svfA3 * v3;
                st.ic1eq = 2.0f * v1 - st.ic1eq;
                st.ic2eq = 2.0f * v2 - st.ic2eq;
                return isLowPass ? v2 : (in - svfK * v1 - v2);
            };
            const float fl = stepSvf(l, strip.svfL);
            const float fr = stepSvf(r, strip.svfR);
            l = l + (fl - l) * filterBlend;
            r = r + (fr - r) * filterBlend;
        }

        if (eqActive)
        {
            strip.lowShelf.process(l, r);
            strip.midPeak.process(l, r);
            strip.highShelf.process(l, r);
        }

        if (compActive)
        {
            const float peak = std::max(std::abs(l), std::abs(r));
            const float coeff = peak > strip.compEnv ? compAtkCoeff_ : compRelCoeff_;
            strip.compEnv = peak + coeff * (strip.compEnv - peak);

            const float envDb = gainToDb(strip.compEnv, -96.0f);
            float gainRedDb = 0.0f;
            if (envDb > compThreshDb)
                gainRedDb = (compThreshDb - envDb) * (1.0f - 1.0f / compRatio);

            const float g = dbToGain(gainRedDb) * compMakeup;
            l *= g;
            r *= g;
        }

        masterL[i] += l;
        masterR[i] += r;

        if (i < safeSendLen)
        {
            if (sendDel)
            {
                delaySendL_[i] += l * settings.delaySend;
                delaySendR_[i] += r * settings.delaySend;
            }
            if (sendRev)
            {
                reverbSendL_[i] += l * settings.reverbSend;
                reverbSendR_[i] += r * settings.reverbSend;
            }
        }
    }
}

void MixerBus::processSendReturns(float* masterL, float* masterR, std::size_t numSamples) noexcept
{
    if (masterL == nullptr || masterR == nullptr || numSamples == 0 || delayLineL_.empty())
        return;

    const std::size_t n = std::min(numSamples, delaySendL_.size());
    const std::size_t delBufSize = delayLineL_.size();

    double beatsPerDelay = 0.5;
    if (sendParams_.delayDivision == 4)
        beatsPerDelay = 1.0;       // 1/4 note
    else if (sendParams_.delayDivision == 6)
        beatsPerDelay = 0.75;      // dotted 1/8 note
    else if (sendParams_.delayDivision == 8)
        beatsPerDelay = 0.5;       // 1/8 note
    else
        beatsPerDelay = 0.25;      // 1/16 note

    const double delaySamplesF = (60.0 / sendParams_.bpm) * beatsPerDelay * spec_.sampleRate;
    const auto delaySamplesL = static_cast<std::size_t>(std::clamp(delaySamplesF, 64.0, static_cast<double>(delBufSize - 1)));
    const auto delaySamplesR = static_cast<std::size_t>(std::clamp(delaySamplesF * 1.5, 64.0, static_cast<double>(delBufSize - 1)));

    const float delRet = sendParams_.delayReturn;
    const float delFb = sendParams_.delayFeedback;
    const float revRet = sendParams_.reverbReturn;
    const float revFb = sendParams_.reverbDecay;

    for (std::size_t i = 0; i < n; ++i)
    {
        // Ping-pong stereo delay
        const std::size_t readL = (delayWritePos_ + delBufSize - delaySamplesL) % delBufSize;
        const std::size_t readR = (delayWritePos_ + delBufSize - delaySamplesR) % delBufSize;

        const float tapL = delayLineL_[readL];
        const float tapR = delayLineR_[readR];

        // Gentle warm LP in delay feedback
        delayLpL_ = tapL * 0.55f + delayLpL_ * 0.45f;
        delayLpR_ = tapR * 0.55f + delayLpR_ * 0.45f;

        delayLineL_[delayWritePos_] = delaySendL_[i] + delayLpR_ * delFb;
        delayLineR_[delayWritePos_] = delaySendR_[i] + delayLpL_ * delFb;
        delayWritePos_ = (delayWritePos_ + 1) % delBufSize;

        // Stereo Send Reverb
        const float revIn = (reverbSendL_[i] + reverbSendR_[i]) * 0.25f;
        float wetRevL = 0.0f;
        float wetRevR = 0.0f;
        for (std::size_t c = 0; c < 4; ++c)
        {
            wetRevL += revCombL_[c].process(revIn, revFb);
            wetRevR += revCombR_[c].process(revIn, revFb);
        }
        for (std::size_t a = 0; a < 2; ++a)
        {
            wetRevL = revApL_[a].process(wetRevL);
            wetRevR = revApR_[a].process(wetRevR);
        }

        masterL[i] += tapL * delRet + wetRevL * revRet * 0.5f;
        masterR[i] += tapR * delRet + wetRevR * revRet * 0.5f;
    }
}

} // namespace rokaj::dsp
