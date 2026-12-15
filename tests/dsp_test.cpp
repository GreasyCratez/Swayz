// DSP tests for src/swayz_engine.h (no plugin framework). Build and run: python tools/run_tests.py.
//
//   * Bend off = Sway 1.0.0, bit for bit (tests/sway_ref.h is the frozen 1.0.0 DSP), across modes, link, knob
//     jumps, mode changes, resets, sample rates and block sizes, whatever the bend knobs are set to.
//   * Bend on with every bend at 0 (Stages 6) is also the stock sound.
//   * Engage: default on, off = the input bit for bit, no click either way.
//   * Each bend audibly does what it says (measured), everything stays finite and bounded at the extremes,
//     non-finite input heals, the tail fits in the reported tailSamples, other sample rates work.
//   * CPU figure (stock and bent).
#include "swayz_engine.h"
#include "sway_ref.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

using swayz::Engine;
using swayz::Settings;

static int fails = 0;
static int checks = 0;
#define CHECK(c, ...) do { ++checks; if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const float kPiF = 3.14159265358979f;
static const int kTailSamples = 88200;   // = PluginInfo::tailSamples in src/Swayz.cpp

// ---------------------------------------------------------------------------------------------------------------
// Test signal: a stereo phrase with sines, a noise burst, plucks and silence (different on L and R).
// ---------------------------------------------------------------------------------------------------------------
static void makeInput(std::vector<float>& L, std::vector<float>& R, int n, float sr, uint32_t seed = 1)
{
    L.assign((size_t)n, 0.0f);
    R.assign((size_t)n, 0.0f);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    for (int i = 0; i < n; ++i)
    {
        const float t = (float)i / sr;
        float a = 0.25f * std::sin(2.0f * kPiF * 220.0f * t) + 0.12f * std::sin(2.0f * kPiF * 1330.0f * t);
        float b = 0.22f * std::sin(2.0f * kPiF * 277.0f * t + 0.5f) + 0.1f * std::sin(2.0f * kPiF * 3100.0f * t);
        const float seg = std::fmod(t, 1.5f);
        if (seg > 0.6f && seg < 0.8f) { a += 0.3f * u(rng); b += 0.3f * u(rng); }        // noise burst
        if (seg > 1.1f) { a *= 0.0f; b *= 0.0f; }                                         // silence (tails)
        if (i % 9000 < 40) { a += 0.6f * (1.0f - (float)(i % 9000) / 40.0f); }            // plucks
        L[(size_t)i] = a;
        R[(size_t)i] = b;
    }
}

static Settings toSettings(const swayref::SwayRef& r)
{
    Settings s;
    s.outputDb = r.p[swayref::kOutput];
    s.mode     = (int)std::lround(r.p[swayref::kMode]);
    s.rateL    = r.p[swayref::kRateL];
    s.depthL   = r.p[swayref::kDepthL];
    s.rateR    = r.p[swayref::kRateR];
    s.depthR   = r.p[swayref::kDepthR];
    s.link     = r.p[swayref::kLink] >= 0.5f;
    s.feedback = r.p[swayref::kFeedback];
    s.mix      = r.p[swayref::kMix];
    return s;
}

// Settings from the reference's parameters, keeping the 1.1.0-only fields of `keep`.
static Settings toSettingsKeep(const swayref::SwayRef& r, const Settings& keep)
{
    Settings s = toSettings(r);
    s.engage = keep.engage;
    s.bend = keep.bend;
    s.starve = keep.starve; s.drunk = keep.drunk; s.jet = keep.jet; s.bleed = keep.bleed;
    s.negfb = keep.negfb; s.leak = keep.leak; s.stages = keep.stages;
    return s;
}

// A random 1.0.0 parameter set (plain values as the framework produces them).
static void randomParams(swayref::SwayRef& r, std::mt19937& rng)
{
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    r.p[swayref::kOutput]   = -12.0f + 24.0f * u(rng);
    r.p[swayref::kMode]     = (float)(rng() % 3);
    r.p[swayref::kRateL]    = 0.02f * std::pow(500.0f, u(rng));
    r.p[swayref::kDepthL]   = 100.0f * u(rng);
    r.p[swayref::kRateR]    = 0.02f * std::pow(500.0f, u(rng));
    r.p[swayref::kDepthR]   = 100.0f * u(rng);
    r.p[swayref::kLink]     = (float)(rng() % 2);
    r.p[swayref::kFeedback] = 100.0f * u(rng);
    r.p[swayref::kMix]      = 100.0f * u(rng);
}

static void randomBends(Settings& s, std::mt19937& rng, bool allZero)
{
    std::uniform_real_distribution<float> u(0.0f, 100.0f);
    s.starve = allZero ? 0.0f : u(rng);
    s.drunk  = allZero ? 0.0f : u(rng);
    s.jet    = allZero ? 0.0f : u(rng);
    s.bleed  = allZero ? 0.0f : u(rng);
    s.negfb  = allZero ? 0.0f : u(rng);
    s.leak   = allZero ? 0.0f : u(rng);
    s.stages = allZero ? 1 : (int)(rng() % 3);
}

// ---------------------------------------------------------------------------------------------------------------
// 1. Bend off (or Bend on with every bend at 0) = Sway 1.0.0, bit for bit
// ---------------------------------------------------------------------------------------------------------------
static bool compareRun(uint32_t seed, float sr, bool bendOnZero, int* firstDiff)
{
    std::mt19937 rng(seed);
    auto ref = std::make_unique<swayref::SwayRef>();
    auto eng = std::make_unique<Engine>();
    randomParams(*ref, rng);
    Settings s = toSettings(*ref);
    s.bend = bendOnZero;
    randomBends(s, rng, bendOnZero);

    ref->prepare(sr, 512);
    ref->reset();
    eng->prepare(sr);
    eng->reset(s);

    const int total = (int)(sr * 4.0f);
    std::vector<float> L, R;
    makeInput(L, R, total, sr, seed);
    std::vector<float> aL = L, aR = R, bL = L, bR = R;   // in place, like the MPC
    const int sizes[] = { 32, 128, 512, 1, 17, 64, 96, 192, 256, 33 };
    int pos = 0, blockNo = 0;
    while (pos < total)
    {
        int n = sizes[(seed + (uint32_t)blockNo) % 10];
        if (pos + n > total) n = total - pos;
        // events between blocks: knob jumps, mode / link changes, a resume (reset), a sample-rate change
        if (blockNo % 40 == 39)
        {
            const int what = (int)(rng() % 6);
            if (what == 0) ref->p[swayref::kMode] = (float)(rng() % 3);
            else if (what == 1) ref->p[swayref::kLink] = 1.0f - ref->p[swayref::kLink];
            else if (what == 2) randomParams(*ref, rng);
            else if (what == 3) { ref->reset(); eng->reset(toSettingsKeep(*ref, s)); }
            else if (what == 4) { ref->p[swayref::kFeedback] = 100.0f; ref->p[swayref::kMix] = (float)(rng() % 101); }
            else { ref->p[swayref::kRateL] = 10.0f; ref->p[swayref::kDepthL] = 100.0f; }
            Settings ns = toSettingsKeep(*ref, s);
            if (!bendOnZero) randomBends(ns, rng, false);   // bend knobs move too: they must not matter
            s = ns;
        }
        ref->process(aL.data() + pos, aR.data() + pos, aL.data() + pos, aR.data() + pos, n);
        eng->process(bL.data() + pos, bR.data() + pos, bL.data() + pos, bR.data() + pos, n, s);
        if (std::memcmp(aL.data() + pos, bL.data() + pos, sizeof(float) * (size_t)n) != 0
            || std::memcmp(aR.data() + pos, bR.data() + pos, sizeof(float) * (size_t)n) != 0)
        {
            for (int i = pos; i < pos + n; ++i)
                if (aL[(size_t)i] != bL[(size_t)i] || aR[(size_t)i] != bR[(size_t)i]) { *firstDiff = i; break; }
            return false;
        }
        pos += n;
        ++blockNo;
    }
    return true;
}

static void testBitIdentical()
{
    int runs = 0, samePass = 0, zeroPass = 0;
    for (uint32_t seed = 1; seed <= 24; ++seed)
    {
        const float sr = seed % 3 == 0 ? 48000.0f : 44100.0f;
        int diff = -1;
        const bool okOff = compareRun(seed, sr, false, &diff);
        CHECK(okOff, "Bend off differs from Sway 1.0.0 (seed %u, %.0f Hz, first sample %d)", seed, (double)sr, diff);
        diff = -1;
        const bool okZero = compareRun(seed + 1000, sr, true, &diff);
        CHECK(okZero, "Bend on with every bend at 0 differs from Sway 1.0.0 (seed %u, first sample %d)", seed + 1000, diff);
        ++runs;
        samePass += okOff;
        zeroPass += okZero;
    }
    std::printf("  bit-identical to Sway 1.0.0: Bend off %d/%d runs, Bend on + all bends 0 %d/%d runs (4 s each, in place,\n"
                "    block sizes 1-512, knob jumps, mode / link changes, resets, bend knobs moving)\n", samePass, runs, zeroPass, runs);
}

// ---------------------------------------------------------------------------------------------------------------
// helpers for the measured tests
// ---------------------------------------------------------------------------------------------------------------
struct Out { std::vector<float> L, R; };

static Out render(const Settings& s, const std::vector<float>& inL, const std::vector<float>& inR, float sr = 44100.0f,
                  int block = 128, const Settings* change = nullptr, int changeAt = -1)
{
    auto e = std::make_unique<Engine>();
    e->prepare(sr);
    e->reset(s);
    Out o{ inL, inR };
    const int n = (int)inL.size();
    for (int pos = 0; pos < n; pos += block)
    {
        const int m = pos + block > n ? n - pos : block;
        const Settings& cur = (change && changeAt >= 0 && pos >= changeAt) ? *change : s;
        e->process(o.L.data() + pos, o.R.data() + pos, o.L.data() + pos, o.R.data() + pos, m, cur);
    }
    return o;
}

static double rms(const std::vector<float>& v, int from = 0, int to = -1)
{
    if (to < 0) to = (int)v.size();
    double a = 0.0;
    for (int i = from; i < to; ++i) a += (double)v[(size_t)i] * v[(size_t)i];
    return std::sqrt(a / std::max(1, to - from));
}

static double diffDb(const Out& a, const Out& b)
{
    double d = 0.0, r = 0.0;
    for (size_t i = 0; i < a.L.size(); ++i)
    {
        d += (double)(a.L[i] - b.L[i]) * (a.L[i] - b.L[i]) + (double)(a.R[i] - b.R[i]) * (a.R[i] - b.R[i]);
        r += (double)a.L[i] * a.L[i] + (double)a.R[i] * a.R[i];
    }
    return 10.0 * std::log10((d + 1e-30) / (r + 1e-30));
}

static bool finiteBounded(const Out& o, float limit, float* peakOut = nullptr)
{
    float peak = 0.0f;
    for (size_t i = 0; i < o.L.size(); ++i)
    {
        if (!std::isfinite(o.L[i]) || !std::isfinite(o.R[i])) return false;
        peak = std::max(peak, std::max(std::fabs(o.L[i]), std::fabs(o.R[i])));
    }
    if (peakOut) *peakOut = peak;
    return peak < limit;
}

// energy of the first difference relative to the signal: a crude "brightness"
static double brightness(const std::vector<float>& v, int from)
{
    double d = 0.0, s = 0.0;
    for (size_t i = (size_t)from + 1; i < v.size(); ++i) { const double x = v[i] - v[i - 1]; d += x * x; s += (double)v[i] * v[i]; }
    return d / (s + 1e-30);
}

// ---------------------------------------------------------------------------------------------------------------
// 2. Engage (the footswitch)
// ---------------------------------------------------------------------------------------------------------------
static void testEngage()
{
    const float sr = 44100.0f;
    const int n = 44100;
    std::vector<float> L(n), R(n);
    for (int i = 0; i < n; ++i) { L[(size_t)i] = 0.5f * std::sin(2.0f * kPiF * 110.0f * (float)i / sr); R[(size_t)i] = L[(size_t)i]; }
    Settings on;                                // defaults: engaged
    CHECK(on.engage, "Engage must default to On");
    Settings off = on;
    off.engage = false;
    // engaged for 0.5 s, then the footswitch
    Out a = render(on, L, R, sr, 128, &off, 22016);
    bool bypassExact = true;
    for (int i = 22016 + 512; i < n; ++i) bypassExact = bypassExact && a.L[(size_t)i] == L[(size_t)i] && a.R[(size_t)i] == R[(size_t)i];
    CHECK(bypassExact, "Engage off is not the input bit for bit after the fade");
    // no click: the largest sample step around the switch is close to the largest step elsewhere
    float stepBefore = 0.0f, stepAround = 0.0f;
    for (int i = 11000; i < 22000; ++i) stepBefore = std::max(stepBefore, std::fabs(a.L[(size_t)i] - a.L[(size_t)i - 1]));
    for (int i = 1; i < 2000; ++i) stepBefore = std::max(stepBefore, std::fabs(L[(size_t)i] - L[(size_t)i - 1]));   // or the dry's
    for (int i = 22000; i < 23000; ++i) stepAround = std::max(stepAround, std::fabs(a.L[(size_t)i] - a.L[(size_t)i - 1]));
    CHECK(stepAround < stepBefore * 1.25f, "click when bypassing: step %.4f vs %.4f", (double)stepAround, (double)stepBefore);
    // and back on
    Out b = render(off, L, R, sr, 128, &on, 22016);
    float stepB = 0.0f;
    for (int i = 22000; i < 23000; ++i) stepB = std::max(stepB, std::fabs(b.L[(size_t)i] - b.L[(size_t)i - 1]));
    CHECK(stepB < stepBefore * 1.25f, "click when engaging: step %.4f vs %.4f", (double)stepB, (double)stepBefore);
    bool startBypassed = true;
    for (int i = 0; i < 22016; ++i) startBypassed = startBypassed && b.L[(size_t)i] == L[(size_t)i];
    CHECK(startBypassed, "a plugin loaded with Engage off is not bypassed from the first sample");
    std::printf("  engage: off = input bit for bit; largest step at the switch %.4f / %.4f (largest elsewhere %.4f)\n",
                (double)stepAround, (double)stepB, (double)stepBefore);
}

// ---------------------------------------------------------------------------------------------------------------
// 2b. Shape (1.2.0): Triangle and Square change the sound; switching shape mid-play does not click
// ---------------------------------------------------------------------------------------------------------------
static void testShape()
{
    const float sr = 44100.0f;
    const int n = 88200;
    std::vector<float> L(n), R(n);
    for (int i = 0; i < n; ++i) { L[(size_t)i] = 0.5f * std::sin(2.0f * kPiF * 220.0f * (float)i / sr); R[(size_t)i] = L[(size_t)i]; }
    for (int mode = 0; mode < 3; ++mode)
    {
        Settings sine; sine.mode = mode; sine.rateL = 2.0f; sine.rateR = 2.3f; sine.depthL = sine.depthR = 100.0f; sine.mix = 100.0f;
        Out base = render(sine, L, R, sr);
        float stepWorst = 0.0f, stepRef = 0.0f;
        for (int i = 1; i < n; ++i) stepRef = std::max(stepRef, std::fabs(base.L[(size_t)i] - base.L[(size_t)i - 1]));
        for (int shape = 1; shape <= 2; ++shape)
        {
            Settings other = sine; other.shape = shape;
            const double d = diffDb(base, render(other, L, R, sr));
            CHECK(d > -30.0, "mode %d: shape %d hardly changes the sound (%.1f dB)", mode, shape, d);
            float peak = 0.0f;
            Out sw = render(sine, L, R, sr, 128, &other, 44032);
            CHECK(finiteBounded(sw, 4.0f, &peak), "mode %d shape %d: non-finite or peak %.2f", mode, shape, (double)peak);
            float stepOther = 0.0f;
            Out o = render(other, L, R, sr);
            for (int i = 1; i < n; ++i) stepOther = std::max(stepOther, std::fabs(o.L[(size_t)i] - o.L[(size_t)i - 1]));
            for (int i = 44000; i < 46000; ++i) stepWorst = std::max(stepWorst, std::fabs(sw.L[(size_t)i] - sw.L[(size_t)i - 1]));
            CHECK(stepWorst < std::max(stepRef, stepOther) * 1.25f, "mode %d: click switching to shape %d: step %.4f vs %.4f",
                  mode, shape, (double)stepWorst, (double)std::max(stepRef, stepOther));
        }
        if (mode == 1) std::printf("  shape: Triangle / Square differ from Sine; worst step at a switch (Flanger) %.4f, elsewhere %.4f\n",
                                   (double)stepWorst, (double)stepRef);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// 3. Each bend does what it says
// ---------------------------------------------------------------------------------------------------------------
static void testBends()
{
    const float sr = 44100.0f;
    std::vector<float> L, R;
    makeInput(L, R, (int)(sr * 3.0f), sr, 7);
    Settings base;
    base.bend = true;
    const Out ref = render(base, L, R);

    struct One { const char* name; float Settings::*field; int mode; };
    const One ones[] = { { "Starve", &Settings::starve, swayz::kFlanger }, { "Drunk", &Settings::drunk, swayz::kChorus },
                         { "Jet Lock", &Settings::jet, swayz::kFlanger }, { "Clk Bleed", &Settings::bleed, swayz::kFlanger },
                         { "Neg FB", &Settings::negfb, swayz::kFlanger }, { "Leak", &Settings::leak, swayz::kChorus } };
    for (const One& o : ones)
    {
        Settings a = base, b = base;
        a.mode = b.mode = o.mode;
        b.*(o.field) = 100.0f;
        const Out ra = render(a, L, R), rb = render(b, L, R);
        const double d = diffDb(ra, rb);
        CHECK(d > -30.0, "%s at 100 %% hardly changes the sound (%.1f dB)", o.name, d);
        float peak = 0.0f;
        CHECK(finiteBounded(rb, 4.0f, &peak), "%s at 100 %%: non-finite or peak %.2f", o.name, (double)peak);
        std::printf("  %-9s at 100 %%: output differs from Bend-on-zero by %+.1f dB (peak %.2f)\n", o.name, d, (double)peak);
    }

    // Stages: 4 / 12 vs 6 in Phaser mode
    for (int st : { 0, 2 })
    {
        Settings a = base, b = base;
        a.mode = b.mode = swayz::kPhaser;
        b.stages = st;
        const double d = diffDb(render(a, L, R), render(b, L, R));
        CHECK(d > -30.0, "Stages %d hardly changes the Phaser (%.1f dB)", st == 0 ? 4 : 12, d);
    }

    // Leak darkens the wet path (Flanger, 100 % wet, no feedback, noise in)
    {
        std::vector<float> nL((size_t)sr), nR((size_t)sr);
        std::mt19937 rng(3);
        std::uniform_real_distribution<float> u(-0.3f, 0.3f);
        for (size_t i = 0; i < nL.size(); ++i) { nL[i] = u(rng); nR[i] = u(rng); }
        Settings a = base;
        a.mode = swayz::kFlanger; a.mix = 100.0f; a.feedback = 0.0f;
        Settings b = a;
        b.leak = 100.0f;
        const double ba = brightness(render(a, nL, nR).L, 4410), bb = brightness(render(b, nL, nR).L, 4410);
        CHECK(bb < ba * 0.5, "Leak does not darken: %.3f -> %.3f", ba, bb);
        std::printf("  Leak 100 %%: wet brightness %.3f -> %.3f\n", ba, bb);
    }

    // Clk Bleed: a pure 300 Hz sine through 100 % wet picks up aliasing images (energy off 300 Hz)
    {
        const int n = (int)sr;
        std::vector<float> sL((size_t)n), sR((size_t)n);
        for (int i = 0; i < n; ++i) sL[(size_t)i] = sR[(size_t)i] = 0.4f * std::sin(2.0f * kPiF * 300.0f * (float)i / sr);
        Settings a = base;
        a.mode = swayz::kChorus; a.mix = 100.0f; a.feedback = 0.0f; a.depthL = a.depthR = 0.0f;
        Settings b = a;
        b.bleed = 70.0f;
        auto offTone = [&](const std::vector<float>& v) {
            double c = 0, s2 = 0, all = 0;
            for (int i = 4410; i < n; ++i)
            {
                const double ph = 2.0 * 3.141592653589793 * 300.0 * i / sr;
                c += v[(size_t)i] * std::cos(ph); s2 += v[(size_t)i] * std::sin(ph); all += (double)v[(size_t)i] * v[(size_t)i];
            }
            const double m = n - 4410;
            const double tone = 2.0 * (c * c + s2 * s2) / m;   // energy in the 300 Hz component
            return (all - tone) / (all + 1e-30);
        };
        const double ra = offTone(render(a, sL, sR).L), rb = offTone(render(b, sL, sR).L);
        CHECK(rb > ra * 20.0 && rb > 0.01, "Clk Bleed adds no aliasing: off-tone energy %.5f -> %.5f", ra, rb);
        std::printf("  Clk Bleed 70 %%: energy off the 300 Hz tone %.5f -> %.4f\n", ra, rb);
    }

    // Neg FB: the first fed-back echo of an impulse flips sign (Flanger, depth 0, 100 % wet)
    {
        const int n = 4096;
        std::vector<float> iL((size_t)n, 0.0f), iR((size_t)n, 0.0f);
        iL[100] = iR[100] = 0.5f;
        Settings a = base;
        a.mode = swayz::kFlanger; a.mix = 100.0f; a.feedback = 80.0f; a.depthL = a.depthR = 0.0f; a.link = true;
        Settings b = a;
        b.negfb = 100.0f;
        // fixed delay at depth 0: u = 0.5 -> 0.25 + 7.75 * 0.25 = 2.1875 ms
        const int d = (int)std::lround(2.1875e-3 * sr);
        auto echo2 = [&](const Out& o) {
            float best = 0.0f;
            for (int i = 100 + 2 * d - 3; i <= 100 + 2 * d + 3; ++i) if (std::fabs(o.L[(size_t)i]) > std::fabs(best)) best = o.L[(size_t)i];
            return best;
        };
        const float ea = echo2(render(a, iL, iR)), eb = echo2(render(b, iL, iR));
        CHECK(ea > 0.01f && eb < -0.01f, "Neg FB does not invert the feedback: second echo %.3f -> %.3f", (double)ea, (double)eb);
        std::printf("  Neg FB 100 %%: second echo of an impulse %+.3f -> %+.3f\n", (double)ea, (double)eb);
    }

    // Starve: a loud input slows the sweep (fewer zero crossings of the delay sweep): compare wet against a slow LFO
    {
        const int n = (int)(sr * 4.0f);
        std::vector<float> nL((size_t)n), nR((size_t)n);
        std::mt19937 rng(5);
        std::uniform_real_distribution<float> u(-0.5f, 0.5f);
        for (int i = 0; i < n; ++i) { nL[(size_t)i] = u(rng); nR[(size_t)i] = u(rng); }
        Settings a = base;
        a.mode = swayz::kFlanger; a.rateL = a.rateR = 2.0f; a.link = true; a.feedback = 60.0f;
        Settings b = a;
        b.starve = 100.0f;
        const Out ra = render(a, nL, nR), rb = render(b, nL, nR);
        CHECK(rms(rb.L, 4410) < rms(ra.L, 4410), "Starve does not sag the level (%.3f vs %.3f)", rms(rb.L, 4410), rms(ra.L, 4410));
    }
}

// ---------------------------------------------------------------------------------------------------------------
// 4. Extremes, automation, non-finite input, other sample rates
// ---------------------------------------------------------------------------------------------------------------
static void testStability()
{
    const float sr = 44100.0f;
    std::vector<float> L, R;
    makeInput(L, R, (int)(sr * 2.0f), sr, 11);
    for (float& x : L) x *= 3.0f;   // +10 dB hot
    for (float& x : R) x *= 3.0f;
    float worst = 0.0f;
    bool allFinite = true;
    for (int mode = 0; mode < 3; ++mode)
        for (int st = 0; st < 3; ++st)
            for (int bent = 0; bent < 2; ++bent)
            {
                Settings s;
                s.mode = mode; s.stages = st; s.bend = bent != 0;
                s.feedback = 100.0f; s.mix = 100.0f; s.outputDb = 12.0f; s.rateL = 10.0f; s.rateR = 0.02f;
                s.depthL = s.depthR = 100.0f;
                if (bent) { s.starve = s.drunk = s.jet = s.bleed = s.negfb = s.leak = 100.0f; }
                float peak = 0.0f;
                const Out o = render(s, L, R, sr, 64);
                allFinite = finiteBounded(o, 1.0e9f, &peak) && allFinite;
                worst = std::max(worst, peak);
            }
    CHECK(allFinite, "non-finite output at the extremes");
    CHECK(worst < 16.0f, "peak %.2f at the extremes (+10 dB input, +12 dB output)", (double)worst);
    std::printf("  extremes (every mode x stages, feedback / mix / bends 100 %%, +10 dB in, +12 dB out): peak %.2f, finite\n",
                (double)worst);

    // random automation of everything, block sizes 1..512, 20 s
    {
        auto e = std::make_unique<Engine>();
        e->prepare(sr);
        Settings s;
        e->reset(s);
        std::mt19937 rng(99);
        std::uniform_real_distribution<float> u(0.0f, 1.0f);
        std::vector<float> a(512), b(512);
        bool ok = true;
        float peak = 0.0f;
        for (int k = 0, done = 0; done < (int)(sr * 20.0f); ++k)
        {
            const int n = 1 + (int)(rng() % 512);
            if (k % 7 == 0)
            {
                s.mode = (int)(rng() % 3); s.link = rng() % 2; s.engage = rng() % 4 != 0; s.bend = rng() % 2;
                s.rateL = 0.02f * std::pow(500.0f, u(rng)); s.rateR = 0.02f * std::pow(500.0f, u(rng));
                s.depthL = 100 * u(rng); s.depthR = 100 * u(rng); s.feedback = 100 * u(rng); s.mix = 100 * u(rng);
                s.outputDb = -12 + 24 * u(rng); s.starve = 100 * u(rng); s.drunk = 100 * u(rng); s.jet = 100 * u(rng);
                s.bleed = 100 * u(rng); s.negfb = 100 * u(rng); s.leak = 100 * u(rng); s.stages = (int)(rng() % 3);
            }
            if (k % 97 == 0) e->reset(s);
            for (int i = 0; i < n; ++i) { a[(size_t)i] = 0.5f * std::sin(0.01f * (float)(done + i)) + 0.2f * (u(rng) - 0.5f); b[(size_t)i] = a[(size_t)i]; }
            e->process(a.data(), b.data(), a.data(), b.data(), n, s);
            for (int i = 0; i < n; ++i)
            {
                ok = ok && std::isfinite(a[(size_t)i]) && std::isfinite(b[(size_t)i]);
                peak = std::max(peak, std::fabs(a[(size_t)i]));
            }
            done += n;
        }
        CHECK(ok && peak < 8.0f, "random automation: finite %d, peak %.2f", ok, (double)peak);
    }

    // non-finite input: becomes silence, the loop never holds a NaN
    {
        auto e = std::make_unique<Engine>();
        e->prepare(sr);
        Settings s;
        s.feedback = 90.0f;
        s.bend = true; s.leak = 50.0f; s.bleed = 50.0f;
        e->reset(s);
        std::vector<float> a(256), b(256);
        bool ok = true;
        for (int k = 0; k < 400; ++k)
        {
            for (int i = 0; i < 256; ++i) { a[(size_t)i] = 0.3f * std::sin(0.05f * (float)(k * 256 + i)); b[(size_t)i] = a[(size_t)i]; }
            if (k == 100) { a[10] = std::nanf(""); b[20] = INFINITY; a[30] = -INFINITY; }
            if (k == 101) for (int i = 0; i < 256; ++i) a[(size_t)i] = std::nanf("");
            e->process(a.data(), b.data(), a.data(), b.data(), 256, s);
            for (int i = 0; i < 256; ++i) ok = ok && std::isfinite(a[(size_t)i]) && std::isfinite(b[(size_t)i]);
        }
        CHECK(ok, "NaN / inf input leaks into the output");
        CHECK(e->heals() == 0, "the state went non-finite %d time(s) (input sanitising should prevent it)", e->heals());
    }

    // other sample rates (the MPC runs at 44.1 kHz; hosts and tests may not)
    for (float rate : { 22050.0f, 48000.0f, 96000.0f, 192000.0f, 384000.0f, 4000.0f, std::nanf("") })
    {
        auto e = std::make_unique<Engine>();
        e->prepare(rate);
        Settings s;
        s.mode = swayz::kChorus; s.depthL = s.depthR = 100.0f; s.feedback = 100.0f; s.rateL = 0.02f;
        e->reset(s);
        std::vector<float> a(512), b(512);
        bool ok = true;
        for (int k = 0; k < 400; ++k)
        {
            for (int i = 0; i < 512; ++i) { a[(size_t)i] = 0.3f * std::sin(0.02f * (float)(k * 512 + i)); b[(size_t)i] = a[(size_t)i]; }
            e->process(a.data(), b.data(), a.data(), b.data(), 512, s);
            for (int i = 0; i < 512; ++i) ok = ok && std::isfinite(a[(size_t)i]) && std::fabs(a[(size_t)i]) < 4.0f;
        }
        CHECK(ok, "bad output at sample rate %.0f (engine uses %.0f)", (double)rate, (double)e->sampleRate());
    }
}

// ---------------------------------------------------------------------------------------------------------------
// 5. The tail fits in tailSamples (worst cases: full feedback, 100 % wet)
// ---------------------------------------------------------------------------------------------------------------
static void testTail()
{
    const float sr = 44100.0f;
    int worst = 0;
    for (int mode = 0; mode < 3; ++mode)
        for (int bent = 0; bent < 2; ++bent)
        {
            Settings s;
            s.mode = mode; s.feedback = 100.0f; s.mix = 100.0f; s.outputDb = 12.0f; s.depthL = s.depthR = 0.0f;
            s.bend = bent != 0; s.negfb = bent ? 100.0f : 0.0f; s.stages = 2;
            const int n = (int)sr * 5;
            std::vector<float> L((size_t)n, 0.0f), R((size_t)n, 0.0f);
            std::mt19937 rng(1);
            std::uniform_real_distribution<float> u(-0.9f, 0.9f);
            for (int i = 0; i < (int)sr; ++i) { L[(size_t)i] = u(rng); R[(size_t)i] = u(rng); }
            const Out o = render(s, L, R, sr);
            int last = (int)sr;
            for (int i = (int)sr; i < n; ++i) if (std::fabs(o.L[(size_t)i]) > 3.2e-5f || std::fabs(o.R[(size_t)i]) > 3.2e-5f) last = i;
            worst = std::max(worst, last - (int)sr);
        }
    CHECK(worst < kTailSamples, "ring-out to -90 dBFS takes %d samples, tailSamples is %d", worst, kTailSamples);
    std::printf("  tail: worst ring-out to -90 dBFS %d samples (%.2f s), tailSamples %d\n", worst, worst / 44100.0, kTailSamples);
}

// ---------------------------------------------------------------------------------------------------------------
// 6. CPU
// ---------------------------------------------------------------------------------------------------------------
static void testCpu()
{
    const float sr = 44100.0f;
    const int secs = 30;
    for (int bent = 0; bent < 2; ++bent)
    {
        double worstX = 1e9;
        for (int mode = 0; mode < 3; ++mode)
        {
            auto e = std::make_unique<Engine>();
            e->prepare(sr);
            Settings s;
            s.mode = mode; s.stages = 2;
            if (bent) { s.bend = true; s.starve = s.drunk = s.jet = s.bleed = s.negfb = s.leak = 50.0f; }
            e->reset(s);
            std::vector<float> a(128), b(128);
            for (int i = 0; i < 128; ++i) { a[(size_t)i] = 0.1f * (float)(i % 13); b[(size_t)i] = a[(size_t)i]; }
            const auto t0 = std::chrono::steady_clock::now();
            for (int k = 0; k < (int)(sr * secs / 128); ++k) e->process(a.data(), b.data(), a.data(), b.data(), 128, s);
            const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            worstX = std::min(worstX, secs / dt);
        }
        std::printf("  CPU (%s, slowest mode%s): %.0fx real time on this machine (%.3f %% of a core)\n", bent ? "Bend on, every bend 50 %" : "stock",
                    bent ? ", 12 stages" : "", worstX, 100.0 / worstX);
    }
}

int main()
{
    std::printf("Swayz DSP tests\n");
    testBitIdentical();
    testEngage();
    testShape();
    testBends();
    testStability();
    testTail();
    testCpu();
    if (fails) { std::printf("dsp_test: %d of %d checks FAILED\n", fails, checks); return 1; }
    std::printf("dsp_test: all %d checks passed\n", checks);
    return 0;
}
