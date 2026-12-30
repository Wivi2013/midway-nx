// midway-nx (2026-12-27): game functions this port replaces although they have a fast copy (app/src/cpu/hot): the copy's hook asks here
// first (BANJO_HOT_HOOK_EX). Decided when it is compiled: a function not named costs nothing.
#pragma once
#include <string_view>

struct PPCContext;

namespace midway {
bool ShadowMaps(PPCContext &ctx, unsigned char *base);  // sub_824C00E0, midway_frame_cuts.cpp
bool Tangent(PPCContext &ctx, unsigned char *base);  // sub_825625C0, midway_particles.cpp
bool EffectUpdate(PPCContext &ctx, unsigned char *base);  // sub_824A3F98, midway_particles.cpp
// The effects' work on several cores, midway_effects.cpp.
bool EffectLoop(PPCContext &ctx, unsigned char *base);  // sub_822DFC18
bool EffectNoted(PPCContext &ctx, unsigned char *base);  // sub_824A3F98, before EffectUpdate
bool EffectOver(PPCContext &ctx, unsigned char *base);  // sub_824A3EC8
bool EffectDistances(PPCContext &ctx, unsigned char *base);  // sub_8249FA60
bool EffectDistance(PPCContext &ctx, unsigned char *base);  // sub_824A38E0
bool SoundUpdate(PPCContext &ctx, unsigned char *base);  // sub_82507C18, midway_draw_worker.cpp
bool EngineSound(PPCContext &ctx, unsigned char *base);  // sub_82282A30, midway_units.cpp
void DrawWorkerFrame(const PPCContext &ctx);  // sub_820FC490 begins, midway_draw_worker.cpp
bool Remainder(PPCContext &ctx, unsigned char *base);  // sub_82562438, midway_particles.cpp
bool Particle(PPCContext &ctx, unsigned char *base);   // sub_824A8C78, the same
#if defined(RENUT_RACE_CENSUS)
bool RaceAlloc(PPCContext &ctx, unsigned char *base);  // sub_8239CBA8
bool RaceDraw(PPCContext &ctx, unsigned char *base);
bool RaceEffectLoop(int loop, PPCContext &ctx, unsigned char *base);
bool RaceEffect(int loop, PPCContext &ctx, unsigned char *base);
bool RaceShadowMap(PPCContext &ctx, unsigned char *base);  // sub_824BF088, race_census.cpp (a PC measurement build)
#endif

// True when the replacement did the function's work; false: the copy (or the original) runs.
template <int kWhich>
inline bool RunOverride(PPCContext &ctx, unsigned char *base) {
  if constexpr (kWhich == 1)
    return ShadowMaps(ctx, base);
  if constexpr (kWhich == 5)
    return Tangent(ctx, base);
#if !defined(RENUT_RACE_CENSUS)
  if constexpr (kWhich == 6)
    return EffectNoted(ctx, base) || EffectUpdate(ctx, base);
  if constexpr (kWhich == 7)
    return EffectLoop(ctx, base);
  if constexpr (kWhich == 8)
    return EffectDistances(ctx, base);
  if constexpr (kWhich == 10)
    return EffectDistance(ctx, base);
  if constexpr (kWhich == 12)
    return EffectOver(ctx, base);
  if constexpr (kWhich == 13)
    return SoundUpdate(ctx, base);
  if constexpr (kWhich == 15)
    return EngineSound(ctx, base);
#endif
  if constexpr (kWhich == 16)
    return Remainder(ctx, base);
  if constexpr (kWhich == 17)
    return Particle(ctx, base);
  if constexpr (kWhich == 3)
    DrawWorkerFrame(ctx);
#if defined(RENUT_RACE_CENSUS)
  if constexpr (kWhich == 2)
    return RaceShadowMap(ctx, base);
  if constexpr (kWhich == 14)
    return RaceAlloc(ctx, base);
  if constexpr (kWhich == 4)
    return RaceDraw(ctx, base);
  if constexpr (kWhich == 6 || kWhich == 10 || kWhich == 11)
    return RaceEffect(kWhich == 6 ? 1 : kWhich - 8, ctx, base);
  if constexpr (kWhich >= 7 && kWhich <= 9)
    return RaceEffectLoop(kWhich - 6, ctx, base);
#endif
  return false;
}
constexpr int OverrideOf(std::string_view name) { return name == "sub_824C00E0" ? 1 : name == "sub_824BF088" ? 2 : name == "sub_820FC490" ? 3 : name == "sub_8253CB78" ? 4 : name == "sub_825625C0" ? 5 : name == "sub_824A3F98" ? 6
       : name == "sub_822DFC18" ? 7 : name == "sub_8249FA60" ? 8 : name == "sub_8249EF00" ? 9 : name == "sub_824A38E0" ? 10 : name == "sub_824A42F8" ? 11 : name == "sub_824A3EC8" ? 12 : name == "sub_82507C18" ? 13 : name == "sub_8239CBA8" ? 14 : name == "sub_82282A30" ? 15 : name == "sub_82562438" ? 16 : name == "sub_824A8C78" ? 17 : 0; }

// The next shadow map (1-4) of the frame's lists being drawn, for its clear; 0: not known.
unsigned NextShadowMap();
// The renderer keeps every shadow map from frame to frame, so one may be left as it is (render thread sets, game thread reads).
void SetShadowMapsKept(bool kept);
constexpr unsigned kClearMapShift = 28;  // D3DDevice_Clear's flags carry NextShadowMap() here
}  // namespace midway
