// Swayz - a stereo modulation pedal (phaser / flanger / chorus) for the MPC, by GreasyCratez.
//
// SPDX-License-Identifier: MIT
//
// Was "Sway" 1.0.0 (same uid G4NC, same parameter ids and order, same MPC Sample Knob FX mapping). 1.1.0 adds:
//   * Engage (parameter 9): the footswitch. A 10 ms crossfade to the untouched input, default On.
//   * The BENT page (parameters 10-17, ids b_*): modulation-pedal circuit bends. While Bend is off the output is
//     bit-identical to Sway 1.0.0 (tests/dsp_test.cpp compares against a verbatim copy of the 1.0.0 DSP).
//   * Crash hardening: prepare() and reset() only record what to do; process() applies it at the start of the
//     next block on the audio thread. No allocation after the constructor. Details: docs/DESIGN.md.
//
// 1.2.0 (2026-12-13): the face is now a two-circle stereo modulator in the style the original Sway followed
// (LEFT and RIGHT LFO circles, link, dry / wet), with its LFO shape choice: Shape (parameter 18).
//
// The DSP and its signal flow are in src/swayz_engine.h.
//
// Parameters (the order is permanent: it is what the MPC stores in projects and what the MPC Sample's Knob FX
// mapping in plugin.json refers to; append new ones at the end):
//    0 Output     dB    output trim. Parameter 0 is nudged by the MPC on load: harmless here.
//    1 Mode             Phaser / Flanger / Chorus
//    2 Rate L     Hz    left LFO speed (both sides while Link is on)
//    3 Depth L    %     left sweep width (both sides while Link is on)
//    4 Rate R     Hz    right LFO speed   (ignored while Link is on)
//    5 Depth R    %     right sweep width (ignored while Link is on)
//    6 Link             the right side follows the left LFO exactly
//    7 Feedback   %     swept signal fed back into the stage (resonance)
//    8 Mix        %     dry / wet
//    9 Engage           the footswitch (1.1.0)
//   10 Starve     %     BENT: dying battery          14 Neg FB  %  BENT: feedback through zero to inverted
//   11 Drunk      %     BENT: random-walk LFO        15 Leak    %  BENT: leaky buckets: dark, gritty
//   12 Jet Lock   %     BENT: the LFO sticks         16 Stages     BENT: 4 / 6 / 12
//   13 Clk Bleed  %     BENT: BBD clock bleed        17 Bend       BENT master (Off = the stock pedal)
//   18 Shape            LFO shape: Sine / Triangle / Square (1.2.0; Sine = the 1.1.0 sound)

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "swayz_engine.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

enum ParamIndex
{
    kOutput = 0, kMode, kRateL, kDepthL, kRateR, kDepthR, kLink, kFeedback, kMix,
    kEngage,                                                              // 1.1.0
    kStarve, kDrunk, kJet, kBleed, kNegFb, kLeak, kStages, kBend,         // 1.1.0 BENT
    kShape,                                                               // 1.2.0
    kNumParams
};

} // namespace

class Swayz : public mpc::Plugin
{
public:
    Swayz() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        //                  id          screen name  min     max     default  unit  decimals
        addParam(floatParam("out",      "Output",   -12.0f,  12.0f,  0.0f,    "dB", 1));
        addParam(choiceParam("mode",    "Mode",     {"Phaser", "Flanger", "Chorus"}, swayz::kFlanger));
        addParam(logParam  ("rate_l",   "Rate L",    0.02f,  10.0f,  0.20f,   "Hz", 2));
        addParam(floatParam("depth_l",  "Depth L",   0.0f,   100.0f, 70.0f,   "%",  0));
        addParam(logParam  ("rate_r",   "Rate R",    0.02f,  10.0f,  0.27f,   "Hz", 2));
        addParam(floatParam("depth_r",  "Depth R",   0.0f,   100.0f, 70.0f,   "%",  0));
        addParam(boolParam ("link",     "Link",      false));
        addParam(floatParam("feedback", "Feedback",  0.0f,   100.0f, 45.0f,   "%",  0));
        addParam(floatParam("mix",      "Mix",       0.0f,   100.0f, 50.0f,   "%",  0));
        // 1.1.0
        addParam(boolParam ("engage",   "Engage",    true));
        addParam(floatParam("b_starve", "Starve",    0.0f,   100.0f, 0.0f,    "%",  0));
        addParam(floatParam("b_drunk",  "Drunk",     0.0f,   100.0f, 0.0f,    "%",  0));
        addParam(floatParam("b_jet",    "Jet Lock",  0.0f,   100.0f, 0.0f,    "%",  0));
        addParam(floatParam("b_bleed",  "Clk Bleed", 0.0f,   100.0f, 0.0f,    "%",  0));
        addParam(floatParam("b_negfb",  "Neg FB",    0.0f,   100.0f, 0.0f,    "%",  0));
        addParam(floatParam("b_leak",   "Leak",      0.0f,   100.0f, 0.0f,    "%",  0));
        addParam(choiceParam("b_stages","Stages",   {"4", "6", "12"}, 1));
        addParam(boolParam ("b_bend",   "Bend",      false));
        // 1.2.0
        addParam(choiceParam("shape",   "Shape",    {"Sine", "Triangle", "Square"}, 0));
        if (numParams() != kNumParams) mpc::log("Swayz: parameter count mismatch");

        // Built-in programs, every value in parameter order (a program sets every parameter, so it also resets
        // the footswitch and the bends). The first eight are Sway 1.0.0's, in the same order.
        //                                     Out  Mode RateL DepthL RateR DepthR Link Fdbk  Mix   Eng  Stv  Drk  Jet  Bld  Neg  Lk   Stg  Bend Shp
        addProgram("Swayz",                 {  0.0f, 1, 0.20f, 70.0f, 0.27f, 70.0f, 0, 45.0f, 50.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 0 });  // = the defaults
        addProgram("Wide Chorus",           {  0.0f, 2, 0.30f, 60.0f, 0.43f, 60.0f, 0,  0.0f, 50.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 0 });
        addProgram("Ensemble",              {  0.0f, 2, 0.80f, 75.0f, 1.10f, 75.0f, 0, 25.0f, 50.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 0 });
        addProgram("Slow Jet",              { -1.0f, 1, 0.08f,100.0f, 0.08f,100.0f, 1, 80.0f, 50.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 0 });
        addProgram("Liquid",                {  0.0f, 1, 0.50f, 55.0f, 0.62f, 55.0f, 0, 30.0f, 45.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 0 });
        addProgram("Old Phaser",            {  0.0f, 0, 0.45f, 80.0f, 0.45f, 80.0f, 1, 40.0f, 50.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 0 });
        addProgram("Deep Swirl",            { -1.0f, 0, 0.12f,100.0f, 0.17f,100.0f, 0, 70.0f, 50.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 0 });
        addProgram("Vibrato",               {  0.0f, 2, 5.50f, 40.0f, 5.50f, 40.0f, 1,  0.0f,100.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 0 });
        // Shape programs (1.2.0)
        addProgram("Triangle Sweep",        {  0.0f, 0, 0.18f, 90.0f, 0.23f, 90.0f, 0, 55.0f, 50.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 1 });
        addProgram("Square Warble",         { -1.0f, 2, 3.20f, 45.0f, 2.70f, 45.0f, 0, 10.0f, 60.0f, 1,   0,   0,   0,   0,   0,   0,   1,   0, 2 });
        // BENT programs (1.1.0)
        addProgram("Bent: Dying Battery",   {  0.5f, 1, 0.35f, 80.0f, 0.42f, 80.0f, 0, 60.0f, 50.0f, 1,  75,   0,   0,   0,   0,  20,   1,   1, 0 });
        addProgram("Bent: Drunk Chorus",    {  0.0f, 2, 0.60f, 85.0f, 0.75f, 85.0f, 0, 15.0f, 50.0f, 1,   0,  75,   0,   0,   0,  25,   1,   1, 0 });
        addProgram("Bent: Jet Lock",        { -1.0f, 1, 0.15f,100.0f, 0.15f,100.0f, 1, 75.0f, 50.0f, 1,   0,   0,  70,   0,   0,   0,   1,   1, 0 });
        addProgram("Bent: Clock Whine",     { -0.5f, 1, 0.25f, 70.0f, 0.31f, 70.0f, 0, 55.0f, 50.0f, 1,   0,   0,   0,  55,   0,   0,   0,   1, 0 });
        addProgram("Bent: Hollow Twelve",   {  2.5f, 0, 0.20f, 90.0f, 0.24f, 90.0f, 0, 70.0f, 50.0f, 1,   0,   0,   0,   0, 100,   0,   2,   1, 0 });
        addProgram("Bent: Leaky Buckets",   {  0.5f, 2, 0.45f, 70.0f, 0.55f, 70.0f, 0, 35.0f, 55.0f, 1,  25,  20,   0,  20,   0,  80,   0,   1, 0 });
    }

    // Value text for the screen, with the unit (the MPC shows this text as it is).
    bool formatValue(int index, float v, std::string& out) override
    {
        char buf[32];
        switch (index)
        {
            case kOutput:
                if (std::fabs(v) < 0.05f) std::snprintf(buf, sizeof(buf), "0.0 dB");
                else                      std::snprintf(buf, sizeof(buf), "%+.1f dB", (double)v);
                break;
            case kRateL: case kRateR:
                std::snprintf(buf, sizeof(buf), v < 0.995f ? "%.2f Hz" : "%.1f Hz", (double)v);
                break;
            case kDepthL: case kDepthR: case kFeedback: case kMix:
            case kStarve: case kDrunk: case kJet: case kBleed: case kNegFb: case kLeak:
                std::snprintf(buf, sizeof(buf), "%d %%", (int)std::lround(v));
                break;
            default:
                return false;   // Mode, Link, Engage, Stages, Bend, Shape: the choice names
        }
        out = buf;
        return true;
    }

    // UI thread (or the framework's lazy prepare on the audio thread): only record the request.
    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        pendingRate_.store((float)sampleRate, std::memory_order_relaxed);
        prepareRequest_.store(true, std::memory_order_release);
    }

    // Resume (UI thread) or state / program load (audio thread): only record the request.
    void reset() override { resetRequest_.store(true, std::memory_order_release); }

    void process(mpc::ProcessContext& ctx) override
    {
        const swayz::Settings s = settings();
        // Requests from prepare() / reset() are applied here, on the audio thread, before any audio.
        if (prepareRequest_.exchange(false, std::memory_order_acq_rel))
            engine_.prepare(pendingRate_.load(std::memory_order_relaxed));
        if (resetRequest_.exchange(false, std::memory_order_acq_rel))
            engine_.reset(s);

        if (ctx.inputs == nullptr || ctx.outputs == nullptr || ctx.numInputs < 1 || ctx.numOutputs < 1
            || ctx.inputs[0] == nullptr || ctx.outputs[0] == nullptr || ctx.numFrames <= 0)
            return;   // nothing to process (never happens on the MPC: effects are 2 in / 2 out)

        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 && ctx.inputs[1] != nullptr ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 && ctx.outputs[1] != nullptr ? ctx.outputs[1] : ctx.outputs[0];
        engine_.process(inL, inR, outL, outR, ctx.numFrames, s);
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "Swayz";
        info.vendor       = "GreasyCratez";                    // must match plugin.json "manufacturer"
        info.uniqueId     = MPC_FOURCC('G', '4', 'N', 'C');    // must match plugin.json "uid" (kept from Sway)
        info.version      = 1200;                              // 1.2.0.0
        info.isInstrument = false;
        info.numInputs    = 2;
        info.numOutputs   = 2;
        info.tailSamples  = 88200;                             // 2 s: full feedback in Chorus rings ~1.3 s to -60 dB
        return info;
    }

    swayz::Settings settings() const
    {
        swayz::Settings s;
        s.mode     = getInt(kMode);
        s.rateL    = get(kRateL);
        s.depthL   = get(kDepthL);
        s.rateR    = get(kRateR);
        s.depthR   = get(kDepthR);
        s.link     = getBool(kLink);
        s.feedback = get(kFeedback);
        s.mix      = get(kMix);
        s.outputDb = get(kOutput);
        s.engage   = getBool(kEngage);
        s.bend     = getBool(kBend);
        s.starve   = get(kStarve);
        s.drunk    = get(kDrunk);
        s.jet      = get(kJet);
        s.bleed    = get(kBleed);
        s.negfb    = get(kNegFb);
        s.leak     = get(kLeak);
        s.stages   = getInt(kStages);
        s.shape    = getInt(kShape);
        return s;
    }

    swayz::Engine engine_;                       // allocates its memory here, in the constructor
    std::atomic<float> pendingRate_{44100.0f};
    std::atomic<bool>  prepareRequest_{false};
    std::atomic<bool>  resetRequest_{false};
};

// Creates the exported VSTPluginMain entry point. Keep it last.
GC_PLUGIN_ENTRY(Swayz)
