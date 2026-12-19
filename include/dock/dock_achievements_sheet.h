// Dock UI achievements sheet, the part every host shares: a centred glass sheet over a dimmed
// game with the game's name, a progress ring, gamerscore, All / Unlocked / Locked tabs and one
// row per achievement (icon, name, description, points, the day it was earned).
//
// It knows nothing about any SDK: the host hands it the list (with icon textures it made) and
// its controller, as for the settings sheet. SDK 0.13's panel (rex13/dock_achievements.h) is
// built on it. Sizes are Dock UI units (pixels at 1080p) times the sheet's scale.
//
//   dock::AchievementsSheet sheet({.list = [] { return ReadList(); }, .close_key = "F7",
//                                  .on_close = [] { HidePanel(); }});
//   sheet.Open();
//   // every frame while it shows:
//   sheet.SetPad(ReadPad());
//   if (!sheet.Draw(io)) { /* it has faded out */ }
//
// Controller: LB / RB (or the D-pad's left and right) switch tabs, the left stick or the D-pad
// scroll, B or Back closes. Keyboard: Tab / arrows / Page Up and Down, Esc. Mouse: tabs, wheel,
// the close button, a click outside.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

#include <dock/dock_settings.h>
#include <dock/dock_ui.h>

namespace dock {

struct AchievementItem {
  uint32_t id = 0;
  std::string label;
  // Shown once unlocked, and before that unless locked_description is set.
  std::string description;
  std::string locked_description;
  uint32_t gamerscore = 0;
  bool unlocked = false;
  // When it was earned, as a Windows FILETIME (100 ns since 1601); 0 for unknown.
  uint64_t unlock_time = 0;
  // The icon, made by the host; 0 for none (a plain well shows).
  IconTexture icon{};
};

struct AchievementsSheetOptions {
  // The list, in the order shown. Read at the first Draw after Open or Refresh (inside the frame,
  // so it may make icon textures). UI thread.
  std::function<std::vector<AchievementItem>()> list;
  // The key that toggles the panel, for the footer ("F7"); empty: "Close" alone.
  std::string close_key;
  // Called once when the player closes it (B, Esc, the close button, a click outside), as the
  // fade starts. The host hides its overlay when Draw returns false.
  std::function<void()> on_close;
  // Pixels per unit. 0: the window's height over 1080 (at least 0.9, shrunk to fit).
  float scale = 0.0f;
  bool dim = true;
};

class AchievementsSheet {
 public:
  explicit AchievementsSheet(AchievementsSheetOptions options = {});
  ~AchievementsSheet();
  AchievementsSheet(const AchievementsSheet&) = delete;
  AchievementsSheet& operator=(const AchievementsSheet&) = delete;

  // Reads the list and plays the opening animation on the All tab.
  void Open();
  // Plays the closing fade; Draw returns false once it ends. Calls options.on_close.
  void Close();
  bool closing() const;
  // Reads the list again (an unlock while it shows).
  void Refresh();

  // Draws the sheet into the current ImGui frame. Returns false once it has closed and faded.
  bool Draw(ImGuiIO& io);

  // The host's controller this frame. Buttons held when the sheet opened act only once let go.
  void SetPad(const PadState& pad);
  // Footer hints for the controller (true) or the keyboard, until the next input.
  void SetPadHints(bool pad);
  // A press from a script, as if from a controller: kUp / kDown scroll a row, kPrevSection /
  // kNextSection switch tabs, kClose closes.
  void Send(SheetInput input);

 private:
  struct State;
  std::unique_ptr<State> s_;
};

}  // namespace dock
