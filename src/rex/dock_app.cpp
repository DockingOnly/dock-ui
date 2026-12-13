// Dock UI for ReX games in one step. See dock_app.h.

#include <dock/dock_app.h>

#include <string>
#include <utility>

#include <rex/cvar.h>
#include <rex/input/input_system.h>
#include <rex/runtime.h>
#include <rex/system/achievement_manager.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_notification.h>
#include <rex/ui/ui_event.h>

#include <dock/dock_achievements.h>
#include <dock/dock_perf.h>
#include <dock/dock_toasts.h>

#include "dock_performance.h"

namespace dock {

App::App(rex::ui::WindowedAppContext& ctx, std::string_view name, rex::PPCImageInfo ppc_info,
         Theme theme, AppOptions options, std::string_view usage)
    : rex::ReXApp(ctx, name, ppc_info, usage),
      theme_(std::move(theme)),
      options_(std::move(options)) {
  SetTheme(theme_);
}

void App::OnPostSetup() {
  SetupToasts(
      imgui_drawer(), immediate_drawer(), runtime(),
      [this](std::function<void()> work) { RunOnUiThread(std::move(work)); }, options_.ready);
  // The runtime stops reading controllers while the mouse is over one of its overlays. Keep
  // reading them while the panel is open, so the pad works wherever the mouse rests (the game
  // is told a system screen is up meanwhile, see dock_achievements.h).
  //
  // The drivers ask this each time the game reads a controller, so it also marks the input
  // reads the performance window measures latency from.
  if (auto* input = static_cast<rex::input::InputSystem*>(runtime()->input_system());
      input && imgui_drawer()) {
    input->SetActiveCallback([this] {
      perf::InputRead();
      return AchievementsPanelOpen() || !imgui_drawer()->GetIO().WantCaptureMouse;
    });
  }

  if (options_.performance_window && imgui_drawer()) {
    const std::string key =
        options_.performance.toggle_key.empty() ? "F9" : options_.performance.toggle_key;
    SetupPerformanceOverlay(
        imgui_drawer(), immediate_drawer(),
        [this](std::function<void()> work) { RunOnUiThread(std::move(work)); },
        options_.performance, [] { return rex::cvar::GetFlagByName("bind_performance"); });
    rex::ui::RegisterBind("bind_performance", key,
                          "Cycle the performance overlay: frame counter, then the window with "
                          "frame times and latency, then off",
                          [] { CyclePerformanceOverlay(); });
  }
  // The SDK's F3 overlay shows the same frame rate, unless the game gives it its own.
  SetGuestFrameStats([] {
    const perf::Snapshot s = perf::Read(60);
    return rex::ui::FrameStats{.frame_time_ms = s.frame_ms_avg, .fps = s.fps, .frame_count = s.frames};
  });
}

void App::OnPreLaunchModule() {
  if (options_.achievement_toasts) {
    achievements().RegisterNotificationCallback(
        [](const rex::system::AchievementEvent& event) { ShowAchievement(event.achievement); });
  }
}

void App::OnConfigureFonts(ImFontAtlas* atlas) {
  SetTheme(theme_);
  if (!options_.font_dir.empty()) {
    SetFontDirectory(options_.font_dir);
  }
  AddFonts(atlas);
}

void App::OnShutdown() {
  ShutdownPerformanceOverlay();
  ShutdownAchievementsPanel();
  ShutdownToasts();
}

std::unique_ptr<rex::ui::ImGuiDialog> App::CreateAchievementsOverlay() {
  if (!options_.achievements_panel) {
    return rex::ReXApp::CreateAchievementsOverlay();
  }
  if (!runtime() || !runtime()->kernel_state() || !imgui_drawer() || !immediate_drawer()) {
    return nullptr;
  }
  return std::make_unique<AchievementsPanel>(imgui_drawer(), immediate_drawer(), runtime(),
                                             &achievements(), [this] { ToggleAchievements(); },
                                             rex::cvar::GetFlagByName("bind_achievements"));
}

std::unique_ptr<rex::ui::AchievementNotificationDialog> App::CreateAchievementNotificationDialog() {
  // Dock UI draws unlocks (OnPreLaunchModule). The SDK's dialog would also stay attached, and
  // the UI layer drawn, all game long.
  if (!options_.achievement_toasts) {
    return rex::ReXApp::CreateAchievementNotificationDialog();
  }
  return nullptr;
}

// The SDK owns the achievements overlay and toggles it with its hotkey, so opening or closing
// it from elsewhere presses that key (on the UI thread's next turn).
void App::ToggleAchievements() {
  RunOnUiThread([] {
    rex::ui::KeyEvent press(nullptr,
                            rex::ui::ParseVirtualKey(rex::cvar::GetFlagByName("bind_achievements")),
                            0, false, false, false, false, false);
    rex::ui::ProcessKeyEvent(press);
  });
}

void App::CyclePerformance() {
  RunOnUiThread([] { CyclePerformanceOverlay(); });
}

void App::SetPerformance(DebugMode mode) {
  RunOnUiThread([mode] { SetPerformanceOverlay(mode); });
}

void App::RunOnUiThread(std::function<void()> work) {
  app_context().CallInUIThreadDeferred(std::move(work));
}

void App::SetDockTheme(Theme theme) {
  theme_ = std::move(theme);
  SetTheme(theme_);
}

}  // namespace dock
