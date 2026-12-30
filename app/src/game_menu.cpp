// The in-game quick settings menu, from Gracemeria-NX (2026-12-27): pages General, Graphics, Menu and Achievements,
// five styles of this game's own. One value for handheld and docked (Setting::mirrors writes the docked key too).
#include "game_menu.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/runtime.h>
#include <rex/string.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_icon_cache.h>

#include "game_menu_fonts.h"
#include "game_menu_ship.h"
#include "renut_engine/gpu/banjo_renut_tuning.h"
#include "game_menu_text.h"
#if BANJO_RENUT_RENDERER
namespace renut::gpu {
std::string OverlayDiag();
}
#endif

#include <rex/system/flags.h>
#include <rex/system/util/xdbf_utils.h>

#if REX_PLATFORM_SWITCH
#include <rex/input/switch/switch_input_driver.h>

extern "C" {
struct BlurPlFontData {
  uint32_t type, offset, size;
  void* address;
};
uint32_t plInitialize(int service_type);
uint32_t plGetSharedFontByType(BlurPlFontData* font, int shared_font_type);
int RexSwitchApplyFourCoreMode(int on);
}
#endif

REXCVAR_DEFINE_STRING(menu_color, "Green", "UI",
                      "The game menu's colour: Green, Yellow, Red, Blue, Purple, Pink, Orange, White or Rainbow");
REXCVAR_DEFINE_STRING(menu_style, "Radar", "UI",
                      "The game menu's style: Radar (the default), Bridge, Chart, FlightDeck or Periscope. The menu changes it at once");
REXCVAR_DEFINE_BOOL(menu_shared_fonts, true, "UI",
                    "The game menu takes the console's shared fonts (System, and the CJK / Cyrillic glyphs merged into "
                    "the others). false: its own fonts only (an emulator without the system archives)");
REXCVAR_DEFINE_STRING(menu_font, "System", "UI",
                      "The game menu's font: System (the console's own), Pixel (the debug overlay's ProggyTiny), "
                      "Roboto, Karla or Cousine. The menu changes it at once (the ImGui drawer's RequestFontRebuild)");
REXCVAR_DEFINE_INT32(menu_background_opacity, 90, "UI",
                     "The game menu's black background, in percent opaque: 0 (the game shows through) to 100; 90 by "
                     "default. The menu changes it at once");

void BlurSetFrameCapLive(int fps);
int BlurFrameCapNow();

namespace blur {

static GameMenuRowsHook g_game_rows = nullptr;
void SetGameMenuRows(GameMenuRowsHook hook) { g_game_rows = hook; }

namespace {

ImFont* g_font_small = nullptr;
ImFont* g_font_large = nullptr;
ImFont* g_font_small_text = nullptr;
ImFont* g_font_large_text = nullptr;

ImFont* InAtlas(const ImGuiIO& io, ImFont* font) {
  return font && io.Fonts && io.Fonts->Fonts.contains(font) ? font : nullptr;
}
ImFont* MenuFont(const ImGuiIO& io) { return InAtlas(io, io.DisplaySize.y > 900.0f ? g_font_large : g_font_small); }
float g_size_main[2] = {22.0f, 33.0f};
float g_size_text[2] = {18.0f, 27.0f};
bool g_cjk_sizes_once = false;
float MenuFontSize(const ImGuiIO& io) { return g_size_main[io.DisplaySize.y > 900.0f ? 1 : 0]; }

ImFont* g_text_font = nullptr;
float g_text_size = 0.0f;
void PickTextFont(const ImGuiIO& io) {
  ImFont* own = InAtlas(io, io.DisplaySize.y > 900.0f ? g_font_large_text : g_font_small_text);
  g_text_font = own ? own : ImGui::GetFont();
  g_text_size = own ? g_size_text[io.DisplaySize.y > 900.0f ? 1 : 0] : ImGui::GetFontSize() * 0.8f;
}
ImVec2 TextSize(const char* text, float wrap = 0.0f) {
  return g_text_font->CalcTextSizeA(g_text_size, FLT_MAX, wrap, text);
}

int g_lang = 0;

const char* Tr(int id) {
  const char* s = kMenuTextTable[g_lang][id];
  return s ? s : kMenuTextTable[0][id];
}
std::string TrS(int id, const char* a) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a);
  return b;
}
std::string TrD(int id, int a) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a);
  return b;
}
std::string TrSD(int id, const char* a, int d) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a, d);
  return b;
}
std::string TrDD(int id, int a, int d) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a, d);
  return b;
}

int RowOfXLanguage(uint32_t x) {
  static const int kRows[] = {0, 0, 8, 2, 1, 4, 3, 9, 11, 7, 10, 5, 6};
  return x < std::size(kRows) ? kRows[x] : 0;
}

std::string ButtonName(const std::string& raw) {
  if (raw == "PLUS") return "+";
  if (raw == "MINUS") return "-";
  if (raw == "LSTICK") return Tr(C_LSTICK);
  if (raw == "RSTICK") return Tr(C_RSTICK);
  if (raw == "UP") return Tr(C_DPAD_UP);
  if (raw == "DOWN") return Tr(C_DPAD_DOWN);
  if (raw == "LEFT") return Tr(C_DPAD_LEFT);
  if (raw == "RIGHT") return Tr(C_DPAD_RIGHT);
  if (raw == "NONE") return Tr(C_NONE);
  return raw;
}

ImVec4 kBlack(0.012f, 0.020f, 0.014f, 0.97f);
ImVec4 kText(0.880f, 1.000f, 0.900f, 1.00f);
ImVec4 kTextDim(0.500f, 0.660f, 0.540f, 1.00f);
const ImVec4 kWarn(1.000f, 0.720f, 0.180f, 1.00f);

ImVec4 kAccent(0.200f, 0.930f, 0.420f, 1.00f);
ImVec4 kAccentDim(0.090f, 0.420f, 0.190f, 1.00f);
ImVec4 kAccentDark(0.050f, 0.230f, 0.105f, 1.00f);
ImVec4 kPanel(0.030f, 0.060f, 0.038f, 1.00f);
ImVec4 kPending(0.780f, 0.960f, 0.350f, 1.00f);

// The menu's styles, made for this game (2026-12-27): a ship's bridge, a sea chart, a radar scope, a carrier's flight deck and
// a submarine's periscope.
enum class Sel { kPointer, kPencil, kMarker, kBand, kRule };
enum class Decor { kBridge, kChart, kRadar, kDeck, kPeriscope };
struct MenuStyle {
  const char* raw;
  Decor decor;
  Sel sel;
  ImVec4 bg, accent, dim, dark, text, text_dim;
  float rounding, border;
  ImVec2 pad;
  float font_scale;
};
ImVec4 Rgb(int hex, float a = 1.0f) {
  return ImVec4(float((hex >> 16) & 255) / 255.0f, float((hex >> 8) & 255) / 255.0f, float(hex & 255) / 255.0f, a);
}
const MenuStyle& CurrentStyle() {
  static const MenuStyle kStyles[] = {
      {"Bridge", Decor::kBridge, Sel::kPointer, Rgb(0x14212B, 0.97f), Rgb(0xDDA94A), Rgb(0x66747C), Rgb(0x2C3E4B),
       Rgb(0xF0E9D6), Rgb(0xAAB6B9), 4.0f, 0.0f, ImVec2(38.0f, 28.0f), 1.35f},
      {"Chart", Decor::kChart, Sel::kPencil, Rgb(0xDCCDA6, 0.97f), Rgb(0xA3291D), Rgb(0x8A7750), Rgb(0xC6B17E),
       Rgb(0x25251F), Rgb(0x51493A), 0.0f, 0.0f, ImVec2(38.0f, 30.0f), 0.88f},
      {"Radar", Decor::kRadar, Sel::kMarker, Rgb(0x120B04, 0.97f), Rgb(0xFFAE42), Rgb(0x80521C), Rgb(0x36220B),
       Rgb(0xFFE2B4), Rgb(0xC29255), 0.0f, 2.0f, ImVec2(28.0f, 18.0f), 0.90f},
      {"FlightDeck", Decor::kDeck, Sel::kBand, Rgb(0x263A4B, 0.97f), Rgb(0xF4F1E6), Rgb(0x6F8799), Rgb(0x3D566A),
       Rgb(0xF4F1E6), Rgb(0xB5C4CE), 0.0f, 1.5f, ImVec2(34.0f, 26.0f), 1.35f},
      {"Periscope", Decor::kPeriscope, Sel::kRule, Rgb(0x0D0404, 0.97f), Rgb(0xF0503C), Rgb(0x6E241C), Rgb(0x36100C),
       Rgb(0xF6D3C8), Rgb(0xBC8478), 2.0f, 1.5f, ImVec2(30.0f, 20.0f), 1.0f},
  };
  const std::string& name = REXCVAR_GET(menu_style);
  for (const MenuStyle& st : kStyles)
    if (rex::string::compare_case(name.c_str(), st.raw) == 0)
      return st;
  return kStyles[2];  // the default
}
void SetTheme() {
  const MenuStyle& st = CurrentStyle();
  const bool light = st.decor == Decor::kChart;  // dark ink on paper
  const auto scaled = [](const ImVec4& c, float f, float add) { return ImVec4(c.x * f + add, c.y * f + add, c.z * f + add, 1.0f); };
  kBlack = st.bg;
  kText = st.text;
  kTextDim = st.text_dim;
  kAccent = st.accent;
  kAccentDim = st.dim;
  kAccentDark = st.dark;
  kPanel = scaled(st.bg, light ? 0.93f : 1.4f, 0.0f);
  kPending = light ? scaled(st.accent, 0.7f, 0.0f) : scaled(st.accent, 0.5f, 0.5f);
}

ImU32 U32(const ImVec4& c, float alpha = 1.0f) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

// Behind the rows. a, b: the window's corners; font: its text size; alpha: the background's.
void DrawStyleDecor(ImDrawList* dl, ImVec2 a, ImVec2 b, float font, float alpha) {
  constexpr float kPi = 3.14159265f;
  const float w = b.x - a.x, h = b.y - a.y;
  const auto at = [](ImVec2 c, float r, float angle) { return ImVec2(c.x + r * std::cos(angle), c.y + r * std::sin(angle)); };
  switch (CurrentStyle().decor) {
    case Decor::kBridge: {
      // An engine telegraph's dial, low on the right.
      const ImVec2 c(b.x - h * 0.34f, b.y - h * 0.36f);
      const float r = h * 0.27f;
      const ImU32 dial = U32(kAccent, 0.13f), faint = U32(kAccent, 0.09f);
      dl->AddCircle(c, r, dial, 64, 3.0f), dl->AddCircle(c, r * 0.62f, faint, 48, 2.0f);
      for (int i = 0; i < 10; ++i) {
        const float g = kPi * (0.75f + 0.1667f * float(i));
        dl->AddLine(at(c, r * 0.62f, g), at(c, r, g), faint, 2.0f);
      }
      const float hand = kPi * 1.78f;
      dl->AddTriangleFilled(at(c, r * 0.95f, hand), at(c, r * 0.09f, hand + kPi * 0.5f), at(c, r * 0.09f, hand - kPi * 0.5f), dial);
      dl->AddCircleFilled(c, r * 0.12f, dial, 24);
      // The plate's edge, its rivets and the brass frame.
      dl->AddRect(a, b, U32(Rgb(0x3A4B57)), 4.0f, 0, 5.0f);
      const float in = 10.0f;
      const ImU32 rivet = U32(Rgb(0x55666F)), shine = U32(Rgb(0x93A3AA, 0.8f));
      const auto rivets = [&](ImVec2 p) {
        dl->AddCircleFilled(p, 3.2f, rivet, 12), dl->AddCircleFilled(ImVec2(p.x - 0.8f, p.y - 0.9f), 1.2f, shine, 8);
      };
      const int nx = std::max(2, int(w / 58.0f)), ny = std::max(2, int(h / 58.0f));
      for (int i = 0; i <= nx; ++i)
        for (const float y : {a.y + in, b.y - in})
          rivets(ImVec2(a.x + in + (w - 2.0f * in) * float(i) / float(nx), y));
      for (int i = 1; i < ny; ++i)
        for (const float x : {a.x + in, b.x - in})
          rivets(ImVec2(x, a.y + in + (h - 2.0f * in) * float(i) / float(ny)));
      dl->AddRect(ImVec2(a.x + 18.0f, a.y + 18.0f), ImVec2(b.x - 18.0f, b.y - 18.0f), U32(kAccent, 0.85f), 7.0f, 0, 2.0f);
      dl->AddRect(ImVec2(a.x + 22.0f, a.y + 22.0f), ImVec2(b.x - 22.0f, b.y - 22.0f), U32(kAccent, 0.30f), 5.0f, 0, 1.0f);
      break;
    }
    case Decor::kChart: {
      const ImU32 ink = U32(kAccentDim, 0.38f * alpha), sea = U32(Rgb(0x4E7480, 0.30f * alpha));
      const ImVec2 ia(a.x + 20.0f, a.y + 20.0f), ib(b.x - 20.0f, b.y - 20.0f);
      dl->PushClipRect(ia, ib, true);
      const float cell = std::max(60.0f, font * 4.6f);
      for (float x = ia.x + cell; x < ib.x; x += cell)
        dl->AddLine(ImVec2(x, ia.y), ImVec2(x, ib.y), ink, 1.0f);
      for (float y = ia.y + cell; y < ib.y; y += cell)
        dl->AddLine(ImVec2(ia.x, y), ImVec2(ib.x, y), ink, 1.0f);
      // The tracks of the Japanese submarines at Midway, 3 to 7 June 1942, after the chart Wivi2013 gave: its own units, 640 by 425.
      const float s = h * 0.70f / 425.0f;
      const ImVec2 o0(ib.x - 636.0f * s, a.y + h * 0.125f);
      const auto map = [&](float x, float y) { return ImVec2(o0.x + x * s, o0.y + y * s); };
      const ImU32 fine = U32(kText, 0.26f), track = U32(kText, 0.36f), pencil = U32(kAccent, 0.55f);
      const auto run = [&](std::initializer_list<ImVec2> points, ImU32 color, float width) {
        for (const ImVec2& p : points)
          dl->PathLineTo(map(p.x, p.y));
        dl->PathStroke(color, 0, width);
      };
      const auto dashes = [&](ImVec2 from, ImVec2 to) {
        const float dx = to.x - from.x, dy = to.y - from.y, len = std::sqrt(dx * dx + dy * dy);
        for (float d = 0.0f; d < len; d += 12.0f) {
          const float e = std::min(d + 7.0f, len);
          dl->AddLine(map(from.x + dx * d / len, from.y + dy * d / len), map(from.x + dx * e / len, from.y + dy * e / len), fine, 1.0f);
        }
      };
      // The patrol lines north of the atoll, and the boats' way to them.
      run({{285, 27}, {480, 74}, {457, 147}, {261, 118}}, fine, 1.0f), run({{285, 27}, {253, 134}}, fine, 1.0f);
      dashes({288, 43}, {477, 82}), dashes({282, 59}, {470, 98}), dashes({275, 75}, {463, 114}), dashes({269, 92}, {460, 133});
      run({{267, 105}, {457, 147}, {472, 149}, {482, 153}, {490, 158}, {610, 241}}, fine, 1.0f);
      run({{253, 134}, {325, 136}, {334, 139}, {343, 147}, {435, 257}, {318, 264}}, fine, 1.0f);
      run({{261, 118}, {335, 128}, {345, 137}, {444, 237}, {578, 249}}, fine, 1.0f);
      // From the Marshalls and on to Yokosuka.
      run({{98, 415}, {207, 323}, {336, 171}, {342, 167}, {346, 169}, {347, 175}, {363, 179}, {248, 148}}, track, 2.0f);
      run({{98, 415}, {297, 309}, {441, 206}, {447, 210}, {454, 208}, {460, 202}, {477, 180}, {430, 198}, {349, 206}, {238, 178}}, track, 2.0f);
      run({{441, 206}, {443, 201}, {447, 200}, {452, 200}, {458, 192}, {481, 164}, {425, 187}, {356, 192}, {243, 163}, {93, 175}, {0, 152}}, track, 2.0f);
      for (const ImVec2& p : {ImVec2(248, 148), ImVec2(243, 163), ImVec2(238, 178), ImVec2(349, 206), ImVec2(356, 192), ImVec2(363, 179),
                              ImVec2(481, 164), ImVec2(477, 180), ImVec2(435, 257)})
        dl->AddCircleFilled(map(p.x, p.y), 3.0f * s, U32(kBlack), 16), dl->AddCircle(map(p.x, p.y), 3.0f * s, track, 16, 1.5f);
      // Which way they went: the arrow's place and heading in degrees.
      static constexpr float kHeads[][3] = {{382, 58, 193}, {380, 74, 193}, {378, 90, 193}, {377, 106, 193}, {146, 171, 175}, {292, 160, 195},
                                            {3, 153, 194}, {370, 191, 177}, {368, 204, 175}, {270, 249, -50}, {326, 288, -36}, {403, 218, 230}};
      for (const auto& p : kHeads) {
        const ImVec2 q = map(p[0], p[1]);
        const float g = p[2] * kPi / 180.0f, r = 6.0f * s;
        dl->AddTriangleFilled(at(q, r, g), at(q, r, g + 2.5f), at(q, r, g - 2.5f), track);
      }
      // I-168's way around the atoll to the Yorktown, in red pencil.
      run({{292, 110}, {282, 114}, {278, 121}, {283, 129}, {290, 135}, {299, 135}, {308, 125}, {316, 121}, {339, 120}}, pencil, 2.5f);
      dl->AddCircleFilled(map(341, 120), 4.0f * s, pencil, 16), dl->AddCircle(map(294, 131), 3.5f * s, U32(kText, 0.55f), 16, 1.5f);
      // Hawaii, the mark, the north cross and the latitudes.
      const ImVec2 hawaii[] = {map(587, 243), map(599, 248), map(604, 254), map(592, 263), map(587, 256)};
      dl->AddConvexPolyFilled(hawaii, 5, U32(kAccentDim, 0.55f));
      dl->AddTriangle(map(314, 264), map(318, 258), map(322, 264), track, 1.0f);
      run({{121, 82}, {121, 126}}, track, 1.0f), run({{97, 108}, {143, 108}}, track, 1.0f), run({{118, 89}, {121, 82}, {124, 89}}, track, 1.0f);
      run({{615, 97}, {615, 247}}, track, 1.0f);
      for (const float y : {97.0f, 173.0f, 247.0f})
        run({{611, y}, {619, y}}, track, 1.0f);
      if (g_text_font) {
        const auto name = [&](float x, float y, float size, float strength, const char* text, float align) {
          const ImVec2 q = map(x, y), box = g_text_font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
          dl->AddText(g_text_font, size, ImVec2(q.x - box.x * align, q.y - box.y * 0.5f), U32(kText, strength), text);
        };
        const float place = g_text_size * 0.84f, note = g_text_size * 0.78f;
        name(248, 134, place, 0.62f, "MIDWAY", 1.0f), name(364, 148, place, 0.60f, "YORKTOWN", 0.0f);
        name(603, 275, place, 0.55f, "HAWAII", 1.0f), name(108, 414, place, 0.55f, "MARSHALL IS.", 0.0f);
        name(121, 74, note, 0.45f, "N", 0.5f);
        name(607, 97, note, 0.45f, "30", 1.0f), name(607, 173, note, 0.45f, "25", 1.0f), name(607, 235, note, 0.45f, "20", 1.0f);
        name(450, 343, place, 0.55f, "TRACK of JAPANESE SUBMARINES", 0.5f), name(450, 366, note, 0.55f, "BATTLE of MIDWAY 3-7 JUNE, 1942", 0.5f);
      }
      dl->PopClipRect();
      // The scale around the sheet: dark and light by turns.
      const ImU32 dark = U32(Rgb(0x3A352A)), pale = U32(Rgb(0xEFE4C6));
      const float o = 9.0f, t = 6.0f;
      dl->AddRect(ImVec2(a.x + o - 1.0f, a.y + o - 1.0f), ImVec2(b.x - o + 1.0f, b.y - o + 1.0f), dark, 0.0f, 0, 1.0f);
      const int nx = std::max(2, int(w / 46.0f)), ny = std::max(2, int(h / 46.0f));
      for (int i = 0; i < nx; ++i) {
        const float x0 = a.x + o + (w - 2.0f * o) * float(i) / float(nx), x1 = a.x + o + (w - 2.0f * o) * float(i + 1) / float(nx);
        dl->AddRectFilled(ImVec2(x0, a.y + o), ImVec2(x1, a.y + o + t), i % 2 ? dark : pale);
        dl->AddRectFilled(ImVec2(x0, b.y - o - t), ImVec2(x1, b.y - o), i % 2 ? dark : pale);
      }
      for (int i = 0; i < ny; ++i) {
        const float y0 = a.y + o + (h - 2.0f * o) * float(i) / float(ny), y1 = a.y + o + (h - 2.0f * o) * float(i + 1) / float(ny);
        dl->AddRectFilled(ImVec2(a.x + o, y0), ImVec2(a.x + o + t, y1), i % 2 ? pale : dark);
        dl->AddRectFilled(ImVec2(b.x - o - t, y0), ImVec2(b.x - o, y1), i % 2 ? pale : dark);
      }
      dl->AddRect(ImVec2(a.x + o + t, a.y + o + t), ImVec2(b.x - o - t, b.y - o - t), dark, 0.0f, 0, 1.0f);
      break;
    }
    case Decor::kRadar: {  // a 1940s plan position indicator: an amber tube that keeps its echoes from one turn to the next
      const ImVec2 c(a.x + w * 0.70f, a.y + h * 0.51f);
      const float r = h * 0.36f, turns = float(std::fmod(ImGui::GetTime() / 7.5, 64.0));  // 8 turns a minute
      const auto on = [&](float d, float bearing) { return at(c, r * d, (bearing - 0.25f) * 2.0f * kPi); };  // 0 to 1 from north
      const auto glow = [](float age) { return age < 0.0f ? 0.0f : std::exp(-1.9f * age); };
      const auto rnd = [](int i, int k) { const float v = std::sin(float(i) * 12.9898f + float(k) * 78.233f) * 43758.547f; return v - std::floor(v); };
      dl->AddCircleFilled(c, r * 1.17f, U32(Rgb(0x1C1207, alpha)), 72);
      dl->AddCircleFilled(c, r, U32(Rgb(0x261504, alpha)), 72);
      for (int i = 0; i < 36; ++i) {  // the bearing dial round the tube
        const bool big = i % 3 == 0;
        const float b = float(i) / 36.0f;
        dl->AddLine(on(1.02f, b), on(big ? 1.075f : 1.05f, b), U32(kAccentDim, 0.9f), big ? 1.6f : 1.0f);
        if (big) {
          char name[8];
          std::snprintf(name, sizeof(name), "%03d", i * 10);
          const float size = font * 0.52f;
          const ImVec2 s = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, name), m = on(1.125f, b);
          dl->AddText(ImGui::GetFont(), size, ImVec2(m.x - s.x * 0.5f, m.y - s.y * 0.5f), U32(kAccentDim), name);
        }
      }
      // An echo painted at turn n: an arc as wide as the beam, strongest in its middle, bright as the trace passes, then fading.
      const auto echo = [&](float d, float b, float half, float thick, float strength, int n, bool soft) {
        for (int k = 0; k < (soft ? 5 : 1); ++k) {
          const float m = soft ? float(k - 2) / 2.5f : 0.0f, mid = b + half * m, age = turns - float(n) - mid;
          const float lit = glow(age) * strength * (1.0f - 0.55f * m * m), fresh = std::max(0.0f, 1.0f - age * 14.0f);
          if (lit < 0.012f)
            continue;
          const ImVec4 ink(1.0f, 0.682f + 0.259f * fresh, 0.259f + 0.525f * fresh, 1.0f);
          const float reach = half * (soft ? 0.2f : 0.7f);
          const ImVec2 p = on(d, mid - reach), q = on(d, mid + reach);
          if (!soft) {
            dl->AddLine(p, q, U32(ink, lit * 0.8f), std::max(1.0f, thick * r));
            continue;
          }
          dl->AddLine(p, q, U32(ink, lit * 0.16f), thick * r * 2.0f);
          dl->AddLine(p, q, U32(ink, lit * 0.34f), thick * r * 1.25f);
          dl->AddLine(p, q, U32(ink, lit * 0.62f), std::max(1.0f, thick * r * 0.6f));
        }
      };
      for (const float ring : {1.0f / 3.0f, 2.0f / 3.0f, 0.985f})  // the range marks, painted by the trace too
        for (int i = 0; i < 60; ++i) {
          const float age = turns + 1.0f - (float(i) + 0.5f) / 60.0f;
          dl->AddLine(on(ring, float(i) / 60.0f), on(ring, float(i + 1) / 60.0f), U32(kAccent, 0.07f + 0.17f * glow(age - std::floor(age))), 1.0f);
        }
      static constexpr float kContacts[][3] = {{0.55f, 0.285f, 1.0f}, {0.61f, 0.312f, 0.9f}, {0.53f, 0.335f, 0.95f},
                                               {0.68f, 0.300f, 0.8f}, {0.86f, 0.415f, 0.6f}, {0.47f, 0.900f, 0.75f}};
      const int now = int(std::floor(turns));
      for (int n = now - 1; n <= now; ++n) {
        const int odd = n & 1;  // the sea and the noise change from turn to turn
        for (int i = 0; i < 150; ++i) {
          const float q = rnd(i, 3 + odd);
          echo(0.03f + 0.40f * q * q, rnd(i, 1 + odd), 0.007f, 0.010f, (0.25f + 0.55f * rnd(i, 5)) * (1.0f - 0.7f * q), n, false);
        }
        for (int i = 0; i < 60; ++i)
          echo(0.3f + 0.68f * rnd(i, 8 + odd), rnd(i, 10 + odd), 0.003f, 0.007f, 0.22f, n, false);
        for (int i = 0; i < 44; ++i) {  // a coast
          const float e = float(i) / 44.0f;
          echo(0.82f + 0.05f * std::sin(e * 9.0f) + 0.03f * std::sin(e * 23.0f) + 0.05f * rnd(i, 12) * float(i % 3), 0.61f + 0.17f * e,
               0.007f + 0.005f * rnd(i, 15), 0.012f + 0.018f * rnd(i, 13), 0.45f + 0.4f * rnd(i, 14), n, true);
        }
        for (const auto& ship : kContacts)
          echo(ship[0], ship[1], 0.010f, 0.020f, ship[2], n, true);
      }
      for (int i = 0; i < 10; ++i)  // the trace and its short glow
        dl->AddTriangleFilled(c, on(1.0f, turns - 0.0045f * float(i + 1)), on(1.0f, turns - 0.0045f * float(i)), U32(kAccent, 0.085f * (1.0f - float(i) / 10.0f)));
      dl->AddLine(c, on(1.0f, turns), U32(Rgb(0xFFD68C, 0.8f)), 1.5f);
      dl->AddCircleFilled(c, r * 0.008f + 1.0f, U32(kAccent, 0.9f), 8);
      break;
    }
    case Decor::kDeck: {
      const ImU32 seam = U32(Rgb(0x15242F, 0.40f * alpha)), wire = U32(Rgb(0x0E1820, 0.60f * alpha)), paint = U32(kText, 0.10f);
      const float plank = std::max(9.0f, font * 0.48f);
      int row = 0;
      for (float y = a.y + plank; y < b.y; y += plank, ++row) {
        dl->AddLine(ImVec2(a.x + 1.0f, y), ImVec2(b.x - 1.0f, y), seam, 1.0f);
        for (float x = a.x + 40.0f + float((row * 97) % 190); x < b.x; x += 190.0f)
          dl->AddLine(ImVec2(x, y - plank), ImVec2(x, y), seam, 1.0f);
      }
      const float mid = a.x + w * 0.5f;  // the centre line and the deck's side lines
      for (float y = a.y + 14.0f; y < b.y - 40.0f; y += 56.0f)
        dl->AddRectFilled(ImVec2(mid - 5.0f, y), ImVec2(mid + 5.0f, std::min(y + 34.0f, b.y - 30.0f)), paint);
      for (const float x : {a.x + 13.0f, b.x - 16.0f})
        dl->AddRectFilled(ImVec2(x, a.y + 10.0f), ImVec2(x + 3.0f, b.y - 24.0f), U32(kText, 0.55f));
      for (int k = 0; k < 4; ++k) {  // the arrester wires
        const float y = a.y + h * (0.24f + 0.17f * float(k));
        dl->AddLine(ImVec2(a.x + 20.0f, y), ImVec2(b.x - 20.0f, y), wire, 2.0f);
        for (const float x : {a.x + 21.0f, b.x - 21.0f})
          dl->AddCircleFilled(ImVec2(x, y), 4.0f, wire, 12);
      }
      for (float x = a.x + 8.0f; x < b.x - 8.0f; x += 24.0f)  // the ramp's stripes
        dl->AddRectFilled(ImVec2(x, b.y - 15.0f), ImVec2(std::min(x + 12.0f, b.x - 8.0f), b.y - 5.0f), U32(kText, 0.75f));
      break;
    }
    case Decor::kPeriscope: {
      const ImVec2 c(a.x + w * 0.5f, a.y + h * 0.5f);
      const float r = h * 0.485f;
      dl->AddCircleFilled(c, r, U32(Rgb(0x2A0B08, 0.75f * alpha)), 96);
      dl->AddCircle(c, r, U32(kAccentDim, 0.9f), 96, 3.0f), dl->AddCircle(c, r * 0.97f, U32(kAccentDim, 0.4f), 96, 1.0f);
      const ImU32 sea = U32(kAccent, 0.10f), mark = U32(kAccent, 0.30f);
      for (int k = 0; k < 7; ++k) {
        const float y = c.y + r * (0.10f + 0.115f * float(k)), half = std::sqrt(std::max(0.0f, r * r - (y - c.y) * (y - c.y))) * 0.92f;
        const float shift = float(std::sin(ImGui::GetTime() * 0.7 + k)) * 5.0f;
        for (float x = c.x - half + float(k * 23 % 40); x < c.x + half - 30.0f; x += 64.0f)
          dl->AddBezierQuadratic(ImVec2(x + shift, y), ImVec2(x + 15.0f + shift, y - 5.0f), ImVec2(x + 30.0f + shift, y), sea, 2.0f);
      }
      // Wivi2013's destroyer on the horizon, right of the mark, each run on whole pixels.
      const bool large = ImGui::GetIO().DisplaySize.y > 900.0f;
      const MenuShipRun* const runs = large ? kMenuShipLarge : kMenuShipSmall;
      const size_t count = large ? std::size(kMenuShipLarge) : std::size(kMenuShipSmall);
      const float ship_x = std::floor(c.x + r * 0.12f), ship_y = std::floor(c.y) - float(large ? kMenuShipLargeHeight : kMenuShipSmallHeight);
      for (size_t i = 0; i < count; ++i) {
        const MenuShipRun& s = runs[i];
        const float x = ship_x + float(s.x), y = ship_y + float(s.y);
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + float(s.length), y + 1.0f), U32(kAccent, 0.42f * float(s.cover) / 255.0f));
      }
      dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), mark, 1.5f), dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), mark, 1.5f);
      for (int i = -20; i <= 20; ++i) {
        const float d = r * 0.048f * float(i), len = i % 5 ? 5.0f : 11.0f;
        dl->AddLine(ImVec2(c.x + d, c.y - len), ImVec2(c.x + d, c.y + len), mark, 1.2f);
        dl->AddLine(ImVec2(c.x - len, c.y + d), ImVec2(c.x + len, c.y + d), mark, 1.2f);
      }
      break;
    }
  }
}

ImVec4 BackgroundBlack() {
  int percent = std::clamp(int(REXCVAR_GET(menu_background_opacity)), 0, 100);
  if (CurrentStyle().decor == Decor::kChart)
    percent = std::max(percent, 90);  // dark ink needs its paper
  return ImVec4(kBlack.x, kBlack.y, kBlack.z, float(percent) / 100.0f);
}

struct FileEdit {
  std::string key;
  bool remove = false;
  std::string toml;
};

std::string Trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t");
  size_t b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

bool LineIsKey(const std::string& line, const std::string& key) {
  const std::string t = Trim(line);
  if (t.size() <= key.size() || t.compare(0, key.size(), key) != 0)
    return false;
  size_t i = key.size();
  while (i < t.size() && (t[i] == ' ' || t[i] == '\t'))
    ++i;
  return i < t.size() && t[i] == '=';
}

bool IsTableLine(const std::string& line, std::string* name) {
  const std::string t = Trim(line);
  if (t.size() < 3 || t.front() != '[' || t.back() != ']')
    return false;
  if (name)
    *name = t.substr(1, t.size() - 2);
  return true;
}

bool UpdateConfigFile(const std::filesystem::path& path, const std::vector<FileEdit>& edits) {
  std::string text;
  {
    std::ifstream in(path, std::ios::binary);
    if (in)
      text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  const bool crlf = text.find("\r\n") != std::string::npos;
  std::vector<std::string> lines;
  {
    size_t start = 0;
    while (start < text.size()) {
      size_t end = text.find('\n', start);
      if (end == std::string::npos)
        end = text.size();
      std::string line = text.substr(start, end - start);
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      lines.push_back(std::move(line));
      start = end + 1;
    }
  }
  for (const FileEdit& e : edits) {
    std::string table, sub = e.key;
    if (e.key.rfind("input_p", 0) == 0 && e.key.size() > 9 && e.key[8] == '_') {
      const std::string want = e.key.substr(0, 8);
      for (const std::string& l : lines) {
        std::string name;
        if (IsTableLine(l, &name) && name == want) {
          table = want;
          sub = e.key.substr(9);
          break;
        }
      }
    }
    size_t begin = 0, end = lines.size();
    if (table.empty()) {
      for (size_t i = 0; i < lines.size(); ++i)
        if (IsTableLine(lines[i], nullptr)) {
          end = i;
          break;
        }
    } else {
      for (size_t i = 0; i < lines.size(); ++i) {
        std::string name;
        if (IsTableLine(lines[i], &name) && name == table) {
          begin = i + 1;
          end = lines.size();
          for (size_t j = begin; j < lines.size(); ++j)
            if (IsTableLine(lines[j], nullptr)) {
              end = j;
              break;
            }
          break;
        }
      }
    }
    bool found = false;
    for (size_t i = begin; i < end; ++i) {
      if (!LineIsKey(lines[i], sub))
        continue;
      found = true;
      if (e.remove)
        lines.erase(lines.begin() + long(i));
      else
        lines[i] = sub + " = " + e.toml;
      break;
    }
    if (!found && !e.remove) {
      size_t at = end;
      while (at > begin && Trim(lines[at - 1]).empty())
        --at;
      lines.insert(lines.begin() + long(at), sub + " = " + e.toml);
    }
  }
  std::string out;
  for (const std::string& l : lines) {
    out += l;
    out += crlf ? "\r\n" : "\n";
  }
  std::filesystem::path temporary = path;
  temporary += ".tmp";
  {
    std::ofstream o(temporary, std::ios::binary | std::ios::trunc);
    if (!o)
      return false;
    o.write(out.data(), std::streamsize(out.size()));
    if (!o.good())
      return false;
  }
  std::error_code ec;
  std::filesystem::remove(path, ec);
  std::filesystem::rename(temporary, path, ec);
  return !ec;
}

using Setting = GameMenuDialog::Setting;
using Choice = GameMenuDialog::Choice;

Choice C(std::string label, std::string raw, std::string toml) { return {std::move(label), std::move(raw), std::move(toml)}; }
Choice Q(std::string label, std::string raw) {
  std::string toml = "\"" + raw + "\"";
  return {std::move(label), std::move(raw), std::move(toml)};
}
std::vector<Choice> OnOff() { return {C("On", "true", "true"), C("Off", "false", "false")}; }

struct ModeText {
  const char *handheld, *docked;
};
inline const ModeText kModeText[blur::kMenuLanguages] = {
    {"handheld", "TV"},          {"portable", "TV"},        {"Handheld", "TV"},        {"portatile", "TV"},
    {"portátil", "TV"},          {"przenośny", "TV"},       {"портативный", "ТВ"},     {"portátil", "TV"},
    {"携帯モード", "TVモード"}, {"휴대 모드", "TV 모드"}, {"掌机模式", "电视模式"}, {"掌機模式", "TV模式"},
};

struct ThrottleText {
  const char *label, *help;
};
inline const ThrottleText kThrottleText[blur::kMenuLanguages] = {
    {"Right stick throttle",
     "Push the right stick right to accelerate: all the way is full throttle, halfway is half. The right stick no "
     "longer moves the camera; ZR still accelerates fully."},
    {"Accélérateur au stick droit",
     "Poussez le stick droit vers la droite pour accélérer : à fond, plein gaz ; à mi-course, la moitié. Le stick droit "
     "ne déplace plus la caméra ; ZR accélère toujours à fond."},
    {"Gas mit dem rechten Stick",
     "Rechten Stick nach rechts drücken, um Gas zu geben: ganz ausgelenkt ist Vollgas, halb ist halbes Gas. Der rechte "
     "Stick bewegt die Kamera nicht mehr; ZR gibt weiterhin Vollgas."},
    {"Acceleratore sulla levetta destra",
     "Spingi la levetta destra verso destra per accelerare: fino in fondo è il massimo, a metà è metà. La levetta destra "
     "non muove più la telecamera; ZR accelera ancora al massimo."},
    {"Acelerador en el stick derecho",
     "Empuja el stick derecho hacia la derecha para acelerar: a fondo es aceleración máxima; a medias, la mitad. El "
     "stick derecho ya no mueve la cámara; ZR sigue acelerando al máximo."},
    {"Gaz na prawej gałce",
     "Przechyl prawą gałkę w prawo, aby przyspieszać: do końca to pełny gaz, do połowy – połowa. Prawa gałka nie porusza "
     "już kamerą; ZR nadal daje pełny gaz."},
    {"Газ правым стиком",
     "Отклоните правый стик вправо для газа: до упора — полный газ, наполовину — половина. Правый стик больше не "
     "управляет камерой; ZR по-прежнему даёт полный газ."},
    {"Acelerador no analógico direito",
     "Empurre o analógico direito para a direita para acelerar: até ao fim é aceleração máxima, a meio é metade. O "
     "analógico direito deixa de mover a câmara; ZR continua a acelerar ao máximo."},
    {"右スティックでアクセル",
     "右スティックを右に倒すとアクセル：最後まで倒すと全開、半分で半分。右スティックでカメラは動かなくなります。ZRは引き続き全開です。"},
    {"오른쪽 스틱 가속",
     "오른쪽 스틱을 오른쪽으로 밀면 가속: 끝까지 밀면 최대, 절반이면 절반. 오른쪽 스틱으로 카메라를 움직일 수 없게 됩니다. ZR은 계속 "
     "최대 가속입니다."},
    {"右摇杆油门", "向右推右摇杆加速：推到底为全油门，推一半为一半油门。右摇杆不再控制镜头；ZR 仍为全油门。"},
    {"右搖桿油門", "向右推右搖桿加速：推到底為全油門，推一半為一半油門。右搖桿不再控制鏡頭；ZR 仍為全油門。"},
};

void SplitRow(std::vector<Setting>& s, const std::string& key, bool per_mode, const ModeText& mode) {
  if (!per_mode || !rex::cvar::GetFlagInfo(key + "_handheld") || !rex::cvar::GetFlagInfo(key + "_docked"))
    return;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i].key != key)
      continue;
    Setting h = s[i], d = s[i];
    h.key = key + "_handheld";
    d.key = key + "_docked";
    h.label = s[i].label + " (" + mode.handheld + ")";
    d.label = s[i].label + " (" + mode.docked + ")";
    s[i] = std::move(h);
    s.insert(s.begin() + long(i) + 1, std::move(d));
    return;
  }
}

std::vector<Setting> MakeSettings(const std::string& file) {
  std::vector<Setting> s;
  auto add = [&](int label, std::string key, bool restart, std::vector<Choice> choices, int def, std::string help,
                 bool always_in_file = true) {
    if (!rex::cvar::GetFlagInfo(key))
      return;
    Setting x;
    x.label = Tr(label);
    x.key = std::move(key);
    x.restart = restart;
    x.choices = std::move(choices);
    x.default_choice = def;
    x.help = std::move(help);
    x.always_in_file = always_in_file;
    s.push_back(std::move(x));
  };
  auto mirror = [&](const char* key, const char* other) {
    if (!s.empty() && s.back().key == key && rex::cvar::GetFlagInfo(other))
      s.back().mirrors.push_back(other);
  };
  auto on_off = [] { return std::vector<Choice>{C(Tr(C_ON), "true", "true"), C(Tr(C_OFF), "false", "false")}; };
  std::vector<Choice> languages = {Q(Tr(C_SYSTEM), "System")};
  for (int i = 0; i < kMenuLanguages; ++i)
    languages.push_back(Q(kMenuLanguageNames[i], kMenuLanguageKeys[i]));
  add(T_LANGUAGE, "language", true, languages, 0, Tr(H_LANGUAGE));
  add(T_REGION, "game_region", true, {Q("USA", "USA"), Q("Japan", "Japan")}, 0, Tr(H_REGION));
  {
#if defined(MIDWAY_BUILTIN_CONFIG)
    constexpr int kCapDefault = 1;  // 30 fps, the original's
#else
    constexpr int kCapDefault = 0;
#endif
    std::vector<Choice> caps{Q("Game", "Game")};
    for (int fps = 30; fps <= 60; fps += 5)
      caps.push_back(Q(std::to_string(fps) + " fps", std::to_string(fps)));
    caps.push_back(Q(Tr(C_OFF), "Off"));
    add(T_FRAMERATE, "frame_cap", false, std::move(caps), kCapDefault, Tr(H_FRAMERATE));
  }
  add(T_GLOBAL_RES, "banjo_renut_render_height_handheld", false,
      {C("960x540", "540", "540"), C("1024x576", "576", "576"), C("1088x612", "612", "612"),
       C("1152x648", "648", "648"), C("1216x684", "684", "684"), C("1280x720", "720", "720")},
      5, Tr(H_GLOBAL_RES));
  mirror("banjo_renut_render_height_handheld", "banjo_renut_render_height_docked");
#if defined(MIDWAY_BUILTIN_CONFIG)
  constexpr int kDynDefault = 0;  // on
#else
  constexpr int kDynDefault = 1;
#endif
  const auto lines = [](const char *key) { return std::atoi(rex::cvar::GetFlagByName(key).c_str()); };
  (void)lines;
  add(T_GLOBAL_DYN, "banjo_renut_dynamic_resolution_handheld", false, on_off(), kDynDefault, Tr(H_GLOBAL_DYN));
  mirror("banjo_renut_dynamic_resolution_handheld", "banjo_renut_dynamic_resolution_docked");
  {
    std::vector<Choice> steps;
    for (int b = -5; b <= 3; ++b)
      steps.push_back(C(b > 0 ? "+" + std::to_string(b) : std::to_string(b), std::to_string(b), std::to_string(b)));
    add(T_BRIGHTNESS, "ssasr_brightness", false, std::move(steps), 5, Tr(H_BRIGHTNESS));
  }
  add(T_RUMBLE, "input_rumble", false, on_off(), 0, Tr(H_RUMBLE), false);
  {
    std::vector<Choice> pct;
    for (int v = 5; v <= 100; v += 5)
      pct.push_back(C(std::to_string(v) + " %", std::to_string(v), std::to_string(v)));
    add(T_RUMBLE_INTENSITY, "input_rumble_intensity", false, std::move(pct), 4, Tr(H_RUMBLE_INTENSITY));
  }
  if (rex::cvar::GetFlagInfo("renut_aa_handheld") && rex::cvar::GetFlagInfo("renut_aa_docked")) {
    const auto aa = [] { return std::vector<Choice>{Q(Tr(C_OFF), "Off"), Q("SMAA", "SMAA"), Q("FXAA", "FXAA")}; };
    add(T_GLOBAL_AA, "renut_aa_handheld", false, aa(), 0, Tr(H_GLOBAL_AA));
    mirror("renut_aa_handheld", "renut_aa_docked");
    add(T_UPSCALE, "banjo_renut_upscale_filter", false,
        {C("Nearest", "3", "3"), C("Bilinear", "0", "0"), C("FSR Full", "2", "2"), C("FSR Lite", "5", "5")}, 1,
        Tr(H_UPSCALE));
  } else {
    add(T_SMAA, "banjo_renut_smaa", false, on_off(), 0, Tr(H_SMAA));
  }
  constexpr int kMsaaDefault = 0;
  add(T_MSAA, "msaa_level", false, {C(Tr(C_OFF), "1", "1"), C("2x", "2", "2"), C("4x", "4", "4")}, kMsaaDefault,
      Tr(H_MSAA));
  {
    const ModeText& mode = kModeText[g_lang >= 0 && g_lang < kMenuLanguages ? g_lang : 0];
    SplitRow(s, "banjo_renut_smaa", banjo::renut_gpu::SmaaPerMode(), mode);
    if (banjo::renut_gpu::MsaaPerMode() && rex::cvar::GetFlagInfo("msaa_level_handheld") &&
        rex::cvar::GetFlagInfo("msaa_level_docked"))
      for (Setting& x : s)
        if (x.key == "msaa_level") {
          x.key = "msaa_level_handheld";
          x.mirrors = {"msaa_level_docked"};
        }
  }
  add(T_XBOXLAYOUT, "input_xbox_layout", false, on_off(), 0, Tr(H_XBOXLAYOUT));
  add(T_MENUBUTTONS, "input_menu_combo", false,
      {Q("L+(+)", "L+PLUS"), Q("A+B+X+Y+L+R", "A+B+X+Y+L+R"), Q("L+R+(-)", "L+R+MINUS"), Q("L+R+(+)", "L+R+PLUS"),
       Q("ZL+ZR+(-)", "ZL+ZR+MINUS"), Q(Tr(C_STICKS), "LSTICK+RSTICK")},
      0, TrS(H_MENUBUTTONS, file.c_str()));
  add(T_MENUSTYLE, "menu_style", false,
      {Q(Tr(C_STYLE_BRIDGE), "Bridge"), Q(Tr(C_STYLE_CHART), "Chart"), Q(Tr(C_STYLE_RADAR), "Radar"),
       Q(Tr(C_STYLE_DECK), "FlightDeck"), Q(Tr(C_STYLE_PERISCOPE), "Periscope")},
      2, Tr(H_MENUSTYLE));
  for (Setting& x : s)
    if (x.key == "banjo_renut_render_height_handheld" || x.key == "banjo_renut_render_height_docked" ||
        x.key == "banjo_renut_dynamic_resolution_handheld" || x.key == "banjo_renut_dynamic_resolution_docked" ||
        x.key == "msaa_level" || x.key == "msaa_level_handheld" || x.key == "msaa_level_docked")
      x.apply_on_close = true;
  {
    std::vector<Choice> opacity;
    for (int p = 0; p <= 100; p += 10)
      opacity.push_back(C(std::to_string(p) + " %", std::to_string(p), std::to_string(p)));
    add(T_MENUOPACITY, "menu_background_opacity", false, std::move(opacity), 9, Tr(H_MENUOPACITY));
  }
  add(T_FPS_COUNTER, "banjo_show_fps", false, on_off(), 1, Tr(H_FPS_COUNTER));
  if (g_game_rows)
    g_game_rows(s, g_lang, file);
  return s;
}

struct XboxButton {
  const char* label;
  int label_id;
  const char* suffix;
  const char* by_letter;
  const char* by_position;
};
const XboxButton kXboxButtons[] = {
    {"A", -1, "a", "A", "B"},
    {"B", -1, "b", "B", "A"},
    {"X", -1, "x", "X", "Y"},
    {"Y", -1, "y", "Y", "X"},
    {"LB", -1, "lb", "L", "L"},
    {"RB", -1, "rb", "R", "R"},
    {"LT", -1, "lt", "ZL", "ZL"},
    {"RT", -1, "rt", "ZR", "ZR"},
    {nullptr, X_START, "start", "PLUS", "PLUS"},
    {nullptr, X_BACK, "back", "MINUS", "MINUS"},
    {nullptr, X_LS, "ls", "LSTICK", "LSTICK"},
    {nullptr, X_RS, "rs", "RSTICK", "RSTICK"},
    {nullptr, C_DPAD_UP, "up", "UP", "UP"},
    {nullptr, C_DPAD_DOWN, "down", "DOWN", "DOWN"},
    {nullptr, C_DPAD_LEFT, "left", "LEFT", "LEFT"},
    {nullptr, C_DPAD_RIGHT, "right", "RIGHT", "RIGHT"},
};
constexpr const char* kResetKey = "#reset";

const char* XboxButtonName(const XboxButton& b) { return b.label ? b.label : Tr(b.label_id); }

std::vector<Setting> MakeControls(int player) {
  std::vector<Choice> buttons = {Q(Tr(C_DEFAULT), "")};
  for (const char* raw : {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "PLUS", "MINUS", "LSTICK", "RSTICK", "UP", "DOWN",
                          "LEFT", "RIGHT", "SL", "SR", "NONE"})
    buttons.push_back(Q(ButtonName(raw), raw));
  std::vector<Setting> s;
  for (const XboxButton& b : kXboxButtons) {
    Setting x;
    x.label = std::string("Xbox ") + XboxButtonName(b);
    x.key = "input_p" + std::to_string(player + 1) + "_" + b.suffix;
    x.restart = false;
    x.always_in_file = false;
    x.choices = buttons;
    x.default_choice = 0;
    x.help = TrSD(H_CONTROL, XboxButtonName(b), player + 1);
    s.push_back(std::move(x));
  }
  Setting reset;
  reset.label = Tr(R_RESET);
  reset.key = kResetKey;
  reset.choices = {C(Tr(R_PRESS), "", "")};
  reset.help = TrD(H_RESET, player + 1);
  s.push_back(std::move(reset));
  return s;
}

int FindChoice(const Setting& s, const std::string& raw) {
  for (size_t i = 0; i < s.choices.size(); ++i)
    if (rex::string::compare_case(s.choices[i].raw.c_str(), raw.c_str()) == 0)
      return int(i);
  return -1;
}

std::string CurrentRaw(const Setting& s) {
  if (s.key == "frame_cap") {
    const int fps = BlurFrameCapNow();
    return fps <= 0 ? "Off" : std::to_string(fps);
  }
  return rex::cvar::GetFlagByName(s.key);
}

const ImGuiKey kGamepadKeys[] = {
    ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp,   ImGuiKey_GamepadFaceLeft,
    ImGuiKey_GamepadDpadUp,   ImGuiKey_GamepadDpadDown,  ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight,
    ImGuiKey_GamepadL1,       ImGuiKey_GamepadR1,        ImGuiKey_GamepadL2,       ImGuiKey_GamepadR2,
    ImGuiKey_GamepadStart,    ImGuiKey_GamepadBack,      ImGuiKey_GamepadL3,       ImGuiKey_GamepadR3,
    ImGuiKey_Escape,          ImGuiKey_F8,               ImGuiKey_Enter,
};

bool Pressed(ImGuiKey a, ImGuiKey b = ImGuiKey_None, ImGuiKey c = ImGuiKey_None, bool repeat = true) {
  return ImGui::IsKeyPressed(a, repeat) || (b != ImGuiKey_None && ImGui::IsKeyPressed(b, repeat)) ||
         (c != ImGuiKey_None && ImGui::IsKeyPressed(c, repeat));
}

std::string TabName(int i) {
  if (i == 0) return Tr(T_TAB_GENERAL);
  if (i == 1) return Tr(T_TAB_GRAPHICS);
  if (i == 2) return Tr(T_TAB_MENU);
  if (i == 3) return Tr(T_TAB_ACHIEVEMENTS);
  return TrD(T_TAB_CONTROLS, i - 3);
}

constexpr int kMenuPages = 3;
int PageOf(const std::string& key) {
  static const char* const kGraphics[] = {"banjo_renut_render_height_handheld", "banjo_renut_dynamic_resolution_handheld",
                                          "ssasr_brightness", "renut_aa_handheld", "banjo_renut_upscale_filter",
                                          "banjo_renut_smaa", "banjo_renut_smaa_handheld", "banjo_renut_smaa_docked",
                                          "msaa_level", "msaa_level_handheld", "msaa_level_docked"};
  static const char* const kMenu[] = {"menu_style", "menu_background_opacity", "input_menu_combo", "banjo_show_fps"};
  for (const char* k : kGraphics)
    if (key == k) return 1;
  for (const char* k : kMenu)
    if (key == k) return 2;
  return 0;
}
void SplitPages(std::vector<Setting> all, std::vector<Setting>* pages) {
  for (int p = 0; p < kMenuPages; ++p)
    pages[p].clear();
  for (Setting& x : all)
    pages[PageOf(x.key)].push_back(std::move(x));
}

}

const char* GameMenuText(int id) { return Tr(id); }
std::vector<GameMenuDialog::Setting> GameMenuSettingsRows(int language_row, const std::string& file) {
  const int saved = g_lang;
  g_lang = language_row >= 0 && language_row < kMenuLanguages ? language_row : 0;
  std::vector<GameMenuDialog::Setting> rows = MakeSettings(file);
  g_lang = saved;
  return rows;
}
std::string GameMenuCurrentRaw(const GameMenuDialog::Setting& s) { return CurrentRaw(s); }

void AddGameMenuFonts(ImFontAtlas* atlas) {
  if (!atlas)
    return;
  static ImVector<ImWchar> s_ranges;
  {
    static const ImWchar kBase[] = {0x0020, 0x017F, 0x0400, 0x045F, 0x2010, 0x2027, 0x2190, 0x2193, 0x25B2, 0x25C0,
                                    0x3000, 0x303F, 0xFF01, 0xFF5E, 0};
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(kBase);
    const int lang = RowOfXLanguage(rex::system::EffectiveLanguage());
    for (int i = 0; i < kMenuTextCount; ++i)
      if (kMenuTextTable[lang][i])
        builder.AddText(kMenuTextTable[lang][i]);
    for (const char* n : kMenuLanguageNames)
      builder.AddText(n);
    if (lang == 8)
      builder.AddRanges(atlas->GetGlyphRangesJapanese());
    if (lang == 10 || lang == 11)
      builder.AddRanges(atlas->GetGlyphRangesChineseSimplifiedCommon());
    s_ranges.clear();
    builder.BuildRanges(&s_ranges);
    g_cjk_sizes_once = lang >= 8;
  }
  const ImWchar* kRanges = s_ranges.Data;
  const std::string& name = REXCVAR_GET(menu_font);
  auto is = [&](const char* n) { return rex::string::compare_case(name.c_str(), n) == 0; };
  ImFontConfig config;
  config.FontDataOwnedByAtlas = false;
  config.OversampleH = 2;
  config.OversampleV = 1;
  const void* data = nullptr;
  int size = 0;
  float sizes[4] = {22.0f, 33.0f, 18.0f, 27.0f};
  struct StyleFont {
    Decor decor;
    const unsigned char* data;
    int size;
  };
  static const StyleFont kStyleFonts[] = {
      {Decor::kBridge, kMenuFontSairaCondensed, int(sizeof(kMenuFontSairaCondensed))},
      {Decor::kChart, kMenuFontCousine, int(sizeof(kMenuFontCousine))},
      {Decor::kRadar, kMenuFontCousine, int(sizeof(kMenuFontCousine))},
      {Decor::kDeck, kMenuFontSairaCondensed, int(sizeof(kMenuFontSairaCondensed))},
      {Decor::kPeriscope, kMenuFontKarla, int(sizeof(kMenuFontKarla))},
  };
  const MenuStyle& style = CurrentStyle();
  for (const StyleFont& sf : kStyleFonts)
    if (sf.decor == style.decor) {
      data = sf.data, size = sf.size;
      for (float& px : sizes)
        px = std::round(px * style.font_scale);
    }
  if (data) {
  } else if (is("Pixel")) {
    data = kMenuFontProggyTiny;
    size = int(sizeof(kMenuFontProggyTiny));
    config.OversampleH = 1;
    config.PixelSnapH = true;
    sizes[0] = 20.0f, sizes[1] = 30.0f, sizes[2] = 20.0f, sizes[3] = 30.0f;
  } else if (is("Roboto")) {
    data = kMenuFontRoboto, size = int(sizeof(kMenuFontRoboto));
  } else if (is("Karla")) {
    data = kMenuFontKarla, size = int(sizeof(kMenuFontKarla));
  } else if (is("Cousine")) {
    data = kMenuFontCousine, size = int(sizeof(kMenuFontCousine));
    sizes[0] = 20.0f, sizes[1] = 30.0f, sizes[2] = 17.0f, sizes[3] = 25.0f;
  }
#if REX_PLATFORM_SWITCH
  const bool shared_fonts = REXCVAR_GET(menu_shared_fonts);
  if (shared_fonts)
    plInitialize(0 );
  if (!data && shared_fonts) {
    BlurPlFontData font{};
    if (plGetSharedFontByType(&font, 0 ) == 0 && font.address && font.size) {
      data = font.address;
      size = int(font.size);
    }
  }
#endif
  if (!data) {
    data = kMenuFontRoboto;
    size = int(sizeof(kMenuFontRoboto));
  }
  void* bytes = const_cast<void*>(data);
  g_size_main[0] = sizes[0], g_size_main[1] = sizes[1], g_size_text[0] = sizes[2], g_size_text[1] = sizes[3];
  auto add = [&](float px) {
    ImFont* f = atlas->AddFontFromMemoryTTF(bytes, size, px, &config, kRanges);
#if REX_PLATFORM_SWITCH
    for (int type : {0 , 4 , 1 , 3 }) {
      if (!REXCVAR_GET(menu_shared_fonts))
        break;
      BlurPlFontData shared{};
      if (plGetSharedFontByType(&shared, type) != 0 || !shared.address || !shared.size || shared.address == data)
        continue;
      ImFontConfig merge = config;
      merge.MergeMode = true;
      merge.FontDataOwnedByAtlas = false;
      merge.PixelSnapH = false;
      merge.OversampleH = 2;
      atlas->AddFontFromMemoryTTF(shared.address, int(shared.size), px, &merge, kRanges);
    }
#endif
    return f;
  };
  g_font_small = add(sizes[0]);
  g_font_small_text = add(sizes[2]);
  g_font_large = g_cjk_sizes_once ? g_font_small : add(sizes[1]);
  g_font_large_text = g_cjk_sizes_once ? g_font_small_text : add(sizes[3]);
}

GameMenuDialog::GameMenuDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path,
                               std::function<rex::Runtime*()> runtime,
                               std::function<rex::ui::ImmediateDrawer*()> immediate_drawer)
    : rex::ui::ImGuiDialog(drawer),
      config_path_(std::move(config_path)),
      runtime_(std::move(runtime)),
      immediate_drawer_(std::move(immediate_drawer)) {
  rex::ui::RegisterBind("bind_game_menu", "F8", "Open or close the game menu (L and + on the Switch)",
                        [this] { Toggle(); });
  static const char* const kGlobalPairs[][2] = {
      {"banjo_renut_render_height_handheld", "banjo_renut_render_height_docked"},
      {"banjo_renut_dynamic_resolution_handheld", "banjo_renut_dynamic_resolution_docked"},
      {"renut_aa_handheld", "renut_aa_docked"},
      {"msaa_level_handheld", "msaa_level_docked"},
  };
  for (const auto& pair : kGlobalPairs)
    if (rex::cvar::GetFlagInfo(pair[0]) && rex::cvar::GetFlagInfo(pair[1])) {
      const std::string v = rex::cvar::GetFlagByName(pair[0]);
      if (v != rex::cvar::GetFlagByName(pair[1])) {
        REXLOG_INFO("game menu: {} = {} (was {}), as {}", pair[1], v, rex::cvar::GetFlagByName(pair[1]), pair[0]);
        rex::cvar::SetFlagByName(pair[1], v);
      }
    }
}

GameMenuDialog::~GameMenuDialog() {
  rex::ui::UnregisterBind("bind_game_menu");
  if (state_ != State::kClosed)
    rex::ui::SetGameInputBlocked(false);
}

void GameMenuDialog::Toggle() {
  if (state_ == State::kClosed)
    Open();
  else if (state_ == State::kOpening || state_ == State::kOpen)
    BeginClose();
}

std::atomic<bool> g_renut_game_menu_open{false};

void GameMenuDialog::Open() {
  const int lang = UiLanguage();
  if (!loaded_ || lang != g_lang) {
    g_lang = lang;
    if (loaded_)
      Relabel();
  }
  LoadValues();
  rex::ui::SetGameInputBlocked(true);
  state_ = State::kOpening;
  g_renut_game_menu_open.store(true, std::memory_order_relaxed);
  scroll_to_row_ = true;
  draws_since_open_ = 0;
  REXLOG_INFO("game menu: open");
}

namespace {
std::atomic<int64_t> g_rumble_preview_end_ms{0};
int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
}
MenuLook GameMenuLook(const ImGuiIO& io) {
  const MenuStyle& st = CurrentStyle();
  MenuLook l;
  l.font = InAtlas(io, io.DisplaySize.y > 900.0f ? g_font_large_text : g_font_small_text);
  l.size = l.font ? g_size_text[io.DisplaySize.y > 900.0f ? 1 : 0] : 0.0f;
  l.bg = st.bg;
  l.accent = st.accent;
  l.accent_dim = st.dim;
  l.text = st.text;
  l.text_dim = st.text_dim;
  l.rounding = std::min(st.rounding, 6.0f);
  l.border = st.border;
  return l;
}

void RumblePreview(bool on, bool stop = false) {
#if REX_PLATFORM_SWITCH
  if (on) {
    rex::input::nx::PreviewRumble(true);
    g_rumble_preview_end_ms.store(NowMs() + 150, std::memory_order_relaxed);
    return;
  }
  const int64_t end = g_rumble_preview_end_ms.load(std::memory_order_relaxed);
  if (end != 0 && (stop || NowMs() >= end)) {
    g_rumble_preview_end_ms.store(0, std::memory_order_relaxed);
    rex::input::nx::PreviewRumble(false);
  }
#else
  (void)on;
  (void)stop;
#endif
}

void GameMenuDialog::BeginClose() {
  RumblePreview(false, true);
  for (auto& page : settings_)
    for (Setting& s : page)
    if (s.apply_on_close && s.dirty)
      Apply(s);
  Save();
  state_ = State::kClosing;
  g_renut_game_menu_open.store(false, std::memory_order_relaxed);
  REXLOG_INFO("game menu: closed");
}

int GameMenuDialog::UiLanguage() const {
  uint32_t lang = rex::system::EffectiveLanguage();
  rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
  if (runtime && runtime->kernel_state()) {
    const auto db = runtime->kernel_state()->title_xdbf();
    if (db.is_valid())
      lang = uint32_t(db.GetExistingLanguage(static_cast<rex::system::XLanguage>(lang)));
  }
  return RowOfXLanguage(lang);
}

void GameMenuDialog::Relabel() {
  auto copy = [](std::vector<Setting>& to, const std::vector<Setting>& from) {
    for (size_t i = 0; i < to.size() && i < from.size(); ++i) {
      to[i].label = from[i].label;
      to[i].help = from[i].help;
      for (size_t j = 0; j < to[i].choices.size() && j < from[i].choices.size(); ++j)
        to[i].choices[j].label = from[i].choices[j].label;
    }
  };
  static_assert(kPages == kMenuPages);
  std::vector<Setting> fresh[kMenuPages];
  SplitPages(MakeSettings(config_path_.filename().string()), fresh);
  for (int p = 0; p < kPages; ++p)
    copy(settings_[p], fresh[p]);
  for (int p = 0; p < 4; ++p)
    copy(controls_[p], MakeControls(p));
}

void GameMenuDialog::LoadValues() {
  if (!loaded_) {
    SplitPages(MakeSettings(config_path_.filename().string()), settings_);
    for (int p = 0; p < 4; ++p)
      controls_[p] = MakeControls(p);
  }
  auto load = [&](Setting& s) {
    if (s.key == kResetKey)
      return;
    if (loaded_ && (s.restart || s.dirty))
      return;
    const std::string raw = CurrentRaw(s);
    s.value = FindChoice(s, raw);
    if (s.value < 0)
      s.custom = raw;
    if (!loaded_)
      s.running = s.value;
  };
  for (auto& page : settings_)
    for (Setting& s : page)
    load(s);
  for (auto& player : controls_)
    for (Setting& s : player)
      load(s);
  loaded_ = true;
}

void GameMenuDialog::Change(Setting& s, int step) {
  if (s.key == kResetKey) {
    for (auto& player : controls_)
      if (&player.back() == &s)
        for (Setting& b : player)
          if (b.key != kResetKey && b.value != b.default_choice) {
            b.value = b.default_choice;
            b.dirty = true;
            Apply(b);
          }
    return;
  }
  const int n = int(s.choices.size());
  if (n == 0)
    return;
  s.value = s.value < 0 ? (step > 0 ? 0 : n - 1) : (s.value + step % n + n) % n;
  s.dirty = true;
  if (!s.apply_on_close)
    Apply(s);
  if (s.key == "input_rumble_intensity")
    RumblePreview(true);
}

void GameMenuDialog::Apply(Setting& s) {
  if (s.restart || s.value < 0)
    return;
  const Choice& c = s.choices[size_t(s.value)];
  if (s.key == "frame_cap") {
    BlurSetFrameCapLive(c.raw == "Off" ? 0 : c.raw == "Game" ? -2 : std::atoi(c.raw.c_str()));
    return;
  }
  if (s.key == "menu_font" || s.key == "menu_style") {
    rex::cvar::SetFlagByName(s.key, c.raw);
    imgui_drawer()->RequestFontRebuild();
    return;
  }
  if (s.key == "input_menu_combo") {
    rex::cvar::SetFlagByName(s.key, c.raw);
#if REX_PLATFORM_SWITCH
    rex::input::nx::SetGameMenuCombo(c.raw);
#endif
    return;
  }
  for (const std::string& m : s.mirrors)
    rex::cvar::SetFlagByName(m, c.raw);
  if (!rex::cvar::SetFlagByName(s.key, c.raw))
    REXLOG_WARN("game menu: {} = {} not taken", s.key, c.raw);
#if REX_PLATFORM_SWITCH
  if (s.key.rfind("input_p", 0) == 0)
    rex::input::nx::RebuildButtonMaps();
#endif
}

void GameMenuDialog::Save() {
  std::vector<FileEdit> edits;
  auto collect = [&](Setting& s) {
    if (!s.dirty || s.key == kResetKey || s.value < 0)
      return;
    s.dirty = false;
    FileEdit e;
    e.key = s.key;
    if (!s.always_in_file && s.value == s.default_choice)
      e.remove = true;
    else
      e.toml = s.choices[size_t(s.value)].toml;
    for (const std::string& m : s.mirrors) {
      FileEdit me = e;
      me.key = m;
      edits.push_back(std::move(me));
    }
    edits.push_back(std::move(e));
  };
  for (auto& page : settings_)
    for (Setting& s : page)
    collect(s);
  for (auto& player : controls_)
    for (Setting& s : player)
      collect(s);
  if (edits.empty())
    return;
  const bool ok = UpdateConfigFile(config_path_, edits);
  REXLOG_INFO("game menu: {} setting(s) written to {}{}", edits.size(), config_path_.string(), ok ? "" : ": FAILED");
#if REX_PLATFORM_SWITCH
  for (const FileEdit& e : edits)
    if (e.key == "four_core_mode")
      REXLOG_INFO("game menu: four-core mode {}: {}", e.toml, RexSwitchApplyFourCoreMode(e.toml == "true" ? 1 : 0));
#endif
}

rex::system::AchievementManager* GameMenuDialog::Achievements() const {
  rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
  return runtime && runtime->kernel_state() ? &runtime->kernel_state()->achievements() : nullptr;
}

bool GameMenuDialog::AnyButtonDown() const {
  for (ImGuiKey k : kGamepadKeys)
    if (ImGui::IsKeyDown(k))
      return true;
  return false;
}

int GameMenuDialog::RowCount() const {
  if (tab_ < kPages)
    return int(settings_[tab_].size());
  if (tab_ == kAchievements) {
    rex::system::AchievementManager* manager = Achievements();
    return manager ? int(manager->ListAchievements().size()) : 0;
  }
  return int(controls_[tab_ - kP1].size());
}

REXCVAR_DEFINE_INT32(menu_diag_open_at_s, 0, "Midway/Diagnostics",
                     "Diagnostic: opens the game menu by itself this many seconds after start (0: never)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_STRING(menu_diag_keys, "", "Midway/Diagnostics",
                      "Diagnostic, with menu_diag_open_at_s: buttons pressed in the menu, one every 3 seconds: R and L (the "
                      "pages), U D (the rows), < > (the value), + (close), . (nothing)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {
std::atomic<bool> g_diag_open_done{false};
}
bool GameMenuDialog::DiagOpenPending() {
  static const bool on = REXCVAR_GET(menu_diag_open_at_s) > 0;
  return on && !g_diag_open_done.load(std::memory_order_relaxed);
}

void GameMenuDialog::OnDraw(ImGuiIO& io) {
  RumblePreview(false);
  if (static const int open_at = REXCVAR_GET(menu_diag_open_at_s); open_at > 0) [[unlikely]] {
    static const auto start = std::chrono::steady_clock::now();
    if (!g_diag_open_done.load(std::memory_order_relaxed) &&
        std::chrono::steady_clock::now() - start >= std::chrono::seconds(open_at)) {
      g_diag_open_done.store(true, std::memory_order_relaxed);
      REXLOG_INFO("game menu: opened by menu_diag_open_at_s ({} s)", open_at);
      if (state_ == State::kClosed)
        Open();
    }
    static const std::string keys = REXCVAR_GET(menu_diag_keys);
    static ImGuiKey down = ImGuiKey_None;
    static size_t next = 0;
    static auto last = start;
    const auto now = std::chrono::steady_clock::now();
    if (down != ImGuiKey_None) {
      io.AddKeyEvent(std::exchange(down, ImGuiKey_None), false);
    } else if (state_ == State::kOpen && next < keys.size() && now - last >= std::chrono::seconds(3)) {
      last = now;
      const char k = keys[next++];
      down = k == 'R' ? ImGuiKey_GamepadR1 : k == 'L' ? ImGuiKey_GamepadL1 : k == 'U' ? ImGuiKey_GamepadDpadUp
             : k == 'D' ? ImGuiKey_GamepadDpadDown : k == '<' ? ImGuiKey_GamepadDpadLeft
             : k == '>' ? ImGuiKey_GamepadDpadRight : k == '+' ? ImGuiKey_GamepadStart : ImGuiKey_None;
      if (down != ImGuiKey_None)
        io.AddKeyEvent(down, true);
    }
  }
  if (state_ == State::kClosed)
    return;
  rex::ui::NoteGameInputBlockDrawn();
  if (++draws_since_open_ == 1 || draws_since_open_ == 120) {
#if BANJO_RENUT_RENDERER
    const std::string overlay = renut::gpu::OverlayDiag();
#else
    const std::string overlay = "not Renut's renderer";
#endif
    REXLOG_INFO("game menu: frame {} drawn ({:.0f}x{:.0f}); the overlay so far: {}", draws_since_open_, io.DisplaySize.x,
                io.DisplaySize.y, overlay);
  }
  if (state_ == State::kClosing) {
    if (!AnyButtonDown()) {
      rex::ui::SetGameInputBlocked(false);
      state_ = State::kClosed;
    }
    return;
  }
  if (state_ == State::kOpening && !AnyButtonDown())
    state_ = State::kOpen;

  ImFont* font = MenuFont(io);
  if (font)
    ImGui::PushFont(font, MenuFontSize(io));
  const float scale = font ? 1.0f : std::max(1.0f, io.DisplaySize.y / 720.0f) * 1.55f;

  const int before_tab = tab_;
  if (state_ == State::kOpen) {
    if (Pressed(ImGuiKey_GamepadStart, ImGuiKey_Escape, ImGuiKey_None, false)) {
      if (font)
        ImGui::PopFont();
      BeginClose();
      return;
    }
    if (Pressed(ImGuiKey_GamepadL1, ImGuiKey_PageUp, ImGuiKey_None, false))
      tab_ = (tab_ + kTabCount - 1) % kTabCount;
    if (Pressed(ImGuiKey_GamepadR1, ImGuiKey_PageDown, ImGuiKey_None, false))
      tab_ = (tab_ + 1) % kTabCount;
    const int rows = RowCount();
    int& row = row_[tab_];
    if (rows > 0) {
      if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow)) {
        row = (row + rows - 1) % rows;
        scroll_to_row_ = true;
      }
      if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow)) {
        row = (row + 1) % rows;
        scroll_to_row_ = true;
      }
      row = std::clamp(row, 0, rows - 1);
      if (tab_ != kAchievements) {
        Setting& s = tab_ < kPages ? settings_[tab_][size_t(row)] : controls_[tab_ - kP1][size_t(row)];
        const ImGuiKey confirm = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
        if (Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow))
          Change(s, -1);
        if (Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow) ||
            Pressed(confirm, ImGuiKey_Enter, ImGuiKey_None, false))
          Change(s, +1);
      }
    }
  }
  if (tab_ != before_tab)
    scroll_to_row_ = true;

  SetTheme();
  const float font_px = font ? MenuFontSize(io) : ImGui::GetFontSize() * scale;
  row_height_ = font_px * 1.75f;
  PickTextFont(io);
  const MenuStyle& style = CurrentStyle();
  const ImVec2 pad = style.pad;
  const float win_w = std::floor(io.DisplaySize.x * 0.88f);
  const float tabs_h = font_px * 2.4f + 6.0f;
  const float footer = FooterHeight(win_w - 2.0f * pad.x);
  const float room = io.DisplaySize.y * 0.92f - 2.0f * pad.y - tabs_h - footer;
  const float list = std::max(row_height_, std::floor(room / row_height_) * row_height_);
  const float win_h = 2.0f * pad.y + tabs_h + list + footer + 2.0f;
  ImGui::SetNextWindowPos(ImVec2(std::floor((io.DisplaySize.x - win_w) * 0.5f), std::floor((io.DisplaySize.y - win_h) * 0.5f)),
                          ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
  ImGui::SetNextWindowFocus();
  ImGui::PushStyleColor(ImGuiCol_WindowBg, BackgroundBlack());
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Border, kAccentDim);
  ImGui::PushStyleColor(ImGuiCol_Text, kText);
  ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, kPanel);
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, kAccentDim);
  ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kAccent);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, kAccentDark);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, style.rounding);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, style.border);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse;
  if (ImGui::Begin("##blur_game_menu", nullptr, flags)) {
    if (!font)
      ImGui::SetWindowFontScale(scale);
    {
      const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
      DrawStyleDecor(ImGui::GetWindowDrawList(), wp, ImVec2(wp.x + ws.x, wp.y + ws.y), font_px,
                     float(std::clamp(int(REXCVAR_GET(menu_background_opacity)), 0, 100)) / 100.0f + 0.2f);
    }
    const float width = ImGui::GetContentRegionAvail().x;
    DrawTabs(width);
    const float footer_here = tab_ == kAchievements ? FooterKeysHeight() : footer;
    ImGui::BeginChild("##list", ImVec2(0.0f, list + footer - footer_here), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
    if (!font)
      ImGui::SetWindowFontScale(scale);
    if (tab_ < kPages)
      DrawSettingsRows(settings_[tab_], false, 0);
    else if (tab_ == kAchievements)
      DrawAchievements();
    else
      DrawSettingsRows(controls_[tab_ - kP1], true, tab_ - kP1);
    ImGui::EndChild();
    DrawFooter(footer_here);
  }
  ImGui::End();
  ImGui::PopStyleVar(4);
  ImGui::PopStyleColor(8);
  if (font)
    ImGui::PopFont();
}

void GameMenuDialog::DrawTabs(float width) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float font = ImGui::GetFontSize();
  const float height = font * 1.9f;
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float hint_w = font * 1.6f;
  auto hint = [&](float x, const char* t) {
    const ImVec2 a(x, origin.y + height * 0.14f), b(x + hint_w, origin.y + height * 0.86f);
    dl->AddRect(a, b, U32(kAccentDim), 5.0f, 0, 2.0f);
    const ImVec2 ts = ImGui::CalcTextSize(t);
    dl->AddText(ImVec2(a.x + (hint_w - ts.x) * 0.5f, origin.y + (height - ts.y) * 0.5f), U32(kTextDim), t);
  };
  hint(origin.x, "L");
  hint(origin.x + width - hint_w, "R");
  const float room = width - 2.0f * (hint_w + font * 0.6f);
  ImFont* tab_font = ImGui::GetFont();
  float tab_size = font;
  float sep = font * 1.1f, pad = font * 0.45f;
  auto total_of = [&](ImFont* f, float size, float s) {
    float total = 0.0f;
    for (int i = 0; i < kTabCount; ++i)
      total += f->CalcTextSizeA(size, FLT_MAX, 0.0f, TabName(i).c_str()).x + (i ? s : 0.0f);
    return total;
  };
  if (total_of(tab_font, tab_size, sep) > room) {
    tab_font = g_text_font;
    tab_size = g_text_size;
    sep = tab_size * 1.1f;
    pad = tab_size * 0.45f;
  }
  const float total = total_of(tab_font, tab_size, sep);
  float x = origin.x + hint_w + font * 0.6f + std::max(0.0f, (room - total) * 0.5f);
  for (int i = 0; i < kTabCount; ++i) {
    if (i) {
      const ImVec2 bar(x + sep * 0.5f, origin.y + height * 0.22f);
      dl->AddLine(bar, ImVec2(bar.x, origin.y + height * 0.78f), U32(kAccentDim), 2.0f);
      x += sep;
    }
    const std::string name = TabName(i);
    const ImVec2 ts = tab_font->CalcTextSizeA(tab_size, FLT_MAX, 0.0f, name.c_str());
    const ImVec2 a(x - pad, origin.y + height * 0.1f), b(x + ts.x + pad, origin.y + height * 0.9f);
    ImGui::SetCursorScreenPos(a);
    ImGui::PushID(i);
    ImGui::InvisibleButton("##tab", ImVec2(b.x - a.x, b.y - a.y));
    if (ImGui::IsItemClicked() && state_ == State::kOpen && tab_ != i) {
      tab_ = i;
      scroll_to_row_ = true;
    }
    ImGui::PopID();
    if (i == tab_)
      dl->AddRectFilled(a, b, U32(kAccent), std::min(6.0f, CurrentStyle().rounding));
    dl->AddText(tab_font, tab_size, ImVec2(x, origin.y + (height - ts.y) * 0.5f),
                i == tab_ ? U32(kBlack, 1.0f / kBlack.w) : U32(kText), name.c_str());
    x += ts.x;
  }
  dl->AddRectFilled(ImVec2(origin.x - 4.0f, origin.y + height + 2.0f),
                    ImVec2(origin.x + width + 4.0f, origin.y + height + 6.0f), U32(kAccent));
  ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + height + 6.0f + font * 0.5f));
  ImGui::Dummy(ImVec2(width, 0.0f));
}

void GameMenuDialog::DrawSettingsRows(std::vector<Setting>& rows, bool controls, int player) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float pad = font * 0.7f;
  const float value_x = width * 0.52f;
  const float value_w = width - value_x - pad;
  const float arrow_w = font * 1.6f;
  const bool by_position = rex::cvar::GetFlagByName("input_xbox_layout") == "true";
  int& selected = row_[tab_];
  for (size_t i = 0; i < rows.size(); ++i) {
    Setting& s = rows[i];
    const bool sel = int(i) == selected;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(int(i));
    ImGui::InvisibleButton("##row", ImVec2(width, row_height_));
    if (ImGui::IsItemClicked() && state_ == State::kOpen) {
      const float mx = ImGui::GetIO().MousePos.x - p.x;
      if (s.key != kResetKey && mx >= value_x && mx < value_x + arrow_w)
        Change(s, -1);
      else if (mx >= value_x + value_w - arrow_w || (sel && mx >= value_x) || s.key == kResetKey)
        Change(s, +1);
      selected = int(i);
    }
    if (sel && scroll_to_row_) {
      const int visible = std::max(1, int(ImGui::GetWindowHeight() / row_height_ + 0.01f));
      const int first = std::clamp(int(i) - visible / 2, 0, std::max(0, int(rows.size()) - visible));
      ImGui::SetScrollY(float(first) * row_height_);
      scroll_to_row_ = false;
    }
    ImGui::PopID();
    const ImVec2 a(p.x, p.y + 2.0f), b(p.x + width, p.y + row_height_ - 2.0f);
    if (sel) {
      const float cy = (a.y + b.y) * 0.5f, x0 = a.x + pad * 0.35f;
      switch (CurrentStyle().sel) {
        case Sel::kPointer: {  // a brass pointer
          dl->AddRectFilled(a, b, U32(kAccentDark, 0.85f), 3.0f);
          dl->AddRectFilled(ImVec2(a.x, a.y + 3.0f), ImVec2(x0, b.y - 3.0f), U32(kAccent));
          dl->AddTriangleFilled(ImVec2(x0, a.y + 3.0f), ImVec2(x0 + font * 0.55f, cy), ImVec2(x0, b.y - 3.0f), U32(kAccent));
          break;
        }
        case Sel::kPencil: {  // ringed twice in red pencil
          dl->AddRectFilled(a, b, U32(kAccentDark, 0.55f), row_height_ * 0.4f);
          dl->AddRect(ImVec2(a.x + 1.0f, a.y), ImVec2(b.x - 1.0f, b.y), U32(kAccent), row_height_ * 0.42f, 0, 2.0f);
          dl->AddRect(ImVec2(a.x + 4.0f, a.y + 2.0f), ImVec2(b.x - 2.0f, b.y - 1.0f), U32(kAccent, 0.45f), row_height_ * 0.5f, 0, 1.2f);
          break;
        }
        case Sel::kMarker:  // a plain bar with a lit edge
          dl->AddRectFilled(a, b, U32(kAccentDark, 0.80f));
          dl->AddRectFilled(a, ImVec2(a.x + 6.0f, b.y), U32(kAccent));
          break;
        case Sel::kBand:
          dl->AddRectFilled(a, b, U32(kAccentDark, 0.92f));
          dl->AddRectFilled(a, ImVec2(a.x + 6.0f, b.y), U32(kAccent));
          dl->AddRectFilled(ImVec2(b.x - 6.0f, a.y), b, U32(kAccent));
          break;
        case Sel::kRule:  // between two lines of the reticle
          dl->AddRectFilled(a, b, U32(kAccentDark, 0.85f));
          for (const float y : {a.y, b.y})
            dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), U32(kAccent, 0.9f), 1.5f);
          dl->AddTriangleFilled(ImVec2(x0, cy - font * 0.22f), ImVec2(x0 + font * 0.34f, cy), ImVec2(x0, cy + font * 0.22f), U32(kAccent));
          break;
      }
    } else {
      dl->AddLine(ImVec2(a.x + pad, b.y + 1.0f), ImVec2(b.x - pad, b.y + 1.0f), U32(kAccentDim, 0.35f), 1.0f);
    }
    const float ty = p.y + (row_height_ - font) * 0.5f;
    std::string label = s.label;
    dl->AddText(ImVec2(p.x + pad * 1.6f, ty), U32(sel ? kText : kTextDim), label.c_str());
    if (s.restart) {
      const float lw = ImGui::CalcTextSize(label.c_str()).x;
      dl->AddText(ImVec2(p.x + pad * 1.6f + lw + font * 0.15f, ty), U32(kAccent), "*");
    }
    std::string value;
    if (s.key == kResetKey) {
      value = s.choices[0].label;
    } else if (s.value < 0) {
      value = s.custom;
    } else if (controls && s.value == 0) {
      const XboxButton& xb = kXboxButtons[i < std::size(kXboxButtons) ? i : 0];
      value = TrS(C_DEFAULT_OF, ButtonName(by_position ? xb.by_position : xb.by_letter).c_str());
    } else {
      value = s.choices[size_t(s.value)].label;
    }
    const bool pending = s.restart && s.value != s.running;
    const bool warn = s.key == "four_core_mode" && s.value != s.default_choice;
    const ImVec2 vs = ImGui::CalcTextSize(value.c_str());
    const float vx = p.x + value_x + (value_w - vs.x) * 0.5f;
    dl->AddText(ImVec2(vx, ty), U32(warn ? kWarn : pending ? kPending : (sel ? kAccent : kText)), value.c_str());
    if (sel && s.key != kResetKey) {
      const float cy = p.y + row_height_ * 0.5f, h = font * 0.32f;
      const float lx = p.x + value_x + arrow_w * 0.35f, rx = p.x + value_x + value_w - arrow_w * 0.35f;
      dl->AddTriangleFilled(ImVec2(lx, cy), ImVec2(lx + h * 1.3f, cy - h), ImVec2(lx + h * 1.3f, cy + h), U32(kAccent));
      dl->AddTriangleFilled(ImVec2(rx, cy), ImVec2(rx - h * 1.3f, cy - h), ImVec2(rx - h * 1.3f, cy + h), U32(kAccent));
    }
    if (pending) {
      const char* tag = Tr(F_NEXT);
      const ImVec2 tsz = TextSize(tag);
      const float tx = std::min(vx + vs.x + font * 0.6f, p.x + width - tsz.x - pad);
      dl->AddText(g_text_font, g_text_size, ImVec2(tx, ty + (font - g_text_size) * 0.7f), U32(kPending, 0.85f), tag);
    }
  }
  (void)player;
}

void GameMenuDialog::DrawAchievements() {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float pad = font * 0.7f;
  rex::system::AchievementManager* manager = Achievements();
  if (!manager) {
    ImGui::TextColored(kTextDim, "%s", Tr(A_NOT_LOADED));
    return;
  }
  if (!icons_) {
    rex::ui::ImmediateDrawer* immediate = immediate_drawer_ ? immediate_drawer_() : nullptr;
    rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
    if (immediate && runtime)
      icons_ = std::make_unique<rex::ui::AchievementIconCache>(immediate, runtime);
  }
  const auto list = manager->ListAchievements();
  int unlocked = 0, earned = 0, total = 0;
  for (const auto& a : list) {
    total += int(a.gamerscore);
    if (manager->IsUnlocked(a.id)) {
      ++unlocked;
      earned += int(a.gamerscore);
    }
  }
  if (list.empty()) {
    ImGui::TextColored(kTextDim, "%s", Tr(A_NONE));
    return;
  }
  {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    char line[96];
    std::snprintf(line, sizeof(line), "%s", TrDD(A_UNLOCKED_OF, unlocked, int(list.size())).c_str());
    dl->AddText(ImVec2(p.x + pad, p.y), U32(kText), line);
    std::snprintf(line, sizeof(line), "%dG / %dG", earned, total);
    const float gw = ImGui::CalcTextSize(line).x;
    dl->AddText(ImVec2(p.x + width - pad - gw, p.y), U32(kAccent), line);
    const float by = p.y + font * 1.35f, bh = font * 0.32f;
    dl->AddRectFilled(ImVec2(p.x + pad, by), ImVec2(p.x + width - pad, by + bh), U32(kAccentDark), bh * 0.5f);
    const float frac = float(unlocked) / float(list.size());
    if (frac > 0.0f)
      dl->AddRectFilled(ImVec2(p.x + pad, by), ImVec2(p.x + pad + (width - 2.0f * pad) * frac, by + bh), U32(kAccent),
                        bh * 0.5f);
    ImGui::Dummy(ImVec2(width, font * 2.1f));
  }
  const float row_h = font * 2.9f;
  const float icon = row_h - font * 0.6f;
  int& selected = row_[tab_];
  ImGui::BeginChild("##ach", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
  ImDrawList* cl = ImGui::GetWindowDrawList();
  const float cw = ImGui::GetContentRegionAvail().x;
  for (size_t i = 0; i < list.size(); ++i) {
    const auto& a = list[i];
    const bool got = manager->IsUnlocked(a.id);
    const bool sel = int(i) == selected;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(int(i));
    ImGui::InvisibleButton("##a", ImVec2(cw, row_h));
    if (ImGui::IsItemClicked() && state_ == State::kOpen)
      selected = int(i);
    if (sel && scroll_to_row_) {
      const int visible = std::max(1, int(ImGui::GetWindowHeight() / row_h + 0.01f));
      const int first = std::clamp(int(i) - visible / 2, 0, std::max(0, int(list.size()) - visible));
      ImGui::SetScrollY(float(first) * row_h);
      scroll_to_row_ = false;
    }
    ImGui::PopID();
    const ImVec2 ra(p.x, p.y + 2.0f), rb(p.x + cw, p.y + row_h - 2.0f);
    if (sel) {
      cl->AddRectFilled(ra, rb, U32(kAccentDark), 6.0f);
      cl->AddRectFilled(ra, ImVec2(ra.x + 5.0f, rb.y), U32(kAccent), 2.0f);
    } else if (got) {
      cl->AddRectFilled(ra, rb, U32(kPanel), 6.0f);
    }
    const ImVec2 ia(p.x + pad * 1.4f, p.y + (row_h - icon) * 0.5f), ib(ia.x + icon, ia.y + icon);
    rex::ui::ImmediateTexture* tex = icons_ ? icons_->GetIcon(a) : nullptr;
    if (tex)
      cl->AddImage(reinterpret_cast<ImTextureID>(tex), ia, ib, ImVec2(0, 0), ImVec2(1, 1),
                   got ? IM_COL32_WHITE : IM_COL32(105, 105, 105, 255));
    else
      cl->AddRect(ia, ib, U32(kAccentDim), 4.0f, 0, 2.0f);
    cl->AddRect(ia, ib, U32(got ? kAccent : kAccentDim), 4.0f, 0, got ? 2.0f : 1.0f);
    const float tx = ib.x + pad;
    const float text_w = p.x + cw - pad - tx;
    char score[16];
    std::snprintf(score, sizeof(score), "%uG", a.gamerscore);
    const float sw = ImGui::CalcTextSize(score).x;
    cl->AddText(ImVec2(p.x + cw - pad - sw, p.y + font * 0.35f), U32(got ? kAccent : kTextDim), score);
    cl->AddText(ImVec2(tx, p.y + font * 0.35f), U32(got ? kText : kTextDim), a.label.c_str());
    const std::string& desc = got ? a.description : a.unachieved_description;
    const char* tag = got ? Tr(A_UNLOCKED) : nullptr;
    const float tw = tag ? TextSize(tag).x + pad : 0.0f;
    cl->AddText(g_text_font, g_text_size, ImVec2(tx, p.y + font * 1.55f), U32(kTextDim, got ? 1.0f : 0.8f), desc.c_str(),
                nullptr, text_w - tw);
    if (tag)
      cl->AddText(g_text_font, g_text_size, ImVec2(p.x + cw - pad - TextSize(tag).x, p.y + font * 1.55f), U32(kAccent), tag);
  }
  ImGui::EndChild();
}

namespace {
#define kNote Tr(F_NOTE)
#define kKeysList Tr(F_KEYS)
#define kKeysScroll Tr(F_KEYS_SCROLL)
}

static const std::string* HelpOf(int tab, const int* rows, const std::vector<GameMenuDialog::Setting>* pages,
                                 int page_count, bool* warning) {
  if (warning)
    *warning = false;
  if (tab >= 0 && tab < page_count && rows[tab] < int(pages[tab].size())) {
    const GameMenuDialog::Setting& x = pages[tab][size_t(rows[tab])];
    if (warning)
      *warning = x.key == "four_core_mode";
    return &x.help;
  }
  return nullptr;
}

float GameMenuDialog::FooterHeight(float width) const {
  const float font = ImGui::GetFontSize();
  const float line = g_text_size * 1.3f;
  float help_h = line;
  auto taller = [&](const std::vector<Setting>& rows) {
    for (const Setting& s : rows)
      if (!s.help.empty())
        help_h = std::max(help_h, TextSize(s.help.c_str(), width - font * 0.6f).y + g_text_size * 0.3f);
  };
  for (const auto& page : settings_)
    taller(page);
  const bool one_line = TextSize(kNote).x + TextSize(kKeysList).x + font * 1.5f <= width;
  return font * 0.55f + help_h + line * (one_line ? 1.0f : 2.0f);
}

float GameMenuDialog::FooterKeysHeight() const {
  return ImGui::GetFontSize() * 0.55f + g_text_size * 1.3f;
}

void GameMenuDialog::DrawFooter(float height) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float line = g_text_size * 1.3f;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  dl->AddLine(ImVec2(p.x - 4.0f, p.y + font * 0.2f), ImVec2(p.x + width + 4.0f, p.y + font * 0.2f), U32(kAccentDim), 2.0f);
  bool warning = false;
  const std::string* help = HelpOf(tab_, row_, settings_, kPages, &warning);
  if (help && !help->empty())
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + font * 0.3f, p.y + font * 0.45f),
                U32(warning ? kWarn : kTextDim), help->c_str(), nullptr, width - font * 0.6f);
  const char* keys = tab_ == kAchievements ? kKeysScroll : kKeysList;
  const bool note = tab_ < kPages;
  const bool one_line = TextSize(kNote).x + TextSize(kKeysList).x + font * 1.5f <= width;
  const float keys_y = p.y + height - line + (line - g_text_size) * 0.5f;
  dl->AddText(g_text_font, g_text_size, ImVec2(p.x + width - TextSize(keys).x - font * 0.3f, keys_y), U32(kTextDim),
              keys);
  if (note)
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + font * 0.3f, one_line ? keys_y : keys_y - line), U32(kAccent),
                kNote);
  ImGui::Dummy(ImVec2(width, height));
}

}
