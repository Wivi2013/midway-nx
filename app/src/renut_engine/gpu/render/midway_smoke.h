// midway-nx: the thick smoke drawn into a smaller target and laid over the scene (midway_smoke.cpp).
#pragma once

#include <cstdint>

namespace renut::gpu {

struct HostSurface;

// The lines the smoke is drawn at while the scene has 'scene_lines' (midway_smoke_lines), or 0: drawn as the game does.
int MidwaySmokeLines(uint32_t scene_lines);
// The smaller target for the smoke over 'scene', cleared to nothing and ready to be drawn into; nullptr: none.
HostSurface *MidwaySmokeBeginLocked(HostSurface *scene, int lines);
// Lays it over 'scene'. depth_slot: the scene's depth as the smoke's shader reads it; depth_add: its constant (see the
// shader). True when it was recorded: the caller binds its state again.
bool MidwaySmokeEndLocked(HostSurface *scene, HostSurface *smoke, uint32_t depth_slot, float depth_add);

}  // namespace renut::gpu
