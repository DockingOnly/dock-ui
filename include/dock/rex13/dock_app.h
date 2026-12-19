// Dock UI for games on ReXGlue SDK 0.13 in one step: derive the game's app from dock::rex13::App
// instead of rex::app::TitleApp, and pass the theme. Link dock_ui_rex13.
//
//   class MyGameApp : public dock::rex13::App {
//    public:
//     MyGameApp()
//         : App("mygame", kPPCImageConfig,
//               {.product = "My Game", .accent = ImVec4(1.0f, 0.42f, 0.24f, 1.0f)},
//               {.ready = [] { return mygame::FirstFrameDrawn(); }}) {}
//   };
//   REX_TITLE_APP(MyGameApp)
//
// That gives the game Dock UI's theme (the launcher's accent when it saved one, dock-theme.ini)
// and fonts, toasts (dock::rex13::ShowNotice from anywhere), the achievements panel (F7, with
// controller support) and unlock toasts in place of the SDK's, the performance overlay when asked
// for, and a clean shutdown.
//
// dock::rex13::App overrides the hooks below. A game that overrides one too calls this class's
// version where it would call TitleApp's: first thing in OnConfigure, OnInit and OnTitleLaunch;
// in OnStop and OnShutdown after its own clean-up, as TitleApp's would be.
//
// The achievements panel and the toast swap need SDK patch 0027 (in NHL Legacy's
// patches/rexglue-sdk-0.13); without it the SDK keeps its own and the log says so.

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>

#include <rex/app/title_app.h>

#include <dock/dock_ui.h>
#include <dock/rex13/dock_achievements.h>
#include <dock/rex13/dock_performance.h>
#include <dock/rex13/dock_toasts.h>

namespace dock::rex13 {

struct AppOptions {
  // Whether the game has drawn its first frame. Toasts wait for it, so none is spent on a black
  // window. Leave empty to show toasts at once.
  std::function<bool()> ready;
  // Whether toasts show at all (off in test runs, say). Leave empty for always.
  std::function<bool()> toasts_enabled;
  // The achievements panel and unlock toasts, in place of the SDK's.
  bool achievements = true;
  AchievementsOptions achievements_options;
  // The performance overlay (F9 by default: a frame counter, a window, off). Left out, the game
  // installs its own or none.
  std::optional<PerformanceOverlayOptions> performance;
  // A fonts folder the game ships (dock::SetFontDirectory), searched before the system's.
  std::filesystem::path font_dir;
};

class App : public rex::app::TitleApp {
 protected:
  App(std::string_view name, const rex::ppc::PPCImage& image, Theme theme,
      AppOptions options = {});

  // --- Hooks Dock UI uses ----------------------------------------------------------------------

  // Turns the SDK's unlock toast off (the panel's toasts replace it).
  [[nodiscard]] rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override;
  // The theme, the fonts, toasts, the achievements panel and the performance overlay.
  [[nodiscard]] rex::Result<void> OnInit() override;
  // The title's achievements: the panel's list, unlock toasts and the launcher's copy.
  [[nodiscard]] rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override;
  // Lets go of the title's achievements, then TitleApp::OnStop.
  void OnStop() override;
  // Closes the panel and drops the toasts and the overlay before the SDK's drawers go, then
  // TitleApp::OnShutdown.
  void OnShutdown() override;

  // --- Helpers for the game ------------------------------------------------------------------

  // Whether the UI is up (not headless). The pieces above are only installed when it is.
  bool HasDockUi() const { return installed_; }
  // Starts the game again with the same command line (settings save as they change). Any thread.
  void RestartGame();
  // Ends the game as closing the window does. Any thread.
  void ExitGame();
  // Changes the theme (an accent per game mode, say). UI thread.
  void SetDockTheme(Theme theme);
  const Theme& dock_theme() const { return theme_; }
  // The options, for a game to fill in from its settings before App::OnInit reads them (its test
  // steps, say: settings aren't loaded yet when the app is made).
  AppOptions& dock_options() { return options_; }

 private:
  Theme theme_;
  AppOptions options_;
  bool installed_ = false;
  bool achievements_ = false;
};

}  // namespace dock::rex13
