// midway-nx (2026-12-28): race_census.h's records. The game thread's frame in parts:
//   0 the simulation and the rest   1-4 the four shadow maps' lists   5 the other lists   6 the lists turned into draws
// A window runs from one frame's draws (6) to the next frame's: what 6 would overlap with if it ran on another core.
// race_census.h comes after the SDK headers: it takes over a store intrinsic they use

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "cpu/race_census.h"
#include "midway_crew.h"

thread_local RexMissSite* rex_miss_last = nullptr;
thread_local uint32_t rex_race_ea = 0;

namespace {
constexpr int kParts = 7;
struct Word {
  uint32_t window;
  uint8_t read, wrote;       // by part, a bit each
  uint8_t rstep, wstep;      // the stream census: 1 + the passes finished when the lists' code last read / wrote it
  uint32_t draw_r, draw_w;   // part 6's last lines
  uint32_t other_r, other_w; // the other parts' last lines
  uint32_t map_w;            // the last line that wrote it in a shadow map's part
  uint8_t held_w, held_r;    // ... in a guarded function
  uint16_t fx_w, fx_r;       // the effects' census: the last effect that wrote / read it (0xFFFF: the loop's own code)
};
std::atomic<Word*> g_pages[1 << 16];
std::vector<RexMissSite*> g_sites{nullptr};
std::mutex g_lock;
std::atomic<uint32_t> g_main{0};
const uint8_t* g_race_base = nullptr;
uint32_t g_window = 1, g_frames = 0;
int g_part = 0;
bool g_stream = false;       // RACE_STREAM=1: which memory pass i's draws share with the building of the passes after it
bool g_lists = false;        // between the frame's first list and its draws
uint32_t g_step = 0, g_pass = 0;
bool g_fx = false;           // RACE_EFFECTS=1: what the effects share in their three loops (update 1, distance 2, vertices 3)
uint32_t g_fx_loop = 0, g_fx_one = 0, g_fx_next = 0;
uint32_t g_stack_lo = 0, g_stack_hi = 0;
bool g_on = false;
int g_held = 0;              // guarded functions the game thread is in
const PPCContext* g_ctx = nullptr;

struct Seen {
  uint64_t n = 0;
  uint32_t ea = 0, first = 0, last = 0, frames = 0;
  uint32_t calls[14] = {};   // the return addresses of the first one's second side
};
std::unordered_map<uint64_t, Seen> g_seen[4];  // 0 draw wrote / other read, 1 draw wrote / other wrote, 2 draw read / other wrote, 3 map/map
std::unordered_map<uint32_t, uint32_t> g_parts_of[4];

uint32_t Id(RexMissSite& s) {
  if (!s.id) {
    std::lock_guard l(g_lock);
    if (!s.id) {
      g_sites.push_back(&s);
      s.id = uint32_t(g_sites.size() - 1);
    }
  }
  return s.id;
}
Word& At(uint32_t ea) {
  if (ea >= 0xA0000000u) ea = (ea & 0x1FFFFFFFu) | 0xA0000000u;  // the physical memory's views
  auto& p = g_pages[ea >> 16];
  Word* w = p.load(std::memory_order_acquire);
  if (!w) {
    Word* fresh = static_cast<Word*>(std::calloc(0x4000, sizeof(Word)));
    if (p.compare_exchange_strong(w, fresh)) w = fresh;
    else std::free(fresh);
  }
  Word& x = w[(ea & 0xFFFF) >> 2];
  if (x.window != g_window) x = Word{g_window};
  return x;
}
void Note(int kind, uint32_t a, uint32_t b, uint32_t ea, int part) {
  Seen& s = g_seen[kind][uint64_t(a) << 32 | b];
  if (!s.n++) {
    s.first = g_frames, s.ea = ea;
    if (g_ctx && g_fx_one) {
      const uint8_t* base = g_race_base;
      const auto word = [&](uint32_t at) { uint32_t w; std::memcpy(&w, base + at, 4); return __builtin_bswap32(w); };
      uint32_t sp = g_ctx->r1.u32;
      for (uint32_t& c : s.calls) {
        if (sp < g_stack_lo || sp >= g_stack_hi) break;
        sp = word(sp);
        if (sp < g_stack_lo || sp >= g_stack_hi) break;
        c = word(sp - 8);
      }
    }
  }
  if (s.last != g_frames || !s.frames) ++s.frames;
  s.last = g_frames;
  (void)part;
}
bool Ours(uint32_t ea) {
  if (!g_on || GetCurrentThreadId() != g_main.load(std::memory_order_relaxed)) return false;
  return ea < g_stack_lo || ea >= g_stack_hi;
}
void WriteCalls(std::FILE* f);
void Write(const char* name) {
  std::FILE* f = std::fopen(name, "w");
  if (!f) return;
  static const char* kinds[] = {"draw-wrote/other-read", "draw-wrote/other-wrote", "draw-read/other-wrote", "map/map"};
  std::fprintf(f, "# frames %u\n", g_frames);
  for (int k = 0; k < 4; ++k)
    for (auto& [key, s] : g_seen[k]) {
      const RexMissSite *a = g_sites[key >> 32], *b = g_sites[uint32_t(key) & 0x0FFFFFFF];
      std::fprintf(f, "%s|%u|%s:%u|%s:%u|%llu|%u|%08X", kinds[k], uint32_t(key) >> 28, a ? a->file : "?", a ? a->line : 0, b ? b->file : "?",
                   b ? b->line : 0, (unsigned long long)s.n, s.frames, s.ea);
      if (s.calls[0]) {
        std::fprintf(f, "|");
        for (uint32_t c : s.calls)
          if (c) std::fprintf(f, " %08X", c);
      }
      std::fputc('\n', f);
    }
  WriteCalls(f);
  std::fclose(f);
}
}  // namespace

void RexRaceLoad(RexMissSite& site, uint32_t ea, uint32_t bytes) {
  rex_miss_last = &site;
  rex_race_ea = ea;
  if (!Ours(ea)) return;
  if (g_fx && !g_fx_loop) return;
  const uint32_t id = Id(site), from = ea & ~3u, end = ea + bytes;
  if (g_fx) {
    const uint16_t me = g_fx_one ? uint16_t(g_fx_one) : 0xFFFF;
    for (uint32_t a = from; a < end; a += 4) {
      Word& w = At(a);
      if (w.fx_w && w.fx_w != me && !(g_held && w.held_w)) Note(0, w.draw_w, id | (g_fx_loop + (g_fx_one ? 0 : 4) + (w.fx_w == 0xFFFF ? 8 : 0)) << 28, a, 0);
      w.fx_r = me, w.draw_r = id, w.held_r = g_held > 0;
    }
    return;
  }
  if (g_stream) {
    if (g_part != 6 && !g_lists) return;
    for (uint32_t a = from; a < end; a += 4) {
      Word& w = At(a);
      if (g_part != 6) w.rstep = uint8_t(g_step + 1), w.other_r = id;
      else if (g_pass && w.wstep > g_pass) Note(2, id, w.other_w | std::min(g_pass, 15u) << 28, a, 0);
    }
    return;
  }
  for (uint32_t a = from; a < end; a += 4) {
    Word& w = At(a);
    if (g_part == 6) {
      w.draw_r = id;
    } else {
      if (w.wrote & 0x40) Note(0, w.draw_w, id | uint32_t(g_part) << 28, a, g_part);
      if (g_part >= 1 && g_part <= 4 && (w.wrote & 0x1E & ~(1 << g_part))) Note(3, w.map_w, id | uint32_t(g_part) << 28, a, g_part);
      w.other_r = id;
    }
    w.read |= uint8_t(1 << g_part);
  }
}

void RexRaceStore(RexMissSite& site, uint32_t ea, uint32_t bytes, bool changed) {
  rex_miss_last = &site;
  if (!Ours(ea)) return;
  if (g_fx && !g_fx_loop) return;
  const uint32_t id = Id(site), from = ea & ~3u, end = ea + bytes;
  if (g_fx) {
    const uint16_t me = g_fx_one ? uint16_t(g_fx_one) : 0xFFFF;
    for (uint32_t a = from; a < end; a += 4) {
      Word& w = At(a);
      if (w.fx_w && w.fx_w != me && !(g_held && w.held_w)) Note(1, w.draw_w, id | (g_fx_loop + (g_fx_one ? 0 : 4) + (w.fx_w == 0xFFFF ? 8 : 0)) << 28, a, 0);
      if (w.fx_r && w.fx_r != me && changed && !(g_held && w.held_r)) Note(2, w.draw_r, id | (g_fx_loop + (g_fx_one ? 0 : 4) + (w.fx_r == 0xFFFF ? 8 : 0)) << 28, a, 0);
      w.fx_w = me, w.draw_w = id, w.held_w = g_held > 0;
    }
    return;
  }
  if (g_stream) {
    if (g_part != 6 && !g_lists) return;
    for (uint32_t a = from; a < end; a += 4) {
      Word& w = At(a);
      if (g_part != 6) {
        if (changed) w.wstep = uint8_t(g_step + 1), w.other_w = id;
      } else if (g_pass) {
        if (w.rstep > g_pass) Note(0, id, w.other_r | std::min(g_pass, 15u) << 28, a, 0);
        if (w.wstep > g_pass) Note(1, id, w.other_w | std::min(g_pass, 15u) << 28, a, 0);
      }
    }
    return;
  }
  for (uint32_t a = from; a < end; a += 4) {
    Word& w = At(a);
    if (g_part == 6) {
      w.draw_w = id;
      w.wrote |= 0x40;
      continue;
    }
    const uint32_t other = id | uint32_t(g_part) << 28;
    if (w.wrote & 0x40) Note(1, w.draw_w, other, a, g_part);
    if ((w.read & 0x40) && changed) Note(2, w.draw_r, other, a, g_part);
    if (g_part >= 1 && g_part <= 4) {
      if ((w.wrote | w.read) & 0x1E & ~(1 << g_part)) Note(3, w.map_w ? w.map_w : w.other_r, other, a, g_part);
      w.map_w = id;
    }
    w.other_w = id;
    w.wrote |= uint8_t(1 << g_part);
  }
}
// The graphics calls (the renderer's hooks): how many the game thread makes in each part, and with the draws' overlap.
static std::unordered_map<const char*, std::array<uint64_t, 10>> g_calls;
void RexRaceHook(const char* name) {
  if (!g_on || GetCurrentThreadId() != g_main.load(std::memory_order_relaxed)) return;
  ++g_calls[name][g_part == 0 && g_lists ? 7 : g_part];
}
void RexMissPrefetch(uint32_t) {}
void RexMissPrefetchFar(uint32_t) {}
void RexTextCensus(int, uint32_t) {}

namespace {
void WriteCalls(std::FILE* f) {
  for (auto& [name, n] : g_calls) {
    std::fprintf(f, "#call %s", name);
    for (uint64_t c : n) std::fprintf(f, " %llu", (unsigned long long)c);
    std::fputc('\n', f);
  }
}
}  // namespace

REX_EXTERN(__imp__sub_824BF088);
REX_EXTERN(__imp__sub_8239CBA8);
REX_EXTERN(__imp__sub_8253D398);
REX_EXTERN(__imp__sub_8253CB78);
REX_EXTERN(__imp__sub_8253CE58);
REX_EXTERN(__imp__sub_822DFC18);
REX_EXTERN(__imp__sub_8249FA60);
REX_EXTERN(__imp__sub_8249EF00);
REX_EXTERN(__imp__sub_824A3F98);
REX_EXTERN(__imp__sub_824A38E0);
REX_EXTERN(__imp__sub_824A42F8);

namespace midway {
// Memory the allocator hands out is nobody's: what was done to it before was with another object in it (the heap has a lock of its own).
bool RaceAlloc(PPCContext& ctx, unsigned char* base) {
  const uint32_t bytes = ctx.r5.u32;
  __imp__sub_8239CBA8(ctx, base);
  const uint32_t at = ctx.r3.u32;
  if (g_fx && g_fx_one && at && bytes < 0x1000000 && GetCurrentThreadId() == g_main.load())
    for (uint32_t a = at & ~3u; a < at + bytes; a += 4) {
      Word& w = At(a);
      w.fx_w = w.fx_r = 0;
    }
  return true;
}
bool RaceShadowMap(PPCContext& ctx, unsigned char* base) {
  if (g_stream && (ctx.r6.u32 & 3) == 0) {  // the frame's first list
    ++g_window;
    g_step = g_pass = 0;
    g_lists = true;
  }
  const int was = g_part;
  g_part = 1 + int(ctx.r6.u32 & 3);
  __imp__sub_824BF088(ctx, base);
  g_part = was == 0 ? 5 : was;
  if (g_part >= 1 && g_part <= 4) g_part = 5;
  return true;
}
// The effects' loops (822DFC18 their updates, 8249FA60 their distances, 8249EF00 their vertices) and one effect's turn in each.
static std::array<std::array<uint64_t, 3>, 4> g_fx_seen;  // loops, effects, the most in one loop
static bool g_units = false;  // RACE_UNITS=1: the units' loops instead (a body's physics step 1, between the steps 2, an entity's turn 3)
bool RaceEffectLoop(int loop, PPCContext& ctx, unsigned char* base) {
  auto* f = loop == 1 ? &__imp__sub_822DFC18 : loop == 2 ? &__imp__sub_8249FA60 : &__imp__sub_8249EF00;
  if (g_units) return f(ctx, base), true;
  if (!g_fx || g_fx_loop || GetCurrentThreadId() != g_main.load()) return f(ctx, base), true;
  ++g_window;
  g_fx_loop = loop, g_fx_next = 0;
  f(ctx, base);
  g_fx_loop = 0;
  auto& n = g_fx_seen[loop];
  ++n[0], n[1] += g_fx_next, n[2] = std::max<uint64_t>(n[2], g_fx_next);
  return true;
}
bool RaceEffect(int loop, PPCContext& ctx, unsigned char* base) {
  auto* f = loop == 1 ? &__imp__sub_824A3F98 : loop == 2 ? &__imp__sub_824A38E0 : &__imp__sub_824A42F8;
  const bool ours = g_fx && !g_units && int(g_fx_loop) == loop && !g_fx_one && GetCurrentThreadId() == g_main.load();
  if (ours) g_fx_one = ++g_fx_next;
  f(ctx, base);
  if (ours) g_fx_one = 0;
  return true;
}
// A pass's draws. Pass 1 is the first; 0: not in a draw (its lists being freed, which would be left to the game thread).
bool RaceDraw(PPCContext& ctx, unsigned char* base) {
  static uint32_t next = 0;
  if (!g_stream || g_part != 6) {
    __imp__sub_8253CB78(ctx, base);
    return true;
  }
  if (g_lists) next = 0, g_lists = false;
  g_pass = ++next;
  __imp__sub_8253CB78(ctx, base);
  g_pass = 0;
  return true;
}
}  // namespace midway

// A pass's lists are complete.
// RACE_LISTS=1: what a pass's gathering (sub_824CBEE8 from sub_8253D398) shares with the frame's code after it: the other passes' (turns
// of loop 1) and the code between them (the loop's own).
// RACE_LISTS=2: only the shadow maps' passes are turns, and the frame's code after them is not looked at.
static bool g_gather = false, g_in_pass = false, g_shadows = false;
REX_EXTERN(__imp__sub_824CBEE8);
REX_HOOK_RAW(sub_824CBEE8) {
  if (!g_gather || !g_in_pass || g_fx_one || GetCurrentThreadId() != g_main.load()) return __imp__sub_824CBEE8(ctx, base);
  if (!g_fx_loop) ++g_window, g_fx_loop = 1, g_fx_next = 0;
  g_fx_one = ++g_fx_next, g_held = 0, g_ctx = &ctx;
  midway::g_units_shared = true;
  __imp__sub_824CBEE8(ctx, base);
  midway::g_units_shared = false;
  g_fx_one = 0;
}
REX_HOOK_RAW(sub_8253D398) {
  g_in_pass = g_gather && g_on && GetCurrentThreadId() == g_main.load() && uint32_t(ctx.r3.u32) != 0;
  if (g_in_pass && g_shadows && (g_part < 1 || g_part > 4)) g_in_pass = false, g_fx_loop = 0;
  __imp__sub_8253D398(ctx, base);
  g_in_pass = false;
  if (g_lists && GetCurrentThreadId() == g_main.load()) ++g_step;
}

REX_HOOK_RAW(sub_8253CE58) {
  const bool frame = uint32_t(ctx.lr) == 0x820FC694u;  // the mission's frame (sub_820FC490), not a menu's or a film's
  if (!g_main.load()) {
    g_main = GetCurrentThreadId();
    g_stack_hi = (ctx.r1.u32 + 0xFFFF) & ~0xFFFFu;
    g_stack_lo = g_stack_hi - 0x80000;
    REXLOG_INFO("[race] game thread {}, stack taken as {:08X}-{:08X}", g_main.load(), g_stack_lo, g_stack_hi);
  }
  if (GetCurrentThreadId() != g_main.load() || !frame) return __imp__sub_8253CE58(ctx, base);
  g_race_base = base;
  static const uint32_t start = [] { const char* s = std::getenv("RACE_START"); return s ? uint32_t(std::atoi(s)) : 30u; }();
  ++g_frames;
  g_on = g_frames >= start;
  g_stream = [] { static const bool on = std::getenv("RACE_STREAM") != nullptr; return on; }();
  midway::g_units = [] { static const bool on = std::getenv("RACE_UNITS") != nullptr; return on; }();
  g_fx = [] { static const bool on = std::getenv("RACE_EFFECTS") != nullptr; return on; }() || midway::g_units;
  g_gather = [] { static const bool on = std::getenv("RACE_LISTS") != nullptr; return on; }();
  g_shadows = [] { static const bool on = std::getenv("RACE_LISTS") && std::getenv("RACE_LISTS")[0] == '2'; return on; }();
  if (g_gather) g_fx = midway::g_units = true, g_fx_loop = 0;
  if (!g_stream) ++g_window;
  g_part = 6;
  __imp__sub_8253CE58(ctx, base);
  g_lists = false;
  g_part = 0;
  if (g_on && g_frames % 200 == 0) {
    Write("logs/race_census.txt");
    if (g_fx)
      for (int i = 1; i < 4; ++i)
        REXLOG_INFO("[race] effects, loop {}: {} loops, {} effects, at most {} in one", i, midway::g_fx_seen[i][0], midway::g_fx_seen[i][1], midway::g_fx_seen[i][2]);
  }
}

// The units' rounds of turns, run by midway_units.cpp one after another and marked here. RACE_UNITS=1. What both sides did inside a
// guarded function (midway::UnitsGuard) is not noted.
namespace midway {
bool RaceUnits(PPCContext& ctx) {
  if (!g_units || g_gather || !g_on || GetCurrentThreadId() != g_main.load()) return false;
  g_ctx = &ctx;
  return true;
}
void RaceLoop(int loop) {
  ++g_window, g_fx_next = 0;
  ++g_fx_seen[loop][0];
}
void RaceTurn(int loop) {
  g_fx_loop = loop, g_fx_one = loop ? ++g_fx_next : 0;
  g_held = 0;
  if (loop) ++g_fx_seen[loop][1], g_fx_seen[loop][2] = std::max<uint64_t>(g_fx_seen[loop][2], g_fx_next);
}
void RaceHeld(int by) { g_held += by; }
}  // namespace midway
