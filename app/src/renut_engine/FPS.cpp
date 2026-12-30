#include <rex/logging.h>
#include "Fps.h"
#include <renut_engine/hooks.h>
#include <renut_engine/Timer.h>
#include <rex/hook.h>
#include "profiler/profiler.h"

// deadpool-nx (v1.0.0, bbccab91): Fps.h's overlay.
REXCVAR_DEFINE_BOOL(deadpool_fps_overlay_skip_empty, true, "Banjo/Enhancements",
                    "deadpool-nx: the FPS overlay draws no window while it has nothing to show (no counter yet, no host "
                    "or generated rate). false: an empty box in the corner then, as before");

// Port 258: the FPS overlay's "Shown" counter, one tick per image the player sees (renut_engine/display_sync.cpp, port
// 196; a weak empty one stands in there for a port without this file).
void RenutCountShownFrame() {
    static FPSCounter *const shown_counter = fpsManager.GetCreateCounter("Shown");
    shown_counter->Tick();
}

void FPSCounter::Tick(){
    auto Time = std::chrono::steady_clock::now();
    std::chrono::duration<double, std::milli> delta = Time - lastTick;
    lastTick = Time;
    float ms = static_cast<float>(delta.count());
    frameTimes.push_back(ms);
    if (frameTimes.size() > AverageCount) {
        frameTimes.erase(frameTimes.begin());
    }
    float total = 0.0f;
    for (float f : frameTimes) {
        total += f;
    }
    averageMs = total / frameTimes.size();
    averageFps = 1000.0f / averageMs;
}

