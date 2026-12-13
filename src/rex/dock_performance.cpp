// Dock UI performance window for ReX games: dock::DebugWindow in an ImGui dialog that exists
// only while the window shows, so the presenter doesn't draw an empty UI layer every frame.
// dock::App toggles it with bind_performance (F9). See dock_app.h.

#include "dock_performance.h"

#include <memory>
#include <utility>

#include <imgui.h>
#include <rex/ui/imgui_dialog.h>

#include <dock/dock_debug_window.h>

#include "dock_backdrop.h"

namespace dock {
namespace {

rex::ui::ImGuiDrawer* g_drawer = nullptr;
rex::ui::ImmediateDrawer* g_immediate = nullptr;
std::function<void(std::function<void()>)> g_ui_thread;
DebugWindowOptions g_options;
std::function<std::string()> g_key;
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
    }
  });
}

}  // namespace

void SetupPerformanceWindow(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                            std::function<void(std::function<void()>)> ui_thread,
                            DebugWindowOptions options, std::function<std::string()> key) {
  g_drawer = drawer;
  g_immediate = immediate;
  g_ui_thread = std::move(ui_thread);
  g_options = std::move(options);
  g_key = std::move(key);
}

void TogglePerformanceWindow() {
  if (!g_drawer) {
    return;
  }
  if (!g_window || !g_window->IsOpen()) {
    // A fresh window each time, so the footer shows the key as it is bound now.
    DebugWindowOptions options = g_options;
    if (g_key && !options.toggle_key.empty()) {
      options.toggle_key = g_key();
    }
    g_window = std::make_unique<DebugWindow>(std::move(options));
    g_window->Open();
  } else {
    g_window->Toggle();
  }
  if (!g_dialog) {
    g_dialog = std::make_unique<PerformanceDialog>(g_drawer);
  }
}

bool PerformanceWindowOpen() { return g_window && g_window->IsOpen(); }

void ShutdownPerformanceWindow() {
  g_dialog.reset();
  g_window.reset();
  g_ui_thread = nullptr;
  g_drawer = nullptr;
  g_immediate = nullptr;
}

}  // namespace dock
