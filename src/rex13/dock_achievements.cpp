// Dock UI achievements on SDK 0.13. See <dock/rex13/dock_achievements.h>.
//
// As the performance overlay does, the overlay that owns the key (the SDK's "achievements", taken
// over through SDK patch 0027) is never shown: it takes every press in OnToggle, and a separate
// dialog draws the sheet, so the sheet can fade out after it closes.

#include <dock/rex13/dock_achievements.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>  // ImGui::RegisterUserTexture
#include <rex/filesystem/xdbf.h>
#include <rex/kernel/object/notification_broadcaster.h>
#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/path_settings.h>
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>
#include <rex/xam/achievement_manager.h>

#include <dock/dock_achievements_sheet.h>
#include <dock/dock_ui.h>
#include <dock/rex13/dock_toasts.h>

#include "dock_host_pad.h"

// Icons are PNGs; stb_image decodes them when the game has it on its include path (the SDK ships
// a copy in thirdparty/stb). Static, so it can't clash with the game's own copy. Without it the
// rows show a plain well.
#if __has_include(<stb_image.h>)
#define DOCK_HAS_STB_IMAGE 1
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include <stb_image.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#endif

namespace dock::rex13 {
namespace {

namespace fs = std::filesystem;

// XN_SYS_UI: data 1 while a system screen is up. Games pause or ignore the pad while it is.
constexpr uint32_t kXnSysUi = 0x9;

AchievementsOptions g_options;
std::string g_name;                     // the overlay's name, kept alive for the SDK
rex::ui::IUISystem* g_ui = nullptr;     // UI thread
rex::kernel::TitleRuntime* g_title = nullptr;  // UI thread, between Attach and Detach
std::atomic<bool> g_open{false};
std::unique_ptr<AchievementsSheet> g_sheet;  // UI thread
rex::ScopeGuard g_shown;                // the drawing dialog, while it is added
bool g_added = false;
rex::ScopeGuard g_unlocks;              // the manager's callback
std::jthread g_script;
std::jthread g_chord;                   // posts ChordTick to the UI thread 20 times a second
std::atomic<bool> g_chord_posted{false};

// The icons' PNG bytes by image id, read at attach; the textures made from them on the UI thread.
std::mutex g_icon_mutex;
std::map<uint32_t, std::vector<uint8_t>> g_icon_bytes;
std::map<uint32_t, std::unique_ptr<ImTextureData>> g_textures;  // UI thread

std::string Log() { return g_options.log_name + ": achievements"; }

// UI thread. The icon's texture, made the first time it is asked for.
// GetTexRef, never ImTextureRef(texture): ImGui 1.92 takes a bare pointer as a legacy backend
// id, and the SDK's renderer then reads the ImTextureData as one of its own textures (a crash in
// CreateShaderResourceView on the present thread).
IconTexture Icon(uint32_t image_id) {
  if (image_id == 0) return IconTexture{};
  if (auto it = g_textures.find(image_id); it != g_textures.end()) {
    return it->second ? it->second->GetTexRef() : IconTexture{};
  }
  if (!ImGui::GetCurrentContext()) return IconTexture{};  // outside a frame: try again in one
  std::unique_ptr<ImTextureData>& texture = g_textures[image_id];
#if DOCK_HAS_STB_IMAGE
  std::vector<uint8_t> bytes;
  {
    std::lock_guard lock(g_icon_mutex);
    if (auto it = g_icon_bytes.find(image_id); it != g_icon_bytes.end()) bytes = it->second;
  }
  int w = 0, h = 0, channels = 0;
  stbi_uc* rgba = bytes.empty() ? nullptr
                                : stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h,
                                                        &channels, 4);
  if (rgba && w > 0 && h > 0) {
    texture = std::make_unique<ImTextureData>();
    texture->Create(ImTextureFormat_RGBA32, w, h);
    std::memcpy(texture->GetPixels(), rgba, size_t(w) * size_t(h) * 4);
    texture->UseColors = true;
    ImGui::RegisterUserTexture(texture.get());
  }
  if (rgba) stbi_image_free(rgba);
#endif
  return texture ? texture->GetTexRef() : IconTexture{};
}

void BroadcastSystemUi(bool up) {
  if (g_title && g_title->IsRunning()) {
    g_title->GetNotificationBroadcaster().BroadcastNotification(kXnSysUi, up ? 1 : 0);
  }
}

// UI thread. The list as the sheet shows it; empty before the title loads.
std::vector<AchievementItem> ReadList() {
  std::vector<AchievementItem> out;
  if (!g_title || !g_title->IsLoaded()) return out;
  rex::xam::IAchievementManager& manager = g_title->GetAchievementManager();
  for (const rex::Achievement& a : manager.ListAchievements()) {
    AchievementItem item;
    item.id = a.id;
    item.label = a.label;
    item.description = a.description;
    item.locked_description = a.unachieved_description;
    item.gamerscore = a.gamerscore;
    item.unlocked = manager.IsUnlocked(a.id);
    item.unlock_time = manager.GetUnlockTime(a.id).value_or(0);
    item.icon = Icon(a.image_id);
    out.push_back(std::move(item));
  }
  // The ones the player has first, the latest at the top, then the rest in the title's order.
  std::stable_sort(out.begin(), out.end(), [](const AchievementItem& l, const AchievementItem& r) {
    if (l.unlocked != r.unlocked) return l.unlocked;
    return l.unlocked && l.unlock_time > r.unlock_time;
  });
  return out;
}

// UI thread.
void Hide();

class PanelDialog final : public rex::ui::DialogBase {
 public:
  bool Draw(ImGuiIO& io) override {
#if defined(REX_UI_HAS_BACKDROP_BLUR)
    dock::SetBackdrop(static_cast<ImTextureID>(rex::ui::kOverlayBackdropTexture),
                g_ui && g_ui->IsOverlayBackdropAvailable());
#endif
    if (g_sheet && !g_sheet->closing()) {
      const host::Pad pad = host::ReadPad();
      g_sheet->SetPad(host::ToPadState(pad));
    }
    if (!g_sheet || !g_sheet->Draw(io)) {
      g_added = false;
      g_shown.Reset();  // takes effect at once, even in here
    }
    return true;
  }
  // The game gets no input while it is open (not while it fades).
  bool WantsExclusiveInput() const override { return g_open.load(); }
};

PanelDialog g_dialog;

// Owns the key and is never shown: each press opens or closes the panel here.
class PanelKey final : public rex::ui::DialogBase {
 public:
  bool Draw(ImGuiIO&) override { return true; }
  bool OnToggle() override {
    ToggleAchievements();
    return true;
  }
};

std::unique_ptr<rex::ui::IDialog> CreateKey(rex::ui::IUISystem&) {
  return std::make_unique<PanelKey>();
}

// The pad's sticks pressed in, as XInput names them.
constexpr uint16_t kStickClicks = 0x0040 | 0x0080;  // XINPUT_GAMEPAD_LEFT_THUMB, RIGHT_THUMB

void Show(bool pad_hints);

// UI thread (SDL's calls belong there). L3 and R3 held together for a second open or close the
// panel, once per hold.
void ChordTick() {
  using clock = std::chrono::steady_clock;
  static clock::time_point held_since{};
  static bool fired = false;
  g_chord_posted = false;
  if (!g_ui) return;
  const host::Pad pad = host::ReadPad();
  if (!pad.connected || (pad.buttons & kStickClicks) != kStickClicks) {
    held_since = {};
    fired = false;
    return;
  }
  if (held_since == clock::time_point{}) held_since = clock::now();
  if (!fired && clock::now() - held_since > std::chrono::seconds(1)) {
    fired = true;
    REXLOG_INFO("{}: L3 and R3 held", Log());
    if (g_open) {
      Hide();
    } else {
      Show(true);
    }
  }
}

void WatchChord(std::stop_token stop) {
  while (!stop.stop_requested()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    // One tick waiting at a time: a busy UI thread doesn't collect a queue of them.
    if (rex::ui::IUISystem* ui = g_ui; ui && !g_chord_posted.exchange(true)) ui->PostTask(ChordTick);
  }
}

std::string KeyLabel() {
  if (auto found = rex::GetSettingsRegistry().Find("ui.bind." + g_name); found) {
    if (std::string text = (*found)->GetText(); !text.empty()) return text;
  }
  return rex::KeyChordToString(g_options.default_key);
}

// UI thread.
void Show(bool pad_hints) {
  if (!g_ui || g_open) return;
  g_sheet = std::make_unique<AchievementsSheet>(AchievementsSheetOptions{
      .list = ReadList,
      .close_key = KeyLabel(),
      .on_close = [] {
        // The sheet fades on its own; the game has its input back now.
        g_open = false;
        BroadcastSystemUi(false);
        REXLOG_INFO("{}: panel closed", Log());
      },
  });
  g_sheet->Open();
  // Opened with the controller in hand (a menu row): its hints from the start.
  if (pad_hints || host::ReadPad().buttons != 0) g_sheet->SetPadHints(true);
  if (!g_added) {
    g_shown = g_ui->AddDialog(g_dialog);
    g_added = true;
  }
  g_open = true;
  BroadcastSystemUi(true);
  REXLOG_INFO("{}: panel open", Log());
}

void Hide() {
  if (g_sheet && !g_sheet->closing()) g_sheet->Close();
}

// --- The launcher's copy -------------------------------------------------------------------------

std::string JsonString(std::string_view text) {
  std::string out = "\"";
  for (const char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          out += std::format("\\u{:04x}", int(c));
        } else {
          out += c;
        }
    }
  }
  return out + "\"";
}

// <user_root>/achievements/<title id>.list.json and icons/<image id>.png, for Dock.Wpf's
// AchievementStore. The unlocks are the SDK's <title id>.toml beside them.
void WriteForLauncher(const std::vector<rex::Achievement>& list, uint32_t title_id) {
  const fs::path dir = REX_PATHS().user_root.Get() / "achievements";
  std::error_code ec;
  fs::create_directories(dir / "icons", ec);
  if (ec) {
    REXLOG_WARN("{}: no folder {} for the launcher: {}", Log(), dir.string(), ec.message());
    return;
  }
  std::ostringstream json;
  json << "{\n  \"achievements\": [\n";
  int icons = 0;
  for (size_t i = 0; i < list.size(); ++i) {
    const rex::Achievement& a = list[i];
    std::string icon;
    {
      std::lock_guard lock(g_icon_mutex);
      if (auto it = g_icon_bytes.find(a.image_id); it != g_icon_bytes.end() && !it->second.empty()) {
        icon = std::format("icons/{}.png", a.image_id);
        std::ofstream file(dir / "icons" / std::format("{}.png", a.image_id), std::ios::binary);
        file.write(reinterpret_cast<const char*>(it->second.data()), std::streamsize(it->second.size()));
        icons += file ? 1 : 0;
      }
    }
    json << "    {\"id\": " << a.id << ", \"name\": " << JsonString(a.label)
         << ", \"description\": " << JsonString(a.description)
         << ", \"locked_description\": " << JsonString(a.unachieved_description)
         << ", \"gamerscore\": " << a.gamerscore << ", \"icon\": " << JsonString(icon) << "}"
         << (i + 1 < list.size() ? ",\n" : "\n");
  }
  json << "  ]\n}\n";
  const fs::path path = dir / std::format("{:08X}.list.json", title_id);
  std::ofstream file(path, std::ios::binary);
  file << json.str();
  if (file) {
    REXLOG_INFO("{}: wrote {} achievements and {} icons for the launcher to {}", Log(), list.size(),
                icons, path.string());
  } else {
    REXLOG_WARN("{}: couldn't write {}", Log(), path.string());
  }
}

// --- Test steps ----------------------------------------------------------------------------------

void RunScript(std::stop_token stop, std::string script) {
  std::stringstream steps(script);
  std::string step;
  while (!stop.stop_requested() && std::getline(steps, step, ';')) {
    std::stringstream words(step);
    std::string op, arg;
    words >> op >> arg;
    if (op.empty()) continue;
    if (op == "wait") {
      const auto until = std::chrono::steady_clock::now() +
                         std::chrono::duration<double>(arg.empty() ? 0.0 : std::stod(arg));
      while (!stop.stop_requested() && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
      continue;
    }
    REXLOG_INFO("{}: script: {}", Log(), step);
    rex::ui::IUISystem* ui = g_ui;
    if (!ui) break;
    if (op == "open") {
      ui->PostTask([] { Show(true); });
    } else if (op == "close") {
      ui->PostTask([] { Hide(); });
    } else if (op == "next" || op == "prev" || op == "down" || op == "up") {
      const SheetInput in = op == "next"   ? SheetInput::kNextSection
                            : op == "prev" ? SheetInput::kPrevSection
                            : op == "down" ? SheetInput::kDown
                                           : SheetInput::kUp;
      ui->PostTask([in] {
        if (g_sheet) g_sheet->Send(in);
      });
    } else if (op == "unlock") {
      const uint32_t id = uint32_t(std::stoul(arg.empty() ? "0" : arg));
      ui->PostTask([id] {
        if (!g_title || !g_title->IsLoaded()) return;
        for (const rex::Achievement& a : g_title->GetAchievementManager().ListAchievements()) {
          if (a.id == id || id == 0) {
            ShowUnlock({.label = a.label, .gamerscore = a.gamerscore, .id = a.id,
                        .image_id = a.image_id, .icon_path = a.icon_path});
            return;
          }
        }
      });
    } else {
      REXLOG_WARN("{}: script: unknown step '{}'", Log(), step);
    }
  }
}

}  // namespace

bool TurnOffSdkUnlockToast() {
  auto found = rex::GetSettingsRegistry().Find("ui.achievement_toast");
  if (!found) return false;
  return bool((*found)->SetText(rex::SettingLayer::kTitle, "false"));
}

bool InstallAchievements(rex::ui::IUISystem& ui, AchievementsOptions options) {
  g_options = std::move(options);
  g_name = g_options.overlay_name;
  g_options.overlay_name = g_name;
  const rex::ui::OverlayConfig config[] = {{g_name, g_options.default_key, &CreateKey}};
  if (auto result = ui.AddOverlays(config); !result) {
    REXLOG_WARN("{}: panel not added, the SDK's list stays (needs SDK patch 0027): {}", Log(),
                result.error().message);
    return false;
  }
  g_ui = &ui;
  if (!g_options.script.empty()) g_script = std::jthread(RunScript, g_options.script);
  if (g_options.pad_chord) g_chord = std::jthread(WatchChord);
  REXLOG_INFO("{}: panel on {}{}", Log(), KeyLabel(),
              g_options.pad_chord ? ", or hold L3 and R3 on a controller for 1 s" : "");
  return true;
}

void AttachAchievements(rex::kernel::TitleRuntime& title) {
  g_title = &title;
  rex::xam::IAchievementManager& manager = title.GetAchievementManager();
  const std::vector<rex::Achievement> list = manager.ListAchievements();
  // The icons: the file achievements.toml names, else the XDBF's image.
  const std::unique_ptr<rex::filesystem::IXDBFTitleData> xdbf = title.GetTitleXDBF();
  {
    std::lock_guard lock(g_icon_mutex);
    for (const rex::Achievement& a : list) {
      if (a.image_id == 0 || g_icon_bytes.contains(a.image_id)) continue;
      std::vector<uint8_t> bytes;
      if (!a.icon_path.empty()) {
        std::ifstream file(a.icon_path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
      }
      if (bytes.empty() && xdbf && xdbf->IsValid()) {
        const rex::filesystem::XDBFBlock block =
            xdbf->GetEntry(rex::filesystem::XDBFSection::kImage, a.image_id);
        if (block && block.size) bytes.assign(block.buffer, block.buffer + block.size);
      }
      g_icon_bytes[a.image_id] = std::move(bytes);
    }
  }
  REXLOG_INFO("{}: {} in the title's list, {} unlocked", Log(), list.size(),
              std::count_if(list.begin(), list.end(),
                            [&](const rex::Achievement& a) { return manager.IsUnlocked(a.id); }));
  if (g_options.write_for_launcher) WriteForLauncher(list, title.GetTitleID());

  // Unlocks: a toast, and the panel's list again if it shows. Only when the SDK's own toast is
  // off, so an unlock never shows twice.
  auto sdk_toast = rex::GetSettingsRegistry().Find("ui.achievement_toast");
  const bool sdk_toast_off = sdk_toast && (*sdk_toast)->GetText() == "false";
  if (g_options.unlock_toasts && sdk_toast_off) {
    g_unlocks = manager.RegisterNotificationCallback([](const rex::xam::AchievementEvent& event) {
      const rex::Achievement& a = event.achievement;
      REXLOG_INFO("dock-ui: achievement unlocked: {} ({} G)", a.label, a.gamerscore);
      ShowUnlock({.label = a.label, .gamerscore = a.gamerscore, .id = a.id,
                  .image_id = a.image_id, .icon_path = a.icon_path});
      if (rex::ui::IUISystem* ui = g_ui) {
        ui->PostTask([] {
          if (g_sheet) g_sheet->Refresh();
        });
      }
    });
    SetUnlockIcons([](const Unlock& unlock) { return Icon(unlock.image_id); });
  } else if (g_options.unlock_toasts) {
    REXLOG_INFO("{}: the SDK's unlock toast is on (no SDK patch 0027?), so it shows unlocks", Log());
  }
}

void DetachAchievements() {
  g_unlocks.Reset();
  if (g_open) {
    Hide();
  }
  g_title = nullptr;
}

void UninstallAchievements() {
  g_script.request_stop();
  if (g_script.joinable()) g_script.join();
  g_chord.request_stop();
  if (g_chord.joinable()) g_chord.join();
  g_unlocks.Reset();
  g_added = false;
  g_shown.Reset();
  g_sheet.reset();
  g_open = false;
  SetUnlockIcons(nullptr);
  // The icons stay registered and are never freed: the renderer's own shutdown, after this, may
  // still walk them (as NHL Legacy's splash found). The process is ending.
  for (auto& [id, texture] : g_textures) (void)texture.release();
  g_textures.clear();
  g_ui = nullptr;
}

void ShowAchievements(bool show, bool pad_hints) {
  if (rex::ui::IUISystem* ui = g_ui) {
    ui->PostTask([show, pad_hints] {
      if (show) {
        Show(pad_hints);
      } else {
        Hide();
      }
    });
  }
}

void ToggleAchievements() {
  if (rex::ui::IUISystem* ui = g_ui) {
    ui->PostTask([] {
      if (g_open) {
        Hide();
      } else {
        Show(false);
      }
    });
  }
}

bool AchievementsPanelOpen() { return g_open.load(); }

bool AchievementsInstalled() { return g_ui != nullptr; }

}  // namespace dock::rex13
