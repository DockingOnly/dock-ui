// Dock UI toasts: short cards at the top centre of the window, stacked (up to three at a time,
// the rest wait), sliding in and fading out, with a thin bar along the bottom that runs down
// as the toast's time passes. Achievement unlocks get the reward colour, their icon and a
// sweep of light; notices get the game's accent.
//
// The ImGui dialog behind them only exists while a toast is up, so the presenter doesn't
// draw an empty UI layer every frame.

#pragma once

#include <functional>
#include <string>

#include <rex/system/achievement_store.h>

#include <dock/dock_toast_stack.h>

namespace rex {
class Runtime;
namespace ui {
class ImGuiDrawer;
class ImmediateDrawer;
}  // namespace ui
}  // namespace rex

namespace dock {

// dock::Notice is in dock_toast_stack.h, shared with SDK 0.13's toasts.

// Call once on the UI thread when the drawers and the runtime exist (ReXApp::OnPostSetup).
// `ui_thread` runs work on the UI thread later. `ready` says whether the game has shown its
// first frame: until then toasts wait, so none is spent on a black window.
void SetupToasts(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                 rex::Runtime* runtime, std::function<void(std::function<void()>)> ui_thread,
                 std::function<bool()> ready = nullptr);

// Drops the toasts and their icon textures; call before the drawers go (ReXApp::OnShutdown).
void ShutdownToasts();

// Both are safe from any thread.
void ShowNotice(Notice notice);
void ShowAchievement(const rex::system::AchievementInfo& achievement);

}  // namespace dock
