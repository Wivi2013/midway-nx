// midway-nx (2026-12-27): the particle effects' time step.
//
// Every effect system (sub_824A3A68 makes one) steps its emitters by a fixed time, 1 / the rate its description gives
// (system + 496; the update sub_824A3F98 runs floor(time since / step) steps, each through sub_824AE3E8 with the step as its
// delta). An effect described at 60 steps a second runs two steps a frame at the game's own 30 frames a second, three at 20: the
// slower the frame, the more there is to do in it. The step here is at least 1/30 s, one a frame at the game's rate; the
// emitters take the delta they are given, so rates, speeds and lifetimes stay the same.
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>
#include <rex/system/xmemory.h>

#include "midway_call.h"
#include "midway_crew.h"
#include "midway_overrides.h"

#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

REXCVAR_DEFINE_INT32(midway_particle_steps, 30, "Midway/CPU",
                     "The most steps a second a particle effect runs (0: as the game sets it, up to 60)")
    .range(0, 240)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_824A3A68);
REX_HOOK_RAW(sub_824A3A68) {
  const uint32_t system = ctx.r3.u32;
  __imp__sub_824A3A68(ctx, base);
  static const int32_t most = REXCVAR_GET(midway_particle_steps);
  if (most <= 0 || !system)
    return;
  uint32_t word;
  std::memcpy(&word, base + system + 496, 4);
  const float step = std::bit_cast<float>(__builtin_bswap32(word)), least = 1.0f / float(most);
  if (step > 0.0f && step < least) {
    static bool said = false;
    if (!said) {
      said = true;
      REXLOG_INFO("[midway] particle effects: a step of {:.4f} s is made {:.4f} s", step, least);
    }
    word = __builtin_bswap32(std::bit_cast<uint32_t>(least));
    std::memcpy(base + system + 496, &word, 4);
  }
}

// The same update (sub_824A3F98) in a slow frame. At 20 frames a second a 1/30 s step runs once in one frame and twice in the next: the
// slower the frame, the more work in it. When more than one step is due, one step of all the time that is due runs instead, and
// nothing is left over. The emitters take the delta they are given, as above. No more than 1/8 s at once: past that, the game's way.
REXCVAR_DEFINE_BOOL(midway_particle_one_step, true, "Midway/CPU",
                    "In a slow frame a particle effect runs one longer step, not several. false: as the game")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// tan(x), exactly as the game computes it: every effect asks it twice a frame for its distance, and gets the same two answers. The last
// answers are kept.
REXCVAR_DEFINE_BOOL(midway_tangent_memo, true, "Midway/CPU", "The game's tan() keeps its last answers. Exact")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(midway_tangent_memo_verify, false, "Midway/CPU", "Diagnostic: every kept answer is computed as well and compared")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(sub_824A3F98);
REX_EXTERN(__imp__sub_825625C0);

namespace {
float Float(const uint8_t* base, uint32_t at) {
  uint32_t w;
  std::memcpy(&w, base + at, 4);
  return std::bit_cast<float>(__builtin_bswap32(w));
}
void StoreFloat(uint8_t* base, uint32_t at, float f) {
  const uint32_t w = __builtin_bswap32(std::bit_cast<uint32_t>(f));
  std::memcpy(base + at, &w, 4);
}
}  // namespace

namespace midway {
bool EffectUpdate(PPCContext& ctx, unsigned char* base) {
  static const bool on = REXCVAR_GET(midway_particle_one_step);
  const uint32_t system = ctx.r3.u32;
  if (!on || !system) return false;
  constexpr uint32_t kLeft = 472, kStep = 496;  // the time not stepped yet, the step
  const float step = Float(base, system + kStep), due = Float(base, system + kLeft) + float(ctx.f1.f64);
  if (!(step > 0.0f) || !(due >= 2.0f * step) || due > 0.125f) return false;
  StoreFloat(base, system + kStep, due);  // floor(due / due) = 1 step, 0 left
  sub_824A3F98(ctx, base);  // its hook again: now one step is due, so the function runs
  StoreFloat(base, system + kStep, step);
  return true;
}

bool Tangent(PPCContext& ctx, unsigned char* base) {
  static const bool on = REXCVAR_GET(midway_tangent_memo), verify = REXCVAR_GET(midway_tangent_memo_verify);
  if (!on) return false;
  struct Answer {
    uint64_t of = 0x7FF8000000000001ull, is = 0;  // (no argument the game gives: a NaN is never looked up)
  };
  static thread_local struct {
    Answer a[8];
    uint32_t last = 0, next = 0;
  } kept;
  const uint64_t of = ctx.f1.u64;
  if ((of & 0x7FF0000000000000ull) == 0x7FF0000000000000ull) return false;
  uint32_t at = kept.last;
  if (kept.a[at].of != of)
    for (at = 0; at < 8 && kept.a[at].of != of; ++at) {
    }
  const bool had = at < 8;
  if (had && !verify) {
    kept.last = at;
    ctx.fpscr.disableFlushMode();  // as the function leaves it
    ctx.f1.u64 = kept.a[at].is;
    return true;
  }
  const uint32_t caller = uint32_t(ctx.lr);
  __imp__sub_825625C0(ctx, base);
  if (verify) {
    static std::atomic<uint64_t> same{0}, other{0}, made{0};
    (had ? (kept.a[at].is == ctx.f1.u64 ? same : other) : made).fetch_add(1);
    const uint64_t n = same + other + made;
    if (n % 200000 == 0)
      REXLOG_INFO("[midway] tangent: {} kept answers right, {} WRONG, {} computed", same.load(), other.load(), made.load());
    if (n % 200000 < 12)
      REXLOG_INFO("[midway] tangent of {:016X} ({}) for {:08X}", of, std::bit_cast<double>(of), caller);
  }
  if (!had) {
    at = kept.next++ & 7;
    kept.a[at] = {of, ctx.f1.u64};
  }
  kept.last = at;
  return true;
}
}  // namespace midway

// One particle of smoke, spray or fire (sub_824A8C78), written out in C++ (2026-12-29): it is moved by its curves, and its square, or two that fade
// into each other, is written for the graphics chip. The same floats in the same order. This file is built without fused sums that the game does not
// make (CMakeLists.txt). midway_diag_particles (PC) does each particle both ways and compares.
REXCVAR_DEFINE_BOOL(midway_fast_particles, true, "Midway/CPU", "The particles' squares are made in C++. false: the game's own")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(midway_diag_particles, false, "Midway/CPU", "PC, a check: every particle is made both ways and compared")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REX_EXTERN(sub_824AF370);
REX_EXTERN(__imp__sub_824A8C78);

namespace {
uint32_t Word(const uint8_t* base, uint32_t at) {
  uint32_t w;
  std::memcpy(&w, base + at, 4);
  return __builtin_bswap32(w);
}
int Kind(const uint8_t* base, uint32_t curve) { return base[curve + 10] << 8 | base[curve + 11]; }  // 0: constant, 1: straight pieces, 2: bent

// The sum of a curve up to t (sub_824A9720, sub_824A96A8).
float Sum(const uint8_t* base, uint32_t curve, float t) {
  const int kind = Kind(base, curve);
  if (kind == 0) return Float(base, curve + 4) * t;
  const uint32_t step = kind == 1 ? 20 : 28;
  uint32_t key = Word(base, curve + 4);
  while (t > Float(base, key + 4)) key += step;
  const float d = t - Float(base, key);
  if (kind == 1) return std::fma(std::fma(Float(base, key + 12) * d, 0.5f, Float(base, key + 8)), d, Float(base, key + 16));
  const float a = std::fma(Float(base, key + 12) * d, 0.25f, Float(base, key + 16) * std::bit_cast<float>(0x3EAAAAABu));
  return std::fma(std::fma(std::fma(a, d, Float(base, key + 20) * 0.5f), d, Float(base, key + 24)), d, Float(base, key + 8));
}
// A curve's value at t (sub_824A9608, sub_824A9650).
float Value(const uint8_t* base, uint32_t curve, float t) {
  const int kind = Kind(base, curve);
  if (kind == 0) return Float(base, curve + 4);
  const uint32_t step = kind == 1 ? 20 : 28;
  uint32_t key = Word(base, curve + 4);
  while (t > Float(base, key + 4)) key += step;
  const float from = Float(base, key);
  if (from == t) return Float(base, key + 8);
  const float d = t - from;
  if (kind == 1) return std::fma(d, Float(base, key + 12), Float(base, key + 8));
  return std::fma(std::fma(std::fma(Float(base, key + 12), d, Float(base, key + 16)), d, Float(base, key + 20)), d, Float(base, key + 24));
}
// The picture of the smoke's film (sub_824A7A58).
int32_t Picture(const uint8_t* base, uint32_t maker, int32_t i) {
  const int32_t first = int32_t(Word(base, maker + 72)), last = int32_t(Word(base, maker + 76));
  if (!base[maker + 86]) return i < first ? first : i > last ? last : i;
  const int32_t n = last - first + 1;
  return n == 0 ? first : first + (i - first) % n;
}
int32_t Below(float f) {  // as the game rounds down: a whole number below 0 one lower too
  const double whole = double(int64_t(f));
  return int32_t(float(f >= 0.0f ? whole : whole - 1.0));
}
uint32_t Byte(float f) {
  const int32_t i = int32_t(f);
  return uint32_t(i < 0 ? 0 : i > 255 ? 255 : i);
}

struct Square {
  float x, y, z, size, angle, number;
};
void Write(uint8_t* to, const uint8_t* base, const Square& q, uint32_t colour, uint32_t uv) {
  constexpr float kQuarter = std::bit_cast<float>(0x3F490FDBu), kHalf = std::bit_cast<float>(0x3FC90FDBu), kWhole = std::bit_cast<float>(0x40490FDBu);
  const float angles[4] = {(q.angle - kWhole) + kQuarter, (q.angle - kHalf) + kQuarter, q.angle + kQuarter, (q.angle + kQuarter) + kHalf};
  const auto big = [](float f) { return __builtin_bswap32(std::bit_cast<uint32_t>(f)); };
  uint32_t corners[4];
  std::memcpy(corners, base + uv, 16);  // left, top, right, bottom, as they are
  const uint32_t us[4] = {corners[0], corners[2], corners[2], corners[0]}, vs[4] = {corners[3], corners[3], corners[1], corners[1]};
  // (bytes 20 to 31 are not used: the game leaves there what its stack held)
  uint32_t v[14] = {big(q.x), big(q.y), big(q.z), 0, __builtin_bswap32(colour), 0, 0, 0, big(q.size), big(q.size), 0, 0, 0, big(q.number)};
  for (int i = 0; i < 4; ++i, to += 56) {
    v[3] = big(angles[i]), v[10] = us[i], v[11] = vs[i];
    std::memcpy(to, v, 56);
  }
}

// How many squares. The buffer is told by the caller (its method 0).
uint32_t Make(PPCContext& ctx, uint8_t* base, uint32_t maker, uint32_t particle, float t, uint32_t& buffer) {
  constexpr float kLeast = std::bit_cast<float>(0x3B83126Fu);  // 0.004
  const auto at = [&](uint32_t offset) { return Float(base, particle + offset); };
  const auto curve = [&](uint32_t offset) { return Word(base, maker + offset); };
  const float strength = Float(base, Word(base, particle + 88) + 36);
  if (strength < kLeast) return 0;
  const float life = at(44) * Float(base, 0x82000B88u);
  const float turned = at(68) * Sum(base, curve(124), t);
  const float angle = std::fma(turned * life, Float(base, 0x8203AF0Cu), at(36));
  const float way = Sum(base, curve(40), t) * life;
  float x = at(48) * way, y = at(52) * way, z = at(56) * way;
  y = std::fma(at(60) * Sum(base, curve(44), t), life, y);
  const float wind = at(64) * Sum(base, curve(48), t) * life;
  x += wind * Float(base, 0x827B8C68u), y += wind * Float(base, 0x827B8C6Cu), z += wind * Float(base, 0x827B8C70u);
  x += at(12), y += at(16), z += at(20);
  StoreFloat(base, particle, x), StoreFloat(base, particle + 4, y), StoreFloat(base, particle + 8, z);
  if (base[maker + 68]) {
    ctx.r3.u64 = particle;
    sub_824AF370(ctx, base);
    ctx.fpscr.disableFlushMode();
  }
  const float seen = at(76) * Value(base, curve(52), t) * strength;
  if (seen < kLeast) return 0;
  const float most = seen * 255.0f;
  const float red = Value(base, curve(56), t) * most, green = Value(base, curve(60), t) * most, blue = Value(base, curve(64), t) * most;
  const uint32_t alpha = Word(base, maker + 116) == 1 ? 0 : 0xFF000000u;  // 1: added to the picture
  const float film = at(24);
  const int16_t number = int16_t(base[0x8288FD48u] << 8 | base[0x8288FD49u]);
  const Square square{at(0), at(4), at(8), at(72) * Value(base, curve(128), t), angle, float(number)};
  const int32_t now = Picture(base, maker, Below(film));
  buffer = Word(base, Word(base, 0x8288FD4Cu) + 456);
  const uint32_t squares_at = Word(base, buffer + 8);
  uint8_t* to = rex::memory::GuestPtr<uint8_t*>(base, squares_at);
  const uint32_t pictures = Word(base, maker + 88);
  const auto one = [&](float part, int32_t picture) {
    Write(to, base, square, (alpha & Byte(part * most) << 24) | Byte(part * red) << 16 | Byte(part * green) << 8 | Byte(part * blue), pictures + uint32_t(picture) * 24);
    to += 224;
  };
  float left = 1.0f;
  uint32_t squares = 1;
  if (base[maker + 87]) {
    if (const int32_t next = Picture(base, maker, Below(at(32))); next != now) {
      const float part = film - std::trunc(film);
      left = 1.0f - part;
      one(part, next);
      squares = 2;
    }
  }
  one(left, now);
  rex::memory::MarkStoreCardsAt(base, squares_at, squares * 224);  // the renderer copies the pages that are marked
  return squares;
}
}  // namespace

namespace midway {
bool Particle(PPCContext& ctx, unsigned char* base) {
  static const bool on = REXCVAR_GET(midway_fast_particles);
  if (!on || g_game_particles) return false;
  ctx.fpscr.disableFlushMode();
  const uint32_t maker = ctx.r3.u32, particle = ctx.r4.u32;
  const float t = float(ctx.f1.f64);
  uint32_t buffer = 0;
#if defined(_WIN32)
  static const bool compare = REXCVAR_GET(midway_diag_particles);
  if (compare) {
    static uint64_t made = 0, two = 0, none = 0, wrong = 0;
    uint8_t before[96], after[96], squares[448], under[448];
    const PPCContext kept = ctx;
    std::memcpy(before, base + particle, sizeof before);
    uint8_t* const to = rex::memory::GuestPtr<uint8_t*>(base, Word(base, Word(base, Word(base, 0x8288FD4Cu) + 456) + 8));
    std::memcpy(under, to, sizeof under);
    const uint32_t n = Make(ctx, base, maker, particle, t, buffer);
    std::memcpy(after, base + particle, sizeof after), std::memcpy(squares, to, sizeof squares);
    std::memcpy(base + particle, before, sizeof before), std::memcpy(to, under, sizeof under);
    ctx = kept;
    __imp__sub_824A8C78(ctx, base);
    bool same = ctx.r3.u32 == n && std::memcmp(after, base + particle, sizeof after) == 0;
    int first = -1;
    for (uint32_t i = 0; i < n * 224; ++i)
      if ((i % 56 < 20 || i % 56 >= 32) && squares[i] != to[i]) {
        if (first < 0) first = int(i);
        same = false;
      }
    ++made, two += n == 2, none += n == 0;
    if (!same && ++wrong < 20) REXLOG_WARN("[midway] particle DIFFERENCE: {} squares, the game's {}, byte {}", n, ctx.r3.u32, first);
    if (made % 100000 == 0) REXLOG_INFO("[midway] particles compared: {}, {} with two squares, {} not seen, {} wrong", made, two, none, wrong);
    return true;
  }
#endif
  const uint32_t squares = Make(ctx, base, maker, particle, t, buffer);
  if (squares) {
    ctx.r3.u64 = buffer, ctx.r4.u64 = squares;
    Call(Word(base, Word(base, buffer)), ctx, base);
  }
  ctx.r3.u64 = squares;
  return true;
}

// fmod(x, 1) (sub_82562438): the game divides bit by bit. Exact. (On the PC the copies' self-check then switches the copy of sub_824AF370 off: a register
// and stack nobody reads differ.)
bool Remainder(PPCContext& ctx, unsigned char*) {
  static const bool on = REXCVAR_GET(midway_fast_particles);
  const double x = ctx.f1.f64;
  if (!on || g_game_particles || ctx.f2.f64 != 1.0 || !std::isfinite(x)) return false;
  ctx.fpscr.disableFlushMode();
  ctx.f1.f64 = std::copysign(x - std::trunc(x), x);
  return true;
}
}  // namespace midway
