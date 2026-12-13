// Dock UI performance overlay (counter and window) for ReX games. Internal to the ReX layer:
// dock::App drives it.

#pragma once

#include <functional>
#include <string>

#include <dock/dock_debug_window.h>

namespace rex::ui {
class ImGuiDrawer;
class ImmediateDrawer;
}  // namespace rex::ui

namespace dock {

// Call once on the UI thread when the drawers exist. `key` names the key bound to it now, for
// the footer. Shows what the performance_overlay setting says (0 off, 1 counter, 2 window).
void SetupPerformanceOverlay(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                             std::function<void(std::function<void()>)> ui_thread,
                             DebugWindowOptions options, std::function<std::string()> key);
// What the key does: off -> counter -> window -> off. UI thread.
void CyclePerformanceOverlay();
void SetPerformanceOverlay(DebugMode mode);
bool PerformanceOverlayOpen();
// Call before the drawers go.
void ShutdownPerformanceOverlay();

}  // namespace dock
