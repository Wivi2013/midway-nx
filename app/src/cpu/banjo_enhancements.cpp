// banjo-nx: on/off switches for every performance enhancement (see banjo_enhancements.h).

#include "banjo_enhancements.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>

#include <cstdint>

#ifndef BANJO_BUILD_FLAVOR
#define BANJO_BUILD_FLAVOR "classic codegen"  // app/CMakeLists.txt sets it from app/generated/codegen_flavor.txt
#endif
#include <iterator>
#include <string>

REXCVAR_DEFINE_BOOL(banjo_cpu_enhancements, true, "Banjo/Enhancements",
                    "Master switch of the CPU enhancements (each also has its own key). false = all of them off")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(banjo_noncpu_enhancements, true, "Banjo/Enhancements",
                    "Master switch of the non-CPU enhancements: GPU, driver and storage side (each also has its own "
                    "key). false = all of them off")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// The verify configuration (configs/banjo_cpu_verify.toml): the same CPU enhancements, with every self-check of the
// renderer's fast paths comparing on EVERY use instead of the first masseffect_native_verify_n, and the native game
// functions running their original too. Slower: for a test session. The renderer's 10-second report gets a "[verify]"
// line whose difference count must stay 0.
REXCVAR_DEFINE_BOOL(banjo_cpu_verify, false, "Banjo/Enhancements",
                    "Verify configuration: every CPU enhancement checks itself against the original path on every use "
                    "and the log reports '[verify] ... differences: N' (must be 0). Slower; for testing")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// The enhancements' own keys, defined next to the code they switch.
// The native renderer's ring-thread fast paths (masseffect-nx; self-checked against the slow path for the first
// masseffect_native_verify_n uses). Their code reads its key directly, so the CPU master switch turns them off by
// resetting the key (ApplyMasterSwitches).
// The SDK's file log written by a thread of its own (sdk/src/core/logging.cpp, from futari-nx). Read when logging
// starts, before ApplyMasterSwitches: the off configs set it to false themselves (tools/make_enhancement_configs.py).
REXCVAR_DECLARE(bool, log_file_writer);
REXCVAR_DECLARE(bool, banjo_gpu_blend_skip);  // masseffect_native_draws.cpp (from sa2-nx)
REXCVAR_DECLARE(int32_t, banjo_prewarm_threads);
REXCVAR_DECLARE(bool, banjo_hand_memcpy);       // src/cpu/banjo_hot_guest.cpp (hot/banjo_hand_natives.h)
REXCVAR_DECLARE(bool, banjo_hand_memset);       // src/cpu/banjo_hot_guest.cpp
REXCVAR_DECLARE(bool, banjo_gpu_robustness_off);  // masseffect_native_draws.cpp (package 25)
#if BANJO_RENUT_RENDERER
REXCVAR_DECLARE(bool, banjo_renut_pipeline_cache);    // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
REXCVAR_DECLARE(bool, banjo_renut_precise_barriers);  // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
REXCVAR_DECLARE(bool, banjo_renut_pmull_hash);        // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
REXCVAR_DECLARE(bool, banjo_renut_upload_cached);     // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
REXCVAR_DECLARE(bool, banjo_renut_push_point_only);   // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
REXCVAR_DECLARE(bool, banjo_renut_capture_pool);      // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
REXCVAR_DECLARE(bool, banjo_renut_neon_swap);         // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
REXCVAR_DECLARE(bool, banjo_renut_shared_dedupe);     // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
REXCVAR_DECLARE(bool, banjo_gpu_depth_only);          // renut_engine/gpu/banjo_renut_tuning.cpp (package 28)
REXCVAR_DECLARE(bool, banjo_renut_record_worker);     // renut_engine/gpu/banjo_renut_record.cpp (package 28b)
REXCVAR_DECLARE(bool, banjo_gpu_output_trim);         // renut_engine/gpu/banjo_renut_tuning.cpp (package 28)
REXCVAR_DECLARE(bool, banjo_gpu_depth_words_view);    // renut_engine/gpu/banjo_renut_tuning.cpp (package 28)
REXCVAR_DECLARE(bool, banjo_renut_cache_save_quiet);  // renut_engine/gpu/banjo_renut_tuning.cpp (package 28)
REXCVAR_DECLARE(bool, banjo_renut_queue_notify_idle); // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
REXCVAR_DECLARE(bool, banjo_renut_linked_stages);     // renut_engine/gpu/banjo_renut_tuning.cpp (package 26)
#endif
REXCVAR_DECLARE(bool, banjo_gpu_tess_grid);          // masseffect_native_draws.cpp
REXCVAR_DECLARE(bool, banjo_gpu_bool_spec);  // masseffect_native_draws.cpp
// sa2-nx's CPU rounds of 2026-10-12 (docs/enhancements.md): the build-time work is in the generated code
// (tools/post_codegen.py, switches in app/CMakeLists.txt); these are its run-time keys.
REXCVAR_DEFINE_BOOL(banjo_cpu_guest_cas_no_barrier, true, "Banjo/Enhancements",
                    "Compare-and-swap (the game's interlocked operations, tools/guest_cas.py, and the SDK's lock words, "
                    "rex/thread/atomic.h) without the legacy builtin's trailing `dmb ish` on the A57; false puts the "
                    "barrier back at run time")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// blur-nx (2026-11-16, the 15 ms batch: docs/cpu-15ms-batch-1116.md): the generated code's guest compare-and-swap as
// relaxed exclusives (#163) and its lwsync / eieio as `dmb ishld` + `dmb ishst` / `dmb ishst` (#164 / #165), each exact
// with respect to the 360's memory model (lwarx / stwcx. order nothing there; lwsync does not order a store before a
// later load; eieio orders stores). false gives the old form back (AArch64 only; the PC's x86 forms do not change).
REXCVAR_DEFINE_BOOL(blur_guest_cas_relaxed, true, "Banjo/Enhancements",
                    "The game's compare-and-swap as relaxed exclusives (ldxr / stxr), as the 360's lwarx / stwcx.; "
                    "false: the sequentially consistent loop (ldaxr / stlxr) as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(blur_guest_fences_split, true, "Banjo/Enhancements",
                    "The game's lwsync as dmb ishld + dmb ishst and eieio as dmb ishst (the PowerPC orderings); "
                    "false: a full dmb ish for both, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// The SDK's two keys of those rounds are read and set by name: on the PC they live in the runtime DLL, whose
// storage the app cannot link to. kernel_critsec_pcr_owner (xboxkrnl_rtl.cpp): a critical section's owner from the
// PCR, no thread lookup. thread_signal_skip_idle (threading_posix.cpp, Switch only): no notify when nobody is blocked.
static bool SdkKeyOn(const char* name) { return rex::cvar::GetFlagByName(name) == "true"; }
#if defined(__aarch64__)
extern "C" unsigned char g_rex_atomic_legacy_barrier;  // sdk/src/core/atomic_posix.cpp
extern "C" unsigned char g_rex_guest_cas_seq_cst;      // the same file (blur-nx, 2026-11-16)
extern "C" unsigned char g_rex_guest_fence_full;
#endif

// Profiling keys (switch_profile_stacks below) are plain cvars, kept
// OUT of the enhancement table and its master switches: a config with a master off must still be profiled the same
// way as its A/B partner. The configs set both explicitly (tools/make_enhancement_configs.py).

// The SDK's sampler (sdk/src/ui/switch_perf.cpp) reads this by name, as an alternative to logs/rex/stacks_profile.flag.
REXCVAR_DEFINE_BOOL(switch_profile_stacks, false, "Banjo/Enhancements",
                    "Switch: the SDK's sampling profiler records every thread's pc (logs/rex/rex_profile.log), as an "
                    "empty logs/rex/stacks_profile.flag does. On in the A/B and profile configs")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// blur-nx (2026-11-16, the 15 ms batch): the sampler's interval in ms (read by name too). Each sample pauses one game
// thread from a thread above all of them; 5 ms keeps ~24,000 samples in a two-minute race window for the CPU tables
// at a fifth of the pauses.
REXCVAR_DEFINE_INT32(switch_profile_stacks_ms, 1, "Banjo/Enhancements",
                     "Switch: the SDK sampler's interval in milliseconds (1-100; each sample pauses one game thread)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// renut-ultimate (2026-12-14, game-code batch 6): read by name by the SDK's sampler too.
REXCVAR_DEFINE_STRING(switch_profile_stacks_thread, "", "Banjo/Enhancements",
                      "Switch: the SDK sampler takes every sample from the threads whose name starts with this (\"Main\"); "
                      "empty: from all in turn. A diagnostic")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// ssasr-nx (2026-11-27, loads batch M1: L30 with L28, L48, L78): read by name by the SDK's sampler too.
REXCVAR_DEFINE_BOOL(switch_profile_addresses, false, "Banjo/Enhancements",
                    "Switch: with switch_profile_stacks, each sample at a load or store also records the address it "
                    "accesses (the instruction decoded, its registers from the paused thread): rex_profile.log's "
                    "'addresses' section, by guest view and host region, a diagnostic")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// blur-nx (2026-11-17, the Renut audit's #29): read by name by the SDK's profiler thread (switch_perf.cpp).
REXCVAR_DEFINE_BOOL(switch_perf_count_calls, true, "Banjo/Enhancements",
                    "Switch: the wrapped libnx calls (kicks, GPU mappings, cache cleans, yields and sleeps) counted for "
                    "the 10 s report's libnx line, a clock read and two atomics each. false skips that (a shipping "
                    "config that reads no reports)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// Port 758 (NFSMW-Renut, StevensND): read by name by the SDK's overlay thread (switch_perf.cpp, OverlayMain).
REXCVAR_DEFINE_BOOL(switch_overlay_own_thread, false, "Banjo/Enhancements",
                    "Switch: Status Monitor's frame rate published by a thread of its own, not by the profiler's, which "
                    "writes a report every 10 s at the lowest priority (the number can freeze for seconds in heavy scenes). "
                    "Turn it on together with a NAME=0xF@3 in switch_thread_cores. false: the profiler's, as ever")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(switch_overlay_core_gap_ms, 20, "Banjo/Enhancements",
                     "Switch: with a heavy game thread on the fourth core (a port's RexSwitchShareSystemCore), it runs on "
                     "the other cores for this many milliseconds every 500, so that Status Monitor's own thread, which "
                     "only runs there, gets a turn. 0: never. Nothing without such a thread and switch_overlay_own_thread")
    .range(0, 100)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// The native copies of hot game functions (src/cpu/banjo_hot_guest.cpp, from sa2-nx): one key per function
// (banjo_cpu_native_<function>, CPU group), defined by the list tools/localize_native.py writes. Calls `row` for each.
namespace banjo::hot {
void ForEachKey(void (*row)(void* user, const char* key, bool own), void* user);
}  // namespace banjo::hot

namespace banjo {

bool EnhancementActive(EnhancementGroup group, bool own_key) {
  return own_key && (group == EnhancementGroup::kCpu ? REXCVAR_GET(banjo_cpu_enhancements)
                                                     : REXCVAR_GET(banjo_noncpu_enhancements));
}

void ApplyMasterSwitches() {
#if defined(__aarch64__)
  // banjo_cpu_guest_cas_no_barrier: off puts the legacy `dmb ish` back after every compare-and-swap.
  g_rex_atomic_legacy_barrier = EnhancementActive(EnhancementGroup::kCpu, REXCVAR_GET(banjo_cpu_guest_cas_no_barrier)) ? 0 : 1;
  // blur-nx (2026-11-16): the relaxed compare-and-swap and the split fences (the keys above).
  g_rex_guest_cas_seq_cst = EnhancementActive(EnhancementGroup::kCpu, REXCVAR_GET(blur_guest_cas_relaxed)) ? 0 : 1;
  g_rex_guest_fence_full = EnhancementActive(EnhancementGroup::kCpu, REXCVAR_GET(blur_guest_fences_split)) ? 0 : 1;
#endif
  CodegenChecksInit();
#if defined(REX_STACK_RANGE_CHECK)
  LateFormsTell();  // RENUT_LATE_FORMS_CHECK's test builds: how many it compared, every 30 s
#endif
  if (REXCVAR_GET(banjo_cpu_enhancements)) {
    return;
  }
  rex::cvar::SetFlagByName("kernel_critsec_pcr_owner", "false");
#if REX_PLATFORM_SWITCH
  rex::cvar::SetFlagByName("thread_signal_skip_idle", "false");
#endif
}

void LogEnhancements() {
  struct Row {
    const char* key;
    EnhancementGroup group;
    bool own;
  };
  const Row rows[] = {
      {"log_file_writer", EnhancementGroup::kCpu, REXCVAR_GET(log_file_writer)},
      {"banjo_cpu_guest_cas_no_barrier", EnhancementGroup::kCpu, REXCVAR_GET(banjo_cpu_guest_cas_no_barrier)},
      {"kernel_critsec_pcr_owner", EnhancementGroup::kCpu, SdkKeyOn("kernel_critsec_pcr_owner")},
#if REX_PLATFORM_SWITCH
      {"thread_signal_skip_idle", EnhancementGroup::kCpu, SdkKeyOn("thread_signal_skip_idle")},
#endif
      // The hand-written natives (banjo_hot_guest.cpp): in front of the generated copies of their functions in every
      // hook that contains them, so their own rows as well as the hooks' rows below.
      {"banjo_hand_memcpy", EnhancementGroup::kCpu, REXCVAR_GET(banjo_hand_memcpy)},
      {"banjo_hand_memset", EnhancementGroup::kCpu, REXCVAR_GET(banjo_hand_memset)},
      {"banjo_gpu_blend_skip", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_gpu_blend_skip)},
      {"banjo_gpu_robustness_off", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_gpu_robustness_off)},
#if BANJO_RENUT_RENDERER
      // Renut's renderer (banjo_renderer = "renut"): banjo-nx's tuning of it (renut_engine/gpu/banjo_renut_tuning.h).
      {"banjo_renut_pipeline_cache", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_renut_pipeline_cache)},
      {"banjo_renut_precise_barriers", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_renut_precise_barriers)},
      {"banjo_renut_pmull_hash", EnhancementGroup::kCpu, REXCVAR_GET(banjo_renut_pmull_hash)},
      {"banjo_renut_upload_cached", EnhancementGroup::kCpu, REXCVAR_GET(banjo_renut_upload_cached)},
      {"banjo_renut_push_point_only", EnhancementGroup::kCpu, REXCVAR_GET(banjo_renut_push_point_only)},
      {"banjo_renut_capture_pool", EnhancementGroup::kCpu, REXCVAR_GET(banjo_renut_capture_pool)},
      {"banjo_renut_shared_dedupe", EnhancementGroup::kCpu, REXCVAR_GET(banjo_renut_shared_dedupe)},
      {"banjo_gpu_depth_only", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_gpu_depth_only)},
      {"banjo_renut_record_worker", EnhancementGroup::kCpu, REXCVAR_GET(banjo_renut_record_worker)},
      {"banjo_gpu_output_trim", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_gpu_output_trim)},
      {"banjo_gpu_depth_words_view", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_gpu_depth_words_view)},
      {"banjo_renut_cache_save_quiet", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_renut_cache_save_quiet)},
      {"banjo_renut_queue_notify_idle", EnhancementGroup::kCpu, REXCVAR_GET(banjo_renut_queue_notify_idle)},
      {"banjo_renut_linked_stages", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_renut_linked_stages)},
#if defined(__aarch64__)
      {"banjo_renut_neon_swap", EnhancementGroup::kCpu, REXCVAR_GET(banjo_renut_neon_swap)},
#endif
#endif
      {"banjo_gpu_tess_grid", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_gpu_tess_grid)},
      {"banjo_gpu_bool_spec", EnhancementGroup::kNonCpu, REXCVAR_GET(banjo_gpu_bool_spec)},
  };
  std::string line;
  for (const Row& row : rows) {
    if (!line.empty()) line += ", ";
    line += row.key;
    line += EnhancementActive(row.group, row.own) ? " ON" : (row.own ? " off (master)" : " off");
  }
  uint32_t active = 0;
  for (const Row& row : rows) active += EnhancementActive(row.group, row.own) ? 1u : 0u;
  // The native copies of hot game functions, each with its own key (CPU group).
  struct HotRows {
    std::string* line;
    uint32_t active = 0;
    uint32_t total = 0;
  } hot{&line};
  hot::ForEachKey(
      [](void* user, const char* key, bool own) {
        auto& h = *static_cast<HotRows*>(user);
        const bool on = EnhancementActive(EnhancementGroup::kCpu, own);
        *h.line += ", ";
        *h.line += key;
        *h.line += on ? " ON" : (own ? " off (master)" : " off");
        h.active += on ? 1u : 0u;
        ++h.total;
      },
      &hot);
  active += hot.active;
  REXLOG_INFO("[enhancements] " BANJO_BUILD_FLAVOR "; cpu master {}, non-cpu master {}{} | {} of {} active | {} | prewarm threads {} | profiling: CPU sampler {}",
              REXCVAR_GET(banjo_cpu_enhancements) ? "on" : "OFF", REXCVAR_GET(banjo_noncpu_enhancements) ? "on" : "OFF",
              REXCVAR_GET(banjo_cpu_verify) ? ", VERIFY (every self-check on every use)" : "", active,
              std::size(rows) + hot.total, line, REXCVAR_GET(banjo_prewarm_threads),
              REXCVAR_GET(switch_profile_stacks) ? "on" : "off");
  // Every helper that has a form for one processor only, against plain C++ references (banjo_forms_selfcheck.cpp).
  FormsSelfCheck();
}

}  // namespace banjo
