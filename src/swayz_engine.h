// swayz_engine.h - the Swayz DSP: a stereo phaser / flanger / chorus with a BENT page.
//
// SPDX-License-Identifier: MIT
//
// No plugin framework in here (only the SDK's small dsp/ headers), so tests/dsp_test.cpp drives it directly.
// src/Swayz.cpp wraps it as the MPC plugin.
//
// Signal flow, per channel (the 1.0.0 "Sway" engine, unchanged):
//
//   in ──(+)──┬─────────────────────────────────────────────── dry ──┐
//         ▲   │                                                      ├─ Mix ─► Output ─► Engage ─► out
//         │   └──► [ swept stage, chosen by Mode ] ──[bends]──┬ wet ──┘
//         │                                                   │
//         └── soft clip ◄── Feedback (± Neg FB) ◄── low cut ◄─┘
//
//   Mode     the swept stage                                    what the LFO moves
//   -------  -------------------------------------------------  ---------------------------
//   Phaser   6 first-order allpass filters in series (BENT: 4/12) break frequency, 150 Hz-5 kHz
//   Flanger  a very short delay                                 delay time, 0.25-8 ms
//   Chorus   a longer delay                                     delay time, 14 ms +/- up to 6 ms
//
// The fed-back signal also joins the dry side of the mix (all of it at 50 %), which keeps the notches fully deep
// however much feedback is used. Mix is an equal-power crossfade, and the output is turned down a little as
// Feedback rises. Engage (the footswitch) crossfades between that and the untouched input over 10 ms.
//
// BENT (only while Bend is on; while it is off the output is bit-identical to Sway 1.0.0, tests/dsp_test.cpp):
//   Starve     a dying battery: the LFO sags under load (louder input = slower sweep), stalls and sputters
//   Drunk      the sine LFO blends into a smooth random walk
//   Jet Lock   the LFO sticks at random points, holds, then snaps back with a swoosh
//   Clk Bleed  BBD clock bleed: the wet signal is sampled and held at a clock that follows the sweep (aliasing
//              that sweeps), plus a faint clock whine
//   Neg FB     the feedback fades through zero into inverted polarity: hollow, honky notches
//   Leak       leaky buckets: the wet path darkens with the sweep, soft-clips and hisses (also in the loop)
//   Stages     4 / 6 / 12 allpass stages in Phaser mode; in Flanger / Chorus the bucket count (fewer buckets =
//              lower clock: more Clk Bleed, darker Leak)
//
// Threads (see docs/DESIGN.md, "Crash hardening (1.1.0)"): every method here runs on the audio thread. The plugin
// only records prepare / reset requests and applies them at the start of process(). Memory is allocated once, in
// the constructor, sized for 192 kHz.
//
// CPU: the LFOs, their sin / exp2 / tan and every bend's control maths run once every 16 samples, the result is
// ramped in between. Per sample: one 4-point delay read or 4-12 allpass stages per channel (+ a few multiplies
// for the bends).
//
// All DSP in this file is original (textbook structures: Hermite-interpolated delay, first-order allpass chain,
// one-pole filters, xorshift noise). No third-party code.

#ifndef SWAYZ_ENGINE_H
#define SWAYZ_ENGINE_H

#include "dsp/math.h"
#include "dsp/onepole.h"
#include "dsp/smoother.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace swayz {

using namespace mpc::dsp;

enum Mode { kPhaser = 0, kFlanger, kChorus };

// ---------------------------------------------------------------------------
// Tuning constants (1.0.0 values; the engine's sound depends on them)
// ---------------------------------------------------------------------------
constexpr int   kControlBlock    = 16;       // samples between LFO updates
constexpr int   kPhaserStages    = 6;        // 6 allpass stages = 3 notches
constexpr int   kMaxStages       = 12;       // BENT Stages: 4 / 6 / 12
constexpr float kPhaserCentreHz  = 866.0f;   // geometric middle of 150 Hz .. 5 kHz
constexpr float kPhaserOctaves   = 2.53f;    // sweep +/- this many octaves at 100 % depth
constexpr float kFlangerMinMs    = 0.25f;
constexpr float kFlangerMaxMs    = 8.0f;
constexpr float kChorusCentreMs  = 14.0f;
constexpr float kChorusSwingMs   = 6.0f;     // at slow rates; see modTarget()
constexpr float kMaxDelayMs      = 30.0f;    // delay memory needed (14 + 6 ms with room to spare)
constexpr float kMaxFeedbackGain = 0.9f;     // loop gain at Feedback = 100 % (Flanger, Chorus)
constexpr float kPhaserFeedback  = 0.8f;     // the Phaser uses 80 % of that
constexpr float kFeedbackCutHz   = 80.0f;    // low cut inside the feedback loop: no boomy sub build-up
constexpr float kPhaserFbCutHz   = 160.0f;   // higher for the Phaser, whose feedback peaks at the bass end
constexpr float kFeedbackComp    = 0.35f;    // how much of the loudness added by feedback is taken back out
constexpr float kModeFadeMs      = 5.0f;     // wet signal fades out/in around a Mode, Stages or Bend change
constexpr float kEngageFadeMs    = 10.0f;    // footswitch crossfade

// Memory is sized once for the highest rate we accept (hardening: nothing is allocated after the constructor).
constexpr float kMinSampleRate   = 8000.0f;
constexpr float kMaxSampleRate   = 192000.0f;
constexpr int   kDelaySize       = 8192;     // power of two: 30 ms at 192 kHz = 5761 samples, + 8 for the read
static_assert(kDelaySize >= (int)(kMaxDelayMs * 0.001f * kMaxSampleRate) + 1 + 8, "delay memory too small");

constexpr int   kStageCounts[3]  = { 4, 6, 12 };
constexpr float kBucketClock[3]  = { 0.5f, 1.0f, 2.0f };   // Clk Bleed clock per Stages setting
constexpr float kBucketLeak[3]   = { 0.75f, 1.0f, 1.3f };  // Leak cutoff per Stages setting

// The plain parameter values the engine needs, as the plugin's parameters give them.
struct Settings
{
    int   mode     = kFlanger;
    float rateL    = 0.20f;    // Hz
    float depthL   = 70.0f;    // %
    float rateR    = 0.27f;    // Hz
    float depthR   = 70.0f;    // %
    bool  link     = false;
    float feedback = 45.0f;    // %
    float mix      = 50.0f;    // %
    float outputDb = 0.0f;     // dB
    bool  engage   = true;
    // BENT
    bool  bend     = false;
    float starve   = 0.0f;     // % each
    float drunk    = 0.0f;
    float jet      = 0.0f;
    float bleed    = 0.0f;
    float negfb    = 0.0f;
    float leak     = 0.0f;
    int   stages   = 1;        // 0 = 4, 1 = 6, 2 = 12
    // 1.2.0
    int   shape    = 0;        // LFO shape: 0 = Sine, 1 = Triangle, 2 = Square (rounded)
};

// Replaces NaN / inf with 0 by looking at the exponent bits (works under any float optimisation flags).
inline float finiteOr0(float x)
{
    uint32_t b;
    std::memcpy(&b, &x, 4);
    return (b & 0x7f800000u) == 0x7f800000u ? 0.0f : x;
}

// sin(x) for 0 <= x <= pi/2 by polynomial (error under 0.02 %): cheap enough per sample.
inline float quarterSine(float x)
{
    const float x2 = x * x;
    return x * (1.0f - x2 * (1.0f / 6.0f - x2 * (1.0f / 120.0f - x2 * (1.0f / 5040.0f))));
}

// ---------------------------------------------------------------------------
// A delay line read with 4-point Hermite interpolation. The memory is allocated in the constructor only.
// ---------------------------------------------------------------------------
class ModDelay
{
public:
    void allocate() { buffer_.assign((size_t)kDelaySize, 0.0f); }
    void prepare(int maxDelaySamples)
    {
        maxDelay_ = (float)clamp(maxDelaySamples, 3, kDelaySize - 8);
        clear();
    }
    void clear()
    {
        std::memset(buffer_.data(), 0, sizeof(float) * (size_t)kDelaySize);
        write_ = 0;
    }
    void write(float x)
    {
        buffer_[(size_t)write_] = x;
        write_ = (write_ + 1) & kMask;
    }
    // The sample written `delay` writes ago (fractional). Call before write() for this frame.
    float read(float delay) const
    {
        delay = delay >= 2.0f ? (delay <= maxDelay_ ? delay : maxDelay_) : 2.0f;   // = clamp, and NaN -> 2
        const int   d = (int)delay;
        const float f = delay - (float)d;
        const float ym1 = buffer_[(size_t)((write_ - d + 1) & kMask)];
        const float y0  = buffer_[(size_t)((write_ - d)     & kMask)];
        const float y1  = buffer_[(size_t)((write_ - d - 1) & kMask)];
        const float y2  = buffer_[(size_t)((write_ - d - 2) & kMask)];
        const float c1 = 0.5f * (y1 - ym1);
        const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }

private:
    static constexpr int kMask = kDelaySize - 1;
    std::vector<float> buffer_;
    int   write_ = 0;
    float maxDelay_ = 2.0f;
};

// ---------------------------------------------------------------------------
// First-order allpass filters in series, all with the same coefficient.
//   y = a*x + s;  s = x - a*y          (a = -1 .. 1, set from the break frequency)
// ---------------------------------------------------------------------------
struct AllpassChain
{
    float state[kMaxStages] = {};

    void reset() { for (float& s : state) s = 0.0f; }
    float process(float x, float a, int count)
    {
        for (int k = 0; k < count; ++k)
        {
            const float y = a * x + state[k];
            state[k] = x - a * y;
            x = y;
        }
        return x;
    }
};

// A tiny xorshift32: the bends' own randomness (the stock sound never draws from it).
struct Rng
{
    uint32_t s = 0x2545F491u;
    uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }      // 0 .. 1
    float bi() { return uni() * 2.0f - 1.0f; }                              // -1 .. 1
};

// Everything one audio channel owns.
struct Channel
{
    ModDelay     delay;
    AllpassChain allpass;
    OnePoleHP    feedbackCut;
    float phase    = 0.0f;   // LFO phase, 0..1
    float depth    = 0.0f;   // smoothed depth, 0..1
    float rateComp = 1.0f;   // smoothed 1 / (1 + rate): narrows the chorus swing at fast rates
    float mod      = 0.0f;   // what the stage is set to right now: delay in samples, or allpass coefficient
    float modStep  = 0.0f;   // per-sample ramp towards the next LFO value
    float lastWet  = 0.0f;   // previous swept sample, for the feedback path

    // ----- BENT state -----
    float env = 0.0f, envPeak = 0.0f;                  // Starve: input level follower
    int   stall = 0;                                   // Starve: samples the LFO stays stalled
    float sag = 1.0f, sagTarget = 1.0f;                // Starve: wet level under load
    float walkPrev = 0.0f, walkNext = 0.0f, walkPhase = 0.0f;   // Drunk
    float jetHeld = 0.0f, jetMix = 0.0f;               // Jet Lock
    int   jetTimer = 0;
    float lfoOut = 0.0f;                               // last bent LFO value
    float clkPhase = 1.0f, clkInc = 1.0f, held = 0.0f, clkSign = 1.0f;   // Clk Bleed
    OnePoleLP whineLp, leakLp;                         // Clk Bleed whine, Leak tone
    uint32_t hiss = 0x1234567u;                        // Leak hiss

    void clearAudio() { delay.clear(); allpass.reset(); feedbackCut.reset(); lastWet = 0.0f; }
    void clearBend()
    {
        env = envPeak = 0.0f; stall = 0; sag = sagTarget = 1.0f;
        walkPrev = walkNext = walkPhase = 0.0f;
        jetHeld = jetMix = 0.0f; jetTimer = 0; lfoOut = 0.0f;
        clkPhase = 1.0f; clkInc = 1.0f; held = 0.0f; clkSign = 1.0f;
        whineLp.reset(); leakLp.reset();
    }
    float noise()
    {
        hiss ^= hiss << 13; hiss ^= hiss >> 17; hiss ^= hiss << 5;
        return (float)(int32_t)hiss * (1.0f / 2147483648.0f);
    }
};

// ---------------------------------------------------------------------------
// The engine
// ---------------------------------------------------------------------------
class Engine
{
public:
    Engine()
    {
        for (Channel& ch : ch_) ch.delay.allocate();   // the only allocation
        prepare(44100.0f);
        reset(Settings());
    }

    // New sample rate: coefficients and the delay length limit. Clears the delay memory (as 1.0.0 did).
    void prepare(float sampleRate)
    {
        float sr = sampleRate;
        if (!(sr >= kMinSampleRate)) sr = sr > 0.0f ? kMinSampleRate : 44100.0f;   // also catches NaN
        if (sr > kMaxSampleRate) sr = kMaxSampleRate;
        sampleRate_ = sr;
        const int maxDelay = (int)(kMaxDelayMs * 0.001f * sampleRate_) + 1;
        for (Channel& ch : ch_) ch.delay.prepare(maxDelay);
        mix_.setTime(20.0f, (double)sampleRate_);
        feedback_.setTime(20.0f, (double)sampleRate_);
        feedbackComp_.setTime(20.0f, (double)sampleRate_);
        outGain_.setTime(20.0f, (double)sampleRate_);
        depthCoeff_    = 1.0f / (0.030f * sampleRate_);   // ~30 ms, applied per control block
        rateCoeff_     = 1.0f / (0.100f * sampleRate_);   // ~100 ms for the chorus swing to follow Rate
        linkCoeff_     = 1.0f / (0.060f * sampleRate_);   // ~60 ms glide when Link is switched
        modeFadeStep_  = 1.0f / (kModeFadeMs * 0.001f * sampleRate_);
        engageStep_    = 1.0f / (kEngageFadeMs * 0.001f * sampleRate_);
        // bends
        polarity_.setTime(20.0f, (double)sampleRate_);
        envAtt_     = 1.0f / (0.005f * sampleRate_);
        envRel_     = 1.0f / (0.200f * sampleRate_);
        jetRelease_ = 1.0f / (0.030f * sampleRate_);
        bendSmooth_ = 1.0f / (0.030f * sampleRate_);
        sagK_       = 1.0f - std::exp(-1.0f / (0.004f * sampleRate_));
        for (Channel& ch : ch_) ch.whineLp.setCutoff(4500.0f, (double)sampleRate_);
    }

    // Clear all memory and jump to the current settings without gliding (resume, project / preset load).
    void reset(const Settings& s)
    {
        for (Channel& ch : ch_) { ch.clearAudio(); ch.clearBend(); }
        ch_[0].phase = 0.0f;
        ch_[1].phase = 0.25f;   // start the two sides a quarter cycle apart

        mode_ = clamp(s.mode, (int)kPhaser, (int)kChorus);
        bend_ = s.bend;
        stages_ = bend_ ? kStageCounts[clamp(s.stages, 0, 2)] : kPhaserStages;
        modeGain_ = 1.0f;
        const bool link = s.link;
        linkAmount_ = link ? 1.0f : 0.0f;
        snapShape(s.shape);
        if (link) ch_[1].phase = ch_[0].phase;
        ch_[0].depth = s.depthL * 0.01f;
        ch_[1].depth = link ? ch_[0].depth : s.depthR * 0.01f;

        ch_[0].rateComp = 1.0f / (1.0f + s.rateL);
        ch_[1].rateComp = 1.0f / (1.0f + (link ? s.rateL : s.rateR));

        setFeedbackCut();
        const float loopGain = loopGainTarget(s.feedback);
        mix_.snap(s.mix * 0.01f);
        feedback_.snap(loopGain);
        feedbackComp_.snap(std::pow(1.0f - loopGain, kFeedbackComp));
        outGain_.snap(dbToGain(s.outputDb));
        engage_ = s.engage ? 1.0f : 0.0f;
        setBendTargets(s);
        bleedAmt_ = bleedT_;
        leakAmt_ = leakT_;
        polarity_.snap(bend_ ? 1.0f - 2.0f * negfbT_ : 1.0f);
        snapModulation();
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, int numFrames, const Settings& s)
    {
        // ----- once per block: read the settings (1.0.0 order) ------------------------------------
        const int   wantedMode = clamp(s.mode, (int)kPhaser, (int)kChorus);
        const bool  link       = s.link;
        const int   shape      = clamp(s.shape, 0, 2);
        const float rateL      = s.rateL;
        const float rateR      = link ? rateL : s.rateR;
        const float depthL     = s.depthL * 0.01f;
        const float depthR     = link ? depthL : s.depthR * 0.01f;
        const float loopGain   = loopGainTarget(s.feedback);
        mix_.setTarget(s.mix * 0.01f);
        feedback_.setTarget(loopGain);
        feedbackComp_.setTarget(std::pow(1.0f - loopGain, kFeedbackComp));
        outGain_.setTarget(dbToGain(s.outputDb));

        const bool wantBend   = s.bend;
        const int  wantStages = wantBend ? kStageCounts[clamp(s.stages, 0, 2)] : kPhaserStages;
        engageTarget_ = s.engage ? 1.0f : 0.0f;
        if (wantBend) setBendTargets(s);

        Channel& L = ch_[0];
        Channel& R = ch_[1];
        int done = 0;
        while (done < numFrames)
        {
            const int   n  = numFrames - done < kControlBlock ? numFrames - done : kControlBlock;
            const float fn = (float)n;

            // ----- control rate (every n <= 16 samples): structure changes, LFOs ----------------------
            // A Mode, Stages or Bend change fades the wet signal out, swaps the stage, and fades back in.
            float modeGainTarget = 1.0f;
            if (wantedMode != mode_ || wantStages != stages_ || wantBend != bend_)
            {
                modeGainTarget = 0.0f;
                if (modeGain_ <= 0.0f)
                {
                    mode_ = wantedMode;
                    stages_ = wantStages;
                    if (wantBend != bend_)
                    {
                        bend_ = wantBend;
                        for (Channel& ch : ch_) ch.clearBend();
                        bleedAmt_ = bleedT_;
                        leakAmt_ = leakT_;
                        polarity_.snap(bend_ ? 1.0f - 2.0f * negfbT_ : 1.0f);
                    }
                    L.allpass.reset(); R.allpass.reset();
                    L.lastWet = R.lastWet = 0.0f;
                    setFeedbackCut();
                    snapModulation();   // `mod` means something else in the new mode
                    modeGainTarget = 1.0f;
                }
            }

            // Glide depth, the chorus swing and the link amount (one-pole, stepped once per control block).
            const float depthK = fn * depthCoeff_ > 1.0f ? 1.0f : fn * depthCoeff_;
            const float rateK  = fn * rateCoeff_  > 1.0f ? 1.0f : fn * rateCoeff_;
            const float linkK  = fn * linkCoeff_  > 1.0f ? 1.0f : fn * linkCoeff_;
            L.depth    += (depthL - L.depth) * depthK;
            R.depth    += (depthR - R.depth) * depthK;
            L.rateComp += (1.0f / (1.0f + rateL) - L.rateComp) * rateK;
            R.rateComp += (1.0f / (1.0f + rateR) - R.rateComp) * rateK;
            linkAmount_ += ((link ? 1.0f : 0.0f) - linkAmount_) * linkK;
            glideShape(shape, linkK);

            if (!bend_)
            {
                // Advance both LFOs to the end of this control block and aim the ramps there.
                L.phase = wrapPhase(L.phase + fn * rateL / sampleRate_);
                R.phase = wrapPhase(R.phase + fn * rateR / sampleRate_);
                if (linkAmount_ > 0.999f) R.phase = L.phase;   // locked: unlinking later starts in step
                const float lfoL = wave(L.phase);
                const float lfoR = lerp(wave(R.phase), lfoL, linkAmount_);
                L.modStep = (modTarget(lfoL, L.depth, L.rateComp) - L.mod) / fn;
                R.modStep = (modTarget(lfoR, R.depth, R.rateComp) - R.mod) / fn;
            }
            else
            {
                bentControl(n, rateL, rateR);
            }
            healIfNeeded();

            // ----- audio rate ---------------------------------------------------------------------------
            if (bend_) runBlock<true>(inL, inR, outL, outR, done, n, modeGainTarget);
            else       runBlock<false>(inL, inR, outL, outR, done, n, modeGainTarget);
            done += n;
        }
    }

    // For tests: how often the non-finite guard had to step in.
    int heals() const { return heals_; }
    float sampleRate() const { return sampleRate_; }

private:
    template <bool kBent>
    void runBlock(const float* inL, const float* inR, float* outL, float* outR, int from, int n, float modeGainTarget)
    {
        Channel& L = ch_[0];
        Channel& R = ch_[1];
        const bool phaser = (mode_ == kPhaser);
        const bool blend  = !(engage_ >= 1.0f && engageTarget_ >= 1.0f);   // footswitch moving, or off
        for (int i = from; i < from + n; ++i)
        {
            // 5 ms linear fade used around Mode changes (1 the rest of the time).
            if (modeGain_ < modeGainTarget)      modeGain_ = modeGain_ + modeFadeStep_ > modeGainTarget ? modeGainTarget : modeGain_ + modeFadeStep_;
            else if (modeGain_ > modeGainTarget) modeGain_ = modeGain_ - modeFadeStep_ < modeGainTarget ? modeGainTarget : modeGain_ - modeFadeStep_;

            const float mix  = mix_.process() * modeGain_;
            const float fb   = feedback_.process() * modeGain_;
            const float comp = feedbackComp_.process();
            const float gain = outGain_.process();
            L.mod += L.modStep;
            R.mod += R.modStep;

            // Equal-power dry / wet gains. The fed-back signal is added on the dry side in
            // proportion (all of it at 50 %, none at 0 % or 100 %): at 50 % the output is then
            // "stage input + stage output", whose notches stay fully deep with feedback.
            const float dryGain  = quarterSine((1.0f - mix) * kHalfPi);
            const float wetGain  = quarterSine(mix * kHalfPi);
            const float loopGain = kSqrt2 * dryGain * wetGain;
            // Feedback makes the wet signal louder; take part of that back out (not at Mix 0).
            const float level    = gain * (1.0f + (comp - 1.0f) * (mix < 0.5f ? 2.0f * mix : 1.0f));

            // Read the inputs before writing the outputs: the MPC processes in place.
            // (NaN / inf from upstream becomes silence instead of poisoning the loop.)
            const float dryL = finiteOr0(inL[i]), dryR = finiteOr0(inR[i]);

            // Stage input = dry + feedback. The soft clip keeps the loop from running away.
            float fbL, fbR;
            if (kBent)
            {
                const float pol = polarity_.process();   // Neg FB: +1 .. -1
                fbL = softClip(L.feedbackCut.process(L.lastWet) * fb * pol);
                fbR = softClip(R.feedbackCut.process(R.lastWet) * fb * pol);
            }
            else
            {
                fbL = softClip(L.feedbackCut.process(L.lastWet) * fb);
                fbR = softClip(R.feedbackCut.process(R.lastWet) * fb);
            }
            const float xL = dryL + fbL;
            const float xR = dryR + fbR;

            float wetL, wetR;
            if (phaser) { wetL = L.allpass.process(xL, L.mod, stages_); wetR = R.allpass.process(xR, R.mod, stages_); }
            else        { wetL = L.delay.read(L.mod);                   wetR = R.delay.read(R.mod); }
            // The delay memory is written in every mode so a Mode change never starts from silence.
            L.delay.write(xL);
            R.delay.write(xR);
            if (kBent)
            {
                wetL = bendWet(L, wetL, dryL);
                wetR = bendWet(R, wetR, dryR);
            }
            L.lastWet = wetL;
            R.lastWet = wetR;

            float oL = (dryGain * dryL + loopGain * fbL + wetGain * wetL) * level;
            float oR = (dryGain * dryR + loopGain * fbR + wetGain * wetR) * level;
            if (blend)
            {
                // Engage: a 10 ms linear crossfade to the untouched input (true bypass once it is there).
                if (engage_ < engageTarget_)      engage_ = engage_ + engageStep_ > engageTarget_ ? engageTarget_ : engage_ + engageStep_;
                else if (engage_ > engageTarget_) engage_ = engage_ - engageStep_ < engageTarget_ ? engageTarget_ : engage_ - engageStep_;
                if (engage_ <= 0.0f) { oL = dryL; oR = dryR; }
                else { oL = dryL + (oL - dryL) * engage_; oR = dryR + (oR - dryR) * engage_; }
            }
            outL[i] = oL;
            outR[i] = oR;
        }
    }

    // ----- BENT: audio rate ------------------------------------------------------------------------------
    float bendWet(Channel& c, float wet, float dry)
    {
        const float a = std::fabs(dry);
        if (a > c.envPeak) c.envPeak = a;
        if (bleedOn_)
        {
            // Clk Bleed: sample-and-hold at the bucket clock, plus the clock's own whine.
            c.clkPhase += c.clkInc;
            if (c.clkPhase >= 1.0f)
            {
                c.clkPhase -= 1.0f;
                c.held = wet;
                c.clkSign = -c.clkSign;
            }
            wet = c.held + c.whineLp.process(c.clkSign) * whineLevel_;
        }
        if (leakOn_)
        {
            // Leak: charge lost in the buckets: darker, squashed, hiss.
            wet = c.leakLp.process(wet);
            wet = softClip(wet * leakDrive_) * leakInvDrive_ + hissLevel_ * c.noise();
        }
        c.sag += (c.sagTarget - c.sag) * sagK_;
        return wet * c.sag;
    }

    // ----- BENT: control rate ----------------------------------------------------------------------------
    void bentControl(int n, float rateL, float rateR)
    {
        Channel& L = ch_[0];
        Channel& R = ch_[1];
        const float fn = (float)n;
        const float k = fn * bendSmooth_ > 1.0f ? 1.0f : fn * bendSmooth_;
        bleedAmt_ += (bleedT_ - bleedAmt_) * k;
        leakAmt_  += (leakT_ - leakAmt_) * k;
        const bool bleedWas = bleedOn_;
        bleedOn_ = bleedAmt_ > 1.0e-4f;
        leakOn_  = leakAmt_ > 1.0e-4f;
        if (bleedOn_ && !bleedWas) for (Channel& ch : ch_) ch.clkPhase = 1.0f;   // capture on the next sample
        whineLevel_   = 0.012f * bleedAmt_ * bleedAmt_;
        leakDrive_    = 1.0f + 2.5f * leakAmt_;
        leakInvDrive_ = 1.0f / leakDrive_;
        hissLevel_    = 0.0025f * leakAmt_;

        const float mulL = starveStep(L, n);
        const float mulR = starveStep(R, n);
        L.phase = wrapPhase(L.phase + fn * rateL * mulL / sampleRate_);
        R.phase = wrapPhase(R.phase + fn * rateR * mulR / sampleRate_);
        if (linkAmount_ > 0.999f) R.phase = L.phase;
        const float lfoL = bendLfo(L, wave(L.phase), rateL, n);
        const float sinR = bendLfo(R, wave(R.phase), rateR, n);
        const float lfoR = lerp(sinR, lfoL, linkAmount_);
        L.modStep = (modTarget(lfoL, L.depth, L.rateComp) - L.mod) / fn;
        R.modStep = (modTarget(lfoR, R.depth, R.rateComp) - R.mod) / fn;

        if (bleedOn_)
        {
            L.clkInc = clockInc(lfoL, L.depth);
            R.clkInc = clockInc(lfoR, R.depth);
        }
        if (leakOn_)
        {
            L.leakLp.setCutoff(leakHz(lfoL, L.depth), (double)sampleRate_);
            R.leakLp.setCutoff(leakHz(lfoR, R.depth), (double)sampleRate_);
        }
    }

    // Starve: the "battery" sags under load (slower LFO, quieter wet), and the LFO stalls and sputters.
    float starveStep(Channel& c, int n)
    {
        if (starveT_ <= 0.0f) { c.stall = 0; c.sagTarget = 1.0f; c.envPeak = 0.0f; return 1.0f; }
        const float fn = (float)n;
        const float s = starveT_;
        float k = fn * (c.envPeak > c.env ? envAtt_ : envRel_);
        if (k > 1.0f) k = 1.0f;
        c.env += (c.envPeak - c.env) * k;
        c.envPeak = 0.0f;
        const float load = c.env * 3.0f > 1.0f ? 1.0f : c.env * 3.0f;
        float mul = 1.0f - 0.85f * s * load;
        float sag = 1.0f - 0.45f * s * load;
        if (c.stall > 0)
        {
            c.stall -= n;
            mul = 0.0f;
            sag *= stallSag_;
        }
        else if (rng_.uni() < s * s * 4.0f * fn / sampleRate_)
        {
            c.stall = (int)((0.03f + 0.2f * s * rng_.uni()) * sampleRate_);
            mul = 0.0f;
            sag *= stallSag_;
        }
        c.sagTarget = sag;
        return mul;
    }

    // Drunk and Jet Lock act on the LFO value (-1..1).
    float bendLfo(Channel& c, float lfo, float rate, int n)
    {
        const float fn = (float)n;
        if (drunkT_ > 0.0f)
        {
            c.walkPhase += fn * (0.4f + 1.5f * rate) / sampleRate_;
            if (c.walkPhase >= 1.0f)
            {
                c.walkPhase -= std::floor(c.walkPhase);
                c.walkPrev = c.walkNext;
                c.walkNext = clamp(c.walkNext * 0.3f + rng_.bi() * 0.9f, -1.0f, 1.0f);
            }
            const float t = 0.5f - 0.5f * std::cos(kPi * c.walkPhase);
            const float w = c.walkPrev + (c.walkNext - c.walkPrev) * t;
            lfo += (w - lfo) * drunkT_;
        }
        if (jetT_ > 0.0f || c.jetMix > 0.0f)
        {
            if (c.jetTimer > 0)
                c.jetTimer -= n;
            else if (jetT_ > 0.0f && rng_.uni() < jetT_ * 2.5f * fn / sampleRate_)
            {
                c.jetHeld = c.lfoOut;      // stick where it is now
                c.jetMix = 1.0f;
                c.jetTimer = (int)((0.08f + 1.4f * jetT_ * rng_.uni()) * sampleRate_);
            }
            if (c.jetTimer <= 0)
            {
                c.jetMix -= fn * jetRelease_;   // let go: 30 ms swoosh back to the live sweep
                if (c.jetMix < 0.0f) c.jetMix = 0.0f;
            }
            lfo += (c.jetHeld - lfo) * c.jetMix;
        }
        c.lfoOut = lfo;
        return lfo;
    }

    // Clk Bleed: the hold rate per sample (1 = every sample). A longer delay means a slower bucket clock.
    float clockInc(float lfo, float depth) const
    {
        const float inc = std::exp2(-bleedAmt_ * (5.5f + 1.5f * lfo * depth)) * bucketClock_;
        return clamp(inc, 1.0f / 160.0f, 1.0f);
    }

    float leakHz(float lfo, float depth) const
    {
        const float hz = 16000.0f * std::exp2(-leakAmt_ * (3.6f + 0.8f * lfo * depth)) * bucketLeak_;
        return clamp(hz, 300.0f, 0.45f * sampleRate_);
    }

    void setBendTargets(const Settings& s)
    {
        starveT_ = clamp(s.starve * 0.01f, 0.0f, 1.0f);
        drunkT_  = clamp(s.drunk * 0.01f, 0.0f, 1.0f);
        jetT_    = clamp(s.jet * 0.01f, 0.0f, 1.0f);
        bleedT_  = clamp(s.bleed * 0.01f, 0.0f, 1.0f);
        negfbT_  = clamp(s.negfb * 0.01f, 0.0f, 1.0f);
        leakT_   = clamp(s.leak * 0.01f, 0.0f, 1.0f);
        const int st = clamp(s.stages, 0, 2);
        bucketClock_ = kBucketClock[st];
        bucketLeak_  = kBucketLeak[st];
        stallSag_ = starveT_ > 0.5f ? 1.0f - (starveT_ - 0.5f) * 1.5f : 1.0f;
        if (bend_) polarity_.setTarget(1.0f - 2.0f * negfbT_);
    }

    // Non-finite state heals itself here (it cannot arise from finite input; this is the belt and braces).
    void healIfNeeded()
    {
        bool bad = false;
        for (Channel& ch : ch_)
            if (!std::isfinite(ch.lastWet) || !std::isfinite(ch.mod) || !std::isfinite(ch.modStep) || !std::isfinite(ch.held)
                || !std::isfinite(ch.leakLp.last()) || !std::isfinite(ch.phase))
            {
                ch.clearAudio();   // 32 KB per channel at most: cheap, and never expected to run
                ch.clearBend();
                ch.phase = 0.0f;
                bad = true;
            }
        if (bad)
        {
            ++heals_;
            snapModulation();
        }
    }

    // LFO shapes (1.2.0). Phase 0..1, output -1..1, all three start at 0 rising, so a blend stays smooth.
    // While the shape is Sine both weights are exactly 0 and the result is std::sin bit for bit (1.1.0 sound).
    float wave(float phase) const
    {
        const float s = std::sin(kTwoPi * phase);
        if (wTri_ == 0.0f && wSq_ == 0.0f) return s;
        const float tri = phase < 0.25f ? 4.0f * phase : (phase < 0.75f ? 2.0f - 4.0f * phase : 4.0f * phase - 4.0f);
        const float sq  = clamp(s * 4.0f, -1.0f, 1.0f);   // rounded square: steep, but no instant jump
        return s + wTri_ * (tri - s) + wSq_ * (sq - s);
    }
    void snapShape(int shape)
    {
        shape = clamp(shape, 0, 2);
        wTri_ = shape == 1 ? 1.0f : 0.0f;
        wSq_  = shape == 2 ? 1.0f : 0.0f;
    }
    void glideShape(int shape, float k)
    {
        const float tTri = shape == 1 ? 1.0f : 0.0f, tSq = shape == 2 ? 1.0f : 0.0f;
        wTri_ += (tTri - wTri_) * k;
        wSq_  += (tSq - wSq_) * k;
        if (std::fabs(wTri_ - tTri) < 1.0e-4f) wTri_ = tTri;   // settle exactly (Sine is bit-identical again)
        if (std::fabs(wSq_ - tSq) < 1.0e-4f) wSq_ = tSq;
    }

    // Where the LFO puts the stage: an allpass coefficient (Phaser) or a delay in samples.
    //   lfo -1..1, depth 0..1, rateComp = 1 / (1 + rate in Hz)
    float modTarget(float lfo, float depth, float rateComp) const
    {
        switch (mode_)
        {
            case kPhaser:
            {
                // Sweep the break frequency in octaves so it sounds even from low to high.
                float hz = kPhaserCentreHz * std::exp2(kPhaserOctaves * depth * lfo);
                hz = clamp(hz, 20.0f, 0.45f * sampleRate_);
                const float t = std::tan(kPi * hz / sampleRate_);
                return (t - 1.0f) / (t + 1.0f);
            }
            case kFlanger:
            {
                // Squared so the sweep spends more time at the short, bright end.
                const float u  = 0.5f + 0.5f * depth * lfo;   // 0..1
                const float ms = kFlangerMinMs + (kFlangerMaxMs - kFlangerMinMs) * u * u;
                return ms * 0.001f * sampleRate_;
            }
            case kChorus:
            default:
            {
                // The pitch wobble of a chorus grows with rate x swing, so the swing is
                // narrowed as the rate rises: lush when slow, a usable vibrato when fast.
                const float swingMs = kChorusSwingMs * depth * rateComp;
                return (kChorusCentreMs + swingMs * lfo) * 0.001f * sampleRate_;
            }
        }
    }

    // Feedback knob -> loop gain. The Phaser gets less: its feedback also lifts the bass.
    float loopGainTarget(float feedbackPct) const
    {
        return feedbackPct * 0.01f * kMaxFeedbackGain * (mode_ == kPhaser ? kPhaserFeedback : 1.0f);
    }

    // The low cut inside the feedback loop depends on the mode. Called on reset and Mode change only.
    void setFeedbackCut()
    {
        for (Channel& ch : ch_)
        {
            ch.feedbackCut.setCutoff(mode_ == kPhaser ? kPhaserFbCutHz : kFeedbackCutHz, (double)sampleRate_);
            ch.feedbackCut.reset();
        }
    }

    // Jump straight to the current LFO position (no ramp). Used by reset() and on a structure change.
    void snapModulation()
    {
        Channel& L = ch_[0];
        Channel& R = ch_[1];
        const float lfoL = std::sin(kTwoPi * L.phase);
        const float lfoR = lerp(std::sin(kTwoPi * R.phase), lfoL, linkAmount_);
        L.mod = modTarget(lfoL, L.depth, L.rateComp);
        R.mod = modTarget(lfoR, R.depth, R.rateComp);
        L.modStep = R.modStep = 0.0f;
        L.lfoOut = lfoL;
        R.lfoOut = lfoR;
    }

    Channel  ch_[2];
    Smoother mix_, feedback_, feedbackComp_, outGain_, polarity_;
    Rng   rng_;
    float sampleRate_   = 44100.0f;
    float depthCoeff_   = 0.0f;
    float rateCoeff_    = 0.0f;
    float linkCoeff_    = 0.0f;
    float linkAmount_   = 0.0f;   // 0 = independent sides, 1 = right follows left
    float wTri_         = 0.0f;   // LFO shape blend weights (glided like Link: a shape change never jumps)
    float wSq_          = 0.0f;
    float modeFadeStep_ = 0.0f;
    float modeGain_     = 1.0f;   // 0..1, dips to 0 while the structure changes
    int   mode_         = kFlanger;
    int   stages_       = kPhaserStages;
    bool  bend_         = false;
    float engage_       = 1.0f, engageTarget_ = 1.0f, engageStep_ = 0.0f;
    // bends: targets (0..1), smoothed amounts, derived values
    float starveT_ = 0.0f, drunkT_ = 0.0f, jetT_ = 0.0f, bleedT_ = 0.0f, negfbT_ = 0.0f, leakT_ = 0.0f;
    float bleedAmt_ = 0.0f, leakAmt_ = 0.0f;
    bool  bleedOn_ = false, leakOn_ = false;
    float whineLevel_ = 0.0f, leakDrive_ = 1.0f, leakInvDrive_ = 1.0f, hissLevel_ = 0.0f;
    float bucketClock_ = 1.0f, bucketLeak_ = 1.0f, stallSag_ = 1.0f;
    float envAtt_ = 0.0f, envRel_ = 0.0f, jetRelease_ = 0.0f, bendSmooth_ = 0.0f, sagK_ = 1.0f;
    int   heals_ = 0;
};

} // namespace swayz

#endif // SWAYZ_ENGINE_H
