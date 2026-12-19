// Dock UI settings sheet: the in-game PC settings menu every recomp shares.
//
// A game describes its settings as rows (a label, a few values in plain words, a line of help)
// and the sheet does the rest: one glass sheet with a tab per section, a row per setting, the
// focused row's help under the list, and a footer with key hints and Restore defaults. Mouse,
// keyboard and controller drive it the same way: up and down pick a row, left and right change
// it, LB / RB (Tab) switch section, A (Enter) presses, B (Esc) closes.
//
// The sheet knows nothing about any SDK: a row reads and writes its setting through the
// callbacks the game gives it. It needs only ImGui and Dock UI's core, so it works on any host:
// the ReX layer's SDK, ReXGlue SDK 0.13 overlays (NHL Legacy, where this started), or anything
// else that draws ImGui.
//
//   dock::SettingsSheet sheet({.restore_defaults = ..., .on_close = [] { HideMenu(); }});
//   sheet.SetRows(BuildRows());
//   sheet.Open();
//   // every frame while it shows:
//   sheet.SetPad(ReadPad());  // optional: the host's controller, when ImGui has none
//   if (!sheet.Draw(io)) { /* it has faded out */ }
//
// Style: docs/STYLE.md, "Settings sheet".

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

namespace dock {

struct PadState;

// How a key row's listening for a new key ended, so far.
enum class ListenResult { kWaiting, kBound, kCanceled };

// What a key row (SettingRow::keys) does when the player asks to change it. The host knows how
// to read the next key (an SDK's key capture, or ImGui's keys); the sheet only asks.
struct KeyListen {
  // Starts listening for the next key.
  std::function<void()> begin;
  // Every frame while listening, with the host's controller (SettingsSheet::SetPad). kWaiting
  // until a key was taken (kBound) or the player gave up (kCanceled); `message`, if set, shows in
  // the footer ("Space moved here from Jump"). B on the controller cancels without asking.
  std::function<ListenResult(const PadState& pad, std::string* message)> poll;
  // Listening stopped, however it ended: poll's answer, the sheet closing, B on the controller.
  std::function<void()> end;
  // Delete or Backspace on the focused row: unbinds every key of it. Returns an empty string,
  // or what went wrong. Null: they do nothing.
  std::function<std::string()> clear;
};

// One setting, in the player's words.
struct SettingRow {
  // The tab it sits under. Sections show in the order their first row comes.
  std::string section;
  std::string label;
  // One or two sentences, shown under the list while the row has focus.
  std::string help;

  // A choice row: its values in order, the one in effect, and how to pick one.
  std::vector<std::string> choices;
  // The index of the value in effect, or -1 when none of them is (shown as "Custom").
  std::function<int()> current;
  // Applies a value (and saves it). Returns an empty string, or what went wrong, which the
  // sheet shows in its footer.
  std::function<std::string(int)> choose;

  // A button row (no choices): the button's text ("Open", "Show / hide") and what it does.
  std::string button;
  std::function<void()> press;

  // A key row (no choices, no button): "press a key to bind". It shows the keys bound now as
  // key caps ("Space", "LMB", "pad:A"; dock::DrawKeyCap's names), the first being the one A or
  // Enter replaces, and "None" when there are none. A / Enter / a click listen for a new key
  // (`listen`); Esc or B gives up.
  std::function<std::vector<std::string>()> keys;
  KeyListen listen;

  // The value takes effect when the game next starts: the row is marked "Next start", and
  // "Restart to apply" once its value differs from the one the game started with (and, with
  // SettingsSheetOptions::restart, the sheet offers to restart).
  bool next_start = false;
  // With next_start: whether going from the value the game started with to this one waits for
  // the next start, as indexes into choices (null: every change does). For a row only some of
  // whose changes need a restart (a frame rate that sets the display's rate at launch only when
  // it crosses 144). Such a row isn't marked "Next start" while nothing waits.
  std::function<bool(int launch, int now)> restart_if;
  // A change that can leave the screen black or unreadable (window mode, display, resolution):
  // the sheet asks "Keep this setting?" and puts the old value back after 15 s, on B / Esc, or
  // if the sheet closes first, as Windows does with its own display settings.
  bool confirm = false;
  // True while something above the sheet holds the value (the command line): the row shows its
  // value, dimmed and marked "Set at launch", and can't be changed.
  std::function<bool()> locked;
};

// A row made of an SDK's settings, for the ReX layers' settings menus (dock_settings_menu.h on
// the ReX layer's SDK, rex13/dock_settings_menu.h on ReXGlue SDK 0.13), which turn it into a
// SettingRow. Written as NHL Legacy's menu writes its rows.
//
// One value of the row: what it shows, the settings it sets (by name: a cvar such as
// "fullscreen", or an SDK 0.13 setting such as "ui.fullscreen") and their values as text, and a
// step to run once they are set (on the UI thread). Numbers compare as numbers, so 1.0 and 1 are
// the same.
struct SdkChoice {
  std::string label;
  std::vector<std::pair<std::string, std::string>> sets;  // setting, value
  std::function<void()> then = nullptr;
};

// The value whose every setting matches shows, else "Custom".
struct SdkSetting {
  std::string section;
  std::string label;
  std::string help;
  std::vector<SdkChoice> choices;
  // Applied when the game next starts, beyond what the SDK says of its settings.
  bool next_start = false;
  // Can leave the screen unusable (window mode, display): kept only if the player says so.
  bool confirm = false;
  // With next start: which changes (launch value -> now, as choice indexes) wait for the next
  // start; null: all of them (SettingRow::restart_if).
  std::function<bool(int launch, int now)> restart_if = nullptr;
  // A game's row: placed right after the row with this label in its section (the last row of a
  // run placed after the same label comes last). Empty: at the end of its section. A game's row
  // with the same section and label as one of the SDK's takes that row's place instead.
  std::string after;
};

// A controller as the host reads it, for hosts that don't give ImGui the pads (ReXGlue SDK
// 0.13 hides them from ImGui while an overlay shows). Buttons use XInput's bits.
struct PadState {
  bool connected = false;
  uint16_t buttons = 0;
  int16_t left_x = 0, left_y = 0;

  static constexpr uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008;
  static constexpr uint16_t kStart = 0x0010, kBack = 0x0020;
  static constexpr uint16_t kLB = 0x0100, kRB = 0x0200;
  static constexpr uint16_t kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000;
};

// What a key press means to the sheet. Send() takes these, for scripted tests.
// kRestart: restart now while changes wait for the next start (X on a controller, R on the
// keyboard); nothing otherwise.
enum class SheetInput { kUp, kDown, kLeft, kRight, kAccept, kClose, kPrevSection, kNextSection, kDefaults,
                        kRestart };

struct SettingsSheetOptions {
  std::string title = "Settings";
  std::string subtitle = "Changes apply and are saved as you make them.";
  // Puts every row back to its default. Null: no Restore defaults button and no Y.
  // Returns an empty string, or what went wrong. The sheet asks for a second press first.
  std::function<std::string()> restore_defaults;
  // Called when the player closes the sheet (B, Esc, the close button, a click outside, Back and
  // Start together), as the fade-out starts. The host hides its overlay when Draw returns false.
  std::function<void()> on_close;
  // Restarts the game. Set: a change that waits for the next start asks "Restart now?" in the
  // footer (A / Enter restarts, B / Esc leaves it for later), and the header's restart line
  // can be clicked. After "Later" or moving on, the footer keeps a Restart now button while
  // changes wait (X / R, or a click). Null: those changes are only marked, as before.
  std::function<void()> restart;
  // Extra keyboard hints after the sheet's own, as {key, text}: {"F4", "Every setting"}.
  std::vector<std::pair<std::string, std::string>> key_hints;
  // Width in Dock UI units (pixels at 1080p), and the most rows shown before the list scrolls.
  float width = 880.0f;
  int visible_rows = 8;
  // Pixels per unit. 0: the window's height over 1080 (at least 0.9, shrunk to fit), which
  // suits a host that hands ImGui the window's real pixels and one whose drawer scales alike.
  float scale = 0.0f;
  // Dim the game behind the sheet.
  bool dim = true;
  // Back and Start held together close it (the chord games use to open it). The chord that
  // opened the sheet must be let go first.
  bool pad_chord_closes = true;
};

class SettingsSheet {
 public:
  explicit SettingsSheet(SettingsSheetOptions options = {});
  ~SettingsSheet();
  SettingsSheet(const SettingsSheet&) = delete;
  SettingsSheet& operator=(const SettingsSheet&) = delete;

  // The rows, in order. Rows may be replaced while the sheet shows (a display was plugged in):
  // the section and row in focus stay where they were when they still exist.
  void SetRows(std::vector<SettingRow> rows);
  const std::vector<SettingRow>& rows() const;

  // Plays the opening animation from the first section (or `section`, by name).
  void Open(std::string_view section = {});
  // Plays the closing fade; Draw returns false once it ends. Calls options.on_close.
  void Close();
  bool closing() const;

  // Draws the sheet into the current ImGui frame. Returns false once it has closed and faded.
  bool Draw(ImGuiIO& io);

  // The host's controller this frame (see PadState). Not needed when ImGui has the pads.
  void SetPad(const PadState& pad);
  // Which hints the footer shows until the next input: the controller's (true) or the
  // keyboard's. For the host to call after Open with what the player used last, so a sheet
  // opened from the controller doesn't start with keyboard hints. Any later key, mouse move or
  // pad press switches them again. The controller's hints are drawn as that controller shows
  // them (dock_pad.h: ReportPad tells it which one the player is holding).
  void SetPadHints(bool pad);
  // A key press from a script, handled at the next Draw as if from a controller.
  void Send(SheetInput input);
  // Shows a line in the footer until the next change (a save that failed, say).
  void SetStatus(std::string text);

 private:
  struct State;
  std::unique_ptr<State> s_;
};

}  // namespace dock
