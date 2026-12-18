// Dock UI settings menu for ReX games: the settings sheet (dock_settings.h) on F1, or Back and
// Start held together for a second on a controller, filled with the SDK's common settings, each
// change applied and saved to the game's settings file.
//
// It is NHL Legacy's PC settings menu (nhllegacy_menu.cpp in nhl-legacy-recomp, on ReXGlue SDK
// 0.13) for the ReX layer's SDK: the same rows where this SDK has the setting, in the same words,
// the same sections in the same order, and rows described the same way (a choice can set more
// than one setting, and run a step after). dock::App gives a game the whole menu with one option:
//
//   dock::App(ctx, "mygame", PPCImageConfig, theme, {.settings_menu = true})
//
// The sections: Display (window mode, display, VSync, picture shape, upscaling, the performance
// overlay), Graphics (render resolution, anti-aliasing, multisampling, texture filtering),
// Performance (graphics readback, shaders in the background), Audio (mute), Controls (keyboard
// and mouse) and Diagnostics (the logs folder). A row whose setting this build of the SDK doesn't
// have is left out.
//
// Changes apply at once where the SDK allows and are saved to the settings file straight away.
// A setting the SDK only reads at launch (Lifecycle kRequiresRestart or kInitOnly), or a row
// marked next_start, is marked "Next start": its choice is saved for the next launch and the
// running value stays, and the sheet offers to restart. Window mode asks to be kept, and goes
// back by itself after 15 s.
//
// A game adds its own rows the same way:
//
//   .settings = {.settings = {{
//       .section = "Game", .label = "Intro",
//       .help = "Skip goes straight to the title screen.",
//       .choices = {{"Play", {{"skip_intro", "false"}}}, {"Skip", {{"skip_intro", "true"}}}},
//   }}}
//
// Rows of other kinds (a button, a value the game keeps elsewhere) come from `rows`, built each
// time the menu opens. To order the sections differently, turn sdk_settings off and put
// dock::SdkSettings() in `settings` where they belong.
//
// A game that wires Dock UI by hand (it can't change its base class) calls SetupSettingsMenu
// from its OnPostSetup and ShutdownSettingsMenu from its OnShutdown, as dock::App does.

#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <dock/dock_settings.h>

namespace rex {
class Runtime;
}  // namespace rex
namespace rex::ui {
class ImGuiDrawer;
class ImmediateDrawer;
}  // namespace rex::ui

namespace dock {

// One value of a row: what it shows, the settings (cvars) it sets and their values, and a step
// to run once they are set (on the UI thread). Numbers compare as numbers, so 1.0 and 1 are the
// same.
struct CvarChoice {
  std::string label;
  std::vector<std::pair<std::string, std::string>> sets;  // cvar, value
  std::function<void()> then = nullptr;
};

// A row of the menu made of settings: the one whose every value matches shows, else "Custom".
struct CvarSetting {
  std::string section;
  std::string label;
  std::string help;
  std::vector<CvarChoice> choices;
  // Applied when the game next starts, beyond the cvars' own lifecycle.
  bool next_start = false;
  // Can leave the screen unusable (window mode): kept only if the player says so.
  bool confirm = false;
  // With next start: which changes (launch value -> now, as choice indexes) wait for the next
  // start; null: all of them (dock::SettingRow::restart_if).
  std::function<bool(int launch, int now)> restart_if = nullptr;
};

// The SDK's common settings, in the menu's order: Display, Graphics, Performance, Audio,
// Controls. Rows whose settings this SDK doesn't have are left out when the menu opens.
std::vector<CvarSetting> SdkSettings();

struct SettingsMenuOptions {
  // The default key for bind_settings_menu.
  std::string toggle_key = "F1";
  // Back and Start held together for a second open it (and pressed together again close it).
  bool pad_chord = true;
  // SdkSettings() first, then `settings`, then the Diagnostics rows.
  bool sdk_settings = true;
  // The game's own settings. A section named like one of the SDK's joins its tab.
  std::vector<CvarSetting> settings;
  // Rows of any kind, after the cvar rows, built each time the menu opens.
  std::function<std::vector<SettingRow>()> rows;
  // Restarts the game. Set: a "Next start" change offers to restart now. dock::App fills it in
  // with App::RestartGame when the game leaves it empty.
  std::function<void()> restart;
  std::string title = "Settings";
};

// Call once on the UI thread when the drawers exist (ReXApp::OnPostSetup). Registers
// bind_settings_menu. `config_path` is the settings file changes are saved to (the game's .toml);
// `ui_thread` runs work on the UI thread later.
void SetupSettingsMenu(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                       rex::Runtime* runtime, std::filesystem::path config_path,
                       std::function<void(std::function<void()>)> ui_thread,
                       SettingsMenuOptions options = {});
// Opens the menu, or closes it if open (a game menu item). Any thread.
void ToggleSettingsMenu();
// Whether it shows. While it does, the game is told a system screen is up (XN_SYS_UI), as with
// the achievements panel. Any thread.
bool SettingsMenuOpen();
// Call before the drawers go (ReXApp::OnShutdown).
void ShutdownSettingsMenu();
// True while the menu reads the controllers itself (for Back and Start, or to drive the sheet),
// on the thread doing it: an input callback that counts the game's controller reads
// (dock::perf::InputRead) skips these.
bool SettingsMenuReadingPads();

// Writes `key = toml_value` into the settings file, replacing the key's line or adding one, and
// leaves the rest of the file as it is. For a game's own settings kept beside the menu's.
// Returns whether it was written.
bool SaveSettingToConfig(const std::string& key, const std::string& toml_value);

}  // namespace dock
