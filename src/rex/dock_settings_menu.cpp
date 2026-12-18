// Dock UI settings menu for ReX games. See dock_settings_menu.h.
//
// NHL Legacy's settings menu (nhllegacy_menu.cpp in nhl-legacy-recomp) for this SDK: its rows,
// words and sections where this SDK has the setting. What differs comes from the SDK:
//
//   - A "Next start" change keeps the running value and saves the choice for the next launch.
//     (SDK 0.13 holds such a value apart until then; here the renderer can read a cvar again
//     mid-game, so a resolution set now could apply to half the textures.)
//   - Window size has no row: this SDK also hands window_width and window_height to the game as
//     its video mode, so they change more than the window.
//   - No Volume, dead zones, vibration or background rows: this SDK has no such settings.
//
// The SDK draws ImGui dialogs on the UI thread. The menu is one such dialog holding the settings
// sheet; it lives while the sheet shows and fades, then deletes itself. The SDK doesn't hand
// ImGui the controllers, so the dialog reads them from the runtime each frame and passes them to
// the sheet (SetPad), as the achievements panel does. A thread posts a look at the controllers to
// the UI thread 20 times a second, for Back and Start held together (as NHL Legacy does).
//
// Everything here but the file writes, the open flag and the chord thread lives on the UI thread.
// The sheet calls a row's choose() while it draws, so a change is set on the UI thread's next turn
// (it may touch the window or the drawer's dialogs); until then the row shows the choice asked
// for.

#include <dock/dock_settings_menu.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#endif

#include <imgui.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/keybinds.h>

#include <dock/dock_achievements.h>
#include <dock/dock_debug_window.h>
#include <dock/dock_performance.h>
#include <dock/dock_settings.h>
#include <dock/dock_ui.h>

#include "dock_backdrop.h"

namespace dock {
namespace {

std::string Text(std::string_view cvar) { return rex::cvar::GetFlagByName(cvar); }

// The key a bind is on now, or `fallback` if it has none.
std::string BoundKey(std::string_view bind, std::string fallback) {
  if (!rex::cvar::GetFlagInfo(bind)) {
    return fallback;
  }
  std::string key = Text(bind);
  return key.empty() ? fallback : key;
}

SdkChoice On(std::string_view cvar) { return {"On", {{std::string(cvar), "true"}}}; }
SdkChoice Off(std::string_view cvar) { return {"Off", {{std::string(cvar), "false"}}}; }

// Which display the game opens on: monitor counts the displays from 1, in the order the system
// lists them; 0 is the system's choice. Only with more than one display.
std::vector<SdkChoice> MonitorChoices() {
  std::vector<SdkChoice> out;
#ifdef _WIN32
  const int count = GetSystemMetrics(SM_CMONITORS);
  if (count > 1) {
    out.push_back({"Automatic", {{"monitor", "0"}}});
    for (int i = 1; i <= std::min(count, 16); ++i) {
      out.push_back({"Display " + std::to_string(i), {{"monitor", std::to_string(i)}}});
    }
  }
#endif
  return out;
}

}  // namespace

std::vector<SdkSetting> SdkSettings() {
  std::vector<SdkSetting> rows;
  const char* s = "Display";
  rows.push_back({s, "Window mode",
                  "Fullscreen covers the display. Window runs in a normal window you can move "
                  "and size.",
                  {{"Fullscreen", {{"fullscreen", "true"}}}, {"Window", {{"fullscreen", "false"}}}},
                  false,
                  true});
  if (auto monitors = MonitorChoices(); !monitors.empty()) {
    rows.push_back({s, "Display",
                    "Which display the game opens on, counted as Windows lists them. Automatic "
                    "leaves it to Windows.",
                    std::move(monitors)});
  }
  rows.push_back({s, "VSync",
                  "On waits for the display before showing each frame, so the picture doesn't "
                  "tear. Off shows frames as soon as they are ready.",
                  {On("vsync"), Off("vsync")}});
  rows.push_back({s, "Picture shape",
                  "Keep 16:9 adds black bars on wider or taller displays, so nothing is "
                  "stretched. Fill stretches the picture to the whole screen.",
                  {{"Keep 16:9", {{"present_letterbox", "true"}}},
                   {"Fill the screen", {{"present_letterbox", "false"}}}}});
  rows.push_back({s, "Upscaling",
                  "How the picture is enlarged to fill the display. Sharpen and AMD FSR keep "
                  "edges crisper than Smooth when the game draws below the display's resolution.",
                  {{"Smooth", {{"present_effect", "bilinear"}}},
                   {"Sharpen", {{"present_effect", "cas"}}},
                   {"AMD FSR", {{"present_effect", "fsr"}}}}});
  // The performance overlay, when the game has it (dock::App's performance_window).
  if (rex::cvar::GetFlagInfo("bind_performance")) {
    auto mode = [](int m) {
      return [m] { SetPerformanceOverlay(static_cast<DebugMode>(m)); };
    };
    rows.push_back({s, "Performance overlay",
                    "The frame rate in the corner, or a small window with a frame-time graph and "
                    "pacing. Its details add input latency. " +
                        BoundKey("bind_performance", "F9") + " cycles them in game.",
                    {{"Off", {{"performance_overlay", "0"}}, mode(0)},
                     {"Frame counter", {{"performance_overlay", "1"}}, mode(1)},
                     {"Window", {{"performance_overlay", "2"}}, mode(2)},
                     {"Window and details", {{"performance_overlay", "3"}}, mode(3)}}});
  }

  s = "Graphics";
  rows.push_back({s, "Render resolution",
                  "The game draws at its console resolution (1280x720 for most). Higher draws "
                  "more pixels for a sharper picture and costs more of the graphics card.",
                  {{"720p (console)", {{"resolution_scale", "1"}}},
                   {"1440p (2x)", {{"resolution_scale", "2"}}},
                   {"2160p (3x)", {{"resolution_scale", "3"}}}}});
  rows.push_back({s, "Anti-aliasing",
                  "Smooths jagged edges after the game draws. FXAA costs very little.",
                  {{"Off", {{"swap_post_effect", "none"}}},
                   {"FXAA", {{"swap_post_effect", "fxaa"}}},
                   {"FXAA (strong)", {{"swap_post_effect", "fxaa_extreme"}}}}});
  rows.push_back({s, "Multisampling",
                  "The most samples the game may use to smooth edges as it draws. Fewer is "
                  "lighter on the graphics card, with rougher edges.",
                  {{"4x (game's most)", {{"msaa_max_samples", "4"}}},
                   {"2x", {{"msaa_max_samples", "2"}}},
                   {"Off", {{"msaa_max_samples", "1"}}}}});
  rows.push_back({s, "Texture filtering",
                  "Keeps surfaces sharp at an angle. Costs very little.",
                  {{"Game's choice", {{"anisotropic_override", "-1"}}},
                   {"2x", {{"anisotropic_override", "2"}}},
                   {"4x", {{"anisotropic_override", "3"}}},
                   {"8x", {{"anisotropic_override", "4"}}},
                   {"16x", {{"anisotropic_override", "5"}}}}});

  s = "Performance";
  rows.push_back({s, "Graphics readback",
                  "How the game reads pictures back from the graphics card, which some games use "
                  "for effects and colours. Fast doesn't wait for the card. Accurate waits every "
                  "time and is much slower; use it only if something looks wrong.",
                  {{"Off", {{"readback_resolve", "none"}}},
                   {"Fast", {{"readback_resolve", "fast"}}},
                   {"Accurate (slower)", {{"readback_resolve", "full"}}}}});
  rows.push_back({s, "Prepare shaders in the background",
                  "On, a new effect can be missing for a moment the first time it shows. Off, "
                  "the game pauses briefly instead. Shaders are kept, so either happens once.",
                  {On("async_shader_compilation"), Off("async_shader_compilation")}});

  s = "Audio";
  rows.push_back({s, "Mute", "Silence the game.", {Off("audio_mute"), On("audio_mute")}});

  s = "Controls";
  rows.push_back({s, "Keyboard as a controller",
                  "Play with the keyboard: WASD is the left stick, arrows the right stick, Space "
                  "is A, Enter is Start. Keys can be changed in the full settings (" +
                      BoundKey("bind_settings", "F4") + "), under Input/Keybinds.",
                  {Off("mnk_mode"), On("mnk_mode")}});
  rows.push_back({s, "Mouse as the right stick", "With Keyboard as a controller on.",
                  {Off("mnk_mouse"), On("mnk_mouse")}});
  rows.push_back({s, "Mouse sensitivity", "How far the right stick moves for a move of the mouse.",
                  {{"50%", {{"mnk_sensitivity", "0.5"}}},
                   {"75%", {{"mnk_sensitivity", "0.75"}}},
                   {"100%", {{"mnk_sensitivity", "1"}}},
                   {"150%", {{"mnk_sensitivity", "1.5"}}},
                   {"200%", {{"mnk_sensitivity", "2"}}},
                   {"300%", {{"mnk_sensitivity", "3"}}}}});
  return rows;
}

namespace {

// XN_SYS_UI: data 1 while a system screen is up. Games pause or ignore the pad while it is.
constexpr uint32_t kXnSysUi = 0x9;

void BroadcastSystemUi(bool up) {
  if (auto* kernel = rex::system::kernel_state()) {
    kernel->BroadcastNotification(kXnSysUi, up ? 1 : 0);
  }
}

// --- The settings file -------------------------------------------------------------------

std::mutex g_file_mutex;  // g_config_path, and writes to it
std::filesystem::path g_config_path;

std::string_view Trim(std::string_view s) {
  const size_t start = s.find_first_not_of(" \t");
  if (start == std::string_view::npos) {
    return {};
  }
  const size_t end = s.find_last_not_of(" \t\r");
  return s.substr(start, end - start + 1);
}

// Whether a line sets `key` at the top level ("key = ...").
bool SetsKey(std::string_view line, std::string_view key) {
  line = Trim(line);
  if (!line.starts_with(key)) {
    return false;
  }
  line.remove_prefix(key.size());
  line = Trim(line);
  return line.starts_with('=');
}

// Writes `key = toml_value` into the settings file (replacing the key's top-level line, else
// adding one above the file's first [table], where it would read as that table's), or removes
// the key's line (no value). The rest of the file is left alone. Returns whether it was written.
bool WriteConfigLine(std::string_view key, std::optional<std::string_view> toml_value) {
  std::lock_guard lock(g_file_mutex);
  if (g_config_path.empty()) {
    return false;
  }
  std::vector<std::string> lines;
  bool crlf = false;
  if (std::ifstream in(g_config_path, std::ios::binary); in) {
    for (std::string l; std::getline(in, l);) {
      if (!l.empty() && l.back() == '\r') {
        crlf = true;
        l.pop_back();
      }
      lines.push_back(std::move(l));
    }
  }
  const std::string line = toml_value ? std::string(key) + " = " + std::string(*toml_value) : "";
  bool replaced = !toml_value;  // removing: nothing to add
  size_t first_table = lines.size();
  std::vector<std::string> out;
  out.reserve(lines.size() + 1);
  for (size_t i = 0; i < lines.size(); ++i) {
    if (first_table == lines.size() && Trim(lines[i]).starts_with('[')) {
      first_table = i;
    }
    if (i < first_table && SetsKey(lines[i], key)) {
      if (!replaced) {
        out.push_back(line);
        replaced = true;
      }
      continue;  // a later duplicate, or the line being removed
    }
    out.push_back(lines[i]);
  }
  if (!replaced) {
    // Above the first table (and the blank lines before it), else at the end.
    size_t at = std::min(first_table, out.size());
    while (at > 0 && Trim(out[at - 1]).empty()) {
      --at;
    }
    out.insert(out.begin() + static_cast<std::ptrdiff_t>(at), line);
  }

  const auto temp = std::filesystem::path(g_config_path).concat(".tmp");
  {
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    if (!file) {
      REXLOG_WARN("settings menu: can't write {}", temp.string());
      return false;
    }
    for (const auto& l : out) {
      file << l << (crlf ? "\r\n" : "\n");
    }
    if (!file) {
      REXLOG_WARN("settings menu: can't write {}", temp.string());
      return false;
    }
  }
  std::error_code ec;
  std::filesystem::rename(temp, g_config_path, ec);
  if (ec) {
    REXLOG_WARN("settings menu: can't replace {}: {}", g_config_path.string(), ec.message());
    std::filesystem::remove(temp, ec);
    return false;
  }
  return true;
}

std::string CouldntSave() {
  std::lock_guard lock(g_file_mutex);
  return "Couldn't save to " + g_config_path.filename().string();
}

// --- The rows ----------------------------------------------------------------------------

struct Row {
  SdkSetting s;
  bool next_start = false;
  int pending = -1;    // next start: the choice saved for next time
  int requested = -1;  // now: the choice asked for, until the UI thread sets it
};

// UI thread.
rex::ui::ImGuiDrawer* g_drawer = nullptr;
rex::ui::ImmediateDrawer* g_immediate = nullptr;
rex::Runtime* g_runtime = nullptr;
SettingsMenuOptions g_options;
std::vector<Row> g_rows;  // built the first time the menu opens, when every cvar is registered
bool g_rows_built = false;
bool g_shutting_down = false;

std::atomic<bool> g_open{false};
std::mutex g_ui_mutex;  // g_ui_thread
std::function<void(std::function<void()>)> g_ui_thread;

void RunOnUiThread(std::function<void()> work) {
  std::function<void(std::function<void()>)> ui;
  {
    std::lock_guard lock(g_ui_mutex);
    ui = g_ui_thread;
  }
  if (ui) {
    ui(std::move(work));
  }
}

// Numbers compare as numbers, so "1.0" from a file still matches "1" (as in NHL Legacy).
bool Same(const std::string& a, const std::string& b) {
  if (a == b) {
    return true;
  }
  char* end_a = nullptr;
  char* end_b = nullptr;
  const double x = std::strtod(a.c_str(), &end_a);
  const double y = std::strtod(b.c_str(), &end_b);
  return !a.empty() && !b.empty() && end_a && !*end_a && end_b && !*end_b &&
         std::abs(x - y) < 1e-6;
}

// The choice whose every setting has its value now (what the game runs with), else -1.
int Running(const SdkSetting& s) {
  for (size_t i = 0; i < s.choices.size(); ++i) {
    bool all = true;
    for (const auto& [cvar, value] : s.choices[i].sets) {
      all = all && Same(Text(cvar), value);
    }
    if (all) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

// The choice whose every setting is at its default, else -1.
int Defaults(const SdkSetting& s) {
  for (size_t i = 0; i < s.choices.size(); ++i) {
    bool all = true;
    for (const auto& [cvar, value] : s.choices[i].sets) {
      const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(cvar);
      all = all && info && Same(info->default_value, value);
    }
    if (all) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

int CurrentChoice(const Row& row) {
  if (row.pending >= 0) {
    return row.pending;
  }
  if (row.requested >= 0) {
    return row.requested;
  }
  return Running(row.s);
}

std::string Toml(const std::string& cvar, std::string_view value) {
  const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(cvar);
  if (!info || info->type != rex::cvar::FlagType::String) {
    return std::string(value);
  }
  std::string out = "\"";
  for (const char c : value) {
    if (c == '"' || c == '\\') {
      out += '\\';
    }
    out += c;
  }
  return out + "\"";
}

// Set on the command line or by the environment: the menu shows the value but can't change it.
bool Locked(const SdkSetting& s) {
  for (const SdkChoice& c : s.choices) {
    for (const auto& [cvar, value] : c.sets) {
      const rex::cvar::Source source = rex::cvar::GetFlagSource(cvar);
      if (source == rex::cvar::Source::kCommandLine ||
          source == rex::cvar::Source::kEnvironment) {
        return true;
      }
    }
  }
  return false;
}

bool WaitsForRestart(const SdkSetting& s) {
  if (s.next_start) {
    return true;
  }
  for (const SdkChoice& c : s.choices) {
    for (const auto& [cvar, value] : c.sets) {
      const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(cvar);
      if (info && info->lifecycle != rex::cvar::Lifecycle::kHotReload) {
        return true;
      }
    }
  }
  return false;
}

void BuildRows() {
  if (g_rows_built) {
    return;
  }
  g_rows_built = true;
  std::vector<SdkSetting> settings;
  if (g_options.sdk_settings) {
    settings = SdkSettings();
  }
  settings.insert(settings.end(), g_options.settings.begin(), g_options.settings.end());
  for (auto& setting : settings) {
    // A setting this build of the SDK doesn't have (another renderer, say): no row.
    bool known = !setting.choices.empty();
    for (const SdkChoice& c : setting.choices) {
      for (const auto& [cvar, value] : c.sets) {
        known = known && rex::cvar::GetFlagInfo(cvar) != nullptr;
      }
    }
    if (!known) {
      continue;
    }
    Row row;
    row.next_start = WaitsForRestart(setting);
    row.s = std::move(setting);
    g_rows.push_back(std::move(row));
  }
}

// Writes a choice's settings into the file. Returns an empty string, or what went wrong.
std::string Save(const SdkChoice& choice) {
  bool ok = true;
  for (const auto& [cvar, value] : choice.sets) {
    ok = WriteConfigLine(cvar, Toml(cvar, value)) && ok;
  }
  return ok ? std::string() : CouldntSave();
}

// Sets a choice's settings and runs its step, on the UI thread's next turn.
void ApplyLater(size_t index, int choice) {
  RunOnUiThread([index, choice] {
    if (index >= g_rows.size()) {
      return;
    }
    Row& row = g_rows[index];
    const SdkChoice& c = row.s.choices[choice];
    for (const auto& [cvar, value] : c.sets) {
      rex::cvar::SetFlagByName(cvar, value);
    }
    if (c.then) {
      c.then();
    }
    if (row.requested == choice) {
      row.requested = -1;
    }
  });
}

// Sets a row to a choice and saves it. Returns an empty string, or what went wrong.
std::string Choose(size_t index, int choice) {
  if (index >= g_rows.size()) {
    return {};
  }
  Row& row = g_rows[index];
  if (choice < 0 || choice >= static_cast<int>(row.s.choices.size()) ||
      choice == CurrentChoice(row) || Locked(row.s)) {
    return {};
  }
  REXLOG_INFO("settings menu: {} = {}{}", row.s.label, row.s.choices[choice].label,
              row.next_start ? " (next start)" : "");
  if (row.next_start) {
    // The running values stay; back to them, there is nothing left to restart for.
    row.pending = choice == Running(row.s) ? -1 : choice;
  } else {
    row.requested = choice;
    ApplyLater(index, choice);
  }
  return Save(row.s.choices[choice]);
}

// Every setting the rows touch, back to its default (those the command line holds stay): its
// line leaves the file, so the SDK's default applies.
std::string RestoreDefaults() {
  BuildRows();
  bool ok = true;
  for (size_t i = 0; i < g_rows.size(); ++i) {
    Row& row = g_rows[i];
    if (Locked(row.s)) {
      continue;
    }
    const int defaults = Defaults(row.s);
    if (row.next_start) {
      row.pending = defaults == Running(row.s) ? -1 : defaults;
    } else if (defaults >= 0 && defaults != Running(row.s)) {
      row.requested = defaults;
      ApplyLater(i, defaults);
    }
    for (const SdkChoice& c : row.s.choices) {
      for (const auto& [cvar, value] : c.sets) {
        ok = WriteConfigLine(cvar, std::nullopt) && ok;
      }
    }
  }
  REXLOG_INFO("settings menu: defaults restored");
  return ok ? std::string() : CouldntSave();
}

// --- Diagnostics -------------------------------------------------------------------------

std::vector<SettingRow> DiagnosticsRows() {
  std::vector<SettingRow> rows;
#ifdef _WIN32
  const std::filesystem::path exe_dir = rex::filesystem::GetExecutableFolder();
  {
    // Where the SDK writes its logs: beside log_file when it is set, else exe_dir/logs.
    const std::string file = rex::cvar::GetFlagInfo("log_file") ? Text("log_file") : "";
    const std::filesystem::path logs =
        file.empty() ? exe_dir / "logs" : std::filesystem::path(file).parent_path();
    SettingRow row;
    row.section = "Diagnostics";
    row.label = "Open the logs folder";
    row.help = "The game's logs, for a bug report.";
    row.button = "Open";
    row.press = [logs] {
      ShellExecuteW(nullptr, L"open", logs.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    };
    rows.push_back(std::move(row));
  }
  if (const auto share = exe_dir / "Share Logs.cmd"; std::filesystem::exists(share)) {
    SettingRow row;
    row.section = "Diagnostics";
    row.label = "Share logs";
    row.help = "Makes a zip of the latest logs to send with a bug report.";
    row.button = "Open";
    row.press = [share, exe_dir] {
      ShellExecuteW(nullptr, L"open", share.wstring().c_str(), nullptr, exe_dir.wstring().c_str(),
                    SW_SHOWNORMAL);
    };
    rows.push_back(std::move(row));
  }
#endif
  return rows;
}

std::vector<SettingRow> SheetRows() {
  BuildRows();
  std::vector<SettingRow> rows;
  for (size_t i = 0; i < g_rows.size(); ++i) {
    const Row& r = g_rows[i];
    SettingRow out;
    out.section = r.s.section;
    out.label = r.s.label;
    out.help = r.s.help;
    for (const SdkChoice& c : r.s.choices) {
      out.choices.push_back(c.label);
    }
    out.next_start = r.next_start;
    out.restart_if = r.s.restart_if;
    out.confirm = r.s.confirm;
    out.current = [i] { return i < g_rows.size() ? CurrentChoice(g_rows[i]) : -1; };
    out.choose = [i](int choice) { return Choose(i, choice); };
    out.locked = [i] { return i < g_rows.size() && Locked(g_rows[i].s); };
    rows.push_back(std::move(out));
  }
  if (g_options.rows) {
    for (auto& row : g_options.rows()) {
      rows.push_back(std::move(row));
    }
  }
  if (g_options.sdk_settings) {
    for (auto& row : DiagnosticsRows()) {
      rows.push_back(std::move(row));
    }
  }
  return rows;
}

// --- The menu ----------------------------------------------------------------------------

// Set while Dock UI reads the controllers itself, so the performance window doesn't count those
// reads as the game's (dock::App's input callback asks SettingsMenuReadingPads).
thread_local bool t_reading_pads = false;

// Whether a keyboard key is down. The keyboard playing as controller 1 (mnk_mode) reaches the
// menu twice, through ImGui and as a controller, so while a key is down the controllers are left
// out (or Enter would press A twice).
bool KeyboardKeyDown() {
  for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key) {
    if (ImGui::IsKeyDown(static_cast<ImGuiKey>(key))) {
      return true;
    }
  }
  return false;
}

// Every connected controller at once: whoever opens the menu may not be player one.
PadState ReadPads() {
  PadState pad;
  auto* input =
      g_runtime ? static_cast<rex::input::InputSystem*>(g_runtime->input_system()) : nullptr;
  if (!input) {
    return pad;
  }
  t_reading_pads = true;
  for (uint32_t user = 0; user < 4; ++user) {
    rex::input::X_INPUT_STATE state{};
    if (input->GetState(user, &state) != 0) {
      continue;
    }
    pad.connected = true;
    pad.buttons |= uint16_t(state.gamepad.buttons);
    const auto x = int16_t(state.gamepad.thumb_lx), y = int16_t(state.gamepad.thumb_ly);
    if (std::abs(x) > std::abs(pad.left_x)) {
      pad.left_x = x;
    }
    if (std::abs(y) > std::abs(pad.left_y)) {
      pad.left_y = y;
    }
  }
  t_reading_pads = false;
  return pad;
}

SettingsSheetOptions SheetOptions() {
  SettingsSheetOptions o;
  o.title = g_options.title;
  o.restore_defaults = [] { return RestoreDefaults(); };
  o.on_close = [] {
    if (g_open.exchange(false)) {
      BroadcastSystemUi(false);
      REXLOG_INFO("settings menu: closed");
    }
  };
  o.restart = g_options.restart;
  // The SDK's own settings window holds every setting there is.
  o.key_hints.emplace_back(BoundKey("bind_settings", "F4"), "Every setting");
  return o;
}

class Menu final : public rex::ui::ImGuiDialog {
 public:
  explicit Menu(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer), sheet_(SheetOptions()) {}

  void Show(bool from_pad) {
    std::vector<SettingRow> rows = SheetRows();
    if (g_options.exit) {
      rows.push_back(ExitRow());
    }
    exit_armed_ = {};
    sheet_.SetRows(std::move(rows));
    sheet_.Open();
    // The footer's hints start as what opened it: the controller's, or the keyboard's.
    sheet_.SetPadHints(from_pad);
    if (!g_open.exchange(true)) {
      BroadcastSystemUi(true);
      REXLOG_INFO("settings menu: open");
    }
  }
  void Hide() { sheet_.Close(); }
  bool closing() const { return sheet_.closing(); }

 protected:
  void OnDraw(ImGuiIO& io) override {
    UseBackdrop(g_immediate);
    sheet_.SetPad(KeyboardKeyDown() ? PadState{} : ReadPads());
    if (!sheet_.Draw(io)) {
      Close();  // faded out: the SDK deletes this dialog after this draw
    }
  }
  void OnClose() override;

 private:
  // Exit game: its own tab, last. The first press asks, a second within 5 s ends the game as
  // closing the window does (settings are already saved).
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
      REXLOG_INFO("settings menu: exit game");
      g_options.exit();
    };
    return r;
  }

  SettingsSheet sheet_;
  std::chrono::steady_clock::time_point exit_armed_{};
};

Menu* g_menu = nullptr;  // UI thread

void Menu::OnClose() {
  if (g_menu == this) {
    g_menu = nullptr;
  }
}

void ToggleOnUiThread(bool from_pad) {
  if (!g_drawer || g_shutting_down) {
    return;
  }
  if (g_menu && !g_menu->closing()) {
    g_menu->Hide();
    return;
  }
  if (!g_menu) {
    g_menu = new Menu(g_drawer);  // the drawer draws it; it deletes itself once closed
  }
  g_menu->Show(from_pad);  // also brings it back from the closing fade
}

// --- Back and Start ------------------------------------------------------------------------

// Polled on the UI thread 20 times a second, posted from this thread: Back and Start held
// together for a second open the menu. The sheet closes on the same chord itself.
std::atomic<bool> g_stop{false};
std::atomic<bool> g_poll_posted{false};
std::thread g_chord_thread;

// UI thread.
void PollChord() {
  using clock = std::chrono::steady_clock;
  static clock::time_point held_since{};
  static bool fired = false;
  g_poll_posted = false;
  if (!g_drawer || g_shutting_down || g_open || AchievementsPanelOpen()) {
    held_since = {};
    fired = g_open;  // a chord still held as the menu closes doesn't open it again
    return;
  }
  const PadState pad = ReadPads();
  const bool both = pad.connected && (pad.buttons & PadState::kBack) &&
                    (pad.buttons & PadState::kStart);
  if (!both) {
    held_since = {};
    fired = false;
    return;
  }
  if (held_since == clock::time_point{}) {
    held_since = clock::now();
  }
  if (!fired && clock::now() - held_since > std::chrono::seconds(1)) {
    fired = true;
    ToggleOnUiThread(true);
  }
}

void WatchChord() {
  while (!g_stop) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    // One poll waiting at a time: a busy UI thread doesn't collect a queue of them.
    if (!g_stop && !g_poll_posted.exchange(true)) {
      RunOnUiThread(PollChord);
    }
  }
}

}  // namespace

void SetupSettingsMenu(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                       rex::Runtime* runtime, std::filesystem::path config_path,
                       std::function<void(std::function<void()>)> ui_thread,
                       SettingsMenuOptions options) {
  g_drawer = drawer;
  g_immediate = immediate;
  g_runtime = runtime;
  g_shutting_down = false;
  {
    std::lock_guard lock(g_file_mutex);
    g_config_path = std::move(config_path);
  }
  {
    std::lock_guard lock(g_ui_mutex);
    g_ui_thread = std::move(ui_thread);
  }
  g_options = std::move(options);
  const std::string key = g_options.toggle_key.empty() ? "F1" : g_options.toggle_key;
  rex::ui::RegisterBind("bind_settings_menu", key, "Open or close the settings menu",
                        [] { ToggleOnUiThread(false); });
  if (g_options.pad_chord && !g_chord_thread.joinable()) {
    g_stop = false;
    g_chord_thread = std::thread(WatchChord);
  }
  REXLOG_INFO("settings menu: {}{}", BoundKey("bind_settings_menu", key),
              g_options.pad_chord ? ", or hold Back and Start on a controller for 1 s" : "");
}

void ToggleSettingsMenu() { RunOnUiThread([] { ToggleOnUiThread(false); }); }

bool SettingsMenuOpen() { return g_open.load(); }

bool SettingsMenuReadingPads() { return t_reading_pads; }

void ShutdownSettingsMenu() {
  if (!g_drawer) {
    return;
  }
  g_shutting_down = true;
  g_stop = true;
  if (g_chord_thread.joinable()) {
    g_chord_thread.join();
  }
  rex::ui::UnregisterBind("bind_settings_menu");
  if (g_menu) {
    delete std::exchange(g_menu, nullptr);  // leaves the drawer's list
  }
  if (g_open.exchange(false)) {
    BroadcastSystemUi(false);
  }
  {
    std::lock_guard lock(g_ui_mutex);
    g_ui_thread = nullptr;
  }
  g_drawer = nullptr;
  g_immediate = nullptr;
  g_runtime = nullptr;
}

bool SaveSettingToConfig(const std::string& key, const std::string& toml_value) {
  return WriteConfigLine(key, toml_value);
}

}  // namespace dock
