// Dock UI performance overlay for ReX games: the frame counter and performance window
// (dock::DebugWindow) on a key, in an ImGui dialog that exists only while something shows.
//
// dock::App sets it up by itself. A game that wires Dock UI's pieces by hand (it can't change
// its base class) calls these from its own ReXApp hooks:
//
//   void OnPostSetup() override {
//     dock::SetupPerformanceOverlay(imgui_drawer(), immediate_drawer(),
//                                   [this](auto work) { app_context().CallInUIThreadDeferred(std::move(work)); });
//     // and in the input system's active callback, if it sets one: dock::perf::InputRead();
//   }
//   void OnShutdown() override { dock::ShutdownPerformanceOverlay(); ... }
//
// plus dock::perf::FrameSwapped() in its swap hook (dock_perf.h).

#pragma once

#include <functional>

#include <dock/dock_debug_window.h>

namespace rex::ui {
class ImGuiDrawer;
class ImmediateDrawer;
}  // namespace rex::ui

namespace dock {

// Call once on the UI thread when the drawers exist (ReXApp::OnPostSetup). Registers
// bind_performance (options.toggle_key, F9 by default), which cycles counter, window and off,
// and shows what the performance_overlay setting says (0 off, 1 counter, 2 window, 3 window with details).
// `ui_thread` runs work on the UI thread later.
void SetupPerformanceOverlay(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                             std::function<void(std::function<void()>)> ui_thread,
                             DebugWindowOptions options = {});
// What the key does: off -> counter -> window -> details -> off. UI thread.
void CyclePerformanceOverlay();
// Shows one of them, or nothing (a menu item). UI thread.
void SetPerformanceOverlay(DebugMode mode);
bool PerformanceOverlayOpen();
// Call before the drawers go (ReXApp::OnShutdown).
void ShutdownPerformanceOverlay();

}  // namespace dock
