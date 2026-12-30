// midway-nx (2026-12-27): work the game repeats every frame that can be spread over two.
//
// SHADOW MAPS (midway_shadow_alternate). sub_824C00E0(system) makes four shadow maps a frame (5-35, 35-100, 100-300 and 300-1000 m
// from the camera), each by sub_824BF088(system, near, far, map): the map's matrices from the camera's view, kept in the system, and
// a list of every caster in it, drawn later. In the attack on Pearl Harbor they are about a third of the frame's draws. Those from
// midway_shadow_alternate_from on may be made every second frame. A map left out keeps its picture
// and its matrices, which go from the world to the map: its shadows stay where they are, and what moves out there is one frame late:
// a moving ship is tested against its own shadow of the frame before and blinks. Seen on the player's bow with maps 1-3 left out in turn
// (from = 1), not with only map 3 (from = 3), which saved nothing that could be measured. So all of it is OFF by default.
// The view the matrices fit is the camera's, so a map is made anyway when the camera has turned or moved too far since.
#include "midway_crew.h"
#include "midway_overrides.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>

REXCVAR_DEFINE_BOOL(midway_shadow_alternate, false, "Midway/CPU",
                    "The farthest shadow map (past 300 m) is made every second frame, the others every frame. false: all four every frame")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_INT32(midway_shadow_alternate_from, 3, "Midway/CPU",
                     "midway_shadow_alternate: the nearest map (1, 2 or 3) that may be left out of a frame; the ones before it are made every frame")
    .range(1, 3)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_BOOL(midway_fast_scripts, true, "Midway/CPU", "The scripts' GetPosition in C++, and their search for the nearest unit stops when it has it. false: the game's own")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(midway_diag_scripts, false, "Midway/CPU",
                    "PC, a measurement: writes the scripts the game loads to logs/scripts, compares the fast GetPosition with the game's and counts its calls")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(sub_820C1140);
REX_EXTERN(sub_824844C8);
REX_EXTERN(sub_824844E8);
REX_EXTERN(sub_824847D0);
REX_EXTERN(sub_82484AF0);
REX_EXTERN(sub_82491E20);
REX_EXTERN(sub_82495608);
REX_EXTERN(__imp__sub_82300820);
REX_EXTERN(sub_824BF088);
REX_EXTERN(sub_824C62E8);

namespace {
#if defined(__SWITCH__)
std::atomic<bool> g_kept{false};  // until the shadow atlas has all four (render/draw.cpp)
#else
std::atomic<bool> g_kept{true};
#endif

// Game thread only: the maps whose lists wait to be drawn, in order.
unsigned g_queue[64], g_first = 0, g_count = 0;
void Queue(unsigned map) {
  if (g_count < 64)
    g_queue[(g_first + g_count++) % 64] = map + 1;
}

struct Eye {
  float forward[3], at[3];
};
struct {
  uint32_t system = 0;
  Eye eye[4];
  bool made[4] = {};
  uint32_t turn = 0;
  uint64_t calls = 0, left_out = 0;
} g_maps;

uint32_t Word(const uint8_t *base, uint32_t at) {
  uint32_t w;
  std::memcpy(&w, base + at, 4);
  return __builtin_bswap32(w);
}
float Float(const uint8_t *base, uint32_t at) { return std::bit_cast<float>(Word(base, at)); }

bool Moved(const Eye &was, const Eye &is, float near_edge) {
  float turn = 0, moved = 0;
  for (int i = 0; i < 3; ++i) {
    turn += was.forward[i] * is.forward[i];
    moved += (was.at[i] - is.at[i]) * (was.at[i] - is.at[i]);
  }
  const float far_enough = 0.1f * near_edge;
  return !(turn > 0.99966f) || moved > far_enough * far_enough;  // 1.5 degrees
}
}  // namespace

namespace midway {
void SetShadowMapsKept(bool kept) { g_kept.store(kept, std::memory_order_relaxed); }

unsigned NextShadowMap() {
  if (!g_count)
    return 0;
  const unsigned map = g_queue[g_first];
  g_first = (g_first + 1) % 64;
  --g_count;
  return map;
}

bool ShadowMaps(PPCContext &ctx, unsigned char *base) {
  static const bool on = REXCVAR_GET(midway_shadow_alternate);
  auto &m = g_maps;
  const uint32_t system = ctx.r3.u32, camera = Word(base, system + 44);
  Eye eye{};
  if (on && camera) {
    ctx.r3.u64 = camera;
    sub_824C62E8(ctx, base);  // the camera's matrix in the world
    for (int i = 0; i < 3; ++i) {
      eye.forward[i] = Float(base, ctx.r3.u32 + 32 + 4 * i);
      eye.at[i] = Float(base, ctx.r3.u32 + 48 + 4 * i);
    }
    ctx.r3.u64 = system;
  }
  if (!on || !camera || m.system != system || !g_kept.load(std::memory_order_relaxed)) {
    m.system = system;  // all four, by the game's own function
    for (unsigned map = 0; map < 4; ++map) {
      m.eye[map] = eye;
      Queue(map);
    }
    return false;
  }
  ++m.calls;
  static const unsigned from = unsigned(REXCVAR_GET(midway_shadow_alternate_from));
  const bool odd = ++m.turn & 1;
  for (unsigned map = 0; map < 4; ++map) {
    const float near_edge = map ? Float(base, system + 840 + 4 * map) : Float(base, 0x82000AFCu);  // as the game's own calls
    const bool due = map < from || (map == 3) == odd;
    if (!due && !Moved(m.eye[map], eye, near_edge)) {
      ++m.left_out;
      continue;
    }
    m.eye[map] = eye;
    Queue(map);
    ctx.r3.u64 = system;
    ctx.r6.u64 = map;
    ctx.f1.f64 = near_edge;
    ctx.f2.f64 = Float(base, system + 844 + 4 * map);
    sub_824BF088(ctx, base);
  }
  if (m.calls == 300)
    REXLOG_INFO("[midway] shadow maps: {} of {} left as they were in the first 300 frames", m.left_out, m.calls * 4);
  return true;
}
}  // namespace midway

// THE SCRIPTS' GetPosition (sub_82300820). A mission's script asks it for hundreds of units in one frame, every three seconds: a stutter of 60 to 80 ms
// on the console. The game answers through three layers of objects of its script library, and the table {x, y, z} grows three times on the way
// (none, one, two, four places: a block of the heap each time, for the script's clean-up to give back). Here the table has its four places at once.
namespace {
constexpr uint32_t kPtr = 0x8200DE10u, kNames = 0x8200BF7Cu;  // "Ptr"; "x", "y", "z", four bytes apart
uint32_t Get(const uint8_t* base, uint32_t at) {
  uint32_t w;
  std::memcpy(&w, base + at, 4);
  return __builtin_bswap32(w);
}
void Put(uint8_t* base, uint32_t at, uint32_t w) {
  w = __builtin_bswap32(w);
  std::memcpy(base + at, &w, 4);
}
// The script's state: the stack's next free place at +8, its first at +12, what all states share at +16. A value: its kind, then the value.
constexpr uint32_t kTop = 8, kBase = 12, kShared = 16, kPointer = 2, kTable = 5;
void Name(PPCContext& ctx, uint8_t* base, uint32_t state, uint32_t name, uint32_t length) {
  ctx.r3.u64 = state, ctx.r4.u64 = name, ctx.r5.u64 = length;
  sub_824844E8(ctx, base);
}
bool Position(PPCContext& ctx, uint8_t* base) {
  const uint32_t state = ctx.r3.u32, first = Get(base, state + kBase), top = Get(base, state + kTop);
  if (top <= first || Get(base, first) != kTable) return false;
  Name(ctx, base, state, kPtr, 3);
  ctx.r3.u64 = state, ctx.r4.s64 = 1;
  sub_824847D0(ctx, base);
  const uint32_t unit = Get(base, top) == kPointer ? Get(base, top + 4) : 0;
  Put(base, state + kTop, top);
  if (!unit) return false;
  if (!base[unit + 220]) ctx.r3.u64 = unit, sub_820C1140(ctx, base);
  const uint32_t shared = Get(base, state + kShared);
  if (Get(base, shared + 36) >= Get(base, shared + 32)) ctx.r3.u64 = state, sub_82491E20(ctx, base);  // the clean-up, when it is due
  ctx.r3.u64 = state, ctx.r4.s64 = 0, ctx.r5.s64 = 2;  // four places
  sub_82495608(ctx, base);
  Put(base, top, kTable), Put(base, top + 4, ctx.r3.u32);
  Put(base, state + kTop, top + 8);
  for (uint32_t i = 0; i < 3; ++i) {
    Name(ctx, base, state, kNames + 4 * i, 1);
    ctx.r3.u64 = state, ctx.f1.f64 = std::bit_cast<float>(Get(base, unit + 272 + 4 * i));
    sub_824844C8(ctx, base);
    ctx.r3.u64 = state, ctx.r4.s64 = -3;
    sub_82484AF0(ctx, base);
  }
  ctx.r3.u64 = 1;  // one answer
  return true;
}
#if defined(_WIN32)
bool g_original = false;
void Compare(PPCContext& ctx, uint8_t* base) {
  static uint64_t calls = 0, wrong = 0, now = 0;
  static double ms[2] = {};
  static auto last = std::chrono::steady_clock::now();
  const auto from = std::chrono::steady_clock::now();
  if (std::chrono::duration<double>(from - last).count() > 5) {
    last = from;
    REXLOG_INFO("[midway] GetPosition: {} calls in 5 s, the game's {:.2f} ms, the fast one {:.2f} ms; {} of {} answers wrong", now, ms[0], ms[1], wrong, calls);
    now = 0, ms[0] = ms[1] = 0;
  }
  const PPCContext kept = ctx;
  const uint32_t state = ctx.r3.u32, top = Get(base, state + kTop);
  uint32_t got[2][5] = {};
  for (int which = 0; which < 2; ++which) {
    ctx = kept;
    Put(base, state + kTop, top);
    const auto start = std::chrono::steady_clock::now();
    if (which == 0) g_original = true, __imp__sub_82300820(ctx, base), g_original = false;
    else if (!Position(ctx, base)) got[1][4] = 1;
    ms[which] += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const uint32_t answers = ctx.r3.u32, end = Get(base, state + kTop);
    got[which][3] = answers + 16 * (end - top);
    for (uint32_t i = 0; i < 3; ++i) {
      Name(ctx, base, state, kNames + 4 * i, 1);
      ctx.r3.u64 = state, ctx.r4.s64 = -2;
      sub_824847D0(ctx, base);
      got[which][i] = Get(base, end + 4);
      Put(base, state + kTop, end);
    }
    ctx.r3.u64 = answers;
  }
  ++calls, ++now;
  if (std::memcmp(got[0], got[1], sizeof(got[0]))) {
    if (++wrong < 10) REXLOG_WARN("[midway] GetPosition DIFFERENCE: {:08X} {:08X} {:08X} {:X} {} / {:08X} {:08X} {:08X} {:X} {}", got[0][0], got[0][1], got[0][2], got[0][3], got[0][4],
                                  got[1][0], got[1][1], got[1][2], got[1][3], got[1][4]);
  }
}
#endif
}  // namespace

bool midway::GetPosition(PPCContext& ctx, unsigned char* base) {
  static const bool on = REXCVAR_GET(midway_fast_scripts);
#if defined(_WIN32)
  static const bool compare = REXCVAR_GET(midway_diag_scripts);
  if (g_original) return false;
  if (compare) return Compare(ctx, base), true;
#endif
  if (!on) return false;
  const PPCContext kept = ctx;
  if (Position(ctx, base)) return true;
  ctx = kept;
  return false;
}

// The other half of that stutter. The music check wants the nearest enemy only, but the scripts' luaSortByDistance puts the whole list in order first,
// looking at every unit left for each place: some N * N distances of two positions each. Asked for the nearest, it may stop after its first round,
// which has found it: the same answer. The words come in the text before it is compiled, in the room of a comment of that function: the size stays.
static void NearestOnly(char* text, uint32_t size) {
  constexpr std::string_view kStop = "if nearest ~= nil then break end ";
  std::string_view all(text, size);
  const size_t from = all.find("function luaSortByDistance(");
  if (from == all.npos) return;
  const size_t end = std::min(all.find("\nfunction ", from), all.size());
  all = all.substr(0, end);
  const size_t note = all.find("--[[", from), over = all.find("]]", note), at = all.find("table.remove(targetList, minKey)", from);
  if (note == all.npos || over == all.npos || at == all.npos || at < over || over - note < 4 + kStop.size() + 1 || all.find("[[", note + 4) < over ||
      all.find(kStop, from) != all.npos) {
    REXLOG_WARN("[midway] scripts: luaSortByDistance is not the one known, left alone");
    return;
  }
  const size_t room = note + 4;
  std::memmove(text + room, text + room + kStop.size(), at - room - kStop.size());
  std::memcpy(text + at - kStop.size(), kStop.data(), kStop.size());
  REXLOG_INFO("[midway] scripts: luaSortByDistance stops at the nearest");
}

void midway::ScriptLoaded(PPCContext& ctx, unsigned char* base) {
  static const bool fast = REXCVAR_GET(midway_fast_scripts);
  if (fast) NearestOnly(reinterpret_cast<char*>(base + ctx.r4.u32), ctx.r5.u32);
#if defined(_WIN32)
  static const bool on = REXCVAR_GET(midway_diag_scripts);
  if (!on) return;
  static int number = 0;
  std::string name = reinterpret_cast<const char*>(base + ctx.r6.u32);
  name = name.substr(0, 60);
  REXLOG_INFO("[midway] script {}: {} bytes, {}", number, ctx.r5.u32, name);
  for (char& c : name)
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.') c = '_';
  std::error_code ec;
  std::filesystem::create_directories("logs/scripts", ec);
  if (std::FILE* f = std::fopen(("logs/scripts/" + std::to_string(number++) + "_" + name + ".lua").c_str(), "wb")) {
    std::fwrite(base + ctx.r4.u32, 1, ctx.r5.u32, f);
    std::fclose(f);
  }
#endif
}
