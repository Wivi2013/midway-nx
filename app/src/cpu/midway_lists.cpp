// midway-nx (2026-12-29): what each view of the scene draws, written out in C++.
//
// The game makes a list of meshes for every view: the four shadow maps, the picture, the reflection. sub_824CBEE8 walks all objects of the scene
// for one view, each object tests its sphere against the view's planes, chooses its detail by its size on the screen and notes its meshes, each
// with its depth. On the console that was some 8 ms of the main thread's 42 in the smoke at the end of the first mission (samples of build 11), most
// of it in tiny functions called through tables, waiting for memory. Here the kinds of object every scene is made of are tested in one place:
// - the objects are fetched ahead: the list is read first, then walked;
// - a sphere already made this frame is read, not asked for;
// - a mesh's depth needs one column of the product (object's matrix * view), not the whole of it, nor the sphere's scaled radius.
// Any other kind of object, and everything not made yet, is left to the game's own functions. The same floats in the same order: the lists are the
// same to the bit. midway_diag_lists (PC) runs this one without writing, then the game's, and compares every mesh noted.
#include "midway_call.h"
#include "midway_crew.h"

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>

REXCVAR_DEFINE_BOOL(midway_fast_lists, true, "Midway/CPU", "What each view draws is found in C++. false: the game's own")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(midway_diag_lists, false, "Midway/CPU", "PC, a check: every list is found both ways and compared")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_BOOL(midway_time_lists, false, "Midway/CPU", "A measurement: the lists by the game's code and by the C++ in turn, their time in the log")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(sub_824CBEE8);
REX_EXTERN(sub_824C62E8);
REX_EXTERN(sub_824C6368);
REX_EXTERN(sub_824C8360);
REX_EXTERN(sub_824C8698);
REX_EXTERN(sub_8253DD60);

namespace {
constexpr uint32_t kGroup = 0x824D9168u, kModel = 0x824D1DA0u, kNode = 0x824C61A0u, kKeptSphere = 0x824C66B0u, kOwnSphere = 0x824D9370u;
constexpr uint32_t kOutside = 2730, kAllInside = 1365;  // two bits for each of six planes
constexpr uint32_t kNotes = 0x828928DCu;                // -> the array of notes (+4) and how many (+8), 32 bytes each

inline uint32_t Word(const uint8_t* base, uint32_t at) {
  uint32_t w;
  std::memcpy(&w, base + at, 4);
  return __builtin_bswap32(w);
}
inline float Float(const uint8_t* base, uint32_t at) { return std::bit_cast<float>(Word(base, at)); }
inline void Put(uint8_t* base, uint32_t at, uint32_t w) {
  w = __builtin_bswap32(w);
  std::memcpy(base + at, &w, 4);
}
inline void Put(uint8_t* base, uint32_t at, float f) { Put(base, at, std::bit_cast<uint32_t>(f)); }

struct Sphere {
  float x, y, z, radius;
};

struct Trace {
  uint64_t hash = 14695981039346656037ull;
  uint32_t notes = 0;
  uint32_t last[6] = {};
  void Add(const uint32_t (&note)[6]) {
    // A material drawn more than once copies the note right behind it, all but its last word.
    if (std::memcmp(last, note, 5 * sizeof(uint32_t)) == 0) return;
    std::memcpy(last, note, sizeof last), ++notes;
    for (uint32_t w : note) hash = (hash ^ w) * 1099511628211ull;
  }
};

bool g_game = false;  // the check or the measurement has the game make this list
#if defined(_WIN32)
// Below an object of a kind that is left to the game (the pass that writes nothing does not visit those).
bool UnderOther(const uint8_t* base, uint32_t object) {
  while ((object = Word(base, object + 44)) != 0) {
    const uint32_t method = Word(base, Word(base, object) + 32);
    if (method != kModel && method != kGroup && method != kNode) return true;
  }
  return false;
}
uint64_t g_under = 0;
#endif

struct Walk {
  PPCContext& ctx;
  uint8_t* base;
  uint32_t view;    // the view's camera
  Trace* dry;       // not null: nothing is noted, only added up here

  void Game(uint32_t function, uint32_t r3) {
    ctx.r3.u64 = r3;
    midway::Call(function, ctx, base);
    ctx.fpscr.disableFlushMode();
  }
  uint32_t Matrix(uint32_t object) {  // sub_824C62E8
    if (Word(base, object + 64) & 2) [[likely]] return object + 132;
    ctx.r3.u64 = object, sub_824C62E8(ctx, base), ctx.fpscr.disableFlushMode();
    return ctx.r3.u32;
  }
  uint32_t ViewMatrix() {  // sub_824C8360
    if (Word(base, view + 812) & 0x80) [[likely]] return view + 604;
    ctx.r3.u64 = view, sub_824C8360(ctx, base), ctx.fpscr.disableFlushMode();
    return ctx.r3.u32;
  }
  uint32_t ToView() {  // sub_824C6368
    if (Word(base, view + 64) & 8) [[likely]] return view + 260;
    ctx.r3.u64 = view, sub_824C6368(ctx, base), ctx.fpscr.disableFlushMode();
    return ctx.r3.u32;
  }

  Sphere Moved(uint32_t s, uint32_t m) const {  // sub_822648C8, the scale by sub_82261578
    const float x = Float(base, s), y = Float(base, s + 4), z = Float(base, s + 8);
    float a[15];
    for (uint32_t i = 0; i < 15; ++i) a[i] = Float(base, m + 4 * i);
    Sphere to;
    to.x = std::fma(a[0], x, std::fma(a[4], y, a[8] * z)) + a[12];
    to.y = std::fma(a[9], z, std::fma(a[1], x, a[5] * y)) + a[13];
    to.z = std::fma(a[10], z, std::fma(a[2], x, a[6] * y)) + a[14];
    const float p = std::fma(a[2], a[2], std::fma(a[0], a[0], a[1] * a[1]));
    const float q = std::fma(a[6], a[6], std::fma(a[4], a[4], a[5] * a[5]));
    const float r = std::fma(a[10], a[10], std::fma(a[8], a[8], a[9] * a[9]));
    const float most = p < q ? (q < r ? r : q) : (p < r ? r : p);
    to.radius = std::sqrt(most) * Float(base, s + 12);
    return to;
  }
  uint32_t SphereOf(uint32_t object) {  // the object's method +72
    const uint32_t method = Word(base, Word(base, object) + 72);
    const bool made = Word(base, object + 332) & 0x30;
    if (method == kKeptSphere && made) [[likely]] return object + 336;
    if (method == kOwnSphere) {
      if (base[object + 393]) {
        if (made) return object + 336;
      } else {
        const Sphere s = Moved(object + 396, Matrix(object));
        Put(base, object + 336, s.x), Put(base, object + 340, s.y), Put(base, object + 344, s.z), Put(base, object + 348, s.radius);
        return object + 336;
      }
    }
    Game(method, object);
    return ctx.r3.u32;
  }

  uint32_t Planes(const Sphere& s) const {  // sub_8277CD90
    const uint32_t count = Word(base, view + 816 + 320);
    uint32_t mask = 0;
    for (uint32_t i = 0, plane = view + 816; int32_t(i) < int32_t(count); ++i, plane += 20) {
      const float d = std::fma(Float(base, plane + 4), s.y, std::fma(Float(base, plane), s.x, Float(base, plane + 8) * s.z)) + Float(base, plane + 12);
      if (d < -s.radius) return kOutside;
      if (d > s.radius) mask |= 1u << (2 * i);
    }
    return mask;
  }
  bool PlanesMade() const { return Word(base, view + 812) & 4; }
  uint32_t Inside(uint32_t s) {  // sub_824C8698
    if (PlanesMade()) [[likely]] return Planes({Float(base, s), Float(base, s + 4), Float(base, s + 8), Float(base, s + 12)});
    ctx.r3.u64 = view, ctx.r4.u64 = s, ctx.r5.u64 = 0;
    sub_824C8698(ctx, base), ctx.fpscr.disableFlushMode();
    return ctx.r3.u32;
  }

  // How much of the picture the object does not fill, 0 to 1: its detail.
  float Detail(uint32_t object) {
    const uint32_t m = ViewMatrix();
    const Sphere s = Moved(SphereOf(object), m);
    const float least = Float(base, 0x82000B88u);
    const float size = std::fabs(s.radius / (s.z > least ? s.z : least));
    const float d = -std::fma(Float(base, view + 16), size, -1.0f);
    return d < 0.0f ? 0.0f : d > 1.0f ? 1.0f : d;
  }

  // sub_8254D428 and sub_8253D740: a mesh is noted, then its material asked to put the note where it is drawn.
  void Note(uint32_t part, uint32_t mesh, uint32_t object, float detail, uint32_t mask) {
    uint32_t note = 0;
    if (!dry) {
      const uint32_t array = Word(base, kNotes) + 4, count = Word(base, array + 4) + 1, first = Word(base, array);
      Put(base, array + 4, count);
      note = first + (count << 5) - 32;
      Put(base, note, detail), Put(base, note + 4, 0u), Put(base, note + 8, part), Put(base, note + 12, mesh);
      Put(base, note + 16, object), Put(base, note + 20, view), Put(base, note + 28, mask);
    }
    const uint32_t v = ToView(), m = Matrix(object);
    const float v2 = Float(base, v + 8), v6 = Float(base, v + 24), v10 = Float(base, v + 40), v14 = Float(base, v + 56);
    float z[4];  // the third column of m * v (sub_820C0D48)
    for (uint32_t i = 0; i < 4; ++i)
      z[i] = std::fma(v14, Float(base, m + 16 * i + 12), std::fma(v10, Float(base, m + 16 * i + 8), std::fma(v2, Float(base, m + 16 * i), v6 * Float(base, m + 16 * i + 4))));
    const float x = Float(base, part + 36), y = Float(base, part + 40), w = Float(base, part + 44);
    const float depth = Float(base, part + 52) + (std::fma(z[2], w, std::fma(z[0], x, z[1] * y)) + z[3]);
    if (dry) {
#if defined(_WIN32)
      if (!UnderOther(base, object))
#endif
      dry->Add({std::bit_cast<uint32_t>(detail), part, mesh, object, std::bit_cast<uint32_t>(depth), mask});
      return;
    }
    Put(base, note + 24, depth);
    const uint32_t material = Word(base, Word(base, part + 32) + 64), method = Word(base, Word(base, material) + 8);
    ctx.r4.u64 = note;
    if (method == 0x8253DD60u) [[likely]] ctx.r3.u64 = material, sub_8253DD60(ctx, base), ctx.fpscr.disableFlushMode();
    else Game(method, material);
  }

  void Mesh(uint32_t mesh, uint32_t object, float detail, uint32_t mask) {  // sub_824D0B08
    if ((mask & kAllInside) != kAllInside && base[mesh + 68]) {
      const Sphere s = Moved(mesh + 72, Matrix(object));
      if (PlanesMade()) [[likely]] {
        mask = Planes(s);
      } else {  // the game's own takes it from memory: under its stack
        const uint32_t at = ctx.r1.u32 - 256, r1 = ctx.r1.u32;
        Put(base, at + 96, s.x), Put(base, at + 100, s.y), Put(base, at + 104, s.z), Put(base, at + 108, s.radius);
        ctx.r1.u64 = at;
        mask = Inside(at + 96);
        ctx.r1.u64 = r1;
      }
    }
    if (mask == kOutside) return;
    const uint32_t ranges = Word(base, mesh + 24);
    if (!ranges) {
      const uint32_t first = Word(base, mesh + 32), end = first + 4 * Word(base, mesh + 36);
      for (uint32_t p = first; p != end; p += 4) Note(Word(base, p), mesh, object, detail, mask);
      return;
    }
    const uint32_t first = Word(base, mesh + 20), end = first + 16 * ranges;
    for (uint32_t r = first; r != end; r += 16) {  // the parts drawn at this detail
      if (Float(base, r) > detail || detail > Float(base, r + 4)) continue;
      for (int32_t i = int32_t(Word(base, r + 8)); i <= int32_t(Word(base, r + 12)); ++i) Note(Word(base, Word(base, mesh + 32) + 4 * uint32_t(i)), mesh, object, detail, mask);
    }
  }

  void Model(uint32_t object, float detail, uint32_t mask) {  // sub_824D1DA0
    if (!(Float(base, object + 60) > 0.0f)) return;
    uint32_t in = mask;
    if ((mask & kAllInside) != kAllInside && (Word(base, object + 332) & 3)) in = Inside(SphereOf(object));
    if (in != kOutside) {
      const float d = Word(base, object + 48) ? detail : Detail(object);
      const uint32_t method = Word(base, Word(base, object) + 88);
      bool drawn = true;
      if (method != 0x8216F730u) {  // (always)
        ctx.r4.u64 = view, ctx.f1.f64 = d;
        Game(method, object);
        drawn = ctx.r3.u8 != 0;
      }
      if (drawn) {
        const uint32_t first = Word(base, object + 400), end = first + 12 * Word(base, object + 404);
        for (uint32_t p = first; p != end; p += 12) Mesh(Word(base, p + 8), object, d, in);
      }
    }
    const uint32_t first = Word(base, object + 32), end = first + 12 * Word(base, object + 36);
    for (uint32_t p = first; p != end; p += 12) {
      if (p + 12 != end) Fetch(Word(base, p + 20));
      Visit(Word(base, p + 8), detail, mask);
    }
  }

  void Children(uint32_t object, float detail, uint32_t mask) {
    for (uint32_t p = Word(base, object + 32); p != Word(base, object + 32) + 12 * Word(base, object + 36); p += 12) {
      if (p + 12 != Word(base, object + 32) + 12 * Word(base, object + 36)) Fetch(Word(base, p + 20));
      Visit(Word(base, p + 8), detail, mask);
    }
  }

  void Group(uint32_t object, uint32_t mask) {  // sub_824D9168
    if (!(Float(base, object + 60) > 0.0f)) return;
    const uint32_t in = (mask & kAllInside) == kAllInside ? mask : Inside(SphereOf(object));
    if (in == kOutside) return;
    const float d = Detail(object);
    if (!(d < Float(base, object + 424))) return;
    Children(object, d, mask);
  }

  void Fetch(uint32_t object) const {
    __builtin_prefetch(base + object), __builtin_prefetch(base + object + 60), __builtin_prefetch(base + object + 336);
  }

  void Visit(uint32_t object, float detail, uint32_t mask) {  // the object's method +32
    const uint32_t method = Word(base, Word(base, object) + 32);
    if (method == kModel) return Model(object, detail, mask);
    if (method == kGroup) return Group(object, mask);
    if (method == kNode) {
      if (Float(base, object + 60) > 0.0f && Word(base, object + 36)) Children(object, detail, mask);
      return;
    }
    if (dry) return;
    ctx.r4.u64 = view, ctx.r6.u64 = mask, ctx.f1.f64 = detail;
    Game(method, object);
  }

  void Scene(uint32_t scene) {  // sub_824CBEE8
    const float detail = Float(base, scene + 20);
    uint32_t left = Word(base, scene + 36), entry = Word(base, Word(base, scene + 32));
    uint32_t objects[256];
    while (left) {
      const uint32_t some = left < 256 ? left : 256;
      for (uint32_t i = 0; i < some; ++i) {
        objects[i] = Word(base, entry + 8), entry = Word(base, entry);
        __builtin_prefetch(base + objects[i], 0, 2), __builtin_prefetch(base + objects[i] + 336, 0, 2);
      }
      for (uint32_t i = 0; i < some; ++i) {
        if (i + 2 < some) Fetch(objects[i + 2]);
        Visit(objects[i], detail, 0);
      }
      left -= some;
    }
  }
};
}  // namespace

namespace midway {
bool g_game_particles = false;  // the measurement has the game make the particles
}

namespace {
// Four ways in turn, a hundred lists each: the game's lists or the C++'s, each with the game's particles or the C++'s.
void Timed(PPCContext& ctx, uint8_t* base) {
  using Clock = std::chrono::steady_clock;
  static uint32_t lists = 0, counts[4] = {};
  static double ms[4] = {};
  static auto since = Clock::now();
  const uint32_t way = lists++ / 100 & 3;
  midway::g_game_particles = !(way & 2);
  const auto from = Clock::now();
  if (way & 1) {
    Walk{ctx, base, ctx.r4.u32, nullptr}.Scene(ctx.r3.u32);
  } else {
    g_game = true;
    sub_824CBEE8(ctx, base);
    g_game = false;
  }
  const auto now = Clock::now();
  midway::g_game_particles = false;
  ms[way] += std::chrono::duration<double, std::milli>(now - from).count(), ++counts[way];
  if (now - since < std::chrono::seconds(10)) return;
  const auto each = [&](int i) { return counts[i] ? ms[i] / counts[i] * 1000 : 0; };
  REXLOG_INFO("[midway] a scene list, {:.0f} a second: the game's code {:.1f} us; lists in C++ {:.1f}; particles in C++ {:.1f}; both {:.1f}",
              (counts[0] + counts[1] + counts[2] + counts[3]) / std::chrono::duration<double>(now - since).count(), each(0), each(1), each(2), each(3));
  for (int i = 0; i < 4; ++i) ms[i] = 0, counts[i] = 0;
  since = now;
}
}  // namespace

bool midway::SceneList(PPCContext& ctx, unsigned char* base) {
  static const bool on = REXCVAR_GET(midway_fast_lists);
  if (!on || g_game) return false;
  ctx.fpscr.disableFlushMode();
  static const bool timed = REXCVAR_GET(midway_time_lists);
  if (timed) return Timed(ctx, base), true;
  const uint32_t scene = ctx.r3.u32, view = ctx.r4.u32;
#if defined(_WIN32)
  static const bool compare = REXCVAR_GET(midway_diag_lists);
  if (compare) {
    // Every list is found without writing it, then by the game and by the writing C++ in turn; what either wrote is read back.
    static uint64_t lists = 0, notes = 0, wrong = 0;
    static auto said = std::chrono::steady_clock::now();
    Trace dry, wrote;
    const PPCContext kept = ctx;
    Walk{ctx, base, view, &dry}.Scene(scene);
    ctx = kept;
    const uint32_t array = Word(base, kNotes) + 4, from = Word(base, array + 4);
    const bool games = (uint32_t(++lists) * 2654435761u) >> 31;  // (a frame has an even number of lists)
    if (games) g_game = true, sub_824CBEE8(ctx, base), g_game = false;
    else Walk{ctx, base, view, nullptr}.Scene(scene);
    for (uint32_t i = from; i < Word(base, array + 4); ++i) {
      const uint32_t note = Word(base, array) + 32 * i, object = Word(base, note + 16);
      if (Word(base, Word(base, object) + 32) != kModel) continue;  // noted by a kind the C++ leaves to the game
      if (UnderOther(base, object)) {
        ++g_under;
        continue;
      }
      wrote.Add({Word(base, note), Word(base, note + 8), Word(base, note + 12), object, Word(base, note + 24), Word(base, note + 28)});
    }
    notes += wrote.notes;
    if (dry.hash != wrote.hash && ++wrong < 20)
      REXLOG_WARN("[midway] scene lists DIFFERENCE: list {} of view {:08X}: {} meshes, {} {}", lists, view, dry.notes, games ? "the game's" : "written", wrote.notes);
    if (const auto now = std::chrono::steady_clock::now(); now - said > std::chrono::seconds(5)) {
      said = now;
      REXLOG_INFO("[midway] scene lists compared: {} with {} meshes, {} wrong ({} meshes below other kinds left out)", lists, notes, wrong, g_under);
    }
    return true;
  }
#endif
  Walk{ctx, base, view, nullptr}.Scene(scene);
  return true;
}
