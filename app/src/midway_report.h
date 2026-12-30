// midway-nx: L and - held together save what is on screen, then the shadow maps, to reports/ next to the program (midway_report).
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <rex/ui/presenter.h>
namespace midway::report {
extern std::atomic<bool> g_show;             // present shows the shadow maps instead of the frame
void Start(std::function<bool(rex::ui::RawImage&)> capture);
}  // namespace midway::report
