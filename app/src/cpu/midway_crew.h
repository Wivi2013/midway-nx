// midway-nx (2026-12-28): the game thread's helpers on other cores (midway_effects.cpp).
#pragma once
#include <atomic>
#include <cstdint>

struct PPCContext;

namespace midway {
// Where the game's code finds its random generator and the "current effect" word, as offsets from 0x82890000 (lis -32119).
// The game's own for every thread but a helper at work, which has a copy of its own of each (tools/midway_thread_state.py
// puts these names in the generated code).
constexpr int32_t kRandomAt = 4200, kEffectAt = -700;
constexpr int32_t kLineAt = 8928;  // from 0x827D0000: where a line is tested against a ship's shape
// Three counts of living particles the effects' code steps: a helper's steps are added to the game's after each round.
constexpr int32_t kCountsAt[3] = {3460, 3464, -688};
#if defined(__clang__) && defined(__SWITCH__)
// Clang looks for a thread's data at tpidr_el0; on the Switch libnx keeps that address in the thread's own area (its
// __aarch64_read_tp). The variables themselves are GCC's (midway_effects.cpp).
#define MIDWAY_THREAD_INT(name, symbol)                                                                   \
  [[gnu::always_inline]] inline int32_t& name##_() {                                                      \
    int32_t* p;                                                                                           \
    __asm__("mrs %0, tpidrro_el0\n\tldr %0, [%0, #504]\n\tadd %0, %0, #:tprel_hi12:" symbol                \
            ", lsl #12\n\tadd %0, %0, #:tprel_lo12_nc:" symbol : "=r"(p));                                \
    return *p;                                                                                            \
  }
MIDWAY_THREAD_INT(g_random_at, "_ZN6midway11g_random_atE")
MIDWAY_THREAD_INT(g_line_at, "_ZN6midway9g_line_atE")
MIDWAY_THREAD_INT(g_effect_at, "_ZN6midway11g_effect_atE")
MIDWAY_THREAD_INT(g_count_a_at, "_ZN6midway12g_count_a_atE")
MIDWAY_THREAD_INT(g_count_b_at, "_ZN6midway12g_count_b_atE")
MIDWAY_THREAD_INT(g_count_c_at, "_ZN6midway12g_count_c_atE")
#undef MIDWAY_THREAD_INT
#define g_random_at g_random_at_()
#define g_line_at g_line_at_()
#define g_effect_at g_effect_at_()
#define g_count_a_at g_count_a_at_()
#define g_count_b_at g_count_b_at_()
#define g_count_c_at g_count_c_at_()
#else
extern thread_local constinit int32_t g_random_at;
extern thread_local constinit int32_t g_line_at;
extern thread_local constinit int32_t g_effect_at;
extern thread_local constinit int32_t g_count_a_at, g_count_b_at, g_count_c_at;
#endif

// While units' turns are shared (midway_units.cpp): one thread at a time in the functions that change what several units use
// (tools/midway_thread_state.py puts a guard at their start).
extern std::atomic<bool> g_units_shared;
void UnitsLock(uint32_t function);
void UnitsUnlock();
struct UnitsGuard {
  explicit UnitsGuard(uint32_t function) : held(g_units_shared.load(std::memory_order_relaxed)) {
    if (held) [[unlikely]] UnitsLock(function);
  }
  ~UnitsGuard() {
    if (held) [[unlikely]] UnitsUnlock();
  }
  UnitsGuard(const UnitsGuard&) = delete;
  UnitsGuard& operator=(const UnitsGuard&) = delete;
  const bool held;
};
// The job has the lock from here until it ends (the script engine: a turn puts its values on one stack, call after call). No object with an
// end of its own: some of these functions end in a jump to the next.
void UnitsKeep(uint32_t function);
inline void UnitsHold(uint32_t function) {
  if (g_units_shared.load(std::memory_order_relaxed)) [[unlikely]] UnitsKeep(function);
}

// sub_821FCAE8 ages the entries of a gun's list (its count at r3 + 20): 330 guns a frame, nearly all without an entry. For those the game only
// takes a block from its heap and gives one back, under the lock.
inline bool NoEntries(const unsigned char* base, uint32_t list) {
  uint32_t count;
  __builtin_memcpy(&count, base + list + 20, 4);
  return !count;
}

// sub_822DF2F0 changes the effects of a kind that was asked for (byte 8). Forty calls a frame, nearly all with nothing asked: what is left is byte 9.
inline bool NothingAsked(unsigned char* base, uint32_t kind) {
  if (base[kind + 8]) return false;
  base[kind + 9] = 0;
  return true;
}
// A part of a function (no jump out of it between the two).
inline void UnitsEnter(uint32_t function) {
  if (g_units_shared.load(std::memory_order_relaxed)) [[unlikely]] UnitsLock(function);
}
inline void UnitsLeave() {
  if (g_units_shared.load(std::memory_order_relaxed)) [[unlikely]] UnitsUnlock();
}

// sub_82300820, the scripts' GetPosition (midway_frame_cuts.cpp). False: the game's own runs.
bool GetPosition(PPCContext& c, unsigned char* base);
extern bool g_game_particles;  // midway_lists.cpp
bool SceneList(PPCContext& c, unsigned char* base);  // sub_824CBEE8, midway_lists.cpp
void ScriptLoaded(PPCContext& c, unsigned char* base);  // sub_8248E810 begins: a measurement (midway_diag_scripts)

// The crew (midway_effects.cpp). Ready: it exists and this is the game thread. Share: turn(ctx, base, i) for every i below count, by the
// game thread and its helpers, in no order; nothing is left running when it returns. Not from inside a turn.
bool CrewReady(PPCContext& c, unsigned char* base);
void CrewShare(PPCContext& c, unsigned char* base, uint32_t count, void (*turn)(PPCContext&, unsigned char*, uint32_t));
}  // namespace midway
