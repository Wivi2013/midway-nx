// midway-nx (2026-12-28): the effects' work shared out over several cores.
//
// The game steps every effect of the mission (smoke, fire, spray, tracers) one after another on its one thread, and tests the
// distance of each for every view. In the smoke at the end of the first mission that is about a quarter of the thread.
//
// - The updates (sub_822DFC18: sub_822DF838 for every group, sub_824A3F98 for every effect of it). The game's loop runs as it is,
//   but an effect's update is only noted down; when the loop is done the game thread and its helpers take the noted ones, and the
//   loop returns when all are finished. Everything after it finds what it would have found. One difference: whether an effect is
//   over (sub_824A3EC8) is asked before its update of this frame instead of after, so a finished one goes a frame later.
//   An effect's first update makes its emitters and their memory: that one runs at once, on the game thread.
// - The distances (sub_8249FA60 asks sub_824A38E0 for each effect): worked out ahead for all of them, then the game's loop runs and
//   is given the answers.
// What an effect's turn shares with the others was measured (race_census.cpp, RACE_EFFECTS=1; docs/midway-notes.md): the random
// generator, the "current effect" word and three counts of living particles. A helper has its own of each (midway_crew.h).
#include "midway_crew.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xthread.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "midway_overrides.h"

namespace midway {
thread_local constinit int32_t g_random_at = kRandomAt;
thread_local constinit int32_t g_line_at = kLineAt;
thread_local constinit int32_t g_effect_at = kEffectAt;
thread_local constinit int32_t g_count_a_at = kCountsAt[0], g_count_b_at = kCountsAt[1], g_count_c_at = kCountsAt[2];
}  // namespace midway

#if !defined(RENUT_RACE_CENSUS)  // (that build watches the same functions)

REXCVAR_DEFINE_INT32(midway_effect_helpers, 3, "Midway/CPU",
                     "How many threads help the game thread with the effects, the units and the physics. The third is the Switch's fourth core's, "
                     "when the process has it. 0: one thread, as the game")
    .range(0, 3)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

#if defined(__SWITCH__)
extern "C" bool RexSwitchSetCurrentThreadMask(int preferred, unsigned long long mask);  // sdk/src/core/threading_switch.h
extern "C" int RexSwitchSystemCore(void);
extern "C" bool RexSwitchShareSystemCore(void);
extern "C" bool RexSwitchSetCurrentThreadPriorityOk(int priority);
#endif

REX_EXTERN(sub_822DFC18);
REX_EXTERN(sub_824A3F98);
REX_EXTERN(sub_824A3EC8);
REX_EXTERN(sub_8249FA60);
REX_EXTERN(sub_824A38E0);
REX_EXTERN(__imp__sub_824C83D8);

namespace {
using Clock = std::chrono::steady_clock;
constexpr uint32_t kHigh = 0x82890000u;                      // lis -32119
constexpr uint32_t kOneRandom = 2504;                         // sub_820CB098's generator: 625 words and two flags
constexpr uint32_t kRandomBytes = 5008, kStateBytes = 5376;  // two of them and the byte that picks one (tools/midway_thread_state.py)
constexpr uint32_t kLine = 5120;                              // 256 bytes for its line tests
constexpr uint32_t kCounts = kRandomBytes + 4;               // in a helper's memory, after its current effect
constexpr uint32_t kEffectClass = 0x8203AC60u;               // an effect's first word while it lives (sub_824A3A68)
constexpr uint32_t kMade = 501;                              // set by an effect's first update
constexpr uint32_t kSettings = kHigh - 680;                  // the effects' settings, made when first asked for
constexpr uint32_t kDistance = 532;                          // sub_824A38E0's second answer, in the effect

uint32_t Word(const uint8_t* base, uint32_t at) {
  uint32_t w;
  std::memcpy(&w, base + at, 4);
  return __builtin_bswap32(w);
}
void Store(uint8_t* base, uint32_t at, uint32_t w) {
  w = __builtin_bswap32(w);
  std::memcpy(base + at, &w, 4);
}

struct Job {
  uint32_t effect;
  uint32_t view;    // the distances' only
  double seconds;   // the updates' only
  double answer;    // the distances' only
};

// The helpers. A round: the jobs are published under the lock, taken by an atomic counter, and Share returns when all are done.
constexpr uint32_t kMost = 3;
std::mutex g_lock;
std::condition_variable g_work, g_done;
uint32_t g_round = 0, g_busy = 0;
bool g_open = false;
uint32_t g_job_count = 0;
void (*g_turn)(PPCContext&, uint8_t*, uint32_t) = nullptr;
std::atomic<uint32_t> g_next{0};
uint8_t* g_base = nullptr;
std::atomic<uint32_t> g_ready{0};
rex::system::object_ref<rex::system::XHostThread> g_threads[kMost];
uint32_t g_states[kMost];  // guest memory

const PPCContext* g_game = nullptr;  // the game thread's
bool g_noting = false;               // inside the updates' loop
std::vector<Job> g_updates, g_distances;
size_t g_answered = 0, g_ask = 0;    // the distances worked out ahead, the next one the loop will ask for

// Which effects are noted in this frame, and where in g_updates: found at once (a frame can have thousands).
constexpr uint32_t kSlots = 16384, kMostNoted = kSlots / 2, kNone = ~0u;
struct Slot {
  uint32_t effect = 0, frame = 0, at = kNone;
};
std::vector<Slot> g_slots(kSlots);
uint32_t g_frame = 0, g_used = 0;

// The effect's slot in this frame; a new one has at == kNone.
Slot& Find(uint32_t effect) {
  for (uint32_t i = (effect * 0x9E3779B1u) >> 18;; i = (i + 1) & (kSlots - 1)) {
    Slot& s = g_slots[i];
    if (s.frame != g_frame) {
      s = {effect, g_frame, kNone};
      ++g_used;
      return s;
    }
    if (s.effect == effect) return s;
  }
}

struct Tally {
  uint64_t rounds = 0, jobs = 0;
  double ms = 0;
};
Tally g_tally[2];
uint64_t g_missed = 0;
uint64_t g_updated = 0, g_over = 0, g_loops = 0, g_groups = 0;  // counted with the helpers off too
bool g_in_loop = false;
Clock::time_point g_since = Clock::now();

void TakeJobs(PPCContext& ctx, uint8_t* base) {
  const uint32_t count = g_job_count;
  for (uint32_t i; (i = g_next.fetch_add(1, std::memory_order_relaxed)) < count;) g_turn(ctx, base, i);
}

int Run(uint32_t which) {
#if defined(__SWITCH__)
  // Free to move over the game's three cores: the draw worker and the render thread rest while the simulation runs.
  // The third is at home on the system core, below the sound and the command stage there, and free to move too.
  const int prefer = which == 0 ? 2 : which == 1 ? 0 : 3;
  const bool placed = which == 2 ? RexSwitchShareSystemCore() : RexSwitchSetCurrentThreadMask(prefer, 0x7);
  if (which == 2) (void)RexSwitchSetCurrentThreadPriorityOk(0x3B);
  REXLOG_INFO("[midway] helper {}: cores 0-{}, best {}{}", which, which == 2 ? 3 : 2, prefer, placed ? "" : " refused");
#endif
  PPCContext* ctx = rex::system::XThread::GetCurrentThread()->thread_state()->context();
  midway::g_random_at = int32_t(g_states[which] - kHigh);
  midway::g_effect_at = int32_t(g_states[which] + kRandomBytes - kHigh);
  midway::g_line_at = int32_t(g_states[which] + kLine - 0x827D0000u);
  const int32_t counts = int32_t(g_states[which] + kCounts - kHigh);
  midway::g_count_a_at = counts;
  midway::g_count_b_at = counts + 4;
  midway::g_count_c_at = counts + 8;
  g_ready.fetch_add(1);
  uint32_t seen = 0;
  std::unique_lock lock(g_lock);
  for (;;) {
    g_work.wait(lock, [&] { return g_open && g_round != seen; });
    seen = g_round;
    ++g_busy;
    lock.unlock();
    TakeJobs(*ctx, g_base);
    lock.lock();
    if (--g_busy == 0) g_done.notify_one();
  }
}

// The game thread and its helpers run fn for every job. Nothing is left running when it returns.
void Share(PPCContext& ctx, uint8_t* base, uint32_t count, void (*turn)(PPCContext&, uint8_t*, uint32_t)) {
  if (!count) return;
  {
    std::lock_guard lock(g_lock);
    g_job_count = count;
    g_turn = turn;
    g_base = base;
    g_next.store(0, std::memory_order_relaxed);
    ++g_round;
    g_open = true;
  }
  g_work.notify_all();
  TakeJobs(ctx, base);
  {
    std::unique_lock lock(g_lock);
    g_open = false;  // a helper that has not woken yet stays out of this round
    g_done.wait(lock, [] { return g_busy == 0; });
  }
  for (uint32_t state : g_states)  // what the helpers counted
    for (uint32_t i = 0; state && i < 3; ++i)
      if (const uint32_t steps = Word(base, state + kCounts + 4 * i)) {
        const uint32_t at = kHigh + uint32_t(midway::kCountsAt[i]);
        Store(base, at, Word(base, at) + steps);
        Store(base, state + kCounts + 4 * i, 0);
      }
}
template <std::vector<Job>& kJobs, void (*kTurn)(PPCContext&, uint8_t*, Job&)>
void ShareJobs(PPCContext& ctx, uint8_t* base, Tally& tally) {
  if (kJobs.empty()) return;
  const auto from = Clock::now();
  Share(ctx, base, uint32_t(kJobs.size()), [](PPCContext& c, uint8_t* b, uint32_t i) { kTurn(c, b, kJobs[i]); });
  ++tally.rounds;
  tally.jobs += kJobs.size();
  tally.ms += std::chrono::duration<double, std::milli>(Clock::now() - from).count();
}

// The helpers, started on the first call. True: they are there and this is the game thread.
bool Ready(PPCContext& ctx, uint8_t* base) {
  static const int32_t want = [] {
    const int32_t asked = REXCVAR_GET(midway_effect_helpers);
#if defined(__SWITCH__)
    if (RexSwitchSystemCore() < 0) return std::min(asked, 2);  // three cores
#endif
    return asked;
  }();
  if (want <= 0) return false;
  if (!g_game) {
    if (!Word(base, kSettings)) return false;  // made by the game's own first call
    // Each helper's random generator: the game's as it is now, moved on by a number of its own.
    const uint32_t block = rex::system::kernel_state()->memory()->SystemHeapAlloc(kStateBytes * kMost);
    if (!block) return false;
    for (uint32_t i = 0; i < uint32_t(want); ++i) {
      g_states[i] = block + i * kStateBytes;
      std::memset(base + g_states[i], 0, kStateBytes);
      std::memcpy(base + g_states[i], base + kHigh + midway::kRandomAt, kRandomBytes);
      base[g_states[i] + 2 * kOneRandom - 4] = 0;  // not in a physics step
      for (uint32_t one = g_states[i]; one < g_states[i] + 2 * kOneRandom - 4; one += kOneRandom) {
        for (uint32_t w = 1; w <= 624; ++w) Store(base, one + 4 * w, Word(base, one + 4 * w) ^ (0x9E3779B9u * (i * 624 + w)));
        Store(base, one, 624);  // all numbers used: the next one makes new ones
      }
    }
    g_game = &ctx;
    for (uint32_t i = 0; i < uint32_t(want); ++i) {
      g_threads[i] = rex::system::object_ref<rex::system::XHostThread>(
          new rex::system::XHostThread(rex::system::kernel_state(), 512 * 1024, 0, [i] { return Run(i); }));
      g_threads[i]->set_name(i == 0 ? "Effects 0" : i == 1 ? "Effects 1" : "Helper on core 3");
      g_threads[i]->Create();
    }
    REXLOG_INFO("[midway] {} helpers for the effects are started (midway_effect_helpers)", want);
  }
  return &ctx == g_game && g_ready.load(std::memory_order_acquire) == uint32_t(want);
}

void Update(PPCContext& ctx, uint8_t* base, Job& job) {
  if (!job.effect || Word(base, job.effect) != kEffectClass) return;  // (taken back, or ended since)
  ctx.r3.u64 = job.effect;
  ctx.f1.f64 = job.seconds;
  sub_824A3F98(ctx, base);
}
void Distance(PPCContext& ctx, uint8_t* base, Job& job) {
  ctx.r3.u64 = job.effect;
  ctx.r4.u64 = job.view;
  sub_824A38E0(ctx, base);
  job.answer = ctx.f1.f64;
}
void Report() {
  if (g_loops < 300) return;
  const auto now = Clock::now();
  REXLOG_INFO("[midway] effects: 300 frames in {:.1f} s; updates {:.0f} a frame in {:.2f} ms, distances {:.0f} a frame in {:.2f} ms ({} not asked in order); "
              "the loop's {:.0f} groups, {:.0f} updates, {:.2f} over a frame",
              std::chrono::duration<double>(now - g_since).count(), double(g_tally[0].jobs) / 300, g_tally[0].ms / 300,
              double(g_tally[1].jobs) / 300, g_tally[1].ms / 300, g_missed,
              double(g_groups) / 300, double(g_updated) / 300, double(g_over) / 300);
  g_tally[0] = g_tally[1] = {};
  g_loops = g_updated = g_over = g_groups = 0;
  g_since = now;
}
}  // namespace

namespace midway {
bool CrewReady(PPCContext& ctx, unsigned char* base) { return Ready(ctx, base); }
void CrewShare(PPCContext& ctx, unsigned char* base, uint32_t count, void (*turn)(PPCContext&, unsigned char*, uint32_t)) {
  Share(ctx, base, count, turn);
}

bool EffectLoop(PPCContext& ctx, unsigned char* base) {
  if (g_in_loop) return false;
  ++g_loops;
  g_groups += Word(base, ctx.r3.u32 + 8);
  g_in_loop = true;
  if (!Ready(ctx, base)) {
    sub_822DFC18(ctx, base);
    g_in_loop = false;
    Report();
    return true;
  }
  g_noting = true;
  g_updates.clear();
  g_used = 0;
  if (++g_frame == 0) {  // (the numbers came round)
    g_slots.assign(kSlots, {});
    g_frame = 1;
  }
  sub_822DFC18(ctx, base);  // its hook again: g_noting, so the game's loop runs
  g_noting = g_in_loop = false;
  const PPCContext kept = ctx;
  ShareJobs<g_updates, Update>(ctx, base, g_tally[0]);
  ctx = kept;
  Report();
  return true;
}

// sub_824A3F98 from the loop: noted down. True when it was.
bool EffectNoted(PPCContext& ctx, unsigned char* base) {
  if (g_in_loop) ++g_updated;
  if (!g_noting || &ctx != g_game) return false;
  const uint32_t effect = ctx.r3.u32;
  if (!base[effect + kMade] || Word(base, effect) != kEffectClass) return false;
  if (g_used >= kMostNoted) return false;  // (never seen: this one runs at once)
  Slot& slot = Find(effect);
  // Asked twice in one frame (it changed lists): the first one now, then this one as the game would.
  if (slot.at != kNone) {
    const PPCContext kept = ctx;
    Job first = g_updates[slot.at];
    g_updates[slot.at].effect = 0;
    slot.at = kNone;
    g_noting = false;
    Update(ctx, base, first);
    ctx = kept;
    sub_824A3F98(ctx, base);
    g_noting = true;
    return true;
  }
  slot.at = uint32_t(g_updates.size());
  g_updates.push_back({effect, 0, ctx.f1.f64, 0});
  return true;
}

// sub_824A3EC8, whether an effect is over: one that is has no update left to run (the game lets go of it next).
bool EffectOver(PPCContext& ctx, unsigned char* base) {
  static bool asking = false;
  if (!g_in_loop || asking) return false;
  const uint32_t effect = ctx.r3.u32;
  asking = true;
  sub_824A3EC8(ctx, base);
  asking = false;
  if (ctx.r3.u32 & 0xFF) ++g_over;
  if (g_noting && (ctx.r3.u32 & 0xFF) && !g_updates.empty() && g_updates.back().effect == effect) {
    Find(effect).at = kNone;
    g_updates.pop_back();
  }
  return true;
}

bool EffectDistances(PPCContext& ctx, unsigned char* base) {
  if (g_answered || g_noting || !Ready(ctx, base)) return false;
  const uint32_t list = ctx.r3.u32, view = ctx.r4.u32;
  const uint32_t first = Word(base, list + 428), count = Word(base, list + 432) & 0x3FFFFFFF;
  if (!first || count < 8 || count > 20000) return false;
  g_distances.clear();
  const bool all = Word(base, view + 420) != 0;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t effect = Word(base, first + 4 * i);
    if (!all && base[Word(base, effect + 476) + 64] == 1) continue;  // the game's loop does not ask for it
    g_distances.push_back({effect, view, 0, 0});
  }
  const PPCContext kept = ctx;
  ctx.r3.u64 = view;
  __imp__sub_824C83D8(ctx, base);  // the view's matrix is made when first asked for: now, not by several at once
  ctx = kept;
  ShareJobs<g_distances, Distance>(ctx, base, g_tally[1]);
  ctx = kept;
  g_answered = g_distances.size();
  g_ask = 0;
  if (g_answered) sub_8249FA60(ctx, base);
  else return false;
  g_answered = 0;
  return true;
}

bool EffectDistance(PPCContext& ctx, unsigned char* base) {
  (void)base;
  if (!g_answered || &ctx != g_game) return false;
  if (g_ask < g_answered && g_distances[g_ask].effect == ctx.r3.u32 && g_distances[g_ask].view == ctx.r4.u32) {
    ctx.f1.f64 = g_distances[g_ask++].answer;
    return true;
  }
  ++g_missed;
  return false;
}
}  // namespace midway
#endif
