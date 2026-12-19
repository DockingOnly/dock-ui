// Dock UI toasts on SDK 0.13. See <dock/rex13/dock_toasts.h>; the cards are dock_toast_stack.

#include <dock/rex13/dock_toasts.h>

#include <atomic>
#include <utility>

#include <imgui.h>
#include <rex/ui/ui_system.h>

#include <dock/dock_ui.h>

namespace dock::rex13 {
namespace {

ToastStack g_stack;
rex::ui::IUISystem* g_ui = nullptr;  // UI thread
ToastOptions g_options;
std::function<IconTexture(const Unlock&)> g_icons;  // UI thread
rex::ScopeGuard g_shown;  // the dialog, while toasts are up; UI thread
bool g_added = false;     // UI thread

// Added only while a toast is up, so the SDK draws no empty UI layer the rest of the time.
class ToastDialog final : public rex::ui::DialogBase {
 public:
  bool Draw(ImGuiIO& io) override {
#if defined(REX_UI_HAS_BACKDROP_BLUR)
    SetBackdrop(static_cast<ImTextureID>(rex::ui::kOverlayBackdropTexture),
                g_ui && g_ui->IsOverlayBackdropAvailable());
#endif
    const bool ready = !g_options.ready || g_options.ready();
    if (!g_stack.Draw(io, ready, g_icons)) {
      // The guard takes effect at once, even in here.
      g_added = false;
      g_shown.Reset();
    }
    return true;
  }
};

ToastDialog g_dialog;

// UI thread.
void EnsureShown() {
  if (g_ui && !g_added && !g_stack.Empty()) {
    g_shown = g_ui->AddDialog(g_dialog);
    g_added = true;
  }
}

}  // namespace

void InstallToasts(rex::ui::IUISystem& ui, ToastOptions options) {
  g_options = std::move(options);
  g_ui = &ui;
  EnsureShown();
}

void UninstallToasts() {
  g_added = false;
  g_shown.Reset();
  g_ui = nullptr;
  g_icons = nullptr;
  g_stack.Clear();
}

void ShowNotice(Notice notice) {
  if (g_options.enabled && !g_options.enabled()) return;
  g_stack.Push(std::move(notice));
  if (rex::ui::IUISystem* ui = g_ui) ui->PostTask([] { EnsureShown(); });
}

void ShowUnlock(Unlock unlock) {
  if (g_options.enabled && !g_options.enabled()) return;
  g_stack.Push(std::move(unlock));
  if (rex::ui::IUISystem* ui = g_ui) ui->PostTask([] { EnsureShown(); });
}

void SetUnlockIcons(std::function<IconTexture(const Unlock&)> icons) { g_icons = std::move(icons); }

}  // namespace dock::rex13
