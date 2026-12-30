// midway-nx (2026-12-28): the draw worker (midway_draw_worker.cpp).
#pragma once
#include <cstdint>

struct PPCContext;

namespace midway {
// The mission's frame function begins on the game thread: the passes it lists may be drawn as they are ready.
void DrawWorkerFrame(const PPCContext& ctx);
// The game thread, listing, is about to send the queued draws to the GPU (a lock of a resource they use): the worker's passes are
// finished first. Any other thread, or no passes out: nothing.
void DrawWorkerBeforeKick();
}  // namespace midway
