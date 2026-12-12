// Dock UI achievements panel: a centred card over a dimmed game, with the game's name, a
// progress ring, gamerscore, All / Unlocked / Locked tabs and one row per achievement (icon,
// name, description, points, the day it was earned). Return it from
// ReXApp::CreateAchievementsOverlay (dock::App does this for you).
//
// It works with a controller as well as the mouse and keyboard: LB / RB or the D-pad switch
// tabs, the sticks or the D-pad scroll, B or Back closes. While it is open the game is told a
// system screen is up (XN_SYS_UI), as a console would, so most games stop reacting to the pad.
// A game that still reacts can hide the pad from itself while AchievementsPanelOpen() is true.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include <rex/system/achievement_store.h>
#include <rex/ui/imgui_dialog.h>

namespace rex {
class Runtime;
namespace system {
class AchievementManager;
}  // namespace system
namespace ui {
class AchievementIconCache;
class ImmediateDrawer;
}  // namespace ui
}  // namespace rex

namespace dock {

// True from the moment a panel opens until it closes. Safe from any thread.
bool AchievementsPanelOpen();

class AchievementsPanel final : public rex::ui::ImGuiDialog {
 public:
  // `close` asks the owner to remove the panel (the close button and a click outside it);
  // `close_key` names the key that toggles it, for the hint at the bottom.
  AchievementsPanel(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                    rex::Runtime* runtime, rex::system::AchievementManager* achievements,
                    std::function<void()> close, std::string close_key);
  ~AchievementsPanel() override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  // Reads every connected controller; returns the scroll for this frame, in pixels.
  float PollController(float dt);

  rex::Runtime* runtime_;
  rex::system::AchievementManager* achievements_;
  rex::ui::ImmediateDrawer* immediate_;
  std::unique_ptr<rex::ui::AchievementIconCache> icons_;
  std::function<void()> close_;
  std::string close_key_;
  float opened_ = -1.0f;  // seconds, for the opening animation
  int tab_ = 0;           // 0 all, 1 unlocked, 2 locked
  int list_tab_ = 0;      // the tab the list was last scrolled for
  float tab_x_ = -1.0f;   // the selection underline, eased between tabs
  float tab_w_ = 0.0f;
  // Controller: buttons seen last frame (all held at open, so a held B can't close it at
  // once), when a held D-pad direction repeats, and whether the pad was used last (the footer
  // then shows pad buttons instead of the key).
  uint16_t pad_last_ = 0xFFFF;
  float pad_repeat_at_ = 0.0f;
  float scroll_pending_ = 0.0f;  // D-pad steps still to glide through
  float last_frame_ = -1.0f;
  bool pad_hints_ = false;
  bool close_requested_ = false;
  bool closing_ = false;
};

}  // namespace dock
