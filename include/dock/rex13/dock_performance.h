// Dock UI performance overlay for games on ReXGlue SDK 0.13 (rex::app::TitleApp, IUISystem):
// the frame counter and performance window (dock::DebugWindow) on a key, F9 by default.
// Link dock_ui_rex13. Games on SDK 0.10 use <dock/dock_performance.h> (dock_ui_rex) instead.
//
//   dock::rex13::InstallPerformanceOverlay(ui, {
//       .initial = static_cast<dock::DebugMode>(settings.performance_overlay.Get()),
//       .on_change = [](dock::DebugMode mode) { /* keep it in the game's setting */ },
//   });
//   ...
//   dock::rex13::UninstallPerformanceOverlay();   // before the UI system goes
//
// plus dock::perf::FrameSwapped() in the game's swap hook (dock_perf.h). SDK 0.13 gives no call
// when the game reads its pads, so input latency shows only if the game calls
// dock::perf::InputRead() from its own pad-read hook.
//
// The key is the overlay setting ui.bind.<overlay_name> (ui.bind.performance), so players can
// rebind it like the SDK's own overlays. Each press cycles counter -> window -> details -> off.

#pragma once

#include <functional>
#include <string_view>

#include <rex/input_keys.h>

#include <dock/dock_debug_window.h>

namespace rex::ui {
class IUISystem;
}  // namespace rex::ui

namespace dock::rex13 {

struct PerformanceOverlayOptions {
  // The counter and window. Its toggle_key is replaced by the bound key's name.
  DebugWindowOptions window;
  // The overlay's name: its key is the setting ui.bind.<name>.
  std::string_view overlay_name = "performance";
  rex::KeyChord default_key = {rex::VirtualKey::kF9, rex::KeyModifiers::kNone};
  // What shows at start (the game's saved choice).
  DebugMode initial = DebugMode::kHidden;
  // Called on the UI thread whenever the mode changes, by the key or by SetPerformanceOverlay,
  // so the game can keep it in a setting and save it.
  std::function<void(DebugMode)> on_change;
};

// Call once, after the UI system exists (on any thread; the start mode is applied on the UI
// thread). False if the SDK refused the overlay, such as a name already taken.
bool InstallPerformanceOverlay(rex::ui::IUISystem& ui, PerformanceOverlayOptions options = {});
// Shows the counter, the window (details folded or open), or nothing (a menu row). UI thread.
void SetPerformanceOverlay(DebugMode mode);
// What the key does: off -> counter -> window -> details -> off. UI thread.
void CyclePerformanceOverlay();
DebugMode PerformanceOverlayMode();
// Whether InstallPerformanceOverlay ran (and Uninstall hasn't).
bool PerformanceOverlayInstalled();
// Call before the UI system goes.
void UninstallPerformanceOverlay();

}  // namespace dock::rex13
