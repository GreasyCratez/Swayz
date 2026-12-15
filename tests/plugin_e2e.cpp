// End-to-end check of the REAL Swayz library, driven through the VST2 interface the way the MPC drives it.
//
// SPDX-License-Identifier: MIT
//
// 1.1.0 is about not crashing the MPC (docs/DESIGN.md, "Crash hardening (1.1.0)"), so most of this checks the
// plugin's behaviour around the host:
//   * identity: uid G4NC, 19 parameters in the 1.0.0 order + the appended ones, 16 programs, no MIDI;
//   * the plugin never calls the host from process() (no audioMasterAutomate, no MIDI out) and starts no threads;
//   * the footswitch: Engage off passes the input through bit for bit; defaults: Engage on, Bend off, bends 0;
//   * state: a chunk round trip restores every parameter; a 1.0.0 project chunk (9 parameters) loads into a fresh
//     instance with Engage on and Bend off; garbage chunks are refused without a crash;
//   * every program, every mode x stages with every bend at 100 %, block sizes 1-512, rates 22.05-192 kHz: finite;
//   * STRESS: audio on one thread while another thread does what the MPC's UI thread may do at any time:
//     suspend/resume (effMainsChanged), sample rate and block size changes, random parameter writes, program
//     changes, state save/load (also 1.0.0 chunks), parameter display strings. Output must stay finite and bounded.
//   * optional, with a second library: bit-identical output to Sway 1.0.0 through the whole host path (same
//     parameter writes, programs 0-7, suspend/resume, block sizes), Engage on and Bend off.
//
// Build and run (macOS: drop -ldl; tools/check_sanitizers.sh does this under ASan/UBSan and TSan):
//   c++ -std=c++17 -O2 -I<sdk>/framework tests/plugin_e2e.cpp -ldl -lpthread -o plugin_e2e
//   ./plugin_e2e build/native/swayz.dylib [sway-1.0.0.dylib]

#include "mpc_vst2_abi.h"

#include <dlfcn.h>
#if defined(__APPLE__)
#include <mach/mach.h>
#else
#include <dirent.h>
#endif

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

enum
{
    kOutput = 0, kMode, kRateL, kDepthL, kRateR, kDepthR, kLink, kFeedback, kMix,
    kEngage, kStarve, kDrunk, kJet, kBleed, kNegFb, kLeak, kStages, kBend, kShape, kNumParams
};
const char* const kIds[kNumParams] = { "out", "mode", "rate_l", "depth_l", "rate_r", "depth_r", "link", "feedback", "mix",
                                       "engage", "b_starve", "b_drunk", "b_jet", "b_bleed", "b_negfb", "b_leak", "b_stages",
                                       "b_bend", "shape" };
const int kNumPrograms = 16;
const int kMaxBlock = 512;

std::atomic<int> hostAutomate{ 0 }, hostMidiOut{ 0 }, hostOther{ 0 };

VstIntPtr hostCallback(AEffect*, VstInt32 op, VstInt32, VstIntPtr, void*, float)
{
    if (op == audioMasterAutomate) ++hostAutomate;
    else if (op == audioMasterProcessEvents) ++hostMidiOut;
    else if (op != audioMasterVersion && op != audioMasterGetTime) ++hostOther;
    return op == audioMasterVersion ? 2400 : 0;
}

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

// Threads in this process (-1 = cannot tell on this system).
int threadCount()
{
#if defined(__APPLE__)
    thread_act_array_t list = nullptr;
    mach_msg_type_number_t n = 0;
    if (task_threads(mach_task_self(), &list, &n) != KERN_SUCCESS) return -1;
    for (mach_msg_type_number_t i = 0; i < n; ++i) mach_port_deallocate(mach_task_self(), list[i]);
    vm_deallocate(mach_task_self(), (vm_address_t)list, sizeof(thread_t) * n);
    return (int)n;
#else
    DIR* d = opendir("/proc/self/task");
    if (!d) return -1;
    int n = 0;
    while (dirent* e = readdir(d)) if (e->d_name[0] != '.') ++n;
    closedir(d);
    return n;
#endif
}

struct Signal
{
    uint32_t seed = 12345;
    double phase = 0.0;
    float next()
    {
        seed = seed * 1664525u + 1013904223u;
        phase += 0.0123;
        if (phase > 6.283185307179586) phase -= 6.283185307179586;
        return 0.35f * (float)std::sin(phase) + 0.08f * (float)((int32_t)seed) / 2147483648.0f;
    }
};

struct Inst
{
    AEffect* e = nullptr;
    std::vector<float> L = std::vector<float>(kMaxBlock), R = std::vector<float>(kMaxBlock);
    Signal sig;
    explicit Inst(void* lib, float rate = 44100.0f, int block = 128)
    {
        typedef AEffect* (*Entry)(audioMasterCallback);
        e = ((Entry)dlsym(lib, "VSTPluginMain"))(hostCallback);
        e->dispatcher(e, effOpen, 0, 0, nullptr, 0.0f);
        e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, rate);
        e->dispatcher(e, effSetBlockSize, 0, block, nullptr, 0.0f);
        e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0.0f);
        e->dispatcher(e, effStartProcess, 0, 0, nullptr, 0.0f);
    }
    ~Inst()
    {
        e->dispatcher(e, effStopProcess, 0, 0, nullptr, 0.0f);
        e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0.0f);
        e->dispatcher(e, effClose, 0, 0, nullptr, 0.0f);
    }
    // One in-place block of the test signal; false if the output is non-finite or out of bounds.
    bool block(int frames = 128)
    {
        for (int i = 0; i < frames; ++i) { L[(size_t)i] = sig.next(); R[(size_t)i] = 0.8f * L[(size_t)i]; }
        float* io[2] = { L.data(), R.data() };
        e->processReplacing(e, io, io, frames);
        bool ok = true;
        for (int i = 0; i < frames; ++i)
            ok = ok && std::isfinite(L[(size_t)i]) && std::isfinite(R[(size_t)i]) && std::fabs(L[(size_t)i]) < 16.0f && std::fabs(R[(size_t)i]) < 16.0f;
        return ok;
    }
    bool blocks(int n, int frames = 128) { bool ok = true; for (int b = 0; b < n; ++b) ok = block(frames) && ok; return ok; }
    void set(int i, float norm) { e->setParameter(e, i, norm); }
    float get(int i) { return e->getParameter(e, i); }
    void program(int p) { e->dispatcher(e, effSetProgram, 0, p, nullptr, 0.0f); }
    void suspendResume()
    {
        e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0.0f);
        e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0.0f);
    }
    std::vector<char> chunk()
    {
        void* data = nullptr;
        const VstIntPtr n = e->dispatcher(e, effGetChunk, 0, 0, &data, 0.0f);
        return n > 0 && data ? std::vector<char>((char*)data, (char*)data + n) : std::vector<char>();
    }
    bool load(std::vector<char>& c) { return e->dispatcher(e, effSetChunk, 0, (VstIntPtr)c.size(), c.data(), 0.0f) == 1; }
    std::string display(int i)
    {
        char buf[64] = {};
        e->dispatcher(e, effGetParamDisplay, i, 0, buf, 0.0f);
        buf[sizeof(buf) - 1] = 0;
        return buf;
    }
};

void putU32(std::vector<char>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back((char)(x >> (8 * i))); }
void putF32(std::vector<char>& v, float f) { uint32_t x; std::memcpy(&x, &f, 4); putU32(v, x); }

// A Sway 1.0.0 project chunk: the framework's format with the nine 1.0.0 parameters only.
std::vector<char> oldChunk(const float plain[9], const float norm[9])
{
    std::vector<char> c = { 'M', 'P', 'C', 'P' };
    putU32(c, 2);
    putU32(c, 9);
    for (int i = 0; i < 9; ++i)
    {
        c.push_back((char)std::strlen(kIds[i]));
        c.insert(c.end(), kIds[i], kIds[i] + std::strlen(kIds[i]));
        putF32(c, plain[i]);
        putF32(c, norm[i]);
    }
    putU32(c, 0);
    return c;
}

bool same(float a, float b) { return std::fabs(a - b) < 1e-5f; }

// ---- optional: Sway 1.0.0 vs Swayz, bit for bit through the host path ----------------------------------------------
void compareWithOld(void* newLib, void* oldLib)
{
    Inst a(newLib), b(oldLib);
    std::mt19937 rng(99);
    const int sizes[] = { 128, 32, 512, 1, 17, 64, 333, 96 };
    long samples = 0, differ = 0;
    for (int step = 0; step < 1600; ++step)
    {
        if (step % 50 == 0)
        {
            const int what = (int)(rng() % 4);
            if (what == 0) { const int p = (int)(rng() % 8); a.program(p); b.program(p); }
            else if (what == 1) { a.suspendResume(); b.suspendResume(); }
            else
                for (int k = 0; k < 3; ++k)
                {
                    const int i = (int)(rng() % 9);
                    const float v = (float)(rng() % 1001) / 1000.0f;
                    a.set(i, v); b.set(i, v);
                }
        }
        const int n = sizes[(step / 7) % 8];
        a.block(n); b.block(n);
        for (int i = 0; i < n; ++i)
        {
            uint32_t x[4];
            std::memcpy(&x[0], &a.L[(size_t)i], 4); std::memcpy(&x[1], &b.L[(size_t)i], 4);
            std::memcpy(&x[2], &a.R[(size_t)i], 4); std::memcpy(&x[3], &b.R[(size_t)i], 4);
            if (x[0] != x[1] || x[2] != x[3]) ++differ;
        }
        samples += n;
    }
    CHECK(differ == 0, "Swayz (Bend off) differs from Sway 1.0.0 in %ld of %ld samples", differ, samples);
    std::printf("  vs Sway 1.0.0 library: %ld stereo samples, %ld differ (programs 0-7, knob writes, suspend/resume, "
                "block sizes 1-512)\n", samples, differ);
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: plugin_e2e <swayz.dylib|.so> [sway-1.0.0.dylib|.so]\n"); return 2; }
    void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!lib) { std::printf("dlopen: %s\n", dlerror()); return 2; }

    const int threadsBefore = threadCount();
    {
        Inst a(lib);
        // --- identity ---
        CHECK(a.e->magic == kEffectMagic, "magic");
        CHECK(a.e->uniqueID == (('G' << 24) | ('4' << 16) | ('N' << 8) | 'C'), "uid is not G4NC");
        CHECK(a.e->numParams == kNumParams, "numParams %d", a.e->numParams);
        CHECK(a.e->numPrograms == kNumPrograms, "numPrograms %d", a.e->numPrograms);
        CHECK(a.e->numInputs == 2 && a.e->numOutputs == 2, "channels %d/%d", a.e->numInputs, a.e->numOutputs);
        CHECK(a.e->dispatcher(a.e, effCanDo, 0, 0, (void*)"receiveVstMidiEvent", 0.0f) != 1, "asks for MIDI");
        const int t = threadCount();
        CHECK(t < 0 || t == threadsBefore, "the plugin started %d thread(s)", t - threadsBefore);
        char name[64] = {};
        a.e->dispatcher(a.e, effGetEffectName, 0, 0, name, 0.0f);
        CHECK(std::string(name) == "Swayz", "effect name \"%s\"", name);
        for (int p = 0; p < kNumPrograms; ++p)
        {
            char pn[64] = {};
            a.e->dispatcher(a.e, effGetProgramNameIndexed, p, 0, pn, 0.0f);
            CHECK(pn[0] != 0 && (p < 10 || std::strncmp(pn, "Bent: ", 6) == 0), "program %d name \"%s\"", p, pn);
        }

        // --- defaults: the footswitch on, the BENT page off ---
        CHECK(same(a.get(kEngage), 1.0f), "Engage default %.3f", a.get(kEngage));
        CHECK(same(a.get(kBend), 0.0f), "Bend default %.3f", a.get(kBend));
        for (int i = kStarve; i <= kLeak; ++i) CHECK(same(a.get(i), 0.0f), "bend %d default %.3f", i, a.get(i));
        CHECK(same(a.get(kStages), 0.5f), "Stages default %.3f (6 stages)", a.get(kStages));
        CHECK(a.blocks(40), "non-finite output at the defaults");
        CHECK(a.display(kOutput) == "0.0 dB" && a.display(kRateL) == "0.20 Hz" && a.display(kMix) == "50 %",
              "display strings \"%s\" \"%s\" \"%s\"", a.display(kOutput).c_str(), a.display(kRateL).c_str(), a.display(kMix).c_str());

        // --- the footswitch: off = the input bit for bit (after the 10 ms fade) ---
        a.set(kEngage, 0.0f);
        a.blocks(8);
        {
            std::vector<float> inL(128), inR(128);
            Signal copy = a.sig;
            for (int i = 0; i < 128; ++i) { inL[(size_t)i] = copy.next(); inR[(size_t)i] = 0.8f * inL[(size_t)i]; }
            a.block(128);
            CHECK(std::memcmp(inL.data(), a.L.data(), 128 * sizeof(float)) == 0 &&
                  std::memcmp(inR.data(), a.R.data(), 128 * sizeof(float)) == 0, "bypass is not bit-exact");
        }
        a.set(kEngage, 1.0f);
        CHECK(a.blocks(8), "non-finite after re-engaging");

        // --- every program, then every mode x stages with every bend at 100 % ---
        bool ok = true;
        for (int p = 0; p < kNumPrograms; ++p) { a.program(p); ok = a.blocks(60) && ok; }
        CHECK(ok, "non-finite output in a program");
        CHECK(same(a.get(kBend), 1.0f), "the last program (Bent) did not switch Bend on");
        a.program(0);
        CHECK(same(a.get(kBend), 0.0f) && same(a.get(kEngage), 1.0f), "program 0 is not the stock pedal");
        ok = true;
        for (int m = 0; m < 3; ++m)
            for (int s = 0; s < 3; ++s)
            {
                a.set(kMode, m * 0.5f); a.set(kStages, s * 0.5f); a.set(kBend, 1.0f); a.set(kFeedback, 1.0f); a.set(kMix, 1.0f);
                for (int i = kStarve; i <= kLeak; ++i) a.set(i, 1.0f);
                a.set(kRateL, (m + s) % 2 ? 1.0f : 0.0f); a.set(kRateR, 1.0f); a.set(kOutput, 1.0f);
                ok = a.blocks(80) && ok;
            }
        CHECK(ok, "non-finite or unbounded output with every bend at 100 %%");

        // --- block sizes and sample rates the host may use ---
        ok = true;
        for (float rate : { 22050.0f, 44100.0f, 48000.0f, 96000.0f, 192000.0f })
            for (int bs : { 1, 32, 128, 512 })
            {
                a.e->dispatcher(a.e, effMainsChanged, 0, 0, nullptr, 0.0f);
                a.e->dispatcher(a.e, effSetSampleRate, 0, 0, nullptr, rate);
                a.e->dispatcher(a.e, effSetBlockSize, 0, bs, nullptr, 0.0f);
                a.e->dispatcher(a.e, effMainsChanged, 0, 1, nullptr, 0.0f);
                ok = a.blocks(bs < 32 ? 400 : 20, bs) && ok;
            }
        CHECK(ok, "non-finite output at some rate / block size");

        // --- state ---
        std::mt19937 rng(3);
        for (int i = 0; i < kNumParams; ++i) a.set(i, (float)(rng() % 1001) / 1000.0f);
        a.blocks(4);
        std::vector<char> saved = a.chunk();
        CHECK(!saved.empty(), "empty chunk");
        {
            Inst b(lib);
            CHECK(b.load(saved), "chunk refused");
            b.blocks(2);
            for (int i = 0; i < kNumParams; ++i) CHECK(same(b.get(i), a.get(i)), "parameter %d: %.4f after load, %.4f saved", i, b.get(i), a.get(i));
            CHECK(b.chunk() == saved, "re-saved chunk differs");
        }
        {
            const float plain[9] = { -3.0f, 2.0f, 1.5f, 40.0f, 2.5f, 60.0f, 1.0f, 80.0f, 75.0f };
            const float norm[9] = { 0.375f, 1.0f, (float)(std::log(1.5 / 0.02) / std::log(500.0)), 0.4f,
                                    (float)(std::log(2.5 / 0.02) / std::log(500.0)), 0.6f, 1.0f, 0.8f, 0.75f };
            std::vector<char> old = oldChunk(plain, norm);
            Inst b(lib);
            CHECK(b.load(old), "1.0.0 chunk refused");
            CHECK(b.blocks(10), "non-finite after a 1.0.0 chunk");
            for (int i = 0; i < 9; ++i) CHECK(std::fabs(b.get(i) - norm[i]) < 1e-4f, "1.0.0 parameter %d: %.4f, want %.4f", i, b.get(i), norm[i]);
            CHECK(same(b.get(kEngage), 1.0f) && same(b.get(kBend), 0.0f), "1.0.0 project: Engage %.2f Bend %.2f", b.get(kEngage), b.get(kBend));
            std::vector<char> junk(saved.begin(), saved.begin() + (long)(saved.size() / 3));
            CHECK(!b.load(junk) || b.blocks(4), "truncated chunk broke the output");
            std::vector<char> garbage(64, (char)0x5a);
            CHECK(!b.load(garbage), "garbage chunk accepted");
            CHECK(b.blocks(4), "non-finite after a refused chunk");
        }
    }

    // --- stress: the overlaps the MPC allows (UI thread vs audio thread) ---
    {
        Inst a(lib, 44100.0f, 512);
        a.set(kBend, 1.0f);
        for (int i = kStarve; i <= kLeak; ++i) a.set(i, 0.5f);
        std::atomic<bool> stop{ false }, bad{ false };
        std::atomic<long> audioBlocks{ 0 };
        std::thread audio([&] {
            int k = 0;
            while (!stop.load())
            {
                const int frames = 1 + (k++ * 7) % 32;          // never above the smallest block size the UI thread sets
                if (!a.block(frames)) bad.store(true);
                ++audioBlocks;
            }
        });
        std::mt19937 rng(7);
        std::vector<char> c = a.chunk();
        const float plain[9] = { 0.0f, 1.0f, 0.2f, 70.0f, 0.27f, 70.0f, 0.0f, 45.0f, 50.0f };
        const float norm[9] = { 0.5f, 0.5f, 0.3705f, 0.7f, 0.4188f, 0.7f, 0.0f, 0.45f, 0.5f };
        std::vector<char> old = oldChunk(plain, norm);
        const auto t0 = std::chrono::steady_clock::now();
        int ops = 0;
        while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(4))
        {
            switch ((int)(rng() % 9))
            {
                case 0: a.suspendResume(); break;
                case 1: a.e->dispatcher(a.e, effSetSampleRate, 0, 0, nullptr, (rng() % 3) == 0 ? 96000.0f : ((rng() % 2) ? 48000.0f : 44100.0f)); break;
                case 2: a.e->dispatcher(a.e, effSetBlockSize, 0, 32 << (rng() % 5), nullptr, 0.0f); break;
                case 3: c = a.chunk(); break;
                case 4: a.load((rng() % 4) == 0 ? old : c); break;
                case 5: a.program((int)(rng() % kNumPrograms)); break;
                case 6: (void)a.display((int)(rng() % kNumParams)); break;
                default: a.set((int)(rng() % kNumParams), (float)(rng() % 1001) / 1000.0f); break;
            }
            ++ops;
        }
        stop.store(true);
        audio.join();
        CHECK(!bad.load(), "non-finite or unbounded output under the stress test");
        CHECK(audioBlocks.load() > 1000, "the audio thread barely ran (%ld blocks)", audioBlocks.load());
        std::printf("  stress: %d UI-thread operations against %ld audio blocks on another thread, output finite\n",
                    ops, audioBlocks.load());
    }

    if (argc > 2)
    {
        void* oldLib = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
        if (!oldLib) { std::printf("dlopen %s: %s\n", argv[2], dlerror()); ++fails; }
        else compareWithOld(lib, oldLib);
    }

    CHECK(hostAutomate.load() == 0, "the plugin called audioMasterAutomate %d times", hostAutomate.load());
    CHECK(hostMidiOut.load() == 0, "the plugin sent MIDI %d times", hostMidiOut.load());
    CHECK(hostOther.load() == 0, "the plugin made %d other host calls", hostOther.load());
    if (fails) { std::printf("plugin_e2e: %d FAILED\n", fails); return 1; }
    std::printf("plugin_e2e: all passed (identity, no host calls, no threads, bypass, programs, state, 1.0.0 chunks, stress%s)\n",
                argc > 2 ? ", bit-identical to 1.0.0" : "");
    return 0;
}
