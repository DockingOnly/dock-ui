// Dock UI key rows for games on ReXGlue SDK 0.13: "press a key to bind" rows for the settings
// sheet (dock::SettingRow::keys), on the SDK's own key bindings and key capture. Link
// dock_ui_rex13.
//
//   for (dock::SettingRow& row : dock::rex13::KeyRows(input, {.save = [] { return Save(); }}))
//     rows.push_back(std::move(row));
//
// Two kinds:
//   - the keyboard as a controller (hid.keybind_*, used with hid.mnk_mode): a row per button and
//     stick direction. A new key replaces the first one bound; a key another button had moves
//     here (the footer says so). Delete unbinds the row.
//   - overlay keys (ui.bind.<overlay>): the settings menu, achievements, the performance overlay,
//     the SDK's own overlays. Keys only; a key another overlay row had moves here.
//
// Rows whose setting the command line holds show "Set at launch" and can't change. Changes go to
// the runtime layer and `save` writes the settings file.

#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <dock/dock_settings.h>

namespace rex::hid {
class IInputSystem;
}  // namespace rex::hid

namespace dock::rex13 {

struct OverlayKey {
  std::string overlay;  // its name: the setting is ui.bind.<overlay>
  std::string label;    // "Settings menu"
  std::string help;
};

struct KeyRowsOptions {
  // The tab the rows sit under.
  std::string section = "Keys";
  // The overlay keys, first (in this order). Overlays that don't exist are left out.
  std::vector<OverlayKey> overlay_keys;
  // The keyboard-as-controller rows, after them.
  bool controller_keys = true;
  // Writes the settings file after a change. Returns an empty string, or what went wrong.
  std::function<std::string()> save;
};

// Builds the rows (on the UI thread, each time the menu opens; they hold one key capture of the
// input system's, so they must not outlive it).
std::vector<SettingRow> KeyRows(rex::hid::IInputSystem& input, KeyRowsOptions options);
// The names of the settings the rows change, for the menu's Restore defaults.
std::vector<std::string> KeyRowSettings(const KeyRowsOptions& options);
// A key's name as a key cap shows it: "Semicolon" is ";", "Return" is "Enter", "Shift+Up" stays.
std::string KeyCapName(std::string_view binding_text);

}  // namespace dock::rex13
