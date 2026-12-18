// Dock UI performance overlay for ReXGlue SDK 0.13 (see <dock/rex13/dock_performance.h>).
//
// The SDK toggles an overlay's key by showing and hiding it, which has no step for the window.
// So the overlay that owns the key stays hidden and takes every press in OnToggle (returning
// true keeps it hidden), and a separate dialog draws the counter or window while either shows.

#include <dock/rex13/dock_performance.h>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include <imgui.h>
#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>
#include <rex/utility.h>

#include <dock/dock_ui.h>

namespace dock::rex13 {
namespace {

rex::ui::IUISystem* g_ui = nullptr;
PerformanceOverlayOptions g_options;
std::string g_name;                    // g_options.overlay_name, kept alive for the SDK
std::unique_ptr<DebugWindow> g_window;  // UI thread
rex::ScopeGuard g_shown;               // the drawing dialog, while it is added
bool g_added = false;

// The bound key's name for the footer, read when the window is made, so a rebind shows.
std::string KeyLabel() {
  if (g_options.window.toggle_key.empty()) return {};
  if (auto found = rex::GetSettingsRegistry().Find("ui.bind." + g_name); found) {
    if (std::string text = (*found)->GetText(); !text.empty()) return text;
  }
  return rex::KeyChordToString(g_options.default_key);
}

class PerformanceDialog final : public rex::ui::DialogBase {
 public:
  bool Draw(ImGuiIO& io) override {
#if defined(REX_UI_HAS_BACKDROP_BLUR)
    SetBackdrop(static_cast<ImTextureID>(rex::ui::kOverlayBackdropTexture),
                g_ui && g_ui->IsOverlayBackdropAvailable());
#endif
    if (!g_window || !g_window->Draw(io)) {
      // Hidden and faded: stop drawing (the guard takes effect at once, even in here).
      g_added = false;
      g_shown.Reset();
    }
    return true;
  }
};

PerformanceDialog g_dialog;

// Owns the key and is never shown: each press cycles the overlay here.
class PerformanceKey final : public rex::ui::DialogBase {
 public:
  bool Draw(ImGuiIO&) override { return true; }
  bool OnToggle() override {
    CyclePerformanceOverlay();
    return true;
  }
};

std::unique_ptr<rex::ui::IDialog> CreateKey(rex::ui::IUISystem&) {
  return std::make_unique<PerformanceKey>();
}

}  // namespace

void SetPerformanceOverlay(DebugMode mode) {
  if (!g_ui) return;
  mode = static_cast<DebugMode>(std::clamp(static_cast<int>(mode), 0, 3));
  if (mode != DebugMode::kHidden && !g_added) {
    // Made anew each time it comes back, so the footer shows the key as bound now.
    DebugWindowOptions options = g_options.window;
    options.toggle_key = KeyLabel();
    g_window = std::make_unique<DebugWindow>(std::move(options));
    g_shown = g_ui->AddDialog(g_dialog);
    g_added = true;
  }
  const DebugMode before = PerformanceOverlayMode();
  if (g_window) g_window->SetMode(mode);
  if (g_options.on_change && mode != before) g_options.on_change(mode);
}

void CyclePerformanceOverlay() {
  const DebugMode now = PerformanceOverlayMode();
  SetPerformanceOverlay(now == DebugMode::kHidden    ? DebugMode::kCounter
                        : now == DebugMode::kCounter ? DebugMode::kWindow
                        : now == DebugMode::kWindow  ? DebugMode::kDetails
                                                     : DebugMode::kHidden);
}

DebugMode PerformanceOverlayMode() {
  return g_window ? g_window->mode() : DebugMode::kHidden;
}

bool PerformanceOverlayInstalled() { return g_ui != nullptr; }

bool InstallPerformanceOverlay(rex::ui::IUISystem& ui, PerformanceOverlayOptions options) {
  g_options = std::move(options);
  g_name = g_options.overlay_name;
  g_options.overlay_name = g_name;
  const rex::ui::OverlayConfig config[] = {{g_name, g_options.default_key, &CreateKey}};
  if (auto result = ui.AddOverlays(config); !result) {
    REXLOG_WARN("dock-ui: performance overlay not added: {}", result.error().message);
    return false;
  }
  g_ui = &ui;
  if (const DebugMode at_start = g_options.initial; at_start != DebugMode::kHidden) {
    ui.PostTask([at_start] { SetPerformanceOverlay(at_start); });
  }
  REXLOG_INFO("dock-ui: performance overlay on {}", rex::KeyChordToString(g_options.default_key));
  return true;
}

void UninstallPerformanceOverlay() {
  g_added = false;
  g_shown.Reset();
  g_window.reset();
  g_ui = nullptr;
}

}  // namespace dock::rex13
