// banjo-nx - hand-written native versions of hot guest functions (CPU enhancements banjo_hand_*).
//
// The localized copies of tools/localize_native.py keep a function's own statements; these replace the statements:
// the XDK C runtime's memcpy and memset, written from what the
// routines do. They are sa2-nx's natives (app/src/cpu/hot/n_827F05C0.h, n_827EFEA0.h, n_d3d_constants.h, GPL-3.0;
// the memcpy came there from masseffect-nx's n_82AC4AF0.h): tools/crt_signatures.py of sa2-nx finds the same three C
// runtime routines in Banjo's image (unique matches), and the two constant writers are the same instructions with
// the same two offsets. Banjo's own additions are the two writers of Direct3D's state flush (namespace flush below).
// What is different here is how they are used and checked:
//
//   * Each is a template on the store policy of banjo_hot_common.h, so the guard's logged form records what it is
//     about to write like any generated copy (no hand-written list of written ranges).
//   * tools/localize_native.py puts them IN FRONT of the generated copy of the same function wherever that copy is
//     used: as a hook of its own, and inside every other function's copy that contains it (app/src/cpu/hot/hand.txt).
//     Inside a caller's copy the call is inlined: no hook, no hand-over of every register (on the Switch that
//     hand-over is what made copies with real calls slower than their originals).
//   * A native returns false to DECLINE a call it does not cover (nothing written yet): the generated copy of the
//     original then runs, in the same place.
//   * The registers the original leaves behind as scratch (hand.txt gives them per function; tools/localize_native.py
//     takes them from the original's own statements) are NOT reproduced: the natives write no register. Those
//     registers are left out of the guard's register compare for every hook whose copy contains the native. Sound
//     because they are caller-saved scratch of assembly routines and of a callee the callers reach through the
//     normal calling convention: a caller that read one after the call would get a different value, would act on
//     it, and the guard would see that in everything else it compares.
//
// ARM (the A57 is where this has to pay, and sa2-nx's first native Direct3D layer lost there for reasons no PC run
// showed: docs/api-renderer.md of sa2-nx, section 6): nothing here is per thread (no thread_local: a function call on
// the Switch), nothing copies a context, no loop keeps a count where a store could alias it, nothing is byte-swapped
// word by word (the copies are guest order to guest order), and sizes up to 128 bytes (memcpy; 64 for memset) are
// moved with overlapping 16/8/4/2-byte loads and stores without a call into the C library. In a PC run of title,
// menus, intro and gameplay 62 % of the 21.9 million memcpy calls were under 64 bytes and 21 % were 64 to 127; 46 %
// of the memsets were 4 to 7 bytes; 98 % of the 26 million constant uploads were 1 to 7 vectors.
//
// Guest function addresses may be named in this folder only (tools/direct_calls.py and tools/localize_native.py
// read every other source's addresses as hooked functions; these four are hooked, by app/src/cpu/hot/localized.txt).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>

#include <rex/ppc/context.h>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#include "cpu/banjo_hot_common.h"
// blur-nx (2026-11-12; port 96): the natives' fmadds / fnmsubs take the generated code's form (tools/fma_single.py
// writes it into the pch; a file without the pch gets the same definition here).
#ifndef REX_FMADDS
#include <rex/ppc/fma_single.h>
#define REX_FMADDS(a, b, c) rex::ppc::FmaddsSingle((a), (b), (c))
#endif
#include <rex/ppc/diet_ops.h>  // katamari-nx: rex::ppc::SingleToDoublePure
#include <rex/ppc/vec_batch2.h>  // game-code idea 147: DpProd, DpPair, DpQuad, DpSum
#include <rex/ppc/vec_matrix.h>  // and VecMatRow
#include "cpu/hot/renut_pack.h"  // port 687: renut::pack::Pack2101010 (tools/pack2101010_neon.py)

// katamari-nx: the in-run A/B's target in its off half (renut_engine/gpu/banjo_renut_tuning.cpp).
#if defined(SSASR_NO_AB)
#include "renut_engine/gpu/ssasr_no_ab.h"
#else
#include <atomic>
#include <rex/latched_switch.h>  // port 459
namespace banjo::renut_gpu {
extern std::atomic<int> g_ab_off;
extern int g_ab_off_plain;  // the same, a plain int (the T4 form's choice, A/B 662)
}  // namespace banjo::renut_gpu
#endif

namespace banjo::hand {

// The natives' own keys (banjo_hot_guest.cpp), each read once: 0 not read yet, 1 off, 2 on.
// midway-nx (2026-12-29): only the two C runtime routines this game has (hand.txt); the other games' natives are gone.
enum : uint32_t {
  kMemcpy = 0,
  kMemset = 1,
  kNatives = 2
};
extern uint8_t g_state[kNatives];
uint8_t Init(uint32_t which);
[[gnu::always_inline]] inline bool On(uint32_t which) {
  const uint8_t state = g_state[which];
  if (state == 2) [[likely]] return true;
  return state == 0 && Init(which) == 2;
}

namespace detail {

// 16 bytes through a register (any alignment). Two forms (the redesign table's T4, 2026-12-17/18): B16T<false>, an inline memcpy,
// which GCC's Cortex-A57 tuning moves through two general registers each; B16T<true>, a NEON q register (vld1q_u8 / vst1q_u8; a
// small compile of CopySmall + CopyMedium: 59 -> 43 instructions, 4 -> 0 stack accesses). The same bytes in the same order. Which
// one the natives use: WithB16 below (the memcpy form unless the build says otherwise; in-run A/B 662 with RENUT_HAND_B16_AB).
#if defined(__aarch64__) && !defined(RENUT_HAND_B16_MEMCPY)
#define RENUT_HAND_B16_HAS_NEON 1
#else
#define RENUT_HAND_B16_HAS_NEON 0
#endif
template <bool Neon>
struct B16T {
  uint8_t b[16];
};
template <bool Neon>
[[gnu::always_inline]] inline B16T<Neon> L16(const uint8_t* p) {
  B16T<Neon> v;
  std::memcpy(v.b, p, 16);
  return v;
}
template <bool Neon>
[[gnu::always_inline]] inline void S16(uint8_t* p, const B16T<Neon>& v) { std::memcpy(p, v.b, 16); }
template <bool Neon>
[[gnu::always_inline]] inline B16T<Neon> Splat16(uint8_t x) {
  B16T<Neon> v;
  std::memset(v.b, x, 16);
  return v;
}
#if RENUT_HAND_B16_HAS_NEON
template <>
struct B16T<true> {
  uint8x16_t v;
};
template <>
[[gnu::always_inline]] inline B16T<true> L16<true>(const uint8_t* p) { return B16T<true>{vld1q_u8(p)}; }
template <>
[[gnu::always_inline]] inline void S16<true>(uint8_t* p, const B16T<true>& v) { vst1q_u8(p, v.v); }
template <>
[[gnu::always_inline]] inline B16T<true> Splat16<true>(uint8_t x) { return B16T<true>{vdupq_n_u8(x)}; }
#endif
// The form a native's copy takes: f(std::true_type{}) for the NEON one, f(std::false_type{}) for the memcpy one. CMake
// RENUT_HAND_B16_NEON: the NEON form; RENUT_HAND_B16_AB (a measurement build): the NEON form except in the off half of the in-run
// A/B's target 662, chosen once a call.
constexpr int kB16AbTarget = 662;
template <class F>
[[gnu::always_inline]] inline void WithB16(F&& f) {
#if RENUT_HAND_B16_HAS_NEON && defined(RENUT_HAND_B16_AB) && !defined(SSASR_NO_AB)
  if (::banjo::renut_gpu::g_ab_off_plain != kB16AbTarget) f(std::true_type{});
  else f(std::false_type{});
#elif RENUT_HAND_B16_HAS_NEON && defined(RENUT_HAND_B16_NEON)
  f(std::true_type{});
#else
  f(std::false_type{});
#endif
}

// 1 <= n <= 64; all loads before all stores (memmove semantics for dst <= src overlap).
template <bool N = false>
[[gnu::always_inline]] inline void CopySmall(uint8_t* d, const uint8_t* s, uint32_t n) {
  if (n >= 16) {
    if (n > 32) {
      const B16T<N> a = L16<N>(s), b = L16<N>(s + 16), c = L16<N>(s + n - 32), e = L16<N>(s + n - 16);
      S16<N>(d, a);
      S16<N>(d + 16, b);
      S16<N>(d + n - 32, c);
      S16<N>(d + n - 16, e);
    } else {
      const B16T<N> a = L16<N>(s), e = L16<N>(s + n - 16);
      S16<N>(d, a);
      S16<N>(d + n - 16, e);
    }
  } else if (n >= 8) {
    uint64_t a, e;
    std::memcpy(&a, s, 8);
    std::memcpy(&e, s + n - 8, 8);
    std::memcpy(d, &a, 8);
    std::memcpy(d + n - 8, &e, 8);
  } else if (n >= 4) {
    uint32_t a, e;
    std::memcpy(&a, s, 4);
    std::memcpy(&e, s + n - 4, 4);
    std::memcpy(d, &a, 4);
    std::memcpy(d + n - 4, &e, 4);
  } else if (n >= 2) {
    uint16_t a, e;
    std::memcpy(&a, s, 2);
    std::memcpy(&e, s + n - 2, 2);
    std::memcpy(d, &a, 2);
    std::memcpy(d + n - 2, &e, 2);
  } else {
    *d = *s;
  }
}

// 64 < n <= 128; all loads before all stores. (Banjo's calls: a fifth are 64 to 127 bytes.)
template <bool N = false>
[[gnu::always_inline]] inline void CopyMedium(uint8_t* d, const uint8_t* s, uint32_t n) {
  const B16T<N> a = L16<N>(s), b = L16<N>(s + 16), c = L16<N>(s + 32), e = L16<N>(s + 48);
  const B16T<N> f = L16<N>(s + n - 64), g = L16<N>(s + n - 48), h = L16<N>(s + n - 32), i = L16<N>(s + n - 16);
  S16<N>(d, a);
  S16<N>(d + 16, b);
  S16<N>(d + 32, c);
  S16<N>(d + 48, e);
  S16<N>(d + n - 64, f);
  S16<N>(d + n - 48, g);
  S16<N>(d + n - 32, h);
  S16<N>(d + n - 16, i);
}

// 1 <= n <= 64, every byte = v.
template <bool N = false>
[[gnu::always_inline]] inline void FillSmall(uint8_t* d, uint8_t v, uint32_t n) {
  if (n >= 16) {
    const B16T<N> x = Splat16<N>(v);
    S16<N>(d, x);
    S16<N>(d + n - 16, x);
    if (n > 32) {
      S16<N>(d + 16, x);
      S16<N>(d + n - 32, x);
    }
  } else {
    const uint64_t x = uint64_t(v) * 0x0101010101010101ull;
    if (n >= 8) {
      std::memcpy(d, &x, 8);
      std::memcpy(d + n - 8, &x, 8);
    } else if (n >= 4) {
      std::memcpy(d, &x, 4);
      std::memcpy(d + n - 4, &x, 4);
    } else if (n >= 2) {
      std::memcpy(d, &x, 2);
      std::memcpy(d + n - 2, &x, 2);
    } else {
      *d = v;
    }
  }
}

// [a, a + n) is one stretch of host memory: it does not wrap around 4 GB and (on hosts with the physical-view
// offset) does not cross its boundary. n >= 1.
[[gnu::always_inline]] inline bool Straight(uint32_t a, uint32_t n) {
  if (uint64_t(a) + n > 0x100000000ull) return false;
  return ::banjo::hot::PhysOff(a) == ::banjo::hot::PhysOff(a + n - 1u);
}

// sasrt-nx (2026-11-11, port 74; its idea 57, sasrt-nx's of 2026-11-08): the four stvewx of one vector at e0, e0 + 4,
// e0 + 8, e0 + 12 (e0 4-aligned), merged by tools/localize_native.py (merge_vector_stores): word j of [e0, e0 + 16) gets
// the vector's lane 3 - (((e0 >> 2) + j) & 3) (the generated code's lane-by-address form); with the host's lane order
// that is the vector rotated by (e0 >> 2) & 3 lanes, then one byte-swapped 16-byte store, and the four card marks of
// the four stores (REX_CARD as this header is read: before banjo_hot_prelude.h's card runs, so they mark at once).
// false: the logged form's run is over (nothing written).
template <class S>
[[gnu::always_inline]] inline bool StoreWordsOfVector(uint8_t* base, S& s, uint32_t e0, const PPCVRegister& v) {
  if (!s.Note(e0, 16u)) return false;
  simde__m128i h = simde_mm_load_si128((const simde__m128i*)v.u8);
  switch ((e0 >> 2) & 3u) {
    case 1:
      h = simde_mm_shuffle_epi32(h, 0x93);  // lanes (3, 0, 1, 2)
      break;
    case 2:
      h = simde_mm_shuffle_epi32(h, 0x4E);  // lanes (2, 3, 0, 1)
      break;
    case 3:
      h = simde_mm_shuffle_epi32(h, 0x39);  // lanes (1, 2, 3, 0)
      break;
    default:
      break;
  }
  simde_mm_storeu_si128((simde__m128i*)REX_RAW_ADDR(e0), REX_BSWAP128(h));
  REX_CARD(e0);
  REX_CARD(e0 + 4u);
  REX_CARD(e0 + 8u);
  REX_CARD(e0 + 12u);
  return true;
}

}  // namespace detail

// sub_82C111C0 - XDK C runtime memcpy: r3 = dst, r4 = src, r5 = n (its 32-bit part); returns r3 as it came.
//
// The original stores r3 at -8(r1) first (a real store: it reloads r3 from there at every return), then copies
// FORWARD: a byte head up to 8-byte dst alignment, then 128-byte blocks / doublewords / words / bytes chosen by the
// alignment of src; dcbt / dcbtst are hints. Facts used:
//   * every size and address is the 32-bit part (cmplw, rlwinm, ea = u32 + u32);
//   * no loop reads past src + n or writes past dst + n;
//   * within each unit all loads precede its stores and units run upward: for dst <= src the result is memmove's,
//     for ranges that do not overlap a plain copy. For dst > src with dst - src < n the forward copy smears bytes it
//     already copied: DECLINED;
//   * n == 0 copies nothing (the save of r3 still happens).
// Also declined: ranges that wrap around 4 GB, and a destination that covers the save slot (the original would then
// return what was copied over it).
// Scratch the original leaves and this does not reproduce (hand.txt): r0, r4-r12.
namespace n_82C111C0 {

template <class S>
[[gnu::always_inline]] inline bool Native(PPCContext& __restrict ctx, uint8_t* base, [[maybe_unused]] S& s) {
  if (!On(kMemcpy)) [[unlikely]] return false;
  const uint32_t dst = ctx.r3.u32, src = ctx.r4.u32, n = ctx.r5.u32, slot = ctx.r1.u32 - 8u;
  s.Hand(kMemcpy, n);
  if (n) {
    if (uint32_t(dst - src - 1u) < n - 1u) [[unlikely]] return false;  // dst > src, dst - src < n
    if (!detail::Straight(dst, n) || !detail::Straight(src, n)) [[unlikely]] return false;
    if (uint64_t(uint32_t(slot + 7u - dst)) < uint64_t(n) + 7u) [[unlikely]] return false;  // dst covers the slot
  }
  if (!s.Note(slot, 8)) [[unlikely]] return true;
  const uint64_t saved = __builtin_bswap64(ctx.r3.u64);
  std::memcpy(::banjo::hot::Raw(base, slot), &saved, 8);
  if (n == 0) return true;
  if (!s.Note(dst, n)) [[unlikely]] return true;
  ::banjo::hot::Card(base, dst, n);
  uint8_t* d = ::banjo::hot::Raw(base, dst);
  const uint8_t* p = ::banjo::hot::Raw(base, src);
  if (n <= 64) {
    detail::WithB16([&](auto neon) { detail::CopySmall<decltype(neon)::value>(d, p, n); });
  } else if (n <= 128) {
    detail::WithB16([&](auto neon) { detail::CopyMedium<decltype(neon)::value>(d, p, n); });
  } else if (uint32_t(src - dst) < n) {
    std::memmove(d, p, n);  // dst < src (or equal), overlapping: the forward copy is memmove
  } else {
    std::memcpy(d, p, n);
  }
  return true;
}

}  // namespace n_82C111C0

// sub_82C116F0 - XDK C runtime memset: r3 = dst, r4 = value (its low byte), r5 = n; r3 is not written.
//
// The original (ori r6,r3,0; ctr = n + 1): single bytes until r6 is 4-aligned or n is used up, the low byte of r4
// replicated into a word, 16-byte blocks of four stw, up to three stw, up to three stb. Every store writes that byte,
// each byte of [dst, dst + n) exactly once, nothing outside, and nothing is read. Facts used:
//   * ctr = r5 + 1 is 64-bit: with anything in the upper half of r5 the head loop could run past n: DECLINED;
//   * ranges that wrap around 4 GB are declined.
// Scratch not reproduced (hand.txt): r0, r4, r5, r6.
namespace n_82C116F0 {

template <class S>
[[gnu::always_inline]] inline bool Native(PPCContext& __restrict ctx, uint8_t* base, [[maybe_unused]] S& s) {
  if (!On(kMemset)) [[unlikely]] return false;
  if (ctx.r5.u64 >> 32) [[unlikely]] return false;
  const uint32_t dst = ctx.r3.u32, n = ctx.r5.u32;
  s.Hand(kMemset, n);
  if (n == 0) return true;
  if (!detail::Straight(dst, n)) [[unlikely]] return false;
  if (!s.Note(dst, n)) [[unlikely]] return true;
  ::banjo::hot::Card(base, dst, n);
  uint8_t* d = ::banjo::hot::Raw(base, dst);
  if (n <= 64) {
    detail::WithB16([&](auto neon) { detail::FillSmall<decltype(neon)::value>(d, ctx.r4.u8, n); });
  } else {
    std::memset(d, int(ctx.r4.u8), n);
  }
  return true;
}

}  // namespace n_82C116F0

// sub_827E7A40 - Beautiful Katamari's XDK C runtime memset: the same 40 instructions as banjo-nx's sub_82C116F0
// (compared word for word, 2026-10-30), so the same native (n_82C116F0 above) under the banjo_hand_memset key.
namespace n_827E7A40 {

template <class S>
[[gnu::always_inline]] inline bool Native(PPCContext& __restrict ctx, uint8_t* base, S& s) {
  return n_82C116F0::Native(ctx, base, s);
}

}  // namespace n_827E7A40

}  // namespace banjo::hand

namespace banjo::hand {

// renut-ultimate (2026-12-13, game-code idea 188; tools/hand_live_out.py): the registers anything reads after a native's
// guest function returns, proven over the whole program (tools/reg_liveness.py; what the machine copies go by). In the form
// that runs (Fast) a native leaves those only, so the work for the others goes away with them; the forms the guard and
// the checks compare leave everything, as does RENUT_HAND_ALL_REGISTERS (CMake RENUT_HAND_LIVE_ONLY=OFF).
template <uint32_t F>
struct HandLive {
  static constexpr uint32_t r = 0xFFFFFFFFu, f = 0xFFFFFFFFu, v = 0xFFFFFFFFu;
};
}  // namespace banjo::hand
#if !defined(RENUT_HAND_ALL_REGISTERS) && __has_include("hand_live_out.h")
#include "hand_live_out.h"  // app/generated
#endif
