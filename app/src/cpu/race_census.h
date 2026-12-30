// midway-nx (2026-12-28): which guest memory the parts of a frame share (CMake RENUT_RACE_CENSUS, a PC measurement build only).
// Every guest load and store of the generated code notes the part of the frame it belongs to (race_census.cpp); where two parts that
// could run on two cores at once touch the same word and one writes it, the two code lines go to logs/race_census.txt.
// Included by miss_census.h in place of the cache model. Run with the copies off (banjo_cpu_enhancements = false).
#pragma once
#include <cstdint>

#include <simde/x86/sse4.1.h>

struct RexMissSite {
  const char* file;
  uint32_t line;
  uint32_t id = 0;
};
extern thread_local RexMissSite* rex_miss_last;
extern thread_local uint32_t rex_race_ea;
void RexRaceLoad(RexMissSite& site, uint32_t ea, uint32_t bytes);
void RexRaceStore(RexMissSite& site, uint32_t ea, uint32_t bytes, bool changed);
void RexMissPrefetch(uint32_t ea);

#define REX_MISS_STORE_(T, SWAP, ea, y) ({ static RexMissSite rex_ms_{__FILE__, __LINE__}; const T rex_mv_ = (T)SWAP(y); \
                                           const u32 rex_mea_ = (u32)(ea); \
                                           REX_GUEST_VOLATILE T* const rex_mp_ = (REX_GUEST_VOLATILE T*)(base + rex_mea_ + REX_PHYS_HOST_OFFSET(rex_mea_)); \
                                           RexRaceStore(rex_ms_, rex_mea_, sizeof(T), *rex_mp_ != rex_mv_); *rex_mp_ = rex_mv_; })
#define REX_MISS_N_(ea, n) ({ static RexMissSite rex_ms_{__FILE__, __LINE__}; const u32 rex_mea_ = (u32)(ea); \
                              RexRaceLoad(rex_ms_, rex_mea_, n); (size_t)rex_mea_ + REX_PHYS_HOST_OFFSET(rex_mea_); })
#define REX_MISS_(ea) REX_MISS_N_(ea, 4)
[[gnu::always_inline]] static inline void rex_race_store_v_(const uint8_t* base, simde__m128i* p, simde__m128i v) {
  if ((size_t)((const uint8_t*)p - base) < 0x100002000ull)
    RexRaceStore(*rex_miss_last, rex_race_ea & ~15u, 16, simde_mm_movemask_epi8(simde_mm_cmpeq_epi8(*p, v)) != 0xFFFF);
  simde_mm_store_si128(p, v);
}
#undef REX_LOAD_U8
#undef REX_LOAD_U16
#undef REX_LOAD_U32
#undef REX_LOAD_U64
#define REX_LOAD_U8(x) (*(REX_GUEST_VOLATILE u8*)(base + REX_MISS_N_(x, 1)))
#define REX_LOAD_U16(x) __builtin_bswap16(*(REX_GUEST_VOLATILE u16*)(base + REX_MISS_N_(x, 2)))
#define REX_LOAD_U32(x) __builtin_bswap32(*(REX_GUEST_VOLATILE u32*)(base + REX_MISS_N_(x, 4)))
#define REX_LOAD_U64(x) __builtin_bswap64(*(REX_GUEST_VOLATILE u64*)(base + REX_MISS_N_(x, 8)))
#undef REX_LOAD_D_U8
#undef REX_LOAD_D_U16
#undef REX_LOAD_D_U32
#undef REX_LOAD_D_U64
#define REX_LOAD_D_U8(r, d) REX_LOAD_U8((u32)(r) + (d))
#define REX_LOAD_D_U16(r, d) REX_LOAD_U16((u32)(r) + (d))
#define REX_LOAD_D_U32(r, d) REX_LOAD_U32((u32)(r) + (d))
#define REX_LOAD_D_U64(r, d) REX_LOAD_U64((u32)(r) + (d))
#undef REX_LOAD_D_U64_R
#undef REX_LOAD_D_U32_R
#define REX_LOAD_D_U64_R(r, d) REX_LOAD_D_U64(r, d)
#define REX_LOAD_D_U32_R(r, d) REX_LOAD_D_U32(r, d)
#undef REX_STORE_U8
#undef REX_STORE_U16
#undef REX_STORE_U32
#undef REX_STORE_U64
#define REX_STORE_U8(x, y) REX_MISS_STORE_(u8, , x, y)
#define REX_STORE_U16(x, y) REX_MISS_STORE_(u16, __builtin_bswap16, x, y)
#define REX_STORE_U32(x, y) REX_MISS_STORE_(u32, __builtin_bswap32, x, y)
#define REX_STORE_U64(x, y) REX_MISS_STORE_(u64, __builtin_bswap64, x, y)
#undef REX_STORE_D_U8
#undef REX_STORE_D_U16
#undef REX_STORE_D_U32
#undef REX_STORE_D_U64
#define REX_STORE_D_U8(r, d, y) REX_STORE_U8((u32)(r) + (d), y)
#define REX_STORE_D_U16(r, d, y) REX_STORE_U16((u32)(r) + (d), y)
#define REX_STORE_D_U32(r, d, y) REX_STORE_U32((u32)(r) + (d), y)
#define REX_STORE_D_U64(r, d, y) REX_STORE_U64((u32)(r) + (d), y)
#undef REX_RAW_ADDR  // vector accesses, dcbz, the atomics
#define REX_RAW_ADDR(x) (base + REX_MISS_N_(x, 16))
#undef REX_MEMCPY_CONST  // the game's own memcpy and memset in place of the inline ones
#undef REX_MEMSET_CONST
#define REX_MEMCPY_CONST(n, call) call
#define REX_MEMSET_CONST(n, call) call
#undef REX_PREFETCH
#define REX_PREFETCH(x, write) ((void)(x))
#define simde_mm_store_si128(p, v) rex_race_store_v_(base, (simde__m128i*)(p), (v))
