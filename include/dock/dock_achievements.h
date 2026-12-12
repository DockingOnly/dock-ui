// Dock UI achievements panel: a centred card over a dimmed game, with the game's name, a
// progress ring, gamerscore, All / Unlocked / Locked tabs and one row per achievement (icon,
// name, description, points, the day it was earned). Return it from
// ReXApp::CreateAchievementsOverlay (dock::App does this for you).
//
// It works with a controller as well as the mouse and keyboard: LB / RB or the D-pad switch
// tabs, the sticks or the D-pad scroll, B or Back closes. While it is open the game is told a
// system screen is up (XN_SYS_UI), as a console would, so most games stop reacting to the pad.
// A game that still reacts can hide the pad from itself while AchievementsPanelOpen() is true.
//
// Closing it plays a short fade, however it closes (its key, the close button, B, a click
// outside): the SDK deletes the dialog at once, so the panel is drawn by a sheet that outlives
// it by that fade.

#pragma once

#include <functional>
#include <string>

#include <rex/system/achievement_store.h>
#include <rex/ui/imgui_dialog.h>

namespace rex {
class Runtime;
namespace system {
class AchievementManager;
}  // namespace system
namespace ui {
class ImmediateDrawer;
}  // namespace ui
}  // namespace rex

namespace dock {

// True from the moment a panel opens until it is closed (false again as its closing fade
// starts). Safe from any thread.
bool AchievementsPanelOpen();

// From here on a panel that closes goes at once, without its fade, and one still fading goes
// now. Call from ReXApp::OnShutdown, before the SDK drops its dialogs and drawers (dock::App
// does this for you).
void ShutdownAchievementsPanel();

class AchievementsPanel final : public rex::ui::ImGuiDialog {
 public:
  // `close` asks the owner to remove the panel (the close button and a click outside it);
  // `close_key` names the key that toggles it, for the hint at the bottom.
  AchievementsPanel(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                    rex::Runtime* runtime, rex::system::AchievementManager* achievements,
                    std::function<void()> close, std::string close_key);
  ~AchievementsPanel() override;

  // Draws the panel; it fades out on its own once this dialog is gone.
  class Sheet;

 private:
  Sheet* sheet_ = nullptr;
};

}  // namespace dock
