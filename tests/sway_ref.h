// sway_ref.h - the DSP of Sway 1.0.0 (src/Sway.cpp as released), kept verbatim as the reference that
// tests/dsp_test.cpp compares Swayz against: with Bend off, Swayz must produce exactly these samples.
//
// SPDX-License-Identifier: MIT
//
// Only the plugin framework around it is gone: parameters are a plain array (p[], plain values, 1.0.0 order) and
// the caller runs prepare() / reset() / process() in the order the framework did (prepare + reset on resume).
// Do not "improve" this file: it is a frozen copy.

#ifndef SWAY_REF_H
#define SWAY_REF_H

#include "dsp/math.h"
#include "dsp/onepole.h"
#include "dsp/smoother.h"

#include <cmath>
#include <cstring>
#include <vector>

// 1.0.0's process() declares a per-sample loopGain inside the block's loopGain: kept as it was.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"

namespace swayref {

using namespace mpc::dsp;

enum ParamIndex { kOutput = 0, kMode, kRateL, kDepthL, kRateR, kDepthR, kLink, kFeedback, kMix, kNumParams };
enum Mode { kPhaser = 0, kFlanger, kChorus };

constexpr int   kControlBlock    = 16;
constexpr int   kPhaserStages    = 6;
constexpr float kPhaserCentreHz  = 866.0f;
constexpr float kPhaserOctaves   = 2.53f;
constexpr float kFlangerMinMs    = 0.25f;
constexpr float kFlangerMaxMs    = 8.0f;
constexpr float kChorusCentreMs  = 14.0f;
constexpr float kChorusSwingMs   = 6.0f;
constexpr float kMaxDelayMs      = 30.0f;
constexpr float kMaxFeedbackGain = 0.9f;
constexpr float kPhaserFeedback  = 0.8f;
constexpr float kFeedbackCutHz   = 80.0f;
constexpr float kPhaserFbCutHz   = 160.0f;
constexpr float kFeedbackComp    = 0.35f;
constexpr float kModeFadeMs      = 5.0f;

class ModDelay
{
public:
    void prepare(int maxDelaySamples)
    {
        int size = 16;
        while (size < maxDelaySamples + 8) size <<= 1;
        buffer_.assign((size_t)size, 0.0f);
        mask_ = size - 1;
        maxDelay_ = (float)maxDelaySamples;
        write_ = 0;
    }
    void reset()
    {
        if (!buffer_.empty()) std::memset(buffer_.data(), 0, sizeof(float) * buffer_.size());
        write_ = 0;
    }
    void write(float x)
    {
        buffer_[(size_t)write_] = x;
        write_ = (write_ + 1) & mask_;
    }
    float read(float delay) const
    {
        delay = clamp(delay, 2.0f, maxDelay_);
        const int   d = (int)delay;
        const float f = delay - (float)d;
        const float ym1 = buffer_[(size_t)((write_ - d + 1) & mask_)];
        const float y0  = buffer_[(size_t)((write_ - d)     & mask_)];
        const float y1  = buffer_[(size_t)((write_ - d - 1) & mask_)];
        const float y2  = buffer_[(size_t)((write_ - d - 2) & mask_)];
        const float c1 = 0.5f * (y1 - ym1);
        const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }

private:
    std::vector<float> buffer_;
    int   mask_ = 0, write_ = 0;
    float maxDelay_ = 2.0f;
};

struct AllpassChain
{
    float state[kPhaserStages] = {};

    void reset() { for (float& s : state) s = 0.0f; }
    float process(float x, float a)
    {
        for (float& s : state)
        {
            const float y = a * x + s;
            s = x - a * y;
            x = y;
        }
        return x;
    }
};

inline float quarterSine(float x)
{
    const float x2 = x * x;
    return x * (1.0f - x2 * (1.0f / 6.0f - x2 * (1.0f / 120.0f - x2 * (1.0f / 5040.0f))));
}

struct Channel
{
    ModDelay     delay;
    AllpassChain allpass;
    OnePoleHP    feedbackCut;
    float phase    = 0.0f;
    float depth    = 0.0f;
    float rateComp = 1.0f;
    float mod      = 0.0f;
    float modStep  = 0.0f;
    float lastWet  = 0.0f;

    void clearAudio() { delay.reset(); allpass.reset(); feedbackCut.reset(); lastWet = 0.0f; }
};

class SwayRef
{
public:
    float p[kNumParams] = { 0.0f, (float)kFlanger, 0.20f, 70.0f, 0.27f, 70.0f, 0.0f, 45.0f, 50.0f };

    float get(int i) const { return p[i]; }
    bool  getBool(int i) const { return get(i) >= 0.5f; }
    int   getInt(int i) const { return (int)std::lround(get(i)); }

    void prepare(double sampleRate, int /*maxBlockSize*/)
    {
        sampleRate_ = (float)sampleRate;
        const int maxDelay = (int)(kMaxDelayMs * 0.001f * sampleRate_) + 1;
        for (Channel& ch : channels_) ch.delay.prepare(maxDelay);
        mix_.setTime(20.0f, sampleRate);
        feedback_.setTime(20.0f, sampleRate);
        feedbackComp_.setTime(20.0f, sampleRate);
        outGain_.setTime(20.0f, sampleRate);
        depthCoeff_    = 1.0f / (0.030f * sampleRate_);
        rateCoeff_     = 1.0f / (0.100f * sampleRate_);
        linkCoeff_     = 1.0f / (0.060f * sampleRate_);
        modeFadeStep_  = 1.0f / (kModeFadeMs * 0.001f * sampleRate_);
    }

    void reset()
    {
        for (Channel& ch : channels_) ch.clearAudio();
        channels_[0].phase = 0.0f;
        channels_[1].phase = 0.25f;

        mode_ = clamp(getInt(kMode), (int)kPhaser, (int)kChorus);
        modeGain_ = 1.0f;
        const bool link = getBool(kLink);
        linkAmount_ = link ? 1.0f : 0.0f;
        if (link) channels_[1].phase = channels_[0].phase;
        channels_[0].depth = get(kDepthL) * 0.01f;
        channels_[1].depth = link ? channels_[0].depth : get(kDepthR) * 0.01f;

        channels_[0].rateComp = 1.0f / (1.0f + get(kRateL));
        channels_[1].rateComp = 1.0f / (1.0f + (link ? get(kRateL) : get(kRateR)));

        setFeedbackCut();
        const float loopGain = loopGainTarget();
        mix_.snap(get(kMix) * 0.01f);
        feedback_.snap(loopGain);
        feedbackComp_.snap(std::pow(1.0f - loopGain, kFeedbackComp));
        outGain_.snap(dbToGain(get(kOutput)));
        snapModulation();
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, int numFrames)
    {
        const int   wantedMode = clamp(getInt(kMode), (int)kPhaser, (int)kChorus);
        const bool  link       = getBool(kLink);
        const float rateL      = get(kRateL);
        const float rateR      = link ? rateL : get(kRateR);
        const float depthL     = get(kDepthL) * 0.01f;
        const float depthR     = link ? depthL : get(kDepthR) * 0.01f;
        const float loopGain   = loopGainTarget();
        mix_.setTarget(get(kMix) * 0.01f);
        feedback_.setTarget(loopGain);
        feedbackComp_.setTarget(std::pow(1.0f - loopGain, kFeedbackComp));
        outGain_.setTarget(dbToGain(get(kOutput)));

        Channel& L = channels_[0];
        Channel& R = channels_[1];

        int done = 0;
        while (done < numFrames)
        {
            const int   n  = numFrames - done < kControlBlock ? numFrames - done : kControlBlock;
            const float fn = (float)n;

            float modeGainTarget = 1.0f;
            if (wantedMode != mode_)
            {
                modeGainTarget = 0.0f;
                if (modeGain_ <= 0.0f)
                {
                    mode_ = wantedMode;
                    L.allpass.reset(); R.allpass.reset();
                    L.lastWet = R.lastWet = 0.0f;
                    setFeedbackCut();
                    snapModulation();
                    modeGainTarget = 1.0f;
                }
            }

            const float depthK = fn * depthCoeff_ > 1.0f ? 1.0f : fn * depthCoeff_;
            const float rateK  = fn * rateCoeff_  > 1.0f ? 1.0f : fn * rateCoeff_;
            const float linkK  = fn * linkCoeff_  > 1.0f ? 1.0f : fn * linkCoeff_;
            L.depth    += (depthL - L.depth) * depthK;
            R.depth    += (depthR - R.depth) * depthK;
            L.rateComp += (1.0f / (1.0f + rateL) - L.rateComp) * rateK;
            R.rateComp += (1.0f / (1.0f + rateR) - R.rateComp) * rateK;
            linkAmount_ += ((link ? 1.0f : 0.0f) - linkAmount_) * linkK;

            L.phase = wrapPhase(L.phase + fn * rateL / sampleRate_);
            R.phase = wrapPhase(R.phase + fn * rateR / sampleRate_);
            if (linkAmount_ > 0.999f) R.phase = L.phase;
            const float lfoL = std::sin(kTwoPi * L.phase);
            const float lfoR = lerp(std::sin(kTwoPi * R.phase), lfoL, linkAmount_);
            L.modStep = (modTarget(lfoL, L.depth, L.rateComp) - L.mod) / fn;
            R.modStep = (modTarget(lfoR, R.depth, R.rateComp) - R.mod) / fn;

            const bool phaser = (mode_ == kPhaser);
            for (int i = done; i < done + n; ++i)
            {
                if (modeGain_ < modeGainTarget)      modeGain_ = modeGain_ + modeFadeStep_ > modeGainTarget ? modeGainTarget : modeGain_ + modeFadeStep_;
                else if (modeGain_ > modeGainTarget) modeGain_ = modeGain_ - modeFadeStep_ < modeGainTarget ? modeGainTarget : modeGain_ - modeFadeStep_;

                const float mix  = mix_.process() * modeGain_;
                const float fb   = feedback_.process() * modeGain_;
                const float comp = feedbackComp_.process();
                const float gain = outGain_.process();
                L.mod += L.modStep;
                R.mod += R.modStep;

                const float dryGain  = quarterSine((1.0f - mix) * kHalfPi);
                const float wetGain  = quarterSine(mix * kHalfPi);
                const float loopGain = kSqrt2 * dryGain * wetGain;
                const float level    = gain * (1.0f + (comp - 1.0f) * (mix < 0.5f ? 2.0f * mix : 1.0f));

                const float dryL = inL[i], dryR = inR[i];

                const float fbL = softClip(L.feedbackCut.process(L.lastWet) * fb);
                const float fbR = softClip(R.feedbackCut.process(R.lastWet) * fb);
                const float xL = dryL + fbL;
                const float xR = dryR + fbR;

                float wetL, wetR;
                if (phaser) { wetL = L.allpass.process(xL, L.mod); wetR = R.allpass.process(xR, R.mod); }
                else        { wetL = L.delay.read(L.mod);          wetR = R.delay.read(R.mod); }
                L.delay.write(xL);
                R.delay.write(xR);
                L.lastWet = wetL;
                R.lastWet = wetR;

                outL[i] = (dryGain * dryL + loopGain * fbL + wetGain * wetL) * level;
                outR[i] = (dryGain * dryR + loopGain * fbR + wetGain * wetR) * level;
            }
            done += n;
        }
    }

private:
    float modTarget(float lfo, float depth, float rateComp) const
    {
        switch (mode_)
        {
            case kPhaser:
            {
                float hz = kPhaserCentreHz * std::exp2(kPhaserOctaves * depth * lfo);
                hz = clamp(hz, 20.0f, 0.45f * sampleRate_);
                const float t = std::tan(kPi * hz / sampleRate_);
                return (t - 1.0f) / (t + 1.0f);
            }
            case kFlanger:
            {
                const float u  = 0.5f + 0.5f * depth * lfo;
                const float ms = kFlangerMinMs + (kFlangerMaxMs - kFlangerMinMs) * u * u;
                return ms * 0.001f * sampleRate_;
            }
            case kChorus:
            default:
            {
                const float swingMs = kChorusSwingMs * depth * rateComp;
                return (kChorusCentreMs + swingMs * lfo) * 0.001f * sampleRate_;
            }
        }
    }

    float loopGainTarget() const
    {
        return get(kFeedback) * 0.01f * kMaxFeedbackGain * (mode_ == kPhaser ? kPhaserFeedback : 1.0f);
    }

    void setFeedbackCut()
    {
        for (Channel& ch : channels_)
        {
            ch.feedbackCut.setCutoff(mode_ == kPhaser ? kPhaserFbCutHz : kFeedbackCutHz, (double)sampleRate_);
            ch.feedbackCut.reset();
        }
    }

    void snapModulation()
    {
        Channel& L = channels_[0];
        Channel& R = channels_[1];
        const float lfoL = std::sin(kTwoPi * L.phase);
        const float lfoR = lerp(std::sin(kTwoPi * R.phase), lfoL, linkAmount_);
        L.mod = modTarget(lfoL, L.depth, L.rateComp);
        R.mod = modTarget(lfoR, R.depth, R.rateComp);
        L.modStep = R.modStep = 0.0f;
    }

    Channel  channels_[2];
    Smoother mix_, feedback_, feedbackComp_, outGain_;
    float sampleRate_   = 44100.0f;
    float depthCoeff_   = 0.0f;
    float rateCoeff_    = 0.0f;
    float linkCoeff_    = 0.0f;
    float linkAmount_   = 0.0f;
    float modeFadeStep_ = 0.0f;
    float modeGain_     = 1.0f;
    int   mode_         = kFlanger;
};

} // namespace swayref

#pragma GCC diagnostic pop

#endif // SWAY_REF_H
