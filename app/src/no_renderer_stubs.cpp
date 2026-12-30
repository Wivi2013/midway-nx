// midway-nx: what the app calls in Renut's renderer, for a build without it (BANJO_RENUT_RENDERER OFF: the first boots on
// the SDK's emulated GPU). NextRelease answers 0, so the frame limiter paces on its own timer. Never in a build with Renut.
#include "renut_engine/display_sync.h"
#include "renut_engine/perf/frame_stats.h"

namespace renut::frame_stats {
Snapshot Get() { return {}; }
PacingSnapshot GetPacingSnapshot() { return {}; }
void OnGameThreadWait(double, int) {}
}  // namespace renut::frame_stats

namespace banjo::display_sync {
void Start() {}
uint64_t NextRelease(uint64_t, uint64_t, uint64_t, bool *anchored) {
  if (anchored)
    *anchored = false;
  return 0;
}
void NoteRelease(uint64_t, bool) {}
bool QueueDrainOn() { return false; }
bool FramePacingOn() { return false; }
void WaitForFrameStart() {}
bool TakeHold() { return false; }
}  // namespace banjo::display_sync

namespace banjo::renut_gpu {
extern uint64_t g_ab_draws;
uint64_t g_ab_draws = 0;
bool SmaaPerMode() { return false; }
bool MsaaPerMode() { return false; }
}  // namespace banjo::renut_gpu
