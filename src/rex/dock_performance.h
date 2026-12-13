// Dock UI performance window for ReX games (internal to the ReX layer; dock::App drives it).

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
// the footer.
void SetupPerformanceWindow(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                            std::function<void(std::function<void()>)> ui_thread,
                            DebugWindowOptions options, std::function<std::string()> key);
// Shows or hides it. UI thread.
void TogglePerformanceWindow();
bool PerformanceWindowOpen();
// Call before the drawers go.
void ShutdownPerformanceWindow();

}  // namespace dock
