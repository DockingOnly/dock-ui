// Dock UI settings menu for games on ReXGlue SDK 0.13 (rex::app::TitleApp, IUISystem): NHL
// Legacy's PC settings menu, made shared. Link dock_ui_rex13. Games on SDK 0.10 use
// <dock/dock_settings_menu.h> (dock_ui_rex, AppOptions::settings_menu) instead; both menus have
// the same rows, words and behaviour wherever their SDK has the setting.
//
// The SDK's settings overlay (F4) lists every setting by its internal name. This menu is the
// short list a player needs, in plain words: Display, Graphics, Performance, Audio, Controls,
// Diagnostics and Exit. Each row picks one of a few values; a value can set more than one
// setting (window mode sets ui.fullscreen and ui.fullscreen_exclusive). Changes apply at once
// where the SDK allows, are marked when they wait for the next start, and are saved to the
// config file (app.config_file) straight away. Window mode, display and window size ask to be
// kept, and go back by themselves after 15 s. A row whose setting this build of the SDK doesn't
// have (another input or graphics driver) is left out.
//
// F1 (ui.bind.<overlay_name>), or Back and Start held for a second on a controller, opens it.
// Mouse, keyboard (arrows, Tab, Enter, Esc) and controller (D-pad or left stick, LB/RB, A, B, Y,
// X to restart) drive it the same way. While it shows, the game gets no input.
//
//   dock::rex13::InstallSettingsMenu(ui, &input, {
//       .settings = MyGameRows(),               // the game's own rows, dock::SdkSetting
//       .before_leaving = [] { RestoreDisplay(); },
//   });
//   ...
//   dock::rex13::UninstallSettingsMenu();       // before the UI system goes
//
// The game sets Dock UI's theme and fonts itself (dock::SetTheme, dock::AddFonts), as for its
// other Dock UI pieces.

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <rex/input_keys.h>

#include <dock/dock_pad.h>
#include <dock/dock_settings.h>
#include <dock/rex13/dock_keys.h>

namespace rex::hid {
class IInputSystem;
}  // namespace rex::hid
namespace rex::ui {
class IUISystem;
}  // namespace rex::ui

namespace dock::rex13 {

// The SDK's common settings, in the menu's order: Display, Graphics, Performance, Audio,
// Controls. Rows whose settings this SDK doesn't have are left out when the menu opens.
std::vector<SdkSetting> SdkSettings();

struct SettingsMenuOptions {
  // The overlay's name: its key is the setting ui.bind.<name>. NHL Legacy's.
  std::string_view overlay_name = "game_settings";
  rex::KeyChord default_key = {rex::VirtualKey::kF1, rex::KeyModifiers::kNone};
  // Back and Start held together for a second open it (pressed together again close it).
  bool pad_chord = true;
  // SdkSettings() first, then `settings`, then the Diagnostics and Exit tabs.
  bool sdk_settings = true;
  // The game's own rows. A section named like one of the SDK's joins its tab; rows come in this
  // order within it, or after the row their `after` names. A row with the section and label of
  // one of the SDK's replaces it (the game's own words, or a choice with a `then`).
  std::vector<SdkSetting> settings;
  // A Keys tab after Controls (dock::rex13::KeyRows: the overlays' keys, the keyboard as a
  // controller). Its `save` may be left empty: the menu saves. Restore defaults covers its keys.
  std::optional<KeyRowsOptions> key_rows;
  // An Achievements row, before Exit, when dock::rex13::InstallAchievements ran: it opens the
  // panel (the menu closes first).
  bool achievements_row = true;
  // A toast when a controller is plugged in or goes, by name (those there at start are only
  // logged).
  bool pad_toasts = true;
  // Unbind the SDK's list of every setting (F4, ui.bind.settings) unless the config file or the
  // command line binds it, and drop its hint from the sheet: the menu is the player's settings.
  bool unbind_sdk_settings = false;
  // Rows of any kind, after the settings rows, built each time the menu opens.
  std::function<std::vector<SettingRow>()> rows;
  // A Performance overlay row in Display, when dock::rex13::InstallPerformanceOverlay ran.
  bool performance_row = true;
  // The Exit tab: Exit game, pressed twice.
  bool exit_row = true;
  // Hide the mouse cursor while the controller is in use; it comes back when the mouse moves.
  bool hide_cursor_for_pad = true;
  // The controller was used, with the kind of buttons it has (UI thread; also once at start for
  // a pad that is there). Null: dock::SetPadStyle(style), so Dock UI's prompts follow it. A game
  // with its own prompt setting decides here (NHL Legacy's Button prompts).
  std::function<void(PadStyle)> on_pad;
  // A key was pressed (not the mouse), so the keyboard is in use. UI thread.
  std::function<void()> on_keyboard;
  // Before the game restarts or exits from the menu (a display's refresh rate to put back).
  std::function<void()> before_leaving;
  // Test steps, run without a person, separated by ';': 'wait <s>', 'open', 'close', 'pad' /
  // 'pad ps' / 'pad switch' (as if that controller was used), 'notice <caption>|<text>' (a
  // toast), or a pad key ('up', 'down', 'left', 'right', 'a', 'b', 'x', 'y', 'lb', 'rb'). As
  // NHL Legacy's menu_script.
  std::string script;
  std::string title = "Settings";
  // Logged as "<log_name>: settings menu: ...".
  std::string log_name = "dock-ui";
};

// Call once after the UI system exists (OnInit). `input` hides the cursor only while the SDK's
// pointer mode leaves it free; it may be null. False if the SDK refused the overlay.
bool InstallSettingsMenu(rex::ui::IUISystem& ui, rex::hid::IInputSystem* input,
                         SettingsMenuOptions options = {});
// Call before the UI system goes.
void UninstallSettingsMenu();

// Shows or hides the menu. Any thread.
void ShowSettingsMenu(bool show);
// Writes every setting to the config file (app.config_file). Returns an empty string, or what
// went wrong. Any thread.
std::string SaveSettings();
// Ends the game as the Exit tab does (before_leaving, then the SDK's shutdown). Any thread.
void ExitGame();
// Restarts the game as the sheet's Restart now does (before_leaving, then the SDK starts it again
// with the same command line once it has stopped). Any thread.
void RestartGame();
// Whether the controller was used last (not the keyboard or mouse), and its kind of buttons.
bool PadInUse();
PadStyle PadInUseStyle();

}  // namespace dock::rex13
