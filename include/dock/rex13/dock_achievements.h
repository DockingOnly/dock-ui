// Dock UI achievements for games on ReXGlue SDK 0.13: the achievements panel on F7 (in place of
// the SDK's own list), unlock toasts with their icons (in place of the SDK's toast), and the list
// and icons written where Dock UI's launcher reads them. Link dock_ui_rex13. dock::rex13::App
// does all of this for you.
//
//   dock::rex13::InstallAchievements(ui);           // OnInit, once the UI system exists
//   dock::rex13::AttachAchievements(title);         // OnTitleLaunch, after TitleApp's
//   dock::rex13::DetachAchievements();              // OnStop, before TitleApp::OnStop
//   dock::rex13::UninstallAchievements();           // OnShutdown, before the UI system goes
//
// The list is the title's own (the SDK reads it from the XEX's XDBF at load, merged with an
// achievements.toml from `rexglue init achievements` when there is one); the icons are the XDBF's
// PNGs, or the files that toml names.
//
// Needs SDK patch 0027 (NHL Legacy's patches/rexglue-sdk-0.13): it lets a program's overlay take
// the SDK's "achievements" name and key (ui.bind.achievements), and adds ui.achievement_toast,
// which TurnOffSdkUnlockToast sets off. Without it the SDK keeps its own list and toast, and this
// logs why.
//
// The panel works with the controller (read through SDL or XInput, never the SDK), the keyboard
// and the mouse: LB / RB switch tabs, the stick or D-pad scroll, B or Back closes. While it is open
// the game gets no input and is told a system screen is up (XN_SYS_UI), as on a console.
//
// For the launcher (Dock.Wpf's AchievementStore): <app.user_root>/achievements/<title id>.list.json
// and icons/<image id>.png beside it, rewritten at each launch; the SDK keeps the unlocks in
// <title id>.toml in the same folder.

#pragma once

#include <string>
#include <string_view>

#include <rex/input_keys.h>

namespace rex::kernel {
class TitleRuntime;
}  // namespace rex::kernel
namespace rex::ui {
class IUISystem;
}  // namespace rex::ui

namespace dock::rex13 {

struct AchievementsOptions {
  // The SDK's achievements overlay, whose name and key the panel takes over.
  std::string_view overlay_name = "achievements";
  rex::KeyChord default_key = {rex::VirtualKey::kF7, rex::KeyModifiers::kNone};
  // Both sticks pressed in (L3 and R3) and held for a second open the panel, and close it again,
  // on any controller.
  bool pad_chord = true;
  // Unlock toasts (dock::rex13::ShowUnlock). Off: the SDK's own toast stays.
  bool unlock_toasts = true;
  // Write the list and icons for the launcher at each launch.
  bool write_for_launcher = true;
  // Test steps, separated by ';': 'wait <s>', 'open', 'close', 'next' / 'prev' (tabs), 'down' /
  // 'up' (a row), 'unlock <id>' (as if the game unlocked it: the toast shows; nothing is saved).
  std::string script;
  // Logged as "<log_name>: achievements: ...".
  std::string log_name = "dock-ui";
};

// The ui.achievement_toast setting off at the title layer, so the SDK makes no unlock toast. Call
// from OnConfigure (the setting is read once, when the title attaches). False on an SDK without
// patch 0027.
bool TurnOffSdkUnlockToast();

// Call once on the UI thread after the UI system exists (OnInit). False if the SDK refused the
// overlay (an SDK without patch 0027 keeps its own).
bool InstallAchievements(rex::ui::IUISystem& ui, AchievementsOptions options = {});
// The title's list and unlocks, once it has loaded (OnTitleLaunch, on the UI thread).
void AttachAchievements(rex::kernel::TitleRuntime& title);
// Before the title unloads (OnStop, before TitleApp::OnStop).
void DetachAchievements();
// Before the UI system goes (OnShutdown).
void UninstallAchievements();

// Opens or closes the panel (a menu row). `pad_hints`: opened with the controller, so the footer
// starts with its buttons. Any thread.
void ShowAchievements(bool show, bool pad_hints = false);
void ToggleAchievements();
// True from the moment the panel opens until it is closed (its fade still running is closed).
// Any thread.
bool AchievementsPanelOpen();
// The panel is installed (InstallAchievements took the overlay). UI thread.
bool AchievementsInstalled();

}  // namespace dock::rex13
