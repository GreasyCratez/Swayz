// gc_preset_report.h - makes the MPC's on-screen knobs follow a preset picked in its PRESET menu.
// The master copy lives in GreasyCratez-Handbook/shared/; each plugin carries a copy in src/. Change the master, then copy.
//
// The bug (Lost Habits issue #1, MPC Live II, fixed in 0.2.3, 2026-12-12): Akai's SDK applies a program
// (effSetProgram -> Plugin::setProgram) by writing every parameter, but never tells the host. The MPC keeps its own
// copy of each knob, so the sound changed and the knobs stayed where they were.
//
// Use: include this after mpc_plugin.h and end the plugin with GC_PLUGIN_ENTRY(MyPlugin) instead of
// MPC_PLUGIN_ENTRY(MyPlugin). Nothing else changes, and it builds against Akai's stock SDK.
//
// How: a pick only leaves a note. The next audio blocks report every parameter with audioMasterAutomate, at most
// kPerBlock a block, then ask once for audioMasterUpdateDisplay. Deliberate limits:
//   * nothing is called from inside the host's own effSetProgram call, nor from a thread of ours;
//   * no report for a pick in the 2 s after effOpen or a state load: the MPC picks program 0 by itself then and
//     draws the screen from scratch, and a report could disturb a project that is loading. A load also cancels a report;
//   * only a program pick is reported, never a value the host wrote (Q-Links and automation would fight it).
// This is the one exception to the house rule "no host notifications in process()": a short burst after a user's pick.
//
// SPDX-License-Identifier: MIT
#ifndef GC_PRESET_REPORT_H
#define GC_PRESET_REPORT_H

#include "mpc_plugin.h"

#include <atomic>
#include <chrono>
#include <cstdint>

namespace gc {

template <class PluginClass>
class PresetReporting final : public PluginClass
{
public:
    static constexpr int kPerBlock = 48;        // Lost Habits' 41 in one block were fine on an MPC
    static constexpr int64_t kQuietMs = 2000;

    void process(mpc::ProcessContext& ctx) override
    {
        if (cancel_.exchange(false, std::memory_order_acq_rel)) next_ = -1;
        if (picked_.exchange(false, std::memory_order_acq_rel)) next_ = 0;
        if (next_ >= 0) reportSome();
        PluginClass::process(ctx);
    }

    // Host's thread, after the SDK has handled the opcode.
    void programPicked()
    {
        if (nowMs() >= quietUntilMs_.load(std::memory_order_relaxed)) picked_.store(true, std::memory_order_release);
    }
    void hush()
    {
        quietUntilMs_.store(nowMs() + kQuietMs, std::memory_order_relaxed);
        picked_.store(false, std::memory_order_release);
        cancel_.store(true, std::memory_order_release);
    }

    static VstIntPtr dispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
    {
        auto* p = (e != nullptr && e->object != nullptr)
                      ? static_cast<PresetReporting*>(static_cast<mpc::Plugin*>(e->object)) : nullptr;
        const VstIntPtr r = mpc::detail::dispatcher(e, opcode, index, value, ptr, opt);
        // effClose has deleted p by now: only the opcodes named here may touch it
        if (p != nullptr && opcode == effSetProgram && value >= 0 && value < p->numPrograms()) p->programPicked();
        if (p != nullptr && (opcode == effOpen || opcode == effSetChunk)) p->hush();
        return r;
    }

    static AEffect* create(audioMasterCallback host)
    {
        if (host != nullptr && host(nullptr, audioMasterVersion, 0, 0, nullptr, 0.0f) == 0)
            return nullptr;   // host is VST1 only
        AEffect* e = mpc::detail::createEffect(new PresetReporting(), host);
        if (e != nullptr) e->dispatcher = &PresetReporting::dispatcher;
        return e;
    }

private:
    static int64_t nowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    void reportSome()   // audio thread
    {
        const int n = this->numParams();
        for (int k = 0; k < kPerBlock && next_ < n; ++k, ++next_) this->notifyHostParameterChanged(next_);
        if (next_ >= n) { next_ = -1; this->requestDisplayUpdate(); }
    }

    int next_ = -1;                             // audio thread: the next parameter to report, -1 = idle
    std::atomic<bool> picked_{ false }, cancel_{ false };
    std::atomic<int64_t> quietUntilMs_{ nowMs() + kQuietMs };
};

}  // namespace gc

#ifndef GC_PLUGIN_ENTRY   // a test that includes the plugin's .cpp may define its own empty one first
  #if defined(__APPLE__)
    #define GC_PLUGIN_ENTRY(PluginClass)                                                                             \
      extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)                                         \
      { return gc::PresetReporting<PluginClass>::create(host); }                                                     \
      extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) { return VSTPluginMain(host); }
  #else
    #define GC_PLUGIN_ENTRY(PluginClass)                                                                             \
      extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)                                         \
      { return gc::PresetReporting<PluginClass>::create(host); }
  #endif
#endif

#endif  // GC_PRESET_REPORT_H
