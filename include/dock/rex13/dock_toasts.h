// Dock UI toasts for games on ReXGlue SDK 0.13 (IUISystem): the same cards as on SDK 0.10
// (dock_toast_stack.h), at the top centre of the window. Link dock_ui_rex13.
//
//   dock::rex13::InstallToasts(ui);                    // OnInit, once the UI system exists
//   dock::rex13::ShowNotice({.caption = "Screenshot saved", .text = "In the screenshots folder."});
//   dock::rex13::UninstallToasts();                    // before the UI system goes
//
// Notices only. Achievement unlocks keep the SDK's own toast on this SDK: it is always on, and
// the achievement icons are only decoded inside the SDK (see ROADMAP.md).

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
};

// Call once on the UI thread after the UI system exists.
void InstallToasts(rex::ui::IUISystem& ui, ToastOptions options = {});
// Drops the toasts; call before the UI system goes.
void UninstallToasts();

// Any thread. Before InstallToasts, the notice waits for it.
void ShowNotice(Notice notice);

}  // namespace dock::rex13
