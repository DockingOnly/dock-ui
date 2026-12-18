// Dock UI settings menu for ReXGlue SDK 0.13 (see <dock/rex13/dock_settings_menu.h>).
//
// NHL Legacy's menu (nhllegacy_menu.cpp in nhl-legacy-recomp), with its own rows (frame rate,
// refresh rate, button prompts...) left to the game: the SDK's rows, the overlay, the controller,
// saving, restart and exit are here.

#include <dock/rex13/dock_settings_menu.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <xinput.h>
#pragma comment(lib, "shell32.lib")
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <imgui.h>
#include <rex/app/app.h>
#include <rex/hid/input_system.h>
#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>

#include <dock/dock_ui.h>
#include <dock/rex13/dock_performance.h>

namespace dock::rex13 {
namespace {

SettingsMenuOptions g_options;
std::string g_name;  // g_options.overlay_name, kept alive for the SDK
rex::ui::IUISystem* g_ui = nullptr;
rex::hid::IInputSystem* g_input = nullptr;

rex::SettingBase* Find(std::string_view name) {
  auto found = rex::GetSettingsRegistry().Find(name);
  return found ? *found : nullptr;
}

std::string Text(std::string_view name) {
  rex::SettingBase* s = Find(name);
  return s ? s->GetText() : std::string();
}

SdkChoice On(std::string_view name) { return {"On", {{std::string(name), "true"}}}; }
SdkChoice Off(std::string_view name) { return {"Off", {{std::string(name), "false"}}}; }

// Numbers compare as numbers, so "1.0" from a file still matches "1".
bool Same(const std::string& a, const std::string& b) {
  if (a == b) return true;
  char* end_a = nullptr;
  char* end_b = nullptr;
  const double x = std::strtod(a.c_str(), &end_a);
  const double y = std::strtod(b.c_str(), &end_b);
  return end_a && !*end_a && end_b && !*end_b && !a.empty() && !b.empty() &&
         std::abs(x - y) < 1e-6;
}

int Current(const std::vector<SdkChoice>& choices) {
  for (size_t i = 0; i < choices.size(); ++i) {
    bool all = true;
    for (const auto& [name, text] : choices[i].sets) all = all && Same(Text(name), text);
    if (all) return static_cast<int>(i);
  }
  return -1;
}

std::vector<SdkChoice> Percent(std::string_view name, std::initializer_list<int> percents,
                               double scale) {
  std::vector<SdkChoice> out;
  for (int p : percents) {
    out.push_back({std::format("{}%", p), {{std::string(name), std::format("{}", p * scale)}}});
  }
  return out;
}

#ifdef _WIN32
std::string Narrow(const wchar_t* w) {
  std::string out;
  for (; *w; ++w) out.push_back(*w < 128 ? static_cast<char>(*w) : '?');
  return out;
}

// ui.monitor's order: the primary display, then the others as EnumDisplayDevices lists them.
std::vector<SdkChoice> MonitorChoices() {
  std::vector<SdkChoice> out;
  for (int pass = 0; pass < 2; ++pass) {
    DISPLAY_DEVICEW dd = {sizeof(dd)};
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); ++i, dd = {sizeof(dd)}) {
      if (!(dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
      const bool primary = dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE;
      if (primary != (pass == 0)) continue;
      DISPLAY_DEVICEW monitor = {sizeof(monitor)};
      std::string name = EnumDisplayDevicesW(dd.DeviceName, 0, &monitor, 0)
                             ? Narrow(monitor.DeviceString)
                             : Narrow(dd.DeviceName);
      DEVMODEW mode = {};
      mode.dmSize = sizeof(mode);
      if (EnumDisplaySettingsW(dd.DeviceName, ENUM_CURRENT_SETTINGS, &mode)) {
        name += std::format(", {}x{} {} Hz", mode.dmPelsWidth, mode.dmPelsHeight,
                            mode.dmDisplayFrequency);
      }
      const int index = static_cast<int>(out.size());
      out.push_back({std::format("{}{}: {}", index + 1, primary ? " (main)" : "", name),
                     {{"ui.monitor", std::to_string(index)}}});
    }
  }
  if (out.empty()) out.push_back({"1", {{"ui.monitor", "0"}}});
  return out;
}

// The largest desktop any attached display has: window sizes past it can't be seen whole.
std::pair<DWORD, DWORD> LargestDisplay() {
  DWORD w = 0, h = 0;
  DISPLAY_DEVICEW dd = {sizeof(dd)};
  for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); ++i, dd = {sizeof(dd)}) {
    if (!(dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsW(dd.DeviceName, ENUM_CURRENT_SETTINGS, &mode)) {
      w = std::max(w, mode.dmPelsWidth);
      h = std::max(h, mode.dmPelsHeight);
    }
  }
  return {w ? w : 1920, h ? h : 1080};
}

std::filesystem::path ExeFolder() {
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return std::filesystem::path(path).parent_path();
}
#endif

}  // namespace

std::vector<SdkSetting> SdkSettings() {
  std::vector<SdkSetting> rows;
  const char* s = "Display";
  rows.push_back({s, "Window mode",
                  "Fullscreen covers the display and lets the game set its refresh rate. "
                  "Exclusive fullscreen hands the display to the game alone. Window runs in a "
                  "normal window.",
                  {{"Fullscreen", {{"ui.fullscreen", "true"}, {"ui.fullscreen_exclusive", "false"}}},
                   {"Exclusive fullscreen",
                    {{"ui.fullscreen", "true"}, {"ui.fullscreen_exclusive", "true"}}},
                   {"Window", {{"ui.fullscreen", "false"}, {"ui.fullscreen_exclusive", "false"}}}},
                  false,
                  true});
#ifdef _WIN32
  rows.push_back({s, "Display", "Which display the game opens on.", MonitorChoices(), false, true});
  {
    // The display's own size first (the SDK's 0 x 0, its default), then the common 16:9 sizes
    // that fit on the largest display, and the size in the config file if it is none of these,
    // so the row always shows a real value and a change can always be put back.
    const auto [max_w, max_h] = LargestDisplay();
    std::vector<SdkChoice> sizes = {
        {"The display's size", {{"ui.window_width", "0"}, {"ui.window_height", "0"}}}};
    for (auto [w, h] : {std::pair{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440},
                        {3840, 2160}}) {
      if (w == 1280 || (DWORD(w) <= max_w && DWORD(h) <= max_h)) {
        sizes.push_back({std::format("{} x {}", w, h),
                         {{"ui.window_width", std::to_string(w)},
                          {"ui.window_height", std::to_string(h)}}});
      }
    }
    if (Current(sizes) < 0 && Find("ui.window_width") && Find("ui.window_height")) {
      const std::string w = Text("ui.window_width"), h = Text("ui.window_height");
      sizes.push_back(
          {std::format("{} x {}", w, h), {{"ui.window_width", w}, {"ui.window_height", h}}});
    }
    rows.push_back({s, "Window size", "The window's size when Window mode is Window.", sizes,
                    false, true});
  }
#endif
  rows.push_back({s, "Picture shape",
                  "Keep 16:9 adds black bars on wider or taller displays, so nothing is "
                  "stretched. Fill stretches the picture to the whole screen.",
                  {{"Keep 16:9", {{"gpu.xenos.present_letterbox", "true"}}},
                   {"Fill the screen", {{"gpu.xenos.present_letterbox", "false"}}}}});

  s = "Graphics";
  rows.push_back({s, "Render resolution",
                  "The game draws at 1280x720, as on the console. Higher draws more pixels for a "
                  "sharper picture and costs more of the graphics card.",
                  {{"720p (console)",
                    {{"gpu.resolution_scale_x", "1"}, {"gpu.resolution_scale_y", "1"}}},
                   {"1440p (2x)", {{"gpu.resolution_scale_x", "2"}, {"gpu.resolution_scale_y", "2"}}},
                   {"2160p (3x)", {{"gpu.resolution_scale_x", "3"}, {"gpu.resolution_scale_y", "3"}}}}});
  rows.push_back({s, "Anti-aliasing",
                  "Smooths jagged edges after the game draws. FXAA costs very little.",
                  {{"Off", {{"gpu.xenos.swap_post_effect", "none"}}},
                   {"FXAA", {{"gpu.xenos.swap_post_effect", "fxaa"}}},
                   {"FXAA (strong)", {{"gpu.xenos.swap_post_effect", "fxaa_extreme"}}}}});
  rows.push_back({s, "Texture filtering",
                  "Keeps surfaces sharp at an angle. Costs very little.",
                  {{"Game's choice", {{"gpu.anisotropic_override", "-1"}}},
                   {"2x", {{"gpu.anisotropic_override", "2"}}},
                   {"4x", {{"gpu.anisotropic_override", "3"}}},
                   {"8x", {{"gpu.anisotropic_override", "4"}}},
                   {"16x", {{"gpu.anisotropic_override", "5"}}}}});

  s = "Performance";
  rows.push_back({s, "Graphics readback",
                  "How the game reads pictures back from the graphics card, which some games use "
                  "for effects and colours. Fast doesn't wait for the card. Accurate waits every "
                  "time and is much slower; use it only if something looks wrong.",
                  {{"Fast (recommended)", {{"gpu.xenos.readback_resolve", "fast"}}},
                   {"Accurate (slower)", {{"gpu.xenos.readback_resolve", "full"}}}}});
  rows.push_back({s, "Prepare shaders in the background",
                  "On, a new effect can be missing for a moment the first time it shows. Off, "
                  "the game pauses briefly instead. Shaders are kept, so either happens once.",
                  {On("gpu.xenos.async_shader_compilation"),
                   Off("gpu.xenos.async_shader_compilation")}});

  s = "Audio";
  rows.push_back({s, "Volume", "The game's overall volume.",
                  Percent("apu.gain", {0, 10, 25, 50, 75, 100, 125, 150, 200}, 0.01)});
  rows.push_back({s, "Mute", "Silence the game.", {Off("apu.mute"), On("apu.mute")}});
  rows.push_back({s, "Mute in the background",
                  "Silence the game while another window is in front.",
                  {Off("apu.mute_unfocused"), On("apu.mute_unfocused")}});

  s = "Controls";
  rows.push_back({s, "Vibration", "Controller rumble.", {On("hid.vibration"), Off("hid.vibration")}});
  rows.push_back({s, "Left stick dead zone",
                  "How far the stick must move before the game sees it. Raise it if players "
                  "drift with the stick let go.",
                  Percent("hid.left_stick_deadzone", {0, 5, 10, 15, 20, 25, 30}, 0.01)});
  rows.push_back({s, "Right stick dead zone", "The same for the right stick.",
                  Percent("hid.right_stick_deadzone", {0, 5, 10, 15, 20, 25, 30}, 0.01)});
  rows.push_back({s, "Controller in the background",
                  "Keep the controller working while another window is in front.",
                  {Off("hid.sdl.background_events"), On("hid.sdl.background_events")}});
  rows.push_back({s, "Keyboard as a controller",
                  "Play with the keyboard: WASD is the left stick, arrows the right stick, Space "
                  "is A, Enter is Start. Keys can be changed in the full settings (F4), under hid.",
                  {Off("hid.mnk_mode"), On("hid.mnk_mode")}});
  rows.push_back({s, "Mouse as the right stick", "With Keyboard as a controller on.",
                  {Off("hid.mnk_mouse"), On("hid.mnk_mouse")}});
  return rows;
}

namespace {

// --- The rows ------------------------------------------------------------------------------------

std::string Log() { return g_options.log_name + ": settings menu"; }

// Returns an empty string, or what went wrong (the sheet shows it).
std::string Save() {
  const std::string file = Text("app.config_file");
  if (file.empty()) return {};
  if (auto result = rex::GetSettingsRegistry().Save(std::filesystem::path(file)); !result) {
    const std::string problem = "Couldn't save the settings: " + result.error().message;
    REXLOG_WARN("{}: {}", Log(), problem);
    return problem;
  }
  return {};
}

std::string Apply(const std::string& label, const SdkChoice& choice) {
  for (const auto& [name, text] : choice.sets) {
    rex::SettingBase* setting = Find(name);
    if (!setting) continue;
    if (auto result = setting->SetText(rex::SettingLayer::kRuntime, text); !result) {
      const std::string problem = std::format("{}: {}", label, result.error().message);
      REXLOG_WARN("{}: {}", Log(), problem);
      return problem;
    }
  }
  REXLOG_INFO("{}: {} = {}", Log(), label, choice.label);
  if (choice.then) choice.then();
  return Save();
}

bool WaitsForRestart(const SdkSetting& row) {
  if (row.next_start) return true;
  for (const SdkChoice& c : row.choices) {
    for (const auto& [name, text] : c.sets) {
      rex::SettingBase* s = Find(name);
      if (s && (s->GetConstraints().mode == rex::SettingMode::kRequiresRestart ||
                s->GetConstraints().mode == rex::SettingMode::kInitOnly)) {
        return true;
      }
    }
  }
  return false;
}

// Set at the command line, by the environment or locked by code: the menu can't change it.
// (The runtime layer the menu writes sits above the command line in the SDK's order, so a
// command-line value is "held" by being the top layer, not by being above the runtime one.)
bool HeldAbove(const std::vector<SdkChoice>& choices) {
  for (const SdkChoice& c : choices) {
    for (const auto& [name, text] : c.sets) {
      rex::SettingBase* s = Find(name);
      if (!s) continue;
      const rex::SettingLayer layer = s->GetLayer();
      if (layer == rex::SettingLayer::kEnvironment || layer == rex::SettingLayer::kCommandLine ||
          layer == rex::SettingLayer::kLock) {
        return true;
      }
    }
  }
  return false;
}

// Every settings row, rebuilt each time the menu opens (displays change). A row with a setting no
// driver registered (hid.sdl.* with another input driver) is left out.
std::vector<SdkSetting> BuildRows() {
  std::vector<SdkSetting> rows;
  if (g_options.sdk_settings) rows = SdkSettings();
  rows.insert(rows.end(), g_options.settings.begin(), g_options.settings.end());
  std::erase_if(rows, [](const SdkSetting& row) {
    if (row.choices.empty()) return true;
    for (const SdkChoice& c : row.choices) {
      for (const auto& [name, text] : c.sets) {
        if (!Find(name)) return true;
      }
    }
    return false;
  });
  // A game's row in an SDK section joins it: the rows go section by section, in the order each
  // section first comes.
  std::vector<std::string> order;
  for (const SdkSetting& row : rows) {
    if (std::find(order.begin(), order.end(), row.section) == order.end()) {
      order.push_back(row.section);
    }
  }
  auto rank = [&order](const std::string& section) {
    return std::find(order.begin(), order.end(), section) - order.begin();
  };
  std::stable_sort(rows.begin(), rows.end(), [&rank](const SdkSetting& a, const SdkSetting& b) {
    return rank(a.section) < rank(b.section);
  });
  return rows;
}

SettingRow PerformanceRow() {
  SettingRow r;
  r.section = "Display";
  r.label = "Performance overlay";
  r.help = "The frame rate in the corner, or a small window with a frame-time graph and pacing. "
           "Its details add input latency and the graphics card's time per frame. F9 cycles them "
           "in game.";
  r.choices = {"Off", "Frame counter", "Window", "Window and details"};
  r.current = [] { return static_cast<int>(PerformanceOverlayMode()); };
  r.choose = [](int i) {
    SetPerformanceOverlay(static_cast<DebugMode>(i));  // the game keeps it (on_change)
    REXLOG_INFO("{}: Performance overlay = {}", Log(), i);
    return Save();
  };
  return r;
}

std::vector<SettingRow> DiagnosticsRows() {
  std::vector<SettingRow> rows;
#ifdef _WIN32
  if (Find("app.log_root")) {
    SettingRow r;
    r.section = "Diagnostics";
    r.label = "Open the logs folder";
    r.help = "The game's logs, for a bug report.";
    r.button = "Open";
    r.press = [] {
      const std::wstring logs = std::filesystem::path(Text("app.log_root")).wstring();
      ShellExecuteW(nullptr, L"open", logs.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    };
    rows.push_back(std::move(r));
  }
  if (std::filesystem::exists(ExeFolder() / "Share Logs.cmd")) {
    SettingRow r;
    r.section = "Diagnostics";
    r.label = "Share logs";
    r.help = "Makes a zip of the latest logs to send with a bug report.";
    r.button = "Open";
    r.press = [] {
      const std::wstring cmd = (ExeFolder() / "Share Logs.cmd").wstring();
      ShellExecuteW(nullptr, L"open", cmd.c_str(), nullptr, ExeFolder().wstring().c_str(),
                    SW_SHOWNORMAL);
    };
    rows.push_back(std::move(r));
  }
#endif
  return rows;
}

// The rows as Dock UI's sheet takes them: each reads and writes its SDK settings.
std::vector<SettingRow> SheetRows() {
  std::vector<SettingRow> out;
  for (SdkSetting& row : BuildRows()) {
    SettingRow r;
    r.section = row.section;
    r.label = row.label;
    r.help = row.help;
    r.next_start = WaitsForRestart(row);
    r.restart_if = row.restart_if;
    r.confirm = row.confirm;
    auto choices = std::make_shared<std::vector<SdkChoice>>(std::move(row.choices));
    for (const SdkChoice& c : *choices) r.choices.push_back(c.label);
    r.current = [choices] { return Current(*choices); };
    r.choose = [choices, label = row.label](int i) { return Apply(label, (*choices)[i]); };
    r.locked = [choices] { return HeldAbove(*choices); };
    out.push_back(std::move(r));
  }
  // The performance overlay closes the Display section.
  if (g_options.performance_row && PerformanceOverlayInstalled()) {
    auto at = std::find_if(out.rbegin(), out.rend(),
                           [](const SettingRow& r) { return r.section == "Display"; });
    out.insert(at == out.rend() ? out.end() : at.base(), PerformanceRow());
  }
  if (g_options.rows) {
    for (auto& row : g_options.rows()) out.push_back(std::move(row));
  }
  if (g_options.sdk_settings) {
    for (auto& row : DiagnosticsRows()) out.push_back(std::move(row));
  }
  return out;
}

// Every setting the rows touch, back to its default (those the command line holds stay).
std::string RestoreDefaults() {
  std::set<std::string> names;
  for (const SdkSetting& row : BuildRows()) {
    for (const SdkChoice& c : row.choices) {
      for (const auto& [name, text] : c.sets) names.insert(name);
    }
  }
  for (const std::string& name : names) {
    if (rex::SettingBase* s = Find(name); s && s->GetLayer() == rex::SettingLayer::kRuntime) {
      (void)s->Reset();
    }
  }
  if (g_options.performance_row && PerformanceOverlayInstalled()) {
    SetPerformanceOverlay(DebugMode::kHidden);
  }
  REXLOG_INFO("{}: defaults restored", Log());
  return Save();
}

// --- Controller ----------------------------------------------------------------------------------

// The SDK hides pads from the game while a menu shows, and gives ImGui none, so the menu reads the
// pad itself. Through SDL first: the SDK's input driver is SDL's, which has every pad open
// (Xbox, DualSense, DualShock, Switch Pro), and SDL says what kind each is, for the button names.
// XInput is the fallback (an input driver without SDL). SDL is called on the UI thread only, where
// the SDK pumps its events. Never through the SDK: its GetState can wait on the UI thread while it
// holds the input lock, and deadlocked when called from here (from this thread at exit, from the
// UI thread against a game thread holding the lock).

// A pad as the menu sees it: XInput's button bits and axes (up is positive), and whose names its
// buttons go by.
struct Pad {
  bool connected = false;
  uint16_t buttons = 0;
  int16_t lx = 0, ly = 0, rx = 0, ry = 0;
  uint8_t lt = 0, rt = 0;
  PadStyle glyphs = PadStyle::kXbox;
};

constexpr uint16_t kXiBack = 0x0020, kXiStart = 0x0010;

#ifdef _WIN32
// SDL, through the DLL the SDK already loaded: its window's cursor and the pads it opened.
struct SdlApi {
  bool (*hide_cursor)() = nullptr;
  bool (*show_cursor)() = nullptr;
  bool (*cursor_visible)() = nullptr;
  uint32_t* (*get_gamepads)(int*) = nullptr;
  void* (*gamepad_from_id)(uint32_t) = nullptr;
  int (*gamepad_type)(void*) = nullptr;
  bool (*gamepad_button)(void*, int) = nullptr;
  int16_t (*gamepad_axis)(void*, int) = nullptr;
  void (*free)(void*) = nullptr;

  bool HasCursor() const { return hide_cursor && show_cursor && cursor_visible; }
  bool HasPads() const {
    return get_gamepads && gamepad_from_id && gamepad_type && gamepad_button && gamepad_axis &&
           free;
  }
};

template <typename Fn>
void Load(HMODULE m, Fn& fn, const char* name) {
  fn = reinterpret_cast<Fn>(GetProcAddress(m, name));
}

const SdlApi& Sdl() {
  static const SdlApi sdl = [] {
    SdlApi api;
    for (const wchar_t* dll : {L"SDL3rd.dll", L"SDL3.dll", L"SDL3d.dll"}) {
      if (HMODULE m = GetModuleHandleW(dll)) {
        Load(m, api.hide_cursor, "SDL_HideCursor");
        Load(m, api.show_cursor, "SDL_ShowCursor");
        Load(m, api.cursor_visible, "SDL_CursorVisible");
        Load(m, api.get_gamepads, "SDL_GetGamepads");
        Load(m, api.gamepad_from_id, "SDL_GetGamepadFromID");
        Load(m, api.gamepad_type, "SDL_GetGamepadType");
        Load(m, api.gamepad_button, "SDL_GetGamepadButton");
        Load(m, api.gamepad_axis, "SDL_GetGamepadAxis");
        Load(m, api.free, "SDL_free");
        break;
      }
    }
    if (!api.HasCursor()) REXLOG_WARN("{}: SDL cursor calls not found; it won't hide", Log());
    if (!api.HasPads()) REXLOG_WARN("{}: SDL pad calls not found; the menu reads XInput", Log());
    return api;
  }();
  return sdl;
}

// SDL_GamepadType, SDL_GamepadButton and SDL_GamepadAxis values (SDL3's SDL_gamepad.h).
enum : int {
  kSdlPs3 = 4, kSdlPs4 = 5, kSdlPs5 = 6, kSdlSwitchPro = 7, kSdlJoyConLeft = 8,
  kSdlJoyConRight = 9, kSdlJoyConPair = 10,
};
enum : int {
  kSdlSouth, kSdlEast, kSdlWest, kSdlNorth, kSdlBack, kSdlGuide, kSdlStart, kSdlLeftStick,
  kSdlRightStick, kSdlLeftShoulder, kSdlRightShoulder, kSdlDpadUp, kSdlDpadDown, kSdlDpadLeft,
  kSdlDpadRight,
};
enum : int { kSdlLeftX, kSdlLeftY, kSdlRightX, kSdlRightY, kSdlLeftTrigger, kSdlRightTrigger };

PadStyle GlyphsFor(int sdl_type) {
  switch (sdl_type) {
    case kSdlPs3:
    case kSdlPs4:
    case kSdlPs5:
      return PadStyle::kPlayStation;
    case kSdlSwitchPro:
    case kSdlJoyConLeft:
    case kSdlJoyConRight:
    case kSdlJoyConPair:
      return PadStyle::kNintendo;
    default:
      return PadStyle::kXbox;
  }
}
#endif

const char* GlyphsName(PadStyle glyphs) {
  switch (glyphs) {
    case PadStyle::kPlayStation: return "PlayStation";
    case PadStyle::kNintendo: return "Nintendo";
    default: return "Xbox";
  }
}

constexpr int kStickActive = 12000;  // past XInput's suggested dead zones (7849 left, 8689 right)
constexpr int kTriggerActive = 60;

bool Active(const Pad& p) {
  const auto past = [](int16_t v) { return std::abs(int(v)) > kStickActive; };
  return p.buttons != 0 || past(p.lx) || past(p.ly) || past(p.rx) || past(p.ry) ||
         p.lt > kTriggerActive || p.rt > kTriggerActive;
}

#ifdef _WIN32
// UI thread. The pad in use: the first one with anything held, else the first one.
Pad ReadSdlPad() {
  const SdlApi& sdl = Sdl();
  Pad best;
  if (!sdl.HasPads()) return best;
  int count = 0;
  uint32_t* ids = sdl.get_gamepads(&count);
  if (!ids) return best;
  static constexpr std::pair<int, uint16_t> kButtons[] = {
      {kSdlSouth, XINPUT_GAMEPAD_A},
      {kSdlEast, XINPUT_GAMEPAD_B},
      {kSdlWest, XINPUT_GAMEPAD_X},
      {kSdlNorth, XINPUT_GAMEPAD_Y},
      {kSdlBack, XINPUT_GAMEPAD_BACK},
      {kSdlStart, XINPUT_GAMEPAD_START},
      {kSdlLeftStick, XINPUT_GAMEPAD_LEFT_THUMB},
      {kSdlRightStick, XINPUT_GAMEPAD_RIGHT_THUMB},
      {kSdlLeftShoulder, XINPUT_GAMEPAD_LEFT_SHOULDER},
      {kSdlRightShoulder, XINPUT_GAMEPAD_RIGHT_SHOULDER},
      {kSdlDpadUp, XINPUT_GAMEPAD_DPAD_UP},
      {kSdlDpadDown, XINPUT_GAMEPAD_DPAD_DOWN},
      {kSdlDpadLeft, XINPUT_GAMEPAD_DPAD_LEFT},
      {kSdlDpadRight, XINPUT_GAMEPAD_DPAD_RIGHT},
  };
  // SDL's sticks go -32768..32767 with down positive; XInput's have up positive.
  const auto up = [](int16_t v) { return int16_t(std::clamp(-int(v), -32767, 32767)); };
  const auto trigger = [](int16_t v) {
    return uint8_t(std::clamp(int(v), 0, 32767) * 255 / 32767);
  };
  for (int i = 0; i < count; ++i) {
    void* gp = sdl.gamepad_from_id(ids[i]);
    if (!gp) continue;  // not opened (yet) by the SDK's driver
    Pad p;
    p.connected = true;
    for (const auto& [button, bit] : kButtons) {
      if (sdl.gamepad_button(gp, button)) p.buttons |= bit;
    }
    p.lx = int16_t(std::max(int(sdl.gamepad_axis(gp, kSdlLeftX)), -32767));
    p.ly = up(sdl.gamepad_axis(gp, kSdlLeftY));
    p.rx = int16_t(std::max(int(sdl.gamepad_axis(gp, kSdlRightX)), -32767));
    p.ry = up(sdl.gamepad_axis(gp, kSdlRightY));
    p.lt = trigger(sdl.gamepad_axis(gp, kSdlLeftTrigger));
    p.rt = trigger(sdl.gamepad_axis(gp, kSdlRightTrigger));
    p.glyphs = GlyphsFor(sdl.gamepad_type(gp));
    if (!best.connected || (Active(p) && !Active(best))) best = p;
  }
  sdl.free(ids);
  return best;
}

using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

XInputGetStateFn LoadXInput() {
  static XInputGetStateFn fn = [] {
    for (const wchar_t* dll : {L"xinput1_4.dll", L"xinput9_1_0.dll"}) {
      if (HMODULE m = LoadLibraryW(dll)) {
        return reinterpret_cast<XInputGetStateFn>(GetProcAddress(m, "XInputGetState"));
      }
    }
    return static_cast<XInputGetStateFn>(nullptr);
  }();
  return fn;
}

// The first connected XInput pad.
Pad ReadXInputPad() {
  Pad p;
  XInputGetStateFn get = LoadXInput();
  if (!get) return p;
  for (DWORD i = 0; i < 4; ++i) {
    XINPUT_STATE state = {};
    if (get(i, &state) == ERROR_SUCCESS) {
      const XINPUT_GAMEPAD& g = state.Gamepad;
      p.connected = true;
      p.buttons = g.wButtons;
      p.lx = g.sThumbLX;
      p.ly = g.sThumbLY;
      p.rx = g.sThumbRX;
      p.ry = g.sThumbRY;
      p.lt = g.bLeftTrigger;
      p.rt = g.bRightTrigger;
      break;
    }
  }
  return p;
}
#endif

// UI thread.
Pad ReadAnyPad() {
#ifdef _WIN32
  Pad p = ReadSdlPad();
  return p.connected ? p : ReadXInputPad();
#else
  return {};
#endif
}

PadState ToPadState(const Pad& p) {
  PadState pad;
  pad.connected = p.connected;
  pad.buttons = p.buttons;  // XInput's bits, as dock::PadState uses
  pad.left_x = p.lx;
  pad.left_y = p.ly;
  return pad;
}

// --- What the player used last: the controller, or the keyboard and mouse ------------------------

// While the controller is in use the mouse cursor hides, and comes back when the mouse moves; the
// menu opens with the hints for what was used last, in that pad's button names (it switches by
// itself after that). The SDK still owns the cursor otherwise: one its pointer mode hides stays
// hidden.
std::atomic<bool> g_pad_last{false};
bool g_pad_noted = false;  // a pad was used since the start; UI thread
std::atomic<PadStyle> g_pad_glyphs{PadStyle::kXbox};
bool g_cursor_hidden = false;  // by us, not by the SDK; UI thread

// A new press, or a stick or trigger pushed past its dead zone. Ignores the stick drift a resting
// pad reports.
bool PadUsed(const Pad& p) {
  static uint16_t last_buttons = 0;
  const bool pressed = (p.buttons & ~last_buttons) != 0;
  last_buttons = p.buttons;
  return pressed || Active(Pad{.connected = true, .lx = p.lx, .ly = p.ly, .rx = p.rx, .ry = p.ry,
                               .lt = p.lt, .rt = p.rt});
}

void TellPad(PadStyle glyphs) {
  if (g_options.on_pad) {
    g_options.on_pad(glyphs);
  } else {
    SetPadStyle(glyphs);
  }
}

// UI thread: the controller was used. Hides the cursor (again, if the SDK showed it since).
void NotePad(PadStyle glyphs) {
  g_pad_last = true;
  if (g_pad_glyphs.exchange(glyphs) != glyphs) {
    REXLOG_INFO("{}: controller in use: {} buttons", Log(), GlyphsName(glyphs));
  }
  TellPad(glyphs);
#ifdef _WIN32
  const SdlApi& sdl = Sdl();
  if (g_options.hide_cursor_for_pad && sdl.HasCursor() && sdl.cursor_visible()) {
    sdl.hide_cursor();
    if (!g_cursor_hidden) REXLOG_INFO("{}: cursor hidden: controller in use", Log());
    g_cursor_hidden = true;
  }
#endif
}

// UI thread: a key, or the mouse (`mouse`). The mouse brings back a cursor we hid, unless the
// SDK's pointer mode hides it now.
void NoteKeyboardMouse(bool mouse) {
  g_pad_last = false;
  if (!mouse && g_options.on_keyboard) g_options.on_keyboard();
  if (!mouse || !g_cursor_hidden) return;
  g_cursor_hidden = false;
  if (g_input && g_input->GetPointerModeToApply() != rex::PointerMode::kFree) return;
#ifdef _WIN32
  if (const SdlApi& sdl = Sdl(); sdl.HasCursor()) {
    sdl.show_cursor();
    REXLOG_INFO("{}: cursor shown: the mouse moved", Log());
  }
#endif
}

class InputWatch final : public rex::ui::IUIEventListener {
 public:
  void OnUIEvent(const rex::ui::UIEvent&) override {}
  void OnInputEvent(rex::InputEvent& event) override {
    using T = rex::InputEvent::Type;
    switch (event.type) {
      case T::kMotion: {
        // Hiding or showing the cursor makes Windows send a move to where it already is: only
        // a move that goes somewhere counts.
        const bool moved = std::abs(event.x - last_x_) + std::abs(event.y - last_y_) > 2.0f;
        last_x_ = event.x;
        last_y_ = event.y;
        if (moved) NoteKeyboardMouse(true);
        break;
      }
      case T::kButtonDown:
      case T::kWheel:
        NoteKeyboardMouse(true);
        break;
      case T::kKeyDown:
        NoteKeyboardMouse(false);
        break;
      default:
        break;
    }
  }

 private:
  float last_x_ = 0.0f, last_y_ = 0.0f;
};

InputWatch g_input_watch;
std::optional<rex::ScopeGuard> g_input_watch_guard;

// --- script: pad presses for a test, handed to the sheet -----------------------------------------

std::mutex g_script_mutex;
std::deque<SheetInput> g_script_keys;

// --- Leaving ---------------------------------------------------------------------------------------

// The window goes at once, so the few seconds the title takes to stop aren't spent looking at a
// frozen picture.
void HideWindow() {
#ifdef _WIN32
  if (!g_ui) return;
  if (auto window = g_ui->GetNativeWindow();
      window && window->type == rex::NativeWindow::Type::kWin32 && window->window) {
    ShowWindow(static_cast<HWND>(window->window), SW_HIDE);
  }
#endif
}

// A change that waits for the next start, applied now: the game closes as Exit does and the SDK
// starts it again with the same command line once it has stopped (rex::app::RequestRestart).
// Settings are already saved.
void RestartGame() {
  REXLOG_INFO("{}: restart to apply changes", Log());
  HideWindow();
  if (g_options.before_leaving) g_options.before_leaving();
  rex::app::RequestRestart();
}

void LeaveGame() {
  REXLOG_INFO("{}: exit game", Log());
  HideWindow();
  if (g_options.before_leaving) g_options.before_leaving();
  rex::app::RequestShutdown(0);
}

// --- The overlay -----------------------------------------------------------------------------------

class SettingsMenu final : public rex::ui::DialogBase {
 public:
  SettingsMenu()
      : sheet_({.title = g_options.title,
                .restore_defaults = [] { return RestoreDefaults(); },
                .restart = [] { RestartGame(); },
                .key_hints = {{"F4", "Every setting"}}}) {}

  bool Draw(ImGuiIO& io) override {
    if (!opened_) {
      std::vector<SettingRow> rows = SheetRows();  // rebuilt each time: displays change
      if (g_options.exit_row) rows.push_back(ExitRow());
      sheet_.SetRows(std::move(rows));
      sheet_.Open();
      sheet_.SetPadHints(g_pad_last);
      exit_armed_ = {};
      opened_ = true;
      hiding_ = false;
    }
    // Frosted glass: with an SDK that has the overlay backdrop blur (Dock UI's SDK patch, ported
    // to this SDK), the sheet lays a blurred copy of the game under itself. Drawing with it is
    // what asks the SDK for it, so it costs nothing while the menu is closed.
#if defined(REX_UI_HAS_BACKDROP_BLUR)
    SetBackdrop(static_cast<ImTextureID>(rex::ui::kOverlayBackdropTexture),
                g_ui && g_ui->IsOverlayBackdropAvailable());
#endif
    {
      std::lock_guard lock(g_script_mutex);
      while (!g_script_keys.empty()) {
        sheet_.Send(g_script_keys.front());
        g_script_keys.pop_front();
      }
    }
    if (!(io.BackendFlags & ImGuiBackendFlags_HasGamepad)) sheet_.SetPad(ToPadState(ReadAnyPad()));
    // The menu holds the mouse while it shows, so the listener doesn't see it move.
    if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) NoteKeyboardMouse(true);
    // The sheet has closed and faded: hide the overlay (once).
    if (!hiding_ && !sheet_.Draw(io)) {
      hiding_ = true;
      if (g_ui) g_ui->PostTask([] { if (g_ui) g_ui->ShowOverlay(g_name, false); });
    }
    return true;
  }

  bool WantsExclusiveInput() const override { return true; }

  void OnShow() override { opened_ = false; }

 private:
  // Exit game: its own tab, last. The first press asks, a second within 5 s closes the game the
  // way closing the window does (the title stops, settings are already saved). The window hides
  // at once, so the few seconds the title takes to stop aren't spent looking at a frozen picture.
  SettingRow ExitRow() {
    SettingRow r;
    r.section = "Exit";
    r.label = "Exit game";
    r.help = "Closes the game and goes back to the desktop. Progress the game hasn't saved is "
             "lost, as on the console.";
    r.button = "Exit";
    r.press = [this] {
      const auto now = std::chrono::steady_clock::now();
      if (exit_armed_ == std::chrono::steady_clock::time_point{} ||
          now - exit_armed_ > std::chrono::seconds(5)) {
        exit_armed_ = now;
        sheet_.SetStatus("Press Exit again to close the game.");
        return;
      }
      LeaveGame();
    };
    return r;
  }

  std::chrono::steady_clock::time_point exit_armed_{};
  SettingsSheet sheet_;
  bool opened_ = false;
  bool hiding_ = false;
};

std::unique_ptr<rex::ui::IDialog> CreateMenu(rex::ui::IUISystem&) {
  return std::make_unique<SettingsMenu>();
}

// The pads are polled on the UI thread (SDL's calls belong there) 20 times a second, posted from
// this thread: Back and Start held together for a second open the menu (the sheet closes on the
// same chord, pressed again), and any use of the controller hides the cursor.
std::atomic<bool> g_stop{false};
std::atomic<bool> g_poll_posted{false};
std::thread g_chord_thread;

// UI thread.
void PollPads() {
  using clock = std::chrono::steady_clock;
  static clock::time_point held_since{};
  static bool fired = false;
  g_poll_posted = false;
  if (!g_ui) return;
  const Pad pad = ReadAnyPad();
  static int seen = -1;  // the pad kind last logged, or 0 for none
  if (const int now = pad.connected ? 1 + int(pad.glyphs) : 0; now != seen) {
    seen = now;
    if (pad.connected) {
      REXLOG_INFO("{}: reads a controller with {} buttons", Log(), GlyphsName(pad.glyphs));
    } else {
      REXLOG_INFO("{}: sees no controller", Log());
    }
  }
  if (pad.connected && PadUsed(pad)) {
    NotePad(pad.glyphs);
    g_pad_noted = true;
  } else if (pad.connected && !g_pad_noted) {
    // Nothing pressed yet: the prompts start as the pad that's there.
    TellPad(pad.glyphs);
  }
  const bool both = g_options.pad_chord && pad.connected && (pad.buttons & kXiBack) &&
                    (pad.buttons & kXiStart);
  if (!both) {
    held_since = {};
    fired = false;
    return;
  }
  if (held_since == clock::time_point{}) held_since = clock::now();
  if (!fired && clock::now() - held_since > std::chrono::seconds(1)) {
    fired = true;
    g_ui->ShowOverlay(g_name, true);
  }
}

void WatchPads() {
  while (!g_stop) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    // One poll waiting at a time: a busy UI thread doesn't collect a queue of them.
    if (g_ui && !g_poll_posted.exchange(true)) g_ui->PostTask(PollPads);
  }
}

void RunScript(std::string script) {
  std::stringstream steps(script);
  std::string step;
  while (!g_stop && std::getline(steps, step, ';')) {
    step.erase(0, step.find_first_not_of(' '));
    step.erase(step.find_last_not_of(' ') + 1);
    REXLOG_INFO("{}: script: {}", Log(), step);
    if (step.rfind("wait ", 0) == 0) {
      const double seconds = std::atof(step.c_str() + 5);
      const auto until = std::chrono::steady_clock::now() +
                         std::chrono::milliseconds(static_cast<int>(seconds * 1000));
      while (!g_stop && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
    } else if (step == "pad" || step == "pad ps" || step == "pad switch") {
      // As if the controller (an Xbox pad, a DualSense, a Switch Pro) was used: hides the cursor,
      // and the menu opens with that pad's hints.
      const PadStyle glyphs = step == "pad ps"       ? PadStyle::kPlayStation
                              : step == "pad switch" ? PadStyle::kNintendo
                                                     : PadStyle::kXbox;
      if (g_ui) g_ui->PostTask([glyphs] { NotePad(glyphs); });
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    } else if (step == "open" || step == "close") {
      ShowSettingsMenu(step == "open");
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    } else {
      using I = SheetInput;
      static const std::pair<const char*, I> kKeys[] = {
          {"up", I::kUp},         {"down", I::kDown},       {"left", I::kLeft},
          {"right", I::kRight},   {"a", I::kAccept},        {"b", I::kClose},
          {"y", I::kDefaults},    {"lb", I::kPrevSection},  {"rb", I::kNextSection},
          {"x", I::kRestart}};
      for (const auto& [name, key] : kKeys) {
        if (step == name) {
          std::lock_guard lock(g_script_mutex);
          g_script_keys.push_back(key);
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
  }
}

std::thread g_script_thread;

}  // namespace

void ShowSettingsMenu(bool show) {
  if (!g_ui) return;
  g_ui->PostTask([show] {
    if (g_ui) g_ui->ShowOverlay(g_name, show);
  });
}

std::string SaveSettings() { return Save(); }

void ExitGame() {
  if (!g_ui) {
    rex::app::RequestShutdown(0);
    return;
  }
  g_ui->PostTask([] { LeaveGame(); });
}

bool PadInUse() { return g_pad_last.load(); }

PadStyle PadInUseStyle() { return g_pad_glyphs.load(); }

bool InstallSettingsMenu(rex::ui::IUISystem& ui, rex::hid::IInputSystem* input,
                         SettingsMenuOptions options) {
  g_options = std::move(options);
  g_name = g_options.overlay_name;
  g_options.overlay_name = g_name;
  const rex::ui::OverlayConfig config[] = {{g_name, g_options.default_key, &CreateMenu}};
  if (auto result = ui.AddOverlays(config); !result) {
    REXLOG_WARN("{}: not added: {}", Log(), result.error().message);
    return false;
  }
  g_ui = &ui;
  g_input = input;
  g_input_watch_guard.emplace(ui.AddEventListener(g_input_watch));
  g_stop = false;
  g_chord_thread = std::thread(WatchPads);
  if (!g_options.script.empty()) {
    g_script_thread = std::thread(RunScript, g_options.script);
  }
  REXLOG_INFO("{}: {}{}", Log(), rex::KeyChordToString(g_options.default_key),
              g_options.pad_chord ? ", or hold Back and Start on a controller for 1 s" : "");
  return true;
}

void UninstallSettingsMenu() {
  g_stop = true;
  if (g_chord_thread.joinable()) g_chord_thread.join();
  if (g_script_thread.joinable()) g_script_thread.join();
  g_input_watch_guard.reset();
  g_ui = nullptr;
  g_input = nullptr;
}

}  // namespace dock::rex13
