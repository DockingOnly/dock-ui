// Dock UI toasts on SDK 0.10. See dock_toasts.h; the cards themselves are dock_toast_stack.

#include <dock/dock_toasts.h>

#include <map>
#include <memory>
#include <mutex>
#include <utility>

#include <imgui.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/overlay/achievement_icon_cache.h>

#include <dock/dock_ui.h>

#include "dock_backdrop.h"

namespace dock {
namespace {

ToastStack g_stack;

rex::ui::ImGuiDrawer* g_drawer = nullptr;
rex::ui::ImmediateDrawer* g_immediate = nullptr;
std::function<void(std::function<void()>)> g_ui_thread;
std::function<bool()> g_ready;
std::unique_ptr<rex::ui::AchievementIconCache> g_icons;  // UI thread
bool g_drop_queued = false;                              // UI thread

// The icon each unlock was shown with, by achievement id: the SDK's cache takes the SDK's record.
std::mutex g_mutex;
std::map<uint32_t, rex::system::AchievementInfo> g_unlocked;

void QueueDrop();

class ToastDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit ToastDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

 protected:
  void OnDraw(ImGuiIO& io) override {
    UseBackdrop(g_immediate);
    const bool ready = !g_ready || g_ready();
    const bool more = g_stack.Draw(io, ready, [](const Unlock& unlock) {
      if (!g_icons) {
        return ImTextureID{};
      }
      std::lock_guard lock(g_mutex);
      const auto found = g_unlocked.find(unlock.id);
      return found == g_unlocked.end()
                 ? ImTextureID{}
                 : reinterpret_cast<ImTextureID>(g_icons->GetIcon(found->second));
    });
    if (!more) {
      QueueDrop();
    }
  }
};

std::unique_ptr<ToastDialog> g_dialog;  // UI thread

void EnsureDialog() {
  if (g_dialog || !g_drawer || g_stack.Empty()) {
    return;
  }
  g_dialog = std::make_unique<ToastDialog>(g_drawer);
}

// The dialog can't remove itself while it draws; drop it on the UI thread's next turn.
void QueueDrop() {
  if (g_drop_queued || !g_ui_thread) {
    return;
  }
  g_drop_queued = true;
  g_ui_thread([] {
    g_drop_queued = false;
    if (g_stack.Empty()) {
      g_dialog.reset();
    }
  });
}

void Shown() {
  if (g_ui_thread) {
    g_ui_thread([] { EnsureDialog(); });
  }
}

}  // namespace

void SetupToasts(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                 rex::Runtime* runtime, std::function<void(std::function<void()>)> ui_thread,
                 std::function<bool()> ready) {
  g_drawer = drawer;
  g_immediate = immediate;
  g_ui_thread = std::move(ui_thread);
  g_ready = std::move(ready);
  if (immediate && runtime) {
    g_icons = std::make_unique<rex::ui::AchievementIconCache>(immediate, runtime);
  }
  EnsureDialog();
}

void ShutdownToasts() {
  g_dialog.reset();
  g_icons.reset();
  g_ui_thread = nullptr;
  g_drawer = nullptr;
  g_immediate = nullptr;
  g_stack.Clear();
  std::lock_guard lock(g_mutex);
  g_unlocked.clear();
}

void ShowNotice(Notice notice) {
  g_stack.Push(std::move(notice));
  Shown();
}

void ShowAchievement(const rex::system::AchievementInfo& achievement) {
  {
    std::lock_guard lock(g_mutex);
    g_unlocked[achievement.id] = achievement;
  }
  g_stack.Push(Unlock{.label = achievement.label,
                      .gamerscore = achievement.gamerscore,
                      .id = achievement.id,
                      .image_id = achievement.image_id,
                      .icon_path = achievement.icon_path});
  Shown();
}

}  // namespace dock
