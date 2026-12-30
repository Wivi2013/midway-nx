// midway-nx (2026-12-28): the frame's passes drawn on another core while the game thread lists the next ones.
//
// The game's frame (sub_820FC490) fills one list of objects for each pass (four shadow maps, the reflection, the main view:
// sub_8253D398 makes a pass and gathers it) and then draws them all (sub_8253CE58: sub_8253CB78 for each, in order), all on
// one thread. In the attack on Pearl Harbor the lists take about 30 % of that thread and the drawing 23 %, and it is the frame's
// limit while the other cores idle. Here a pass goes to a thread of its own as soon as its list is complete, and sub_8253CE58
// waits for that thread. The draws, their order and what they read are the game's own.
//
// Why it is the same picture: nothing the simulation changes is changed while the worker draws, because it is waited for before
// sub_8253CE58 returns. What drawing a pass shares with listing the later ones was measured, every guest load and store of 14,000
// frames of the first mission (race_census.cpp, RACE_STREAM=1):
//   - reference counts (sub_824BE988, an assignment that counts): not atomic. The worker's are noted and made at the wait.
//   - the passes' own lists: freed at the wait, not after each pass (the free ones are taken again by the next lists).
//   - matrices made when first asked for (sub_824C6368, sub_824C83D8, sub_824C8458) and the flags that say so: each side makes the
//     same values from the same inputs, so a flag lost only means they are made once more.
// The graphics calls made while listing are locks only: the particles' vertices, added behind what is drawn already (NOOVERWRITE), and
// six textures the water uses, between the fourth shadow map and the reflection: before any pass that shows water is listed. A lock
// that would send the queued draws to the GPU waits for the worker first (DrawWorkerBeforeKick).
#include "midway_draw_worker.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xthread.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#if !defined(RENUT_RACE_CENSUS)  // (that build watches the same functions)

REXCVAR_DEFINE_BOOL(midway_draw_worker, true, "Midway/CPU",
                    "The frame's passes are drawn on another core while the game thread lists the next ones. false: one thread, as the game")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_BOOL(midway_sound_in_wait, true, "Midway/CPU",
                    "The frame's sound update runs while the game thread would wait for the draw worker. false: after it, as the game")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

#if defined(__SWITCH__)
extern "C" bool RexSwitchSetCurrentThreadMask(int preferred, unsigned long long mask);  // sdk/src/core/threading_switch.h
#endif

#if defined(_WIN32)
extern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentThreadId();
extern std::atomic<uint32_t> g_perfil_guest_tid, g_perfil_guest_top;  // profiler/nfsmw_perfil_pc.cpp
extern std::atomic<const void*> g_perfil_guest_r1, g_perfil_guest_base;
extern std::atomic<uint32_t> g_perfil_frame;
REXCVAR_DECLARE(int32_t, midway_diag_passes_s);
#endif

REX_EXTERN(__imp__sub_8253D398);
REX_EXTERN(__imp__sub_8253CE58);
REX_EXTERN(__imp__sub_824BE988);
REX_EXTERN(sub_82507C18);
REX_EXTERN(sub_8219E260);
REX_EXTERN(sub_8253CB78);
REX_EXTERN(sub_8253CAA0);
REX_EXTERN(sub_825618A8);
REX_EXTERN(sub_824E84F0);

namespace {
using Clock = std::chrono::steady_clock;
constexpr uint32_t kList = 228, kCount = 232, kKeep = 240;  // the passes' system: their array, how many, whether they stay

uint32_t Word(const uint8_t* base, uint32_t at) {
  uint32_t w;
  std::memcpy(&w, base + at, 4);
  return __builtin_bswap32(w);
}
void Store(uint8_t* base, uint32_t at, uint32_t w) {
  w = __builtin_bswap32(w);
  std::memcpy(base + at, &w, 4);
}

// The game thread's.
bool g_frame = false;       // in the mission's frame, no other list drawn or pending
uint32_t g_system = 0;      // the system whose passes were given to the worker
std::thread::id g_game_thread;
const PPCContext* g_game_ctx = nullptr;
uint32_t g_given = 0;       // how many of its passes
std::atomic<PPCContext*> g_worker_ctx{nullptr};  // known once the worker runs

// Both threads', under g_lock.
std::mutex g_lock;
std::condition_variable g_work, g_done;
uint32_t g_passes[64];
uint32_t g_put = 0, g_taken = 0, g_finished = 0;
uint8_t* g_base = nullptr;
rex::system::object_ref<rex::system::XHostThread> g_thread;

// The worker's while it draws, the game thread's once it has waited: reference counts to change.
struct Assigned {
  uint32_t added, dropped;
};
std::vector<Assigned> g_assigned;

struct {
  uint64_t frames = 0, passes = 0, lock_waits = 0;
  double drawing = 0, waited = 0, sound = 0;
  Clock::time_point since = Clock::now();
} g_stats;

int Run() {
#if defined(__SWITCH__)
  // Not the render thread's core (1). Its priority is a host thread's, above the game's: on the game thread's core it would stop it.
  const bool placed = RexSwitchSetCurrentThreadMask(2, 0x5);
  REXLOG_INFO("[midway] draw worker: cores 2 and 0{}", placed ? "" : " refused");
#endif
  PPCContext* ctx = rex::system::XThread::GetCurrentThread()->thread_state()->context();
  g_assigned.reserve(4096);
  g_worker_ctx.store(ctx, std::memory_order_release);
  std::unique_lock lock(g_lock);
  for (;;) {
    g_work.wait(lock, [] { return g_taken != g_put; });
    const uint32_t pass = g_passes[g_taken++ % 64];
    uint8_t* base = g_base;
    lock.unlock();
    const auto from = Clock::now();
    ctx->r3.u64 = pass;
    sub_8253CB78(*ctx, base);
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - from).count();
    lock.lock();
    g_stats.drawing += ms;
    ++g_finished;
    if (g_finished == g_put) g_done.notify_one();
  }
}

// The frame's sound update (sub_82507C18: where the listener and every sound are, what plays), about 3 ms on the console. The game runs
// it a little later (sub_822063C8, after the frame's drawing); nothing between here and there moves an object. It stays on the game
// thread, so what it shares with the worker is what listing the passes shares: matrices made when first asked for.
bool g_sound_done = false;
void Sound(PPCContext& ctx, uint8_t* base) {
  static const bool on = REXCVAR_GET(midway_sound_in_wait);
  constexpr uint32_t kSound = 0x82890000u + 9544, kSoundClassUpdate = 8;
  const uint32_t game = Word(base, 0x827D0000u + 5756), view = Word(base, 0x827D0000u + 7628), sound = Word(base, kSound);
  if (!on || g_sound_done || !game || !view || !sound) return;
  const uint32_t state = Word(base, game + 208);
  if (state == 1 || state == 2 || state == 4) return;  // (the game does not call it then)
  if (Word(base, Word(base, sound) + kSoundClassUpdate) != 0x82507C18u) return;
  const auto from = Clock::now();
  const PPCContext kept = ctx;
  ctx.r1.u64 = ctx.r1.u32 - 256;
  const uint32_t matrix = ctx.r1.u32 + 128, where = ctx.r1.u32 + 96;
  Store(base, ctx.r1.u32, kept.r1.u32);
  ctx.r3.u64 = view, ctx.r4.u64 = matrix, ctx.r5.u64 = where;
  sub_8219E260(ctx, base);
  ctx.r3.u64 = sound, ctx.r4.u64 = matrix, ctx.r5.u64 = where;
  sub_82507C18(ctx, base);
  ctx = kept;
  g_sound_done = true;
  g_stats.sound += std::chrono::duration<double, std::milli>(Clock::now() - from).count();
}

// The game thread waits until every pass given is drawn, and makes the reference counts' changes.
void Wait(PPCContext& ctx, uint8_t* base) {
  if (!g_given) return;
  Sound(ctx, base);
  {
    std::unique_lock lock(g_lock);
    if (g_finished != g_put) {
      const auto from = Clock::now();
      g_done.wait(lock, [] { return g_finished == g_put; });
      g_stats.waited += std::chrono::duration<double, std::milli>(Clock::now() - from).count();
    }
  }
  if (g_assigned.empty()) return;
  for (const Assigned& a : g_assigned)
    if (a.added) Store(base, a.added + 4, Word(base, a.added + 4) + 1);
  // The other half by the game's own function (it ends an object nobody holds any more): slot = none, slot being the object.
  const PPCContext kept = ctx;
  const uint32_t slot = ctx.r1.u32 - 32, none = slot + 4;
  ctx.r1.u64 = ctx.r1.u32 - 128;
  for (size_t i = 0; i < g_assigned.size(); ++i) {
    if (!g_assigned[i].dropped) continue;
    Store(base, slot, g_assigned[i].dropped);
    Store(base, none, 0);
    ctx.r3.u64 = slot;
    ctx.r4.u64 = none;
    __imp__sub_824BE988(ctx, base);
  }
  ctx = kept;
  g_assigned.clear();
}
}  // namespace

namespace midway {
// sub_82507C18, the game's own call: this frame's was made in the wait.
bool SoundUpdate(PPCContext& ctx, unsigned char* base) {
  (void)base;
  if (&ctx != g_game_ctx || !g_sound_done) return false;
  g_sound_done = false;
  return true;
}

void DrawWorkerFrame(const PPCContext& ctx) {
#if defined(_WIN32)
  static const bool follow = REXCVAR_GET(midway_diag_passes_s) > 0;  // the PC sampler follows the game thread's calls
  if (const auto* base = static_cast<const uint8_t*>(g_perfil_guest_base.load()); follow && base) {
    g_perfil_guest_top = Word(base, ctx.r13.u32 + 0x70);
    g_perfil_guest_r1 = &ctx.r1;
    g_perfil_guest_tid = GetCurrentThreadId();
    ++g_perfil_frame;
  }
#endif
  static const bool on = REXCVAR_GET(midway_draw_worker);
  if (!on) return;
  if (!g_thread) {
    g_thread = rex::system::object_ref<rex::system::XHostThread>(
        new rex::system::XHostThread(rex::system::kernel_state(), 512 * 1024, 0, [] { return Run(); }));
    g_thread->set_name("Draw Worker");
    g_thread->Create();
    REXLOG_INFO("[midway] the draw worker is started (midway_draw_worker)");
  }
  g_game_thread = std::this_thread::get_id();
  g_game_ctx = &ctx;
  g_frame = g_worker_ctx.load(std::memory_order_acquire) != nullptr;
}

void DrawWorkerBeforeKick() {
  if (std::this_thread::get_id() != g_game_thread || !g_given) return;
  static int said = 0;
  if (said < 8) {
    ++said;
    REXLOG_INFO("[midway] draw worker: a lock of what this frame draws, after {} passes: they are drawn first", g_given);
  }
  ++g_stats.lock_waits;
  std::unique_lock lock(g_lock);
  g_done.wait(lock, [] { return g_finished == g_put; });
}
}  // namespace midway

// A pass: made and its objects listed.
REX_HOOK_RAW(sub_8253D398) {
  const uint32_t system = ctx.r3.u32;
  const bool frame = &ctx == g_game_ctx && g_frame;
  const uint32_t before = frame ? Word(base, system + kCount) : 0;
  __imp__sub_8253D398(ctx, base);
  if (!frame) return;
  // Every pass before it given too, or none: the order stays.
  if (before != g_given || (g_given && system != g_system) || g_given >= 64 || Word(base, system + kKeep) ||
      Word(base, system + kCount) != before + 1) {
    g_frame = false;
    return;
  }
  const uint32_t pass = Word(base, Word(base, system + kList) + 4 * before);
  g_system = system;
  ++g_given;
  {
    std::lock_guard lock(g_lock);
    g_base = base;
    g_passes[g_put++ % 64] = pass;
  }
  g_work.notify_one();
}

// The passes drawn. What was given is waited for and freed here; a pass that was not is drawn by the game thread after them.
REX_HOOK_RAW(sub_8253CE58) {
  if (&ctx != g_game_ctx) return __imp__sub_8253CE58(ctx, base);
  g_frame = false;
  if (!g_given) return __imp__sub_8253CE58(ctx, base);
  Wait(ctx, base);
  const uint32_t given = g_given, system = ctx.r3.u32, theirs = g_system;
  g_given = 0;
  const PPCContext kept = ctx;
  const uint32_t count = Word(base, theirs + kCount);
  for (uint32_t i = given; i < count; ++i) {
    ctx.r3.u64 = Word(base, Word(base, theirs + kList) + 4 * i);
    sub_8253CB78(ctx, base);
  }
  if (!Word(base, theirs + kKeep)) {
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t pass = Word(base, Word(base, theirs + kList) + 4 * i);
      if (!pass) continue;
      ctx.r3.u64 = pass;
      sub_8253CAA0(ctx, base);
      ctx.r3.u64 = pass;
      sub_825618A8(ctx, base);
    }
    ctx.r3.u64 = theirs + kList;
    ctx.r4.u64 = 0;
    sub_824E84F0(ctx, base);
  }
  ctx = kept;
  auto& s = g_stats;
  ++s.frames;
  s.passes += given;
  if (s.frames % 300 == 0) {
    const auto now = Clock::now();
    REXLOG_INFO("[midway] draw worker: 300 frames in {:.1f} s, {:.1f} passes a frame; a frame's drawing {:.2f} ms on its core, the game "
                "thread waited {:.2f} ms for it, after {:.2f} ms of sound; {} waits at a lock", std::chrono::duration<double>(now - s.since).count(), double(s.passes) / 300, s.drawing / 300,
                s.waited / 300, s.sound / 300, s.lock_waits);
    const uint64_t frames = s.frames;
    s = {};
    s.frames = frames;
  }
  if (system != theirs) __imp__sub_8253CE58(ctx, base);
}

// *r3 = *r4, both references counted.
REX_HOOK_RAW(sub_824BE988) {
  if (&ctx != g_worker_ctx.load(std::memory_order_relaxed)) return __imp__sub_824BE988(ctx, base);
  const uint32_t is = Word(base, ctx.r4.u32), was = Word(base, ctx.r3.u32);
  if (is == was) return;
  Store(base, ctx.r3.u32, is);
  g_assigned.push_back({is, was});
}
#else
namespace midway {
void DrawWorkerFrame(const PPCContext&) {}
void DrawWorkerBeforeKick() {}
}  // namespace midway
#endif
