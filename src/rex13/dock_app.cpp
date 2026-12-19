// dock::rex13::App. See <dock/rex13/dock_app.h>.

#include <dock/rex13/dock_app.h>

#include <utility>

#include <rex/app/app.h>
#include <rex/logging/log_category.h>
#include <rex/ui/ui_system.h>

namespace dock::rex13 {

App::App(std::string_view name, const rex::ppc::PPCImage& image, Theme theme, AppOptions options)
    : TitleApp(name, image), theme_(std::move(theme)), options_(std::move(options)) {}

rex::Result<void> App::OnConfigure(rex::SettingsRegistry& settings) {
  if (auto result = TitleApp::OnConfigure(settings); !result) {
    return result;
  }
  if (options_.achievements && options_.achievements_options.unlock_toasts &&
      !TurnOffSdkUnlockToast()) {
    REXLOG_INFO("dock-ui: the SDK has no ui.achievement_toast (SDK patch 0027), so it keeps its "
                "unlock toast");
  }
  return rex::Ok();
}

rex::Result<void> App::OnInit() {
  if (auto result = TitleApp::OnInit(); !result) {
    return result;
  }
  rex::ui::IUISystem* ui = FindUI();
  if (!ui || ui->IsHeadless()) return rex::Ok();
  installed_ = true;
  SetTheme(theme_);
  if (!options_.font_dir.empty()) SetFontDirectory(options_.font_dir);
  ui->PostTask([ui] { AddFonts(&ui->GetFonts()); });
  InstallToasts(*ui, {.ready = options_.ready, .enabled = options_.toasts_enabled});
  if (options_.achievements) {
    achievements_ = InstallAchievements(*ui, options_.achievements_options);
  }
  if (options_.performance) InstallPerformanceOverlay(*ui, *options_.performance);
  return rex::Ok();
}

rex::Result<void> App::OnTitleLaunch(rex::kernel::TitleRuntime& title) {
  if (auto result = TitleApp::OnTitleLaunch(title); !result) {
    return result;
  }
  if (achievements_) AttachAchievements(title);
  return rex::Ok();
}

void App::OnStop() {
  if (achievements_) DetachAchievements();
  TitleApp::OnStop();
}

void App::OnShutdown() {
  if (installed_) {
    if (achievements_) UninstallAchievements();
    if (options_.performance) UninstallPerformanceOverlay();
    UninstallToasts();
    achievements_ = false;
    installed_ = false;
  }
  TitleApp::OnShutdown();
}

void App::RestartGame() { rex::app::RequestRestart(); }

void App::ExitGame() { rex::app::RequestShutdown(0); }

void App::SetDockTheme(Theme theme) {
  theme_ = std::move(theme);
  SetTheme(theme_);
}

}  // namespace dock::rex13
