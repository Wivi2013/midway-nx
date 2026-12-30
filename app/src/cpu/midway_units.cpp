// midway-nx (2026-12-29): the units' turns and their physics shared out over several cores.
//
// In the attack on Pearl Harbor these two loops of the simulation are the largest part of the game thread's frame (about 15 of 40 ms on
// the console, measured):
//   - sub_822E5A68, the physics. A fixed step of 0.05 s: a frame that took longer has more steps to make, so slow frames made
//     themselves slower. In a step every body has its turn (the virtual functions +4, +12 and +8).
//   - sub_8232ED80, every unit's own turn (virtual function +176). Here a job is a ship with all that stands on it (its guns aim from one
//     tree of matrices and share the ship's ammunition and crews), and all the planes are one: they keep each other's distance.
//     What a plane carries (its gunners) has a job for each plane, after the planes' own.
// Both are written out here as the game has them, but for one thing: the turns of the kinds named below are made first, by the game
// thread and its helpers together (midway_crew.h); then the others, in the list's order, one after another.
//
// What a turn shares with the others was measured, every guest load and store of the attack (race_census.cpp, RACE_UNITS=1): they read each
// other's places, and rarely (a hit, a shot, a new effect, who aims at whom) change something common. Those functions are listed in
// tools/midway_shared_functions.txt; tools/midway_thread_state.py puts a UnitsGuard at their start: one thread at a time while turns are shared, nothing otherwise.
#include "midway_call.h"
#include "midway_crew.h"
#include "midway_overrides.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

REXCVAR_DEFINE_BOOL(midway_share_physics, true, "Midway/CPU", "The planes' and ships' physics on several cores. false: one thread, as the game")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(midway_share_units, true, "Midway/CPU", "The units' own turns on several cores. false: one thread, as the game")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(midway_unit_times, false, "Midway/CPU", "Log what each kind of turn takes (with the two above off), or who holds the lock (with them on)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(sub_8232EA78);
REX_EXTERN(sub_820CBE78);
REX_EXTERN(sub_820F5AF0);
REX_EXTERN(sub_820C2330);
REX_EXTERN(sub_821D5B60);
REX_EXTERN(sub_8222EE50);
REX_EXTERN(sub_825618A8);
REX_EXTERN(sub_820C1140);
REX_EXTERN(sub_82282830);

namespace midway {
std::atomic<bool> g_units_shared{false};
static std::atomic<int64_t> g_units_waited_ns{0};
#if defined(RENUT_RACE_CENSUS)
bool RaceUnits(PPCContext& ctx);          // the census runs, and this is the game thread (race_census.cpp)
void RaceLoop(int loop);                  // a round of turns begins
void RaceTurn(int loop);                  // a turn begins (0: it ended)
void RaceHeld(int by);
void UnitsLock(uint32_t) { RaceHeld(1); }
void UnitsUnlock() { RaceHeld(-1); }
static bool g_kept = false;
void UnitsKeep(uint32_t) {
  if (!g_kept) g_kept = true, RaceHeld(1);
}
static void JobEnds() {
  if (g_kept) g_kept = false, RaceHeld(-1);
}
#else
// One thread at a time, the same one as often as it likes. What is done under it takes microseconds: a waiting thread stays awake.
static std::atomic<const void*> g_units_owner{nullptr};
static thread_local constinit char g_me = 0;
static uint32_t g_units_deep = 0;  // the owner's
// midway_unit_times: how often each function took the lock, how long it held it and how long it was waited for.
struct Held {
  uint32_t function = 0, times = 0;
  double held = 0, waited = 0;
};
static std::vector<Held> g_held;
static size_t g_held_now = 0;
static std::chrono::steady_clock::time_point g_held_from;
static bool g_held_noted = false;
static void Rest(uint32_t times) {
#if defined(__SWITCH__)
  if (times > 2) return std::this_thread::sleep_for(std::chrono::microseconds(20));
#endif
  (void)times;
  std::this_thread::yield();
}
void UnitsLock(uint32_t function) {
  if (g_units_owner.load(std::memory_order_relaxed) == &g_me) {
    ++g_units_deep;
    return;
  }
  const void* none = nullptr;
  double waited = 0;
  if (!g_units_owner.compare_exchange_strong(none, &g_me, std::memory_order_acquire, std::memory_order_relaxed)) {
    const auto from = std::chrono::steady_clock::now();
    for (uint32_t i = 1;; ++i) {
      none = nullptr;
      if (!g_units_owner.load(std::memory_order_relaxed) &&
          g_units_owner.compare_exchange_weak(none, &g_me, std::memory_order_acquire, std::memory_order_relaxed))
        break;
#if defined(__aarch64__)
      __asm__ volatile("yield");
#else
      __builtin_ia32_pause();
#endif
      // (a yield lets no thread of a lower priority run, and the owner may be one that waits for this core)
      if (i % 512 == 0) Rest(i / 512);
    }
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count();
    g_units_waited_ns.fetch_add(ns, std::memory_order_relaxed);
    waited = double(ns) / 1e6;
  }
  g_units_deep = 1;
  if (g_held_noted) {
    auto h = std::find_if(g_held.begin(), g_held.end(), [&](const Held& x) { return x.function == function; });
    if (h == g_held.end()) h = g_held.insert(h, Held{function});
    ++h->times, h->waited += waited;
    g_held_now = size_t(h - g_held.begin());
    g_held_from = std::chrono::steady_clock::now();
  }
}
void UnitsUnlock() {
  if (--g_units_deep) return;
  if (g_held_noted) g_held[g_held_now].held += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_held_from).count();
  g_units_owner.store(nullptr, std::memory_order_release);
}
static thread_local constinit bool g_kept = false;
void UnitsKeep(uint32_t function) {
  if (!g_kept) g_kept = true, UnitsLock(function);
}
static void JobEnds() {
  if (g_kept) g_kept = false, UnitsUnlock();
}
#endif
}  // namespace midway

namespace {
using Clock = std::chrono::steady_clock;
// The kinds whose turns are shared, by their function.
constexpr uint32_t kPhysicsKinds[] = {0x82266F88u, 0x8226F8A0u, 0x8229EA38u, 0x822A7328u};
constexpr uint32_t kUnitKinds[] = {0x820CDF70u, 0x821CAB30u, 0x821CEB38u, 0x82267260u, 0x82287E50u, 0x822905F0u, 0x822A6F18u, 0x822CC4A8u, 0x822D3568u, 0x822D8208u};

constexpr uint32_t kFormation = 0x82287E50u;
constexpr uint32_t kPlanes[] = {0x822A6F18u, 0x822D3568u};

uint32_t Word(const uint8_t* base, uint32_t at) {
  uint32_t w;
  std::memcpy(&w, base + at, 4);
  return __builtin_bswap32(w);
}
void Store(uint8_t* base, uint32_t at, uint32_t w) {
  w = __builtin_bswap32(w);
  std::memcpy(base + at, &w, 4);
}
float Float(const uint8_t* base, uint32_t at) { return std::bit_cast<float>(Word(base, at)); }
void Store(uint8_t* base, uint32_t at, float f) { Store(base, at, std::bit_cast<uint32_t>(f)); }
uint32_t Method(const uint8_t* base, uint32_t object, uint32_t slot) { return Word(base, Word(base, object) + slot); }
void Virtual(PPCContext& ctx, uint8_t* base, uint32_t object, uint32_t slot) {
  ctx.r3.u64 = object;
  midway::Call(Method(base, object, slot), ctx, base);
}
template <size_t N>
bool Among(const uint32_t (&kinds)[N], uint32_t f) {
  return std::find(kinds, kinds + N, f) != kinds + N;
}

// What each kind of turn takes (midway_unit_times).
struct Kind {
  uint32_t function = 0, loop = 0;
  uint64_t turns = 0;
  double ms = 0;
};
std::vector<Kind> g_kinds;
bool g_times = false;
struct Timed {
  Timed(uint32_t loop, uint32_t function) : loop_(loop), function_(function) {
    if (g_times) from_ = Clock::now();
  }
  ~Timed() {
    if (!g_times) return;
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - from_).count();
    auto k = std::find_if(g_kinds.begin(), g_kinds.end(), [&](const Kind& x) { return x.function == function_ && x.loop == loop_; });
    if (k == g_kinds.end()) k = g_kinds.insert(k, Kind{function_, loop_});
    ++k->turns, k->ms += ms;
  }
  uint32_t loop_, function_;
  Clock::time_point from_;
};

// A round of shared turns.
std::vector<uint32_t> g_turns;    // bodies or units
// The units' jobs: g_turns in groups, each in the game's order.
struct Group {
  uint32_t key = 0, frame = 0, count = 0, from = 0;
  bool later = false;  // after the planes' job
  bool first = false;  // a formation: goes through its list of ships, and a ship that sinks is taken out of it: before all other jobs
};
constexpr uint32_t kGroupSlots = 4096;
std::vector<Group> g_groups(kGroupSlots);
std::vector<uint32_t> g_used, g_of;  // the groups in use, and each unit's
std::vector<uint32_t> g_sorted;
std::atomic<bool> g_planes_done{false};
std::atomic<uint32_t> g_formations{0};  // still to be done
std::vector<float> g_took;  // each job's ms
double g_first = 0, g_second = 0;  // f1 and f2 of the turns
struct {
  uint64_t frames = 0, steps = 0, bodies = 0, units = 0;
  double physics = 0, physics_shared = 0, turns = 0, turns_shared = 0, sorted = 0;
  uint64_t groups = 0;
  double world = 0, shown = 0;  // of the physics: what follows the bodies in a step, and the bodies shown between two steps
  double all = 0, longest = 0, waited = 0;  // the jobs' time on every core, a frame's longest job, the wait for the lock
} g_stats;

double Since(Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); }

bool Ready(PPCContext& ctx, uint8_t* base) {
#if defined(RENUT_RACE_CENSUS)
  (void)base;
  return midway::RaceUnits(ctx);
#else
  return midway::CrewReady(ctx, base);
#endif
}
void (*g_job)(PPCContext&, uint8_t*, uint32_t) = nullptr;
void Round(PPCContext& ctx, uint8_t* base, int loop, uint32_t count, void (*turn)(PPCContext&, uint8_t*, uint32_t)) {
  if (!count) return;
  const PPCContext kept = ctx;
  midway::g_units_shared.store(true, std::memory_order_relaxed);
#if defined(RENUT_RACE_CENSUS)
  midway::RaceLoop(loop);
  for (uint32_t i = 0; i < count; ++i) {
    midway::RaceTurn(loop);
    turn(ctx, base, i);
    midway::JobEnds();
    midway::RaceTurn(0);
  }
#else
  (void)loop;
  g_job = turn;
  midway::CrewShare(ctx, base, count, [](PPCContext& c, uint8_t* b, uint32_t i) {
    g_job(c, b, i);
    midway::JobEnds();
  });
#endif
  midway::g_units_shared.store(false, std::memory_order_relaxed);
  ctx = kept;
}

// A body's turn in a physics step.
void BodyTurn(PPCContext& ctx, uint8_t* base, uint32_t body) {
  // The byte that says "in a physics step": the thread's own (tools/midway_thread_state.py).
  const uint32_t in_step = 0x82890000u + uint32_t(midway::g_random_at) + 5004;
  ctx.f1.f64 = g_first, ctx.f2.f64 = g_second;
  Virtual(ctx, base, body, 4);
  Virtual(ctx, base, body, 12);
  base[in_step] = 1;
  ctx.f1.f64 = g_first;
  Virtual(ctx, base, body, 8);
  base[in_step] = 0;
}
bool Moves(const uint8_t* base, uint32_t body) {
  const uint32_t state = Word(base, body + 4);
  return !base[state + 114] && base[state + 209];
}

// The units that had their turn in this frame's round.
constexpr uint32_t kSlots = 4096;
struct Slot {
  uint32_t unit = 0, frame = 0;
};
std::vector<Slot> g_had(kSlots);
uint32_t g_frame = 0;
bool Had(uint32_t unit, bool note) {
  for (uint32_t i = (unit * 0x9E3779B1u) >> 20;; i = (i + 1) & (kSlots - 1)) {
    Slot& s = g_had[i];
    if (s.frame != g_frame) {
      if (note) s = {unit, g_frame};
      return false;
    }
    if (s.unit == unit) return true;
  }
}

// The jobs of this frame's units, the largest first.
void Sort(const uint8_t* base) {
  g_used.clear(), g_of.clear();
  for (const uint32_t unit : g_turns) {
    uint32_t root = unit;
    for (uint32_t up, deep = 0; deep < 16 && (up = Word(base, root + 64)); ++deep) root = up;
    const bool plane = Among(kPlanes, Method(base, root, 176)), later = plane && unit != root;
    const bool formation = Method(base, unit, 176) == kFormation;
    const uint32_t key = formation ? unit + 2 : plane && !later ? 1 : root;
    uint32_t i = (key * 0x9E3779B1u) >> 20;
    while (g_groups[i].frame == g_frame && g_groups[i].key != key) i = (i + 1) & (kGroupSlots - 1);
    if (g_groups[i].frame != g_frame) g_groups[i] = {key, g_frame, 0, 0, later && !formation, formation}, g_used.push_back(i);
    ++g_groups[i].count, g_of.push_back(i);
  }
  std::sort(g_used.begin(), g_used.end(), [](uint32_t a, uint32_t b) {
    const Group &x = g_groups[a], &y = g_groups[b];
    if (x.first != y.first) return x.first;
    if (x.later != y.later) return y.later;
    return (x.key == 1) != (y.key == 1) ? x.key == 1 : x.count > y.count;
  });
  uint32_t at = 0;
  for (const uint32_t i : g_used) g_groups[i].from = at, at += g_groups[i].count, g_groups[i].count = 0;
  g_sorted.resize(g_turns.size());
  for (size_t n = 0; n < g_turns.size(); ++n) {
    Group& g = g_groups[g_of[n]];
    g_sorted[g.from + g.count++] = g_turns[n];
  }
}

// The engine sounds that look for the nearest ships and planes, when the round is over: the search goes through all the units and writes in them.
struct Engine {
  uint32_t self, table, unit;
};
std::vector<Engine> g_engines;  // under the lock
void EngineSoundsLeft(PPCContext& ctx, uint8_t* base) {
  const PPCContext kept = ctx;
  for (const Engine& e : g_engines)
    if (Word(base, e.self) == e.table && Word(base, e.self + 12) == e.unit) ctx.r3.u64 = e.self, sub_82282830(ctx, base);
  g_engines.clear();
  ctx = kept;
}

void Report() {
  if (++g_stats.frames < 300) return;
  auto& s = g_stats;
  REXLOG_INFO("[midway] units, a frame: physics {:.2f} ms ({:.2f} steps, {:.0f} shared turns in {:.2f} ms, {:.2f} ms after them, {:.2f} ms between the steps), turns {:.2f} ms ({:.0f} shared in {:.2f} ms, {:.0f} jobs ready after {:.2f} ms; in all {:.2f} ms, the longest {:.2f}, {:.2f} waiting for the lock)",
              s.physics / 300, double(s.steps) / 300, double(s.bodies) / 300, s.physics_shared / 300, s.world / 300, s.shown / 300, s.turns / 300, double(s.units) / 300,
              s.turns_shared / 300, double(s.groups) / 300, s.sorted / 300, s.all / 300, s.longest / 300, s.waited / 300);
  s = {};
  if (!g_times) return;
#if !defined(RENUT_RACE_CENSUS)
  midway::g_held_noted = true;
  std::sort(midway::g_held.begin(), midway::g_held.end(), [](const auto& a, const auto& b) { return a.held > b.held; });
  for (size_t i = 0; i < midway::g_held.size() && i < 12; ++i) {
    const auto& h = midway::g_held[i];
    REXLOG_INFO("[midway]   lock {:08X}: {:.1f} times a frame, held {:.3f} ms, waited for {:.3f} ms", h.function, double(h.times) / 300, h.held / 300, h.waited / 300);
  }
  midway::g_held.clear();
#endif
  std::sort(g_kinds.begin(), g_kinds.end(), [](const Kind& a, const Kind& b) { return a.ms > b.ms; });
  for (size_t i = 0; i < g_kinds.size() && i < 24; ++i)
    REXLOG_INFO("[midway]   {} {:08X}: {:.3f} ms a frame, {:.1f} turns", g_kinds[i].loop == 1 ? "physics" : "turn   ", g_kinds[i].function,
                g_kinds[i].ms / 300, double(g_kinds[i].turns) / 300);
  g_kinds.clear();
}
}  // namespace

// An engine sound's turn (r3, f1 the frame's time). It waits (+144) until it may look for the nearest units again: so many a frame may; the
// others put their time in the frame's list of the four longest waits, which says who is next.
bool midway::EngineSound(PPCContext& ctx, unsigned char* base) {
  constexpr uint32_t kSounds = 0x82840000u, kFour = kSounds - 2848, kLeast = kSounds - 2828, kLooked = kSounds - 2824, kMay = 0x827A0000u + 8028;
  const uint32_t self = ctx.r3.u32;
  const float waited = Float(base, self + 144), time = float(double(waited) + ctx.f1.f64);
  if (waited < Float(base, kLeast)) {
    Store(base, self + 144, time);
    return true;
  }
  const bool shared = g_units_shared.load(std::memory_order_relaxed);
  if (shared) UnitsLock(0x82282A30u);
  const bool look = int32_t(Word(base, kLooked)) < int32_t(Word(base, kMay));
  if (look) {
    Store(base, kLooked, Word(base, kLooked) + 1);
    Store(base, self + 144, Float(base, 0x82000000u + 2560));
    if (shared) g_engines.push_back({self, Word(base, self), Word(base, self + 12)});
  } else {
    for (uint32_t i = 0; i < 4; ++i)
      if (Float(base, kFour + 4 * i) < time) {
        std::memmove(base + kFour + 4 * (i + 1), base + kFour + 4 * i, 4 * (3 - i));
        Store(base, kFour + 4 * i, time);
        break;
      }
  }
  if (shared) UnitsUnlock();
  else if (look) sub_82282830(ctx, base);
  return true;
}

// Every unit's turn, then those that ended three frames ago are let go. r3 the world, f1 the frame's time.
REX_HOOK_RAW(sub_8232ED80) {
  static const bool on = REXCVAR_GET(midway_share_units);
  g_times = REXCVAR_GET(midway_unit_times);
  const auto from = Clock::now();
  const PPCContext kept = ctx;
  const uint32_t world = kept.r3.u32;
  ctx.r1.u64 = ctx.r1.u32 - 256;
  Store(base, ctx.r1.u32, kept.r1.u32);
  const auto first = [&] { return Word(base, Word(base, world + 4)); };
  if (++g_frame == 0) g_had.assign(kSlots, {}), g_frame = 1;
  if (on && Ready(ctx, base)) {
    g_turns.clear();
    for (uint32_t unit = first(); unit && g_turns.size() < kSlots / 2; unit = Word(base, unit + 60))
      if (base[unit + 112] && Among(kUnitKinds, Method(base, unit, 176))) g_turns.push_back(unit), Had(unit, true);
    g_first = kept.f1.f64;
    const auto shared = Clock::now();
    Sort(base);
    // The matrices the units ask each other for are made when first asked: here, so that no two threads make the same one.
    for (uint32_t unit = first(); unit; unit = Word(base, unit + 60))
      if (base[unit + 112] && !base[unit + 220]) ctx.r3.u64 = unit, sub_820C1140(ctx, base);
    g_took.assign(g_used.size(), 0.0f);
    g_stats.sorted += Since(shared), g_stats.groups += g_used.size();
    const auto turn = [](PPCContext& c, uint8_t* b, uint32_t i) {
      const Group& g = g_groups[g_used[i]];
      for (uint32_t n = 1; !g.first && g_formations.load(std::memory_order_acquire); ++n)
        if (n % 256 == 0) std::this_thread::yield();
      // (the planes' job is the first: some thread is at it)
      for (uint32_t n = 1; g.later && !g_planes_done.load(std::memory_order_acquire); ++n)
        if (n % 256 == 0) std::this_thread::yield();
      const auto job = Clock::now();
      for (uint32_t n = g.from; n < g.from + g.count; ++n) {
        const uint32_t unit = g_sorted[n];
        if (!b[unit + 112]) continue;  // (ended by another one's turn)
        c.f1.f64 = g_first;
        Virtual(c, b, unit, 176);
      }
      if (g.key == 1) g_planes_done.store(true, std::memory_order_release);
      if (g.first) g_formations.fetch_sub(1, std::memory_order_release);
      g_took[i] = float(Since(job));
    };
    uint32_t formations = 0;
    while (formations < g_used.size() && g_groups[g_used[formations]].first) ++formations;
    g_formations.store(formations, std::memory_order_relaxed);
    g_planes_done.store(formations == g_used.size() || g_groups[g_used[formations]].key != 1, std::memory_order_relaxed);
    Round(ctx, base, 3, uint32_t(g_used.size()), turn);
    size_t most = 0;
    for (size_t i = 0; i < g_used.size(); ++i) g_stats.all += g_took[i], most = g_took[i] > g_took[most] ? i : most;
    if (!g_used.empty()) {
      g_stats.longest += g_took[most];
      if (g_stats.frames == 299) {
        const Group& g = g_groups[g_used[most]];
        REXLOG_INFO("[midway]   longest job now: {:.2f} ms, {} units, root {:08X} kind {:08X}", g_took[most], g.count, g.key,
                    Method(base, g_sorted[g.from], 176));
      }
    }
    EngineSoundsLeft(ctx, base);
    g_stats.waited += double(midway::g_units_waited_ns.exchange(0, std::memory_order_relaxed)) / 1e6;
    g_stats.turns_shared += Since(shared);
    g_stats.units += g_turns.size();
  }
  for (uint32_t before = 0, unit = first(); unit;) {
    if (!Had(unit, false)) {
      if (base[unit + 112]) {
        Timed timed(3, g_times ? Method(base, unit, 176) : 0);
        ctx.f1 = kept.f1;
        Virtual(ctx, base, unit, 176);
      } else if (int32_t(Word(base, unit + 116)) > 0) {
        Store(base, unit + 116, Word(base, unit + 116) + 1);
      }
    }
    // (its turn may have taken it out of the list)
    const uint32_t is = before ? Word(base, before + 60) : first();
    if (is == unit) before = unit, unit = Word(base, unit + 60);
    else unit = is;
  }
  for (uint32_t before = 0, unit = first(); unit;) {
    if (!base[unit + 112] && int32_t(Word(base, unit + 116)) >= 3) {
      ctx.r4.u64 = 1;
      Virtual(ctx, base, unit, 0);
      unit = before ? Word(base, before + 60) : first();
    } else {
      before = unit, unit = Word(base, unit + 60);
    }
  }
  ctx.r3.u64 = world;
  ctx.f1 = kept.f1;
  sub_8232EA78(ctx, base);
  ctx = kept;
  g_stats.turns += Since(from);
  Report();
}

// The physics: as many steps as the time that has passed holds, then every body shown between its last two places. f1 the frame's time.
REX_HOOK_RAW(sub_822E5A68) {
  static const bool on = REXCVAR_GET(midway_share_physics);
  constexpr uint32_t kHigh = 0x82840000u, kLeft = kHigh - 2336, kNow = kHigh - 2332, kSteps = kHigh - 2328, kShown = kHigh - 2324, kList = kHigh - 2320;
  constexpr uint32_t kGame = 0x827D0000u + 5756;
  g_times = REXCVAR_GET(midway_unit_times);
  const auto from = Clock::now();
  const float step = Float(base, 0x82020000u - 14220);
  const PPCContext kept = ctx;
  ctx.r1.u64 = ctx.r1.u32 - 256;
  Store(base, ctx.r1.u32, kept.r1.u32);
  const float passed = float(kept.f1.f64);
  Store(base, kLeft, Float(base, kLeft) - Float(base, kNow));
  Store(base, kNow, Float(base, kNow) + passed);
  const uint32_t game = Word(base, kGame);
  if (Word(base, game + 3252) == 2 && int32_t(Word(base, Word(base, game + 3308) + 156)) < 8) {
    Store(base, kNow, 0.0f), Store(base, kLeft, 0.0f);
    ctx = kept;
    return;
  }
  const uint32_t end = Word(base, kList + 4);
  while (!(Float(base, kNow) < step)) {
    Store(base, kLeft, Float(base, kLeft) + step);
    Store(base, kSteps, Word(base, kSteps) + 1);
    ++g_stats.steps;
    g_first = step, g_second = float(step - Float(base, kShown));
    const bool share = on && Ready(ctx, base);
    if (share) {
      g_turns.clear();
      for (uint32_t node = Word(base, end); node != end; node = Word(base, node)) {
        const uint32_t body = Word(base, node + 8);
        if (Moves(base, body) && Among(kPhysicsKinds, Method(base, body, 8))) g_turns.push_back(body);
      }
      const auto shared = Clock::now();
      Round(ctx, base, 1, uint32_t(g_turns.size()), [](PPCContext& c, uint8_t* b, uint32_t i) {
        if (Moves(b, g_turns[i])) BodyTurn(c, b, g_turns[i]);
      });
      g_stats.physics_shared += Since(shared);
      g_stats.bodies += g_turns.size();
    }
    for (uint32_t node = Word(base, end); node != end; node = Word(base, node)) {
      const uint32_t body = Word(base, node + 8);
      if (!Moves(base, body)) continue;
      const uint32_t kind = Method(base, body, 8);
      if (share && Among(kPhysicsKinds, kind)) continue;  // it had its turn (or is a new one: from the next step on)
      Timed timed(1, kind);
      BodyTurn(ctx, base, body);
    }
    const auto after = Clock::now();
    if (!Word(base, 0x827D0000u + 4036)) sub_820CBE78(ctx, base);
    ctx.r3.u64 = Word(base, 0x827D0000u + 4036);
    ctx.f1.f64 = step;
    sub_820C2330(ctx, base);
    if (!Word(base, 0x827D0000u + 8080)) sub_820F5AF0(ctx, base);
    ctx.r3.u64 = Word(base, 0x827D0000u + 8080);
    ctx.f1.f64 = step;
    sub_821D5B60(ctx, base);
    Store(base, kNow, Float(base, kNow) - step);
    Store(base, kShown, 0.0f);
    ctx.r3.u64 = Word(base, kGame) + 3248;
    ctx.r5.u64 = 1;
    ctx.f1.f64 = step;
    sub_8222EE50(ctx, base);
    g_stats.world += Since(after);
  }
  Store(base, kLeft, Float(base, kNow) + Float(base, kLeft));
  if (passed > 0 && Float(base, kNow) > 0) {
    const auto after = Clock::now();
    const bool share = on && Ready(ctx, base);
    g_first = Float(base, kNow), g_second = float(Float(base, kNow) - Float(base, kShown));
    for (uint32_t round = 0; round < 2; ++round) {
      g_turns.clear();
      for (uint32_t node = Word(base, end); node != end;) {
        const uint32_t body = Word(base, node + 8), state = Word(base, body + 4);
        if (base[state + 114]) {  // it ended: off the list
          Store(base, body + 16, kList), Store(base, body + 20, end);
          const uint32_t next = Word(base, node), last = Word(base, node + 4);
          Store(base, last, next), Store(base, next + 4, last);
          Store(base, kList + 8, Word(base, kList + 8) - 1);
          ctx.r3.u64 = node;
          sub_825618A8(ctx, base);
          node = next;
          continue;
        }
        Virtual(ctx, base, body, 16);
        if (ctx.r3.u32 == round && base[Word(base, body + 4) + 209]) {
          ctx.f1.f64 = Float(base, kNow), ctx.f2.f64 = float(Float(base, kNow) - Float(base, kShown));
          if (share && Among(kPhysicsKinds, Method(base, body, 8))) g_turns.push_back(body);
          else Virtual(ctx, base, body, 4);
        }
        node = Word(base, node);
      }
      Round(ctx, base, 1, uint32_t(g_turns.size()), [](PPCContext& c, uint8_t* b, uint32_t i) {
        c.f1.f64 = g_first, c.f2.f64 = g_second;
        Virtual(c, b, g_turns[i], 4);
      });
    }
    g_stats.shown += Since(after);
    Store(base, kShown, Float(base, kNow));
  }
  ctx = kept;
  g_stats.physics += Since(from);
}
