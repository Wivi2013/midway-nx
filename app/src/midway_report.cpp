// midway-nx: see midway_report.h. A thread of its own waits for the buttons (or, for tests, a file report.go in that folder).
#include "midway_report.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(midway_report, false, "Midway/Diagnostics",
                    "L and - held together save the picture on screen and the shadow maps to reports/ next to the program");

std::atomic<bool> g_midway_report_pressed{false};  // set by the SDK's Switch input driver
namespace nfsmw::captura {
std::vector<uint8_t> CodificarPng(const rex::ui::RawImage& imagen);
}
namespace midway::report {
std::atomic<bool> g_show{false};
namespace {
void Save(const std::function<bool(rex::ui::RawImage&)>& capture, const std::filesystem::path& path) {
  rex::ui::RawImage image;
  if (!capture(image) || !image.width || !image.height) {
    REXLOG_WARN("[midway] report: no picture for {}", path.string());
    return;
  }
  const std::vector<uint8_t> png = nfsmw::captura::CodificarPng(image);
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
  REXLOG_INFO("[midway] report: {}", path.string());
}
}  // namespace
void Start(std::function<bool(rex::ui::RawImage&)> capture) {
  if (!REXCVAR_GET(midway_report))
    return;
  new std::thread([capture = std::move(capture)] {
    const std::filesystem::path folder = rex::filesystem::GetExecutableFolder() / "reports";
    const std::string go = (folder / "report.go").string();
    int number = 0;
    for (uint32_t turn = 0;; ++turn) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      if (!g_midway_report_pressed.exchange(false) && (turn % 20 != 0 || std::remove(go.c_str()) != 0))
        continue;
      std::error_code ec;
      std::filesystem::create_directories(folder, ec);
      std::filesystem::path base;
      do {
        base = folder / ("report_" + std::to_string(++number));
      } while (std::filesystem::exists(base.string() + "_screen.png", ec));
      Save(capture, base.string() + "_screen.png");
      g_show = true;
      std::this_thread::sleep_for(std::chrono::milliseconds(400));
      Save(capture, base.string() + "_shadows.png");
      g_show = false;
      std::this_thread::sleep_for(std::chrono::milliseconds(400));
      Save(capture, base.string() + "_screen_after.png");
      g_midway_report_pressed = false;
    }
  });  // never ended: the Switch has no detach
}
}  // namespace midway::report
