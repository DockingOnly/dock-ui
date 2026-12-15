// Dock UI performance overlay for ReX games: dock::DebugWindow (the counter and the window) in
// an ImGui dialog that exists only while something shows, so the presenter doesn't draw an
// empty UI layer every frame. dock::App cycles it with bind_performance (F9). See dock_app.h.

#include <dock/dock_performance.h>

#include <memory>
#include <utility>

#include <imgui.h>
#include <rex/cvar.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/keybinds.h>

#include <dock/dock_debug_window.h>

#include "dock_backdrop.h"

REXCVAR_DEFINE_INT32(performance_overlay, 0, "Dock UI",
                     "The performance overlay at launch: 0 off, 1 the frame counter, 2 the window "
                     "with the frame time graph and pacing, 3 the window with its details (input "
                     "latency and more) open (bind_performance cycles them)");

namespace dock {
namespace {

rex::ui::ImGuiDrawer* g_drawer = nullptr;
rex::ui::ImmediateDrawer* g_immediate = nullptr;
std::function<void(std::function<void()>)> g_ui_thread;
DebugWindowOptions g_options;
std::unique_ptr<DebugWindow> g_window;  // UI thread
bool g_drop_queued = false;             // UI thread

void QueueDrop();

class PerformanceDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit PerformanceDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

 protected:
  void OnDraw(ImGuiIO& io) override {
    UseBackdrop(g_immediate);
    if (!g_window || !g_window->Draw(io)) {
      QueueDrop();
    }
  }
};

std::unique_ptr<PerformanceDialog> g_dialog;  // UI thread

// The dialog can't remove itself while it draws; drop it on the UI thread's next turn.
void QueueDrop() {
  if (g_drop_queued || !g_ui_thread) {
    return;
  }
  g_drop_queued = true;
  g_ui_thread([] {
    g_drop_queued = false;
    if (!g_window || !g_window->IsOpen()) {
      g_dialog.reset();
      // Built afresh next time, so its footer shows the key as it is bound then.
      g_window.reset();
    }
  });
}

}  // namespace

void SetupPerformanceOverlay(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                             std::function<void(std::function<void()>)> ui_thread,
                             DebugWindowOptions options) {
  g_drawer = drawer;
  g_immediate = immediate;
  g_ui_thread = std::move(ui_thread);
  g_options = std::move(options);
  const std::string key = g_options.toggle_key.empty() ? "F9" : g_options.toggle_key;
  rex::ui::RegisterBind("bind_performance", key,
                        "Cycle the performance overlay: frame counter, then the window with frame "
                        "times, then its details (latency and more), then off",
                        [] { CyclePerformanceOverlay(); });
  const int32_t at_launch = REXCVAR_GET(performance_overlay);
  if (at_launch == 1) {
    SetPerformanceOverlay(DebugMode::kCounter);
  } else if (at_launch == 2) {
    SetPerformanceOverlay(DebugMode::kWindow);
  } else if (at_launch >= 3) {
    SetPerformanceOverlay(DebugMode::kDetails);
  }
}

void SetPerformanceOverlay(DebugMode mode) {
  if (!g_drawer) {
    return;
  }
  if (!g_window) {
    if (mode == DebugMode::kHidden) {
      return;
    }
    DebugWindowOptions options = g_options;
    if (!options.toggle_key.empty()) {
      // The key as it is bound now, for the footer.
      options.toggle_key = rex::cvar::GetFlagByName("bind_performance");
    }
    g_window = std::make_unique<DebugWindow>(std::move(options));
  }
  g_window->SetMode(mode);
  // Kept in the setting, so the game's config remembers it whenever the config is saved.
  const int value = static_cast<int>(mode);  // 0 off, 1 counter, 2 window, 3 details
  rex::cvar::SetFlagByName("performance_overlay", std::to_string(value));
  if (mode != DebugMode::kHidden && !g_dialog) {
    g_dialog = std::make_unique<PerformanceDialog>(g_drawer);
  }
}

void CyclePerformanceOverlay() {
  const DebugMode now = g_window ? g_window->mode() : DebugMode::kHidden;
  SetPerformanceOverlay(now == DebugMode::kHidden    ? DebugMode::kCounter
                        : now == DebugMode::kCounter ? DebugMode::kWindow
                        : now == DebugMode::kWindow  ? DebugMode::kDetails
                                                     : DebugMode::kHidden);
}

bool PerformanceOverlayOpen() { return g_window && g_window->IsOpen(); }

void ShutdownPerformanceOverlay() {
  g_dialog.reset();
  g_window.reset();
  g_ui_thread = nullptr;
  g_drawer = nullptr;
  g_immediate = nullptr;
}

}  // namespace dock
