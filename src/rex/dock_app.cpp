// Dock UI for ReX games in one step. See dock_app.h.

#include <dock/dock_app.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/input/device_assignment.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_notification.h>
#include <rex/ui/ui_event.h>

#include <dock/dock_achievements.h>
#include <dock/dock_config_file.h>
#include <dock/dock_input.h>
#include <dock/dock_perf.h>
#include <dock/dock_performance.h>
#include <dock/dock_settings_menu.h>
#include <dock/dock_toasts.h>

namespace dock {
namespace {

#ifdef _WIN32
// Set by App::RestartGame for the run it starts: the process to wait for.
constexpr wchar_t kRestartWaitVar[] = L"DOCK_RESTART_AFTER_PID";

// A run started by App::RestartGame waits for the last one to end first, so the two never hold
// the game's files at once.
void WaitForRestartedRun() {
  wchar_t text[32] = {};
  if (!GetEnvironmentVariableW(kRestartWaitVar, text, 32)) {
    return;
  }
  SetEnvironmentVariableW(kRestartWaitVar, nullptr);  // not for this run's own children
  const DWORD pid = wcstoul(text, nullptr, 10);
  if (HANDLE last = OpenProcess(SYNCHRONIZE, FALSE, pid)) {
    WaitForSingleObject(last, 15000);
    CloseHandle(last);
  }
}
#else
void WaitForRestartedRun() {}
#endif

// --- Safe start (dock_config_file.h) ---------------------------------------------------------

std::filesystem::path g_safe_start_config;  // set before the UI thread exists, then UI thread
SafeStartCheck g_safe_start;

// Watches for the game's first frame (AppOptions::ready) while this launch tries "Next start"
// settings, then hands the drop of the note to the UI thread's next turn. UI thread.
class SafeStartWatch final : public rex::ui::ImGuiDialog {
 public:
  SafeStartWatch(rex::ui::ImGuiDrawer* drawer, std::function<bool()> ready,
                 std::function<void()> got_going)
      : ImGuiDialog(drawer), ready_(std::move(ready)), got_going_(std::move(got_going)) {}

 protected:
  void OnDraw(ImGuiIO&) override {
    if (!fired_ && ready_()) {
      fired_ = true;
      got_going_();
    }
  }

 private:
  std::function<bool()> ready_;
  std::function<void()> got_going_;
  bool fired_ = false;
};

std::unique_ptr<SafeStartWatch> g_safe_start_watch;  // UI thread

void GotGoing() {
  if (!g_safe_start.trying) {
    return;
  }
  g_safe_start.trying = false;
  ConfirmSafeStart(g_safe_start_config);
  REXLOG_INFO("safe start: this launch got going; its \"Next start\" settings stay");
}

}  // namespace

App::App(rex::ui::WindowedAppContext& ctx, std::string_view name, rex::PPCImageInfo ppc_info,
         Theme theme, AppOptions options, std::string_view usage)
    : rex::ReXApp(ctx, name, ppc_info, usage),
      theme_(std::move(theme)),
      options_(std::move(options)) {
  WaitForRestartedRun();
  SetTheme(theme_);
}

void App::OnConfigurePaths(rex::PathConfig& paths) {
  rex::ReXApp::OnConfigurePaths(paths);
  g_safe_start_config = paths.config_path;
  g_safe_start = CheckSafeStart(paths.config_path);  // logged in OnPostSetup, once logging is up
}

void App::OnPostSetup() {
  SetupToasts(
      imgui_drawer(), immediate_drawer(), runtime(),
      [this](std::function<void()> work) { RunOnUiThread(std::move(work)); }, options_.ready);
  if (!g_safe_start.problem.empty()) {
    REXLOG_WARN("safe start: {}", g_safe_start.problem);
  }
  if (!g_safe_start.restored.empty()) {
    std::string keys;
    for (const std::string& key : g_safe_start.restored) {
      keys += (keys.empty() ? "" : ", ") + key;
    }
    REXLOG_WARN("safe start: the last launch tried \"Next start\" settings and never got going; "
                "put back: {}",
                keys);
    ShowNotice({.caption = "Settings put back",
                .text = "The last start didn't finish, so the settings marked Next start went "
                        "back to the ones that worked."});
  }
  if (g_safe_start.trying) {
    REXLOG_INFO("safe start: this launch tries \"Next start\" settings");
    if (options_.ready && imgui_drawer()) {
      g_safe_start_watch = std::make_unique<SafeStartWatch>(
          imgui_drawer(), options_.ready, [this] {
            RunOnUiThread([] {
              GotGoing();
              g_safe_start_watch.reset();
            });
          });
    }
  }
  // The runtime stops reading controllers while the mouse is over one of its overlays. Keep
  // reading them while the panel or the settings menu is open, so the pad works wherever the mouse rests (the game
  // is told a system screen is up meanwhile, see dock_achievements.h).
  //
  // The drivers ask this each time the game reads a controller, so it also marks the input
  // reads the performance window measures latency from, and looks for the controller pressed
  // last, whose buttons the prompts show (dock_input.h).
  if (auto* input = static_cast<rex::input::InputSystem*>(runtime()->input_system())) {
    input->SetDeviceAssignment(WatchPadAssignment(std::make_unique<rex::input::SlotAssignment>()));
    SetupPadWatch(input);
    if (imgui_drawer()) {
      input->SetActiveCallback([this] {
        if (!SettingsMenuReadingPads()) {
          OnInputRead();
        }
        return AchievementsPanelOpen() || SettingsMenuOpen() ||
               !imgui_drawer()->GetIO().WantCaptureMouse;
      });
    }
  }

  if (options_.performance_window && imgui_drawer()) {
    SetupPerformanceOverlay(
        imgui_drawer(), immediate_drawer(),
        [this](std::function<void()> work) { RunOnUiThread(std::move(work)); },
        options_.performance);
  }
  if (options_.settings_menu && imgui_drawer()) {
    SettingsMenuOptions settings = options_.settings;
#ifdef _WIN32
    if (!settings.restart) {
      settings.restart = [this] { RestartGame(); };
    }
#endif
    if (!settings.exit) {
      settings.exit = [this] { ExitGame(); };
    }
    SetupSettingsMenu(
        imgui_drawer(), immediate_drawer(), runtime(), config_path_,
        [this](std::function<void()> work) { RunOnUiThread(std::move(work)); },
        std::move(settings));
  }
  // The SDK's F3 overlay shows the same frame rate, unless the game gives it its own.
  SetGuestFrameStats([] {
    const perf::Snapshot s = perf::Read(60);
    return rex::ui::FrameStats{.frame_time_ms = s.frame_ms_avg, .fps = s.fps, .frame_count = s.frames};
  });
}

void App::OnPreLaunchModule() {
  // With no `ready` to wait for, getting this far (window, graphics, runtime) counts.
  if (!g_safe_start_watch) {
    GotGoing();
  }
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
  g_safe_start_watch.reset();
  ShutdownSettingsMenu();
  SetupPadWatch(nullptr);
  ShutdownPerformanceOverlay();
  ShutdownAchievementsPanel();
  ShutdownToasts();
}

std::optional<rex::PathConfig> App::OnFinalizePaths(const rex::PathConfig& defaults,
                                                    std::function<void(rex::PathConfig)> resume) {
  config_path_ = defaults.config_path;
  return rex::ReXApp::OnFinalizePaths(defaults, std::move(resume));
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

void App::ToggleSettings() {
  if (options_.settings_menu) {
    ToggleSettingsMenu();
  }
}

void App::RestartGame() {
#ifdef _WIN32
  // Later on the UI thread: the sheet asks for it while it draws.
  RunOnUiThread([this] {
    const std::wstring exe = rex::filesystem::GetExecutablePath().wstring();
    std::wstring command_line = GetCommandLineW();
    SetEnvironmentVariableW(kRestartWaitVar, std::to_wstring(GetCurrentProcessId()).c_str());
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    const bool started = CreateProcessW(exe.c_str(), command_line.data(), nullptr, nullptr, FALSE,
                                        0, nullptr, nullptr, &startup, &process);
    SetEnvironmentVariableW(kRestartWaitVar, nullptr);
    if (!started) {
      REXLOG_WARN("Restart: couldn't start {} (error {})", rex::filesystem::GetExecutablePath().string(),
                  GetLastError());
      ShowNotice({.caption = "Settings", .text = "Couldn't restart. Close the game and start it again."});
      return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    REXLOG_INFO("Restarting to apply settings");
    EndThisRun();
  });
#endif
}

void App::ExitGame() {
  RunOnUiThread([this] {
    REXLOG_INFO("Exit game");
    EndThisRun();
  });
}

// As closing the window does (ReXApp::OnClosing): end the title, flush the log, hard-exit. UI
// thread.
void App::EndThisRun() {
  if (runtime() && runtime()->kernel_state()) {
    runtime()->kernel_state()->TerminateTitle();
  }
  rex::FlushLogging();
  std::_Exit(0);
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
