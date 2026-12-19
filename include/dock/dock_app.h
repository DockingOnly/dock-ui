// Dock UI for ReX games in one step: derive the game's app from dock::App instead of
// rex::ReXApp, and pass the theme.
//
//   class MyGameApp : public dock::App {
//    public:
//     static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
//       return std::unique_ptr<MyGameApp>(new MyGameApp(ctx));
//     }
//    private:
//     explicit MyGameApp(rex::ui::WindowedAppContext& ctx)
//         : dock::App(ctx, "mygame", PPCImageConfig,
//                     {.product = "My Game", .accent = ImVec4(1.0f, 0.42f, 0.24f, 1.0f)},
//                     {.ready = [] { return mygame::FirstFrameDrawn(); }}) {}
//   };
//
// That gives the game the Dock UI fonts, toasts (dock::ShowNotice from anywhere), achievement
// unlock toasts, the achievements panel (with controller support), the performance overlay
// (F9: a frame counter, then a window with frame times and latency) and clean shutdown.
// `.settings_menu = true` adds the settings menu (F1): the SDK's display, graphics, audio and
// controls settings in Dock UI's settings sheet, saved to the game's settings file
// (dock_settings_menu.h). Its "Next start" changes get a safe start: a launch that tries them and
// never reaches `ready` (it crashes, hangs or is closed first) hands the next launch the settings
// that last worked, with a toast saying so (dock_config_file.h).
//
// The performance overlay needs one line from the game: dock::perf::FrameSwapped() where it
// hands each frame to the GPU (its D3D swap hook). Input reads are counted for it here.
//
// dock::App overrides the hooks listed below. A game that overrides one of them too must call
// dock::App's version from its own, first thing:
//
//   void OnPostSetup() override {
//     dock::App::OnPostSetup();
//     ... the game's own setup ...
//   }
//
// One exception: a game that moves its settings file in OnConfigurePaths sets
// paths.config_path before it calls dock::App's version, which looks beside it for safe start.

#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

#include <rex/rex_app.h>

#include <dock/dock_debug_window.h>
#include <dock/dock_settings_menu.h>
#include <dock/dock_ui.h>

namespace dock {

struct AppOptions {
  // Whether the game has drawn its first frame. Toasts wait for it, so none is spent on a
  // black window. Leave empty to show toasts at once.
  std::function<bool()> ready;
  // The achievements panel, in place of the SDK's list (bind_achievements, F7 by default).
  bool achievements_panel = true;
  // Unlock toasts, in place of the SDK's toast dialog.
  bool achievement_toasts = true;
  // A fonts folder the game ships (dock::SetFontDirectory), searched before the system's.
  std::filesystem::path font_dir;
  // The performance overlay on bind_performance (F9 by default), which cycles a frame counter,
  // a window (frame time graph, pacing, input latency, frame gen) and off. The
  // performance_overlay setting picks what shows at launch. It reads dock::perf: dock_perf.h.
  bool performance_window = true;
  // Its corner, history, extra rows and so on. toggle_key is the bind's default key.
  DebugWindowOptions performance;
  // The settings menu on bind_settings_menu (F1 by default): the SDK's common settings in the
  // settings sheet, each change saved to the game's settings file at once.
  bool settings_menu = false;
  // The game's own settings for it, its key, and how the game restarts for "Next start" changes
  // and exits from the Exit tab (left empty: App::RestartGame on Windows, App::ExitGame).
  SettingsMenuOptions settings;
};

class App : public rex::ReXApp {
 protected:
  App(rex::ui::WindowedAppContext& ctx, std::string_view name, rex::PPCImageInfo ppc_info,
      Theme theme, AppOptions options = {}, std::string_view usage = "");

  // --- Hooks Dock UI uses (call these first if the game overrides them) --------------------

  // Toasts, the performance overlay's key, input reads for its latency, and keeping the
  // controller readable while the panel is open.
  void OnPostSetup() override;
  // Routes achievement unlocks to Dock UI toasts.
  void OnPreLaunchModule() override;
  // The theme and Dock UI's fonts (runs again when the UI scale changes).
  void OnConfigureFonts(ImFontAtlas* atlas) override;
  // Drops the toasts, the settings menu and the performance overlay before the drawers go.
  void OnShutdown() override;
  // Safe start: before the SDK reads the settings file, puts back the settings that last worked
  // if the last launch tried "Next start" changes and never reached `ready`.
  void OnConfigurePaths(rex::PathConfig& paths) override;
  // Notes the settings file, for the settings menu to save to.
  std::optional<rex::PathConfig> OnFinalizePaths(const rex::PathConfig& defaults,
                                                 std::function<void(rex::PathConfig)> resume)
      override;
  std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override;
  std::unique_ptr<rex::ui::AchievementNotificationDialog> CreateAchievementNotificationDialog()
      override;

  // --- Helpers for the game ----------------------------------------------------------------

  // Opens the achievements panel, or closes it if open (from a game menu item, say). Safe
  // from any thread.
  void ToggleAchievements();
  // Opens the settings menu, or closes it if open (needs AppOptions::settings_menu). Safe from
  // any thread.
  void ToggleSettings();
  // Starts the game again with the same command line and ends this run, as closing the window
  // does (settings are saved as they change). The new run waits for this one to end before it
  // starts. Windows only; elsewhere it does nothing. Safe from any thread.
  void RestartGame();
  // Ends the game as closing the window does. Safe from any thread.
  void ExitGame();
  // The performance overlay: what its key does (counter, window, off), or a mode of its own.
  // Safe from any thread.
  void CyclePerformance();
  void SetPerformance(DebugMode mode);
  // Runs `work` on the UI thread on its next turn. Safe from any thread.
  void RunOnUiThread(std::function<void()> work);
  // Changes the theme (an accent per game mode, say). Call on the UI thread.
  void SetDockTheme(Theme theme);
  const Theme& dock_theme() const { return theme_; }

 private:
  Theme theme_;
  AppOptions options_;
  std::filesystem::path config_path_;

  [[noreturn]] void EndThisRun();
};

}  // namespace dock
