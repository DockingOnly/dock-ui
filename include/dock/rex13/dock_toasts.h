// Dock UI toasts for games on ReXGlue SDK 0.13 (IUISystem): the same cards as on SDK 0.10
// (dock_toast_stack.h), at the top centre of the window. Link dock_ui_rex13.
//
//   dock::rex13::InstallToasts(ui);                    // OnInit, once the UI system exists
//   dock::rex13::ShowNotice({.caption = "Screenshot saved", .text = "In the screenshots folder."});
//   dock::rex13::UninstallToasts();                    // before the UI system goes
//
// Unlocks: dock::rex13::InstallAchievements (dock_achievements.h) sends them here, with their
// icons, once the SDK's own unlock toast is off (ui.achievement_toast, SDK patch 0027 in NHL
// Legacy's patches/rexglue-sdk-0.13).

#pragma once

#include <functional>

#include <dock/dock_toast_stack.h>

namespace rex::ui {
class IUISystem;
}  // namespace rex::ui

namespace dock::rex13 {

struct ToastOptions {
  // Whether the game has shown its first frame: until then toasts wait, so none is spent on a
  // black window. Null: they show at once. UI thread.
  std::function<bool()> ready;
  // Whether toasts show at all (autoplay runs keep them quiet, so shots don't change). Read as
  // each toast arrives. Null: always.
  std::function<bool()> enabled;
};

// Call once on the UI thread after the UI system exists.
void InstallToasts(rex::ui::IUISystem& ui, ToastOptions options = {});
// Drops the toasts; call before the UI system goes.
void UninstallToasts();

// Any thread. Before InstallToasts, the notice waits for it.
void ShowNotice(Notice notice);
// An achievement unlock: the reward colour, its icon and a sweep of light. Any thread.
void ShowUnlock(Unlock unlock);
// Where an unlock's icon comes from (dock_achievements.cpp's icon cache). UI thread.
void SetUnlockIcons(std::function<IconTexture(const Unlock&)> icons);

}  // namespace dock::rex13
