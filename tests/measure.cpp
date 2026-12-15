// measure.cpp - loads the native build of Swayz like a host would and measures what it does.
//
// SPDX-License-Identifier: MIT
//
// Build and run from the SDK root (macOS / Linux; add -ldl on Linux):
//   c++ -std=c++17 -O2 -Iframework plugins/Swayz/tests/measure.cpp -o plugins/Swayz/build/measure
//   plugins/Swayz/build/measure plugins/Swayz/build/native/swayz.dylib [plugins/Swayz/docs/demo-audio]
//
// Checks: notch positions of each mode (static response), stereo vs linked behaviour,
// chorus pitch wobble, clicks on Mode / Link / knob jumps, worst-case level at full
// feedback, every program's level (the "Bent: ..." ones too), CPU. With a demo folder it also
// renders every program to a WAV file. Sections A-E run with Engage on and Bend off (the defaults),
// i.e. the stock 1.0.0 sound.

#include "mpc_vst2_abi.h"

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

static const double kSr = 44100.0;
static const double kPiD = 3.14159265358979323846;

enum { pOutput, pMode, pRateL, pDepthL, pRateR, pDepthR, pLink, pFeedback, pMix };

static VstIntPtr hostCallback(AEffect*, VstInt32 opcode, VstInt32, VstIntPtr, void*, float)
{
    return opcode == 1 /* audioMasterVersion */ ? 2400 : 0;
}

struct Host
{
    AEffect* fx = nullptr;

    bool load(const char* path)
    {
        void* lib = dlopen(path, RTLD_NOW);
        if (!lib) { std::printf("cannot open %s: %s\n", path, dlerror()); return false; }
        typedef AEffect* (*Entry)(audioMasterCallback);
        Entry entry = (Entry)dlsym(lib, "VSTPluginMain");
        if (!entry) { std::printf("no VSTPluginMain\n"); return false; }
        fx = entry(hostCallback);
        if (!fx || fx->magic != kEffectMagic) { std::printf("bad effect\n"); return false; }
        fx->dispatcher(fx, effOpen, 0, 0, nullptr, 0.0f);
        fx->dispatcher(fx, effSetSampleRate, 0, 0, nullptr, (float)kSr);
        fx->dispatcher(fx, effSetBlockSize, 0, 128, nullptr, 0.0f);
        return true;
    }
    // Plain values -> the 0..1 the host sends.
    void output(float db)    { fx->setParameter(fx, pOutput, (db + 12.0f) / 24.0f); }
    void mode(int m)         { fx->setParameter(fx, pMode, (float)m / 2.0f); }
    static float rateNorm(float hz) { return std::log(hz / 0.02f) / std::log(10.0f / 0.02f); }
    void rateL(float hz)     { fx->setParameter(fx, pRateL, rateNorm(hz)); }
    void rateR(float hz)     { fx->setParameter(fx, pRateR, rateNorm(hz)); }
    void depthL(float pc)    { fx->setParameter(fx, pDepthL, pc / 100.0f); }
    void depthR(float pc)    { fx->setParameter(fx, pDepthR, pc / 100.0f); }
    void link(bool on)       { fx->setParameter(fx, pLink, on ? 1.0f : 0.0f); }
    void feedback(float pc)  { fx->setParameter(fx, pFeedback, pc / 100.0f); }
    void mix(float pc)       { fx->setParameter(fx, pMix, pc / 100.0f); }
    void set(int m, float rl, float dl, float rr, float dr, bool lk, float fb, float mx, float out = 0.0f)
    { output(out); mode(m); rateL(rl); depthL(dl); rateR(rr); depthR(dr); link(lk); feedback(fb); mix(mx); }
    void program(int i)      { fx->dispatcher(fx, effSetProgram, 0, i, nullptr, 0.0f); }
    // Suspend + resume: the plugin clears its memory and jumps to the current values.
    void restart()
    {
        fx->dispatcher(fx, effMainsChanged, 0, 0, nullptr, 0.0f);
        fx->dispatcher(fx, effMainsChanged, 0, 1, nullptr, 0.0f);
    }
    // In place, like the MPC. `between(frame)` is called before every block.
    template <typename F>
    void run(std::vector<float>& l, std::vector<float>& r, int block, F between)
    {
        const int n = (int)l.size();
        for (int pos = 0; pos < n; pos += block)
        {
            between(pos);
            const int frames = n - pos < block ? n - pos : block;
            float* io[2] = { l.data() + pos, r.data() + pos };
            fx->processReplacing(fx, io, io, frames);
        }
    }
    void run(std::vector<float>& l, std::vector<float>& r, int block = 128) { run(l, r, block, [](int) {}); }
};

// ---- signals -------------------------------------------------------------------------
static uint32_t g_seed = 22222;
static float noise() { g_seed = g_seed * 1664525u + 1013904223u; return (float)((int32_t)g_seed) / 2147483648.0f; }

static std::vector<float> sine(double hz, double seconds, float amp)
{
    std::vector<float> v((size_t)(seconds * kSr));
    for (size_t i = 0; i < v.size(); ++i) v[i] = amp * (float)std::sin(2.0 * kPiD * hz * (double)i / kSr);
    return v;
}
static std::vector<float> whiteNoise(double seconds, float amp)
{
    std::vector<float> v((size_t)(seconds * kSr));
    for (float& x : v) x = amp * noise();
    return v;
}

// ---- analysis ------------------------------------------------------------------------
static void fft(std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> wl = std::polar(1.0, -2.0 * kPiD / (double)len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1.0;
            for (size_t k = 0; k < len / 2; ++k)
            {
                const std::complex<double> u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl;
            }
        }
    }
}

// Magnitude response in dB from an impulse response, and the notches (local minima under -12 dB).
static std::vector<double> notches(const std::vector<float>& ir, double fromHz, double toHz, double* peakDb = nullptr)
{
    const size_t n = 65536;
    std::vector<std::complex<double>> a(n);
    for (size_t i = 0; i < n && i < ir.size(); ++i) a[i] = ir[i];
    fft(a);
    std::vector<double> db(n / 2);
    for (size_t i = 0; i < n / 2; ++i) db[i] = 20.0 * std::log10(std::abs(a[i]) + 1e-12);
    std::vector<double> out;
    double peak = -200.0;
    for (size_t i = 2; i + 2 < n / 2; ++i)
    {
        const double hz = (double)i * kSr / (double)n;
        if (hz < fromHz || hz > toHz) continue;
        if (db[i] > peak) peak = db[i];
        if (db[i] < -12.0 && db[i] < db[i - 1] && db[i] <= db[i + 1]) out.push_back(hz);
    }
    if (peakDb) *peakDb = peak;
    return out;
}

static double maxSecondDiff(const std::vector<float>& v, size_t from = 2)
{
    double m = 0.0;
    for (size_t i = from; i < v.size(); ++i)
    {
        const double d = std::fabs((double)v[i] - 2.0 * v[i - 1] + v[i - 2]);
        if (d > m) m = d;
    }
    return m;
}
static double peakOf(const std::vector<float>& v) { double m = 0; for (float x : v) if (std::fabs(x) > m) m = std::fabs(x); return m; }
static double rmsOf(const std::vector<float>& v) { double s = 0; for (float x : v) s += (double)x * x; return std::sqrt(s / (double)v.size()); }
static bool finite(const std::vector<float>& v) { for (float x : v) if (!std::isfinite(x)) return false; return true; }
static double toDb(double x) { return 20.0 * std::log10(x + 1e-12); }

// Lowest and highest frequency of a (near) sine, from interpolated upward zero crossings.
static void pitchRange(const std::vector<float>& v, size_t from, double& loHz, double& hiHz)
{
    loHz = 1e9; hiHz = 0.0;
    double last = -1.0;
    for (size_t i = from + 1; i < v.size(); ++i)
        if (v[i - 1] < 0.0f && v[i] >= 0.0f)
        {
            const double t = (double)(i - 1) + (double)(-v[i - 1]) / ((double)v[i] - v[i - 1]);
            if (last >= 0.0) { const double hz = kSr / (t - last); if (hz < loHz) loHz = hz; if (hz > hiHz) hiHz = hz; }
            last = t;
        }
}

static void writeWav(const std::string& path, const std::vector<float>& l, const std::vector<float>& r)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::printf("cannot write %s\n", path.c_str()); return; }
    const uint32_t n = (uint32_t)l.size(), bytes = n * 4;
    auto u32 = [f](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [f](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32((uint32_t)kSr); u32((uint32_t)kSr * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; ++i)
    {
        const float s[2] = { l[i], r[i] };
        for (float x : s) { x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x); u16((uint16_t)(int16_t)std::lrint(x * 32767.0f)); }
    }
    std::fclose(f);
}

// A plain test phrase: four sustained saw chords through a soft lowpass, plus a hi-hat tick.
static void phrase(std::vector<float>& l, std::vector<float>& r, double seconds)
{
    const size_t n = (size_t)(seconds * kSr);
    l.assign(n, 0.0f); r.assign(n, 0.0f);
    const double chords[4][4] = { {110.0, 164.81, 220.0, 277.18}, {98.0, 146.83, 196.0, 246.94},
                                  {87.31, 130.81, 174.61, 220.0}, {98.0, 146.83, 196.0, 293.66} };
    double phase[4] = {0, 0.3, 0.6, 0.1}, lp = 0.0, hatEnv = 0.0, hatLp = 0.0;
    const double chordLen = seconds / 4.0;
    for (size_t i = 0; i < n; ++i)
    {
        const double t = (double)i / kSr;
        const int c = (int)(t / chordLen) & 3;
        const double tc = t - chordLen * std::floor(t / chordLen);
        const double env = std::fmin(1.0, tc / 0.02) * std::fmin(1.0, (chordLen - tc) / 0.08);
        double s = 0.0;
        for (int v = 0; v < 4; ++v)
        {
            phase[v] += chords[c][v] / kSr; if (phase[v] >= 1.0) phase[v] -= 1.0;
            s += 2.0 * phase[v] - 1.0;
        }
        lp += 0.25 * (s * 0.11 * env - lp);
        if (std::fmod(t, 0.25) < 1.0 / kSr) hatEnv = 1.0;
        hatEnv *= 0.9985;
        const double h = noise(); hatLp += 0.6 * (h - hatLp);
        const double x = lp + (h - hatLp) * hatEnv * 0.10;
        l[i] = r[i] = (float)x;   // mono source: all the width in the result is the effect's
    }
}

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: measure <swayz.dylib> [demo-folder]\n"); return 1; }
    Host h;
    if (!h.load(argv[1])) return 1;
    int fails = 0;
    auto check = [&fails](bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++fails; };
    const char* modeName[3] = { "Phaser", "Flanger", "Chorus" };

    // ---- A: static response (depth 0, no feedback, mix 50 %) --------------------------
    std::printf("\nA. Notches with the sweep parked in the middle (depth 0, feedback 0, mix 50 %%)\n");
    for (int m = 0; m < 3; ++m)
    {
        h.set(m, 0.2f, 0.0f, 0.2f, 0.0f, true, 0.0f, 50.0f);
        h.restart();
        std::vector<float> l(65536, 0.0f), r(65536, 0.0f);
        l[0] = r[0] = 1.0f;
        h.run(l, r);
        double peak = 0.0;
        const std::vector<double> nt = notches(l, 20.0, 12000.0, &peak);
        std::printf("  %-7s %3zu notches under 12 kHz, first:", modeName[m], nt.size());
        for (size_t i = 0; i < nt.size() && i < 4; ++i) std::printf(" %.0f Hz", nt[i]);
        std::printf("  (loudest point %+.1f dB)\n", peak);
        if (m == 0) check(nt.size() == 3 && std::fabs(nt[1] - 866.0) < 15.0, "phaser: 3 notches, middle one at the 866 Hz centre");
        if (m == 1) check(nt.size() > 20 && std::fabs(nt[0] - 228.6) < 4.0 && std::fabs(nt[1] - 685.7) < 6.0, "flanger: comb with notches at 229, 686 Hz ... (2.19 ms)");
        if (m == 2) check(nt.size() > 100 && std::fabs(nt[1] - nt[0] - 71.4) < 2.0, "chorus: 14 ms delay (notches 71 Hz apart)");
    }

    // ---- A2: the same with feedback: notches must stay deep, peaks appear between them --
    std::printf("\nA2. The same with feedback 70 %%: notches stay, resonant peaks appear\n");
    for (int m = 0; m < 2; ++m)
    {
        h.set(m, 0.2f, 0.0f, 0.2f, 0.0f, true, 70.0f, 50.0f);
        h.restart();
        std::vector<float> l(65536, 0.0f), r(65536, 0.0f);
        l[0] = r[0] = 0.25f;   // small, so the soft clip in the loop stays out of it
        h.run(l, r);
        for (float& x : l) x *= 4.0f;
        double peak = 0.0;
        const std::vector<double> nt = notches(l, 20.0, 12000.0, &peak);
        std::printf("  %-7s %3zu notches under 12 kHz, first:", modeName[m], nt.size());
        for (size_t i = 0; i < nt.size() && i < 4; ++i) std::printf(" %.0f Hz", nt[i]);
        std::printf("  (loudest point %+.1f dB)\n", peak);
        if (m == 0) check(nt.size() == 3 && std::fabs(nt[1] - 866.0) < 15.0 && peak > 3.0, "phaser: same 3 notches, with peaks");
        if (m == 1) check(nt.size() > 20 && std::fabs(nt[0] - 228.6) < 4.0 && peak > 3.0, "flanger: same comb, with peaks");
    }

    // ---- B: stereo / link -------------------------------------------------------------
    std::printf("\nB. Mono noise in: the two sides differ when free, match when linked\n");
    for (int m = 0; m < 3; ++m)
    {
        for (int lk = 0; lk < 2; ++lk)
        {
            h.set(m, 0.4f, 80.0f, 0.55f, 60.0f, lk == 1, 40.0f, 50.0f);
            h.restart();
            std::vector<float> l = whiteNoise(2.0, 0.25f), r = l;
            h.run(l, r);
            double diff = 0.0;
            for (size_t i = 0; i < l.size(); ++i) diff = std::fmax(diff, std::fabs((double)l[i] - r[i]));
            std::printf("  %-7s link %-3s max |L-R| = %.5f\n", modeName[m], lk ? "on" : "off", diff);
            check(lk ? diff == 0.0 : diff > 0.05, lk ? "linked: identical sides" : "free: sides differ");
        }
    }

    // ---- C: chorus pitch wobble ------------------------------------------------------
    std::printf("\nC. Chorus pitch wobble on a 1 kHz sine (mix 100 %%)\n");
    {
        const float rates[3] = { 0.3f, 1.0f, 5.5f }, depths[3] = { 60.0f, 100.0f, 40.0f };
        for (int k = 0; k < 3; ++k)
        {
            h.set(2, rates[k], depths[k], rates[k], depths[k], true, 0.0f, 100.0f);
            h.restart();
            std::vector<float> l = sine(1000.0, 8.0, 0.5f), r = l;
            h.run(l, r);
            double lo, hi; pitchRange(l, 4410, lo, hi);
            const double cents = 1200.0 * std::log2(hi / lo) / 2.0;
            const double expect = 1200.0 * std::log2(1.0 + 2.0 * kPiD * rates[k] * 0.006 * depths[k] / 100.0 / (1.0 + rates[k]));
            std::printf("  rate %.1f Hz depth %3.0f %%: +/- %.1f cents (design value %.1f)\n", rates[k], depths[k], cents, expect);
            check(std::fabs(cents - expect) < 0.15 * expect + 1.0, "wobble matches the design");
        }
    }

    // ---- D: clicks --------------------------------------------------------------------
    std::printf("\nD. Clicks: 220 Hz sine, mix 100 %%, controls jumped 4 times a second\n");
    {
        const double clean = 0.5 * std::pow(2.0 * kPiD * 220.0 / kSr, 2.0);   // second difference of the sine itself
        struct Case { const char* name; int kind; } cases[] = {
            {"steady (reference)", 0}, {"Mode switched", 1}, {"Link switched", 2}, {"Depth 0 <-> 100", 3},
            {"Mix 0 <-> 100", 4}, {"Feedback 0 <-> 100", 5}, {"Rate 0.02 <-> 10 Hz", 6}, {"Output -12 <-> +12 dB", 7} };
        for (const Case& c : cases)
        {
            double worst = 0.0;
            for (int m = 0; m < 3; ++m)
            {
                h.set(m, 0.5f, 70.0f, 0.8f, 70.0f, false, 30.0f, 100.0f);
                h.restart();
                std::vector<float> l = sine(220.0, 4.0, 0.5f), r = l;
                int flip = 0;
                h.run(l, r, 128, [&](int pos) {
                    if (pos == 0 || (pos / 128) % 86 != 0) return;   // every ~0.25 s
                    ++flip;
                    switch (c.kind) {
                        case 1: h.mode((m + flip) % 3); break;
                        case 2: h.link(flip & 1); break;
                        case 3: h.depthL(flip & 1 ? 100.0f : 0.0f); h.depthR(flip & 1 ? 0.0f : 100.0f); break;
                        case 4: h.mix(flip & 1 ? 0.0f : 100.0f); break;
                        case 5: h.feedback(flip & 1 ? 100.0f : 0.0f); break;
                        case 6: h.rateL(flip & 1 ? 10.0f : 0.02f); h.rateR(flip & 1 ? 0.02f : 10.0f); break;
                        case 7: h.output(flip & 1 ? 12.0f : -12.0f); break;
                    } });
                worst = std::fmax(worst, std::fmax(maxSecondDiff(l, 4410), maxSecondDiff(r, 4410)));
            }
            std::printf("  %-22s roughness %.5f  (%.0fx a clean sine)\n", c.name, worst, worst / clean);
            if (c.kind != 0) check(worst < 0.02, "no click (a hard click would be 0.1 or more)");
        }
    }

    // ---- E: worst-case level ---------------------------------------------------------
    std::printf("\nE. Full-scale noise, feedback 100 %%, depth 100 %%, mix 50 %% and 100 %%\n");
    for (int m = 0; m < 3; ++m)
        for (float rate : { 0.02f, 10.0f })
            for (float mx : { 50.0f, 100.0f })
            {
                h.set(m, rate, 100.0f, rate * 1.3f > 10.0f ? 10.0f : rate * 1.3f, 100.0f, false, 100.0f, mx);
                h.restart();
                std::vector<float> l = whiteNoise(4.0, 1.0f), r = whiteNoise(4.0, 1.0f);
                const double inRms = rmsOf(l);
                h.run(l, r);
                std::printf("  %-7s rate %5.2f Hz mix %3.0f %%: peak %+5.1f dBFS, level %+5.1f dB vs input\n",
                            modeName[m], rate, mx, toDb(std::fmax(peakOf(l), peakOf(r))), toDb(rmsOf(l) / inRms));
                check(finite(l) && finite(r) && peakOf(l) < 4.0 && peakOf(r) < 4.0, "bounded");
            }

    // ---- F: presets: level against the dry phrase -----------------------------------
    std::printf("\nF. Presets on the test phrase (dry level %s)\n", "= 0 dB");
    {
        std::vector<float> dl, dr; phrase(dl, dr, 8.0);
        const double dryRms = rmsOf(dl);
        std::string demo = argc > 2 ? argv[2] : "";
        if (!demo.empty()) writeWav(demo + "/00 Dry.wav", dl, dr);
        char name[64];
        for (int p = 0; p < h.fx->numPrograms; ++p)
        {
            h.program(p);
            h.restart();
            h.fx->dispatcher(h.fx, effGetProgramNameIndexed, p, 0, name, 0.0f);
            std::vector<float> l = dl, r = dr;
            h.run(l, r);
            double side = 0.0, mid = 0.0;
            for (size_t i = 0; i < l.size(); ++i) { side += std::pow(0.5 * (l[i] - r[i]), 2.0); mid += std::pow(0.5 * (l[i] + r[i]), 2.0); }
            std::printf("  %2d %-20s level %+5.1f dB, peak %+5.1f dBFS, width (side/mid) %5.1f dB\n", p, name,
                        toDb(0.5 * (rmsOf(l) + rmsOf(r)) / dryRms), toDb(std::fmax(peakOf(l), peakOf(r))),
                        side > 0.0 ? 10.0 * std::log10(side / mid) : -120.0);
            check(finite(l) && peakOf(l) < 1.0 && peakOf(r) < 1.0, "no clipping");
            if (!demo.empty())
            {
                std::string clean(name);                       // "Bent: X" -> "Bent - X" (no ':' in file names)
                for (size_t i = clean.find(':'); i != std::string::npos; i = clean.find(':')) clean.replace(i, 1, " -");
                char file[128]; std::snprintf(file, sizeof(file), "/%02d %s.wav", p + 1, clean.c_str());
                writeWav(demo + file, l, r);
            }
        }
        if (!demo.empty()) std::printf("  wrote %d WAV files to %s\n", h.fx->numPrograms + 1, demo.c_str());
    }

    // ---- G: CPU ----------------------------------------------------------------------
    std::printf("\nG. CPU on this computer (the MPC is 10-40x slower)\n");
    h.program(0);   // back to the defaults (the last program above has Bend on)
    for (int m = 0; m < 3; ++m)
    {
        h.set(m, 1.0f, 100.0f, 1.3f, 100.0f, false, 60.0f, 50.0f);
        h.restart();
        std::vector<float> l = whiteNoise(30.0, 0.3f), r = l;
        const auto t0 = std::chrono::steady_clock::now();
        h.run(l, r);
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  %-7s %.3f %% of one core\n", modeName[m], 100.0 * sec / 30.0);
    }

    std::printf("\n%s (%d failed)\n", fails == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED", fails);
    return fails == 0 ? 0 : 1;
}
