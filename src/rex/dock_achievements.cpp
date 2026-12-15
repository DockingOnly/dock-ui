// Dock UI achievements panel. See dock_achievements.h.

#include <dock/dock_achievements.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <memory>
#include <string>

#include <fmt/format.h>
#include <imgui.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/runtime.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/overlay/achievement_icon_cache.h>

#include <dock/dock_ui.h>

#include "dock_backdrop.h"

namespace dock {
namespace {

// Padding, tabs, footer and the close button match the settings sheet (dock_settings.cpp), so the
// two sheets read as one design.
constexpr float kPad = 32.0f;
constexpr float kHeader = 124.0f;
constexpr float kTabs = 36.0f;     // a tab (the thumb); the track is 4 larger all round
constexpr float kTabsGap = 20.0f;  // tabs to list
constexpr float kFooter = 58.0f;
constexpr float kThumbWash = 0.14f;  // the accent in the selected tab's thumb
constexpr float kRow = 72.0f;
constexpr float kRowGap = 8.0f;
constexpr float kIcon = 48.0f;

// Controller feel: stick dead zone (as a fraction of full tilt), top stick scroll speed in px/s,
// D-pad hold delay and repeat, and how fast a D-pad step glides into place.
constexpr float kStickDeadZone = 0.24f;
constexpr float kStickSpeed = 1400.0f;
constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatEvery = 0.08f;
constexpr float kGlide = 14.0f;

// How long the panel takes to leave: ease-in, quicker than it arrived (STYLE.md, Motion).
constexpr float kExit = 0.2f;

using namespace rex::input;
constexpr uint16_t kCloseButtons = X_INPUT_GAMEPAD_B | X_INPUT_GAMEPAD_BACK;
constexpr uint16_t kPrevTab = X_INPUT_GAMEPAD_LEFT_SHOULDER | X_INPUT_GAMEPAD_DPAD_LEFT;
constexpr uint16_t kNextTab = X_INPUT_GAMEPAD_RIGHT_SHOULDER | X_INPUT_GAMEPAD_DPAD_RIGHT;
constexpr uint16_t kUpDown = X_INPUT_GAMEPAD_DPAD_UP | X_INPUT_GAMEPAD_DPAD_DOWN;

std::atomic<bool> g_open{false};

// XN_SYS_UI: data 1 while a system screen is up. Games pause or ignore the pad while it is.
constexpr uint32_t kXnSysUi = 0x9;

void BroadcastSystemUi(bool up) {
  if (auto* kernel = rex::system::kernel_state()) {
    kernel->BroadcastNotification(kXnSysUi, up ? 1 : 0);
  }
}

// "Dec 9, 2026" from a FILETIME (100 ns since 1601); empty if unknown.
std::string FormatDay(uint64_t filetime) {
  constexpr uint64_t kUnixEpoch = 116444736000000000ull;
  if (filetime <= kUnixEpoch) {
    return {};
  }
  const std::time_t time = std::time_t((filetime - kUnixEpoch) / 10000000ull);
  std::tm local{};
#ifdef _WIN32
  if (localtime_s(&local, &time)) return {};
#else
  if (!localtime_r(&time, &local)) return {};
#endif
  static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  return fmt::format("{} {}, {}", kMonths[local.tm_mon], local.tm_mday, local.tm_year + 1900);
}

// "20 G": points in the title face, a small G after them, right-aligned at `right`.
void DrawPoints(ImDrawList* dl, float right, float y, uint32_t points, ImU32 color) {
  const std::string text = fmt::format("{}", points);
  const float g = CaptionWidth("G");
  const float w = MeasureText(Font::kTitle, text).x;
  DrawLabel(dl, Font::kTitle, ImVec2(right - g - 3.0f - w, y), color, text);
  DrawCaption(dl, ImVec2(right - g, y + FontSize(Font::kTitle) - FontSize(Font::kCaption) - 2.0f),
              color, "G");
}

}  // namespace

// The panel itself. The SDK deletes the AchievementsPanel dialog the moment it closes, so the
// drawing lives here, in a dialog of its own: when the panel goes, the sheet plays its fade
// and then deletes itself (ImGuiDialog::Close).
class AchievementsPanel::Sheet final : public rex::ui::ImGuiDialog {
 public:
  Sheet(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate, rex::Runtime* runtime,
        rex::system::AchievementManager* achievements, std::function<void()> close,
        std::string close_key);
  ~Sheet() override;

  // The panel has closed: fade out, then go.
  void BeginClose() { closing_ = true; }
  bool closing() const { return closing_; }
  // Go at the next draw without drawing again (a new panel opened while this one faded).
  void Dismiss() {
    dismissed_ = true;
    Close();
  }

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  // Reads every connected controller; returns the scroll for this frame, in pixels.
  float PollController(float dt);

  rex::Runtime* runtime_;
  rex::system::AchievementManager* achievements_;
  rex::ui::ImmediateDrawer* immediate_;
  std::unique_ptr<rex::ui::AchievementIconCache> icons_;
  std::function<void()> close_;
  std::string close_key_;
  float opened_ = -1.0f;  // seconds, for the opening animation
  int tab_ = 0;           // 0 all, 1 unlocked, 2 locked
  int list_tab_ = 0;      // the tab the list was last scrolled for
  float tab_x_ = -1.0f;   // the selection underline, eased between tabs
  float tab_w_ = 0.0f;
  // Controller: buttons seen last frame (all held at open, so a held B can't close it at
  // once), when a held D-pad direction repeats, and whether the pad was used last (the footer
  // then shows pad buttons instead of the key).
  uint16_t pad_last_ = 0xFFFF;
  float pad_repeat_at_ = 0.0f;
  float scroll_pending_ = 0.0f;  // D-pad steps still to glide through
  float last_frame_ = -1.0f;
  bool pad_hints_ = false;
  bool close_requested_ = false;
  bool close_sent_ = false;
  // Closing: set when the panel goes; the fade's start is taken at the next draw.
  bool closing_ = false;
  float closed_at_ = -1.0f;
  bool dismissed_ = false;
};

namespace {
// The newest sheet (UI thread), so a panel opened again mid-fade can replace it, and shutdown
// can drop it.
AchievementsPanel::Sheet* g_sheet = nullptr;
bool g_shutting_down = false;
}  // namespace

AchievementsPanel::AchievementsPanel(rex::ui::ImGuiDrawer* drawer,
                                     rex::ui::ImmediateDrawer* immediate, rex::Runtime* runtime,
                                     rex::system::AchievementManager* achievements,
                                     std::function<void()> close, std::string close_key)
    : ImGuiDialog(drawer) {
  // Opened again before the last one finished fading: the new one takes its place.
  if (g_sheet && g_sheet->closing()) {
    g_sheet->Dismiss();
  }
  sheet_ = new Sheet(drawer, immediate, runtime, achievements, std::move(close),
                     std::move(close_key));
  g_open = true;
  BroadcastSystemUi(true);
}

AchievementsPanel::~AchievementsPanel() {
  g_open = false;
  BroadcastSystemUi(false);
  if (g_shutting_down) {
    delete sheet_;
  } else {
    sheet_->BeginClose();
  }
}

AchievementsPanel::Sheet::Sheet(rex::ui::ImGuiDrawer* drawer, rex::ui::ImmediateDrawer* immediate,
                                rex::Runtime* runtime,
                                rex::system::AchievementManager* achievements,
                                std::function<void()> close, std::string close_key)
    : ImGuiDialog(drawer),
      runtime_(runtime),
      achievements_(achievements),
      immediate_(immediate),
      icons_(std::make_unique<rex::ui::AchievementIconCache>(immediate, runtime)),
      close_(std::move(close)),
      close_key_(std::move(close_key)) {
  g_sheet = this;
}

AchievementsPanel::Sheet::~Sheet() {
  if (g_sheet == this) {
    g_sheet = nullptr;
  }
}

bool AchievementsPanelOpen() { return g_open.load(); }

void ShutdownAchievementsPanel() {
  g_shutting_down = true;
  if (g_sheet && g_sheet->closing()) {
    delete g_sheet;  // clears g_sheet
  }
}

float AchievementsPanel::Sheet::PollController(float dt) {
  auto* input = runtime_ ? static_cast<InputSystem*>(runtime_->input_system()) : nullptr;
  if (!input) {
    return 0.0f;
  }
  // Any connected pad drives the panel: whoever opened it may not be player one.
  uint16_t buttons = 0;
  float stick = 0.0f;
  for (uint32_t user = 0; user < 4; ++user) {
    X_INPUT_STATE state{};
    if (input->GetState(user, &state) != 0) {
      continue;
    }
    buttons |= uint16_t(state.gamepad.buttons);
    for (const int16_t v : {int16_t(state.gamepad.thumb_ly), int16_t(state.gamepad.thumb_ry)}) {
      const float f = std::clamp(float(v) / 32767.0f, -1.0f, 1.0f);
      if (std::abs(f) > kStickDeadZone && std::abs(f) > std::abs(stick)) {
        stick = f;
      }
    }
  }
  // Buttons held when the panel opened count only once released and pressed again.
  const uint16_t pressed = buttons & ~pad_last_;
  pad_last_ = buttons;
  if (pressed || stick != 0.0f) {
    pad_hints_ = true;
  }

  if (pressed & kCloseButtons) {
    close_requested_ = true;
  }
  if (pressed & kPrevTab) {
    tab_ = std::max(0, tab_ - 1);
  }
  if (pressed & kNextTab) {
    tab_ = std::min(2, tab_ + 1);
  }

  // Sticks: speed grows with the square of the tilt (past the dead zone), so small tilts are
  // fine control and a full push flies. Up on the stick scrolls up.
  float scroll = 0.0f;
  if (stick != 0.0f) {
    const float tilt = (std::abs(stick) - kStickDeadZone) / (1.0f - kStickDeadZone);
    scroll -= std::copysign(tilt * tilt, stick) * kStickSpeed * dt;
  }
  // D-pad: one row per press, repeating while held; the step glides in (scroll_pending_).
  if (const uint16_t dir = buttons & kUpDown) {
    const float now = float(ImGui::GetTime());
    const bool fresh = (pressed & kUpDown) != 0;
    if (fresh || now >= pad_repeat_at_) {
      pad_repeat_at_ = now + (fresh ? kRepeatDelay : kRepeatEvery);
      scroll_pending_ += (dir & X_INPUT_GAMEPAD_DPAD_DOWN ? 1.0f : -1.0f) * (kRow + kRowGap);
    }
  }
  return scroll;
}

void AchievementsPanel::Sheet::OnDraw(ImGuiIO& io) {
  if (dismissed_) {
    return;
  }
  UseBackdrop(immediate_);
  const Theme& t = GetTheme();
  const float now = float(ImGui::GetTime());
  if (opened_ < 0.0f) {
    opened_ = now;
  }
  // Leaving: everything fades with ease-in and the sheet shrinks a touch, content first.
  float out = 0.0f;
  if (closing_) {
    if (closed_at_ < 0.0f) {
      closed_at_ = now;
    }
    out = EaseInCubic((now - closed_at_) / kExit);
    if (out >= 1.0f) {
      Close();  // deleted once this draw returns
      return;
    }
  }
  const float age = now - opened_;
  const float in = Rise(age, 0.05f, 0.3f) * (1.0f - Clamp01(out * 1.6f));  // content
  const float glass_in = Rise(age, 0.0f, 0.2f) * (1.0f - out);
  const float spring = Spring(age);
  const float dt = last_frame_ < 0.0f ? 0.0f : std::min(now - last_frame_, 0.1f);
  last_frame_ = now;
  // The footer shows the keys for whatever was used last.
  if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
    pad_hints_ = false;
  }
  // A closing sheet takes no input: the game has it back.
  const float stick_scroll = closing_ ? 0.0f : PollController(dt);

  // Dim the game behind the panel.
  ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize,
                                                Col(ImVec4(0.0f, 0.01f, 0.03f, 0.45f), glass_in));

  const float w = std::round(std::min(680.0f, io.DisplaySize.x - 48.0f));
  const float h = std::round(std::min(640.0f, io.DisplaySize.y - 48.0f));
  const ImVec2 pos(std::round((io.DisplaySize.x - w) * 0.5f),
                   std::round((io.DisplaySize.y - h) * 0.5f + (1.0f - in) * 8.0f));
  ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, kRowGap));
  // A thin thumb like the settings sheet's: ImGui insets the grab 2 px a side, leaving it 3 wide.
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 7.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 1.5f);
  ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(1, 1, 1, 0.22f * in));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImVec4(1, 1, 1, 0.32f * in));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImVec4(1, 1, 1, 0.40f * in));

  constexpr ImGuiWindowFlags kFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
  if (ImGui::Begin("##dock_achievements", nullptr, kFlags)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 min = pos;
    const ImVec2 max(pos.x + w, pos.y + h);
    // The sheet springs open from a little smaller. A big sheet needs more frost than a toast
    // to keep a busy game behind it quiet.
    {
      const float sc = (0.94f + 0.06f * spring) * (1.0f - 0.04f * out);
      const ImVec2 c((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
      const ImVec2 hs(w * 0.5f * sc, h * 0.5f * sc);
      const ImVec2 a(c.x - hs.x, c.y - hs.y), b(c.x + hs.x, c.y + hs.y);
      // Unclipped: the card's shadow reaches past the window, and the window's clip would cut it
      // off square at the corners.
      dl->PushClipRectFullScreen();
      DrawSheet(dl, a, b, glass_in, 32.0f);
      dl->PopClipRect();
      if (ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows)) {
        DrawGlint(dl, a, b, io.MousePos, 260.0f, 0.8f * in, 32.0f);
      }
    }

    const auto list = achievements_->ListAchievements();
    int unlocked = 0;
    uint32_t earned = 0, total = 0;
    for (const auto& a : list) {
      total += a.gamerscore;
      if (achievements_->IsUnlocked(a.id)) {
        ++unlocked;
        earned += a.gamerscore;
      }
    }
    const int count = int(list.size());
    const float fraction = count ? float(unlocked) / float(count) : 0.0f;

    // --- Header: game, title, summary; the ring on the right ---------------------------
    float y = min.y + 26.0f;
    if (!t.product.empty()) {
      DrawCaption(dl, ImVec2(min.x + kPad, y), Col(AccentText(t.accent), in), t.product);
    }
    y += FontSize(Font::kCaption) * 1.3f + 1.0f;
    DrawLabel(dl, Font::kDisplay, ImVec2(min.x + kPad - 1.0f, y), Col(t.text, in), "Achievements");
    y += FontSize(Font::kDisplay) * 1.3f + 4.0f;
    {
      float x = min.x + kPad;
      const std::string a = fmt::format("{} of {} unlocked", unlocked, count);
      DrawLabel(dl, Font::kBody, ImVec2(x, y), Col(t.text_dim, in), a);
      x += MeasureText(Font::kBody, a).x;
      DrawLabel(dl, Font::kBody, ImVec2(x, y), Col(t.text_faint, in), "   \xE2\x80\xA2   ");
      x += MeasureText(Font::kBody, "   \xE2\x80\xA2   ").x;
      const std::string g = fmt::format("{} / {} G", earned, total);
      DrawLabel(dl, Font::kBody, ImVec2(x, y), Col(t.reward, in), g);
    }

    const ImVec2 ring(max.x - kPad - 34.0f - 40.0f, min.y + kHeader * 0.5f + 4.0f);
    // The ring sits in a round glass well.
    DrawChip(dl, ImVec2(ring.x - 46.0f, ring.y - 46.0f), ImVec2(ring.x + 46.0f, ring.y + 46.0f), in,
             0.9f);
    DrawRing(dl, ring, 34.0f, 5.0f, fraction * Rise(age, 0.1f, 0.9f), t.accent, in);
    {
      const std::string pct = fmt::format("{}%", int(std::round(fraction * 100.0f)));
      const ImVec2 s = MeasureText(Font::kTitle, pct);
      DrawLabel(dl, Font::kTitle, ImVec2(ring.x - s.x * 0.5f, ring.y - s.y * 0.5f - 1.0f),
               Col(t.text, in), pct);
    }

    // Close button.
    {
      const ImVec2 c(max.x - 30.0f, min.y + 30.0f);
      ImGui::SetCursorScreenPos(ImVec2(c.x - 14.0f, c.y - 14.0f));
      const bool clicked = ImGui::InvisibleButton("##close", ImVec2(28, 28));
      const bool hovered = ImGui::IsItemHovered();
      DrawChip(dl, ImVec2(c.x - 14.0f, c.y - 14.0f), ImVec2(c.x + 14.0f, c.y + 14.0f), in,
               hovered ? 2.2f : 1.0f);
      DrawCross(dl, c, 8.0f, Col(hovered ? t.text : t.text_dim, in), 1.6f);
      if (clicked && !closing_) {
        close_requested_ = true;
      }
    }

    // --- Tabs: a glass segmented control; the selection is a brighter chip that glides --
    const float tabs_y = min.y + kHeader;
    {
      const int counts[] = {count, unlocked, count - unlocked};
      static constexpr const char* kNames[] = {"All", "Unlocked", "Locked"};
      float widths[3];
      float total_w = 0.0f;
      for (int i = 0; i < 3; ++i) {
        widths[i] = MeasureText(Font::kBody, kNames[i]).x + 7.0f +
                    CaptionWidth(fmt::format("{}", counts[i])) + 32.0f;
        total_w += widths[i];
      }
      // The track's edge lines up with the rows; the tabs sit 4 inside it.
      const ImVec2 track0(min.x + kPad, tabs_y - 4.0f);
      const ImVec2 track1(track0.x + total_w + 8.0f, tabs_y + kTabs + 4.0f);
      DrawChip(dl, track0, track1, in, 0.8f);
      float x = track0.x + 4.0f;
      float sel_x = x, sel_w = widths[0];
      for (int i = 0; i < 3; ++i) {
        if (tab_ == i) {
          sel_x = x;
          sel_w = widths[i];
        }
        x += widths[i];
      }
      if (tab_x_ < 0.0f) {
        tab_x_ = sel_x - min.x;
        tab_w_ = sel_w;
      }
      const float follow = 1.0f - std::exp(-io.DeltaTime * 16.0f);
      tab_x_ += (sel_x - min.x - tab_x_) * follow;
      tab_w_ += (sel_w - tab_w_) * follow;
      DrawChip(dl, ImVec2(min.x + tab_x_, tabs_y), ImVec2(min.x + tab_x_ + tab_w_, tabs_y + kTabs), in,
               2.2f, -1.0f, ImVec4(t.accent.x, t.accent.y, t.accent.z, kThumbWash));

      x = track0.x + 4.0f;
      for (int i = 0; i < 3; ++i) {
        const std::string n = fmt::format("{}", counts[i]);
        ImGui::SetCursorScreenPos(ImVec2(x, tabs_y));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", ImVec2(widths[i], kTabs)) && !closing_) {
          tab_ = i;
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool on = tab_ == i;
        const float lx = x + 16.0f;
        const float ty = tabs_y + (kTabs - FontSize(Font::kBody) * 1.3f) * 0.5f;
        const float label_w = MeasureText(Font::kBody, kNames[i]).x;
        DrawLabel(dl, Font::kBody, ImVec2(lx, ty),
                  Col(on ? t.text : hovered ? t.text : t.text_dim, in), kNames[i]);
        DrawCaption(dl, ImVec2(lx + label_w + 7.0f, ty + 4.0f),
                    Col(on ? t.text : t.text_dim, in * (on ? 0.8f : 1.0f)), n);
        x += widths[i];
      }
    }

    // --- The list -----------------------------------------------------------------------
    const float list_top = tabs_y + kTabs + kTabsGap;
    const float list_h = max.y - kFooter - 4.0f - list_top;
    ImGui::SetCursorScreenPos(ImVec2(min.x + kPad - 8.0f, list_top));
    if (ImGui::BeginChild("##list", ImVec2(w - (kPad - 8.0f) * 2.0f, list_h), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav)) {
      ImDrawList* ldl = ImGui::GetWindowDrawList();
      if (list_tab_ != tab_) {
        list_tab_ = tab_;
        scroll_pending_ = 0.0f;
        ImGui::SetScrollY(0.0f);
      }
      // Controller scrolling: the stick directly, D-pad steps eased into place.
      {
        const float glide = scroll_pending_ * std::min(1.0f, dt * kGlide);
        const float before = ImGui::GetScrollY();
        const float after = std::clamp(before + stick_scroll + glide, 0.0f, ImGui::GetScrollMaxY());
        if (after != before) {
          ImGui::SetScrollY(after);
        }
        // Steps past either end are dropped rather than saved up.
        scroll_pending_ = (after == 0.0f || after == ImGui::GetScrollMaxY()) ? 0.0f
                                                                              : scroll_pending_ - glide;
        if (std::abs(scroll_pending_) < 0.5f) {
          scroll_pending_ = 0.0f;
        }
      }
      const float row_w = ImGui::GetContentRegionAvail().x - 10.0f;
      int shown = 0;
      for (const auto& a : list) {
        const bool done = achievements_->IsUnlocked(a.id);
        if ((tab_ == 1 && !done) || (tab_ == 2 && done)) {
          continue;
        }
        // Rows arrive one after another when the panel opens.
        const float ra = Rise(age, 0.06f + float(std::min(shown, 10)) * 0.03f, 0.35f) * in;
        ++shown;
        ImGui::PushID(int(a.id));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##row", ImVec2(row_w, kRow));
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        if (!ImGui::IsItemVisible()) {
          continue;
        }
        const ImVec2 p(p0.x + 8.0f + (1.0f - ra) * 12.0f, p0.y);
        const ImVec2 q(p0.x + row_w, p0.y + kRow);

        // Glass inside glass; earned ones catch a little more light. Corners concentric with
        // the icon's (12 padding + 12).
        DrawChip(ldl, p, q, ra, (done ? 1.25f : 0.8f) * (hovered ? 1.45f : 1.0f), 24.0f);
        if (hovered) {
          DrawGlint(ldl, p, q, io.MousePos, 90.0f, ra, 24.0f);
        }

        const ImVec2 icon(p.x + 12.0f, p.y + (kRow - kIcon) * 0.5f);
        DrawIcon(ldl, reinterpret_cast<ImTextureID>(icons_->GetIcon(a)), icon, kIcon, ra,
                 done ? 0.0f : 1.0f);
        DrawBadge(ldl, ImVec2(icon.x + kIcon - 3.0f, icon.y + kIcon - 3.0f), 8.0f, done, ra);

        // Points (and the day it was earned) on the right.
        const float right = q.x - 18.0f;
        DrawPoints(ldl, right, p.y + 15.0f, a.gamerscore, Col(done ? t.reward : t.text_dim, ra));
        float right_w = 60.0f;
        if (done) {
          const std::string day = FormatDay(achievements_->GetUnlockTime(a.id));
          if (!day.empty()) {
            const float dw = CaptionWidth(day);
            DrawCaption(ldl, ImVec2(right - dw, p.y + 43.0f), Col(t.text_dim, ra * 0.8f), day);
            right_w = std::max(right_w, dw);
          }
        }

        const float tx = icon.x + kIcon + 14.0f;
        const float text_w = right - right_w - 16.0f - tx;
        const std::string& desc = done ? a.description : a.unachieved_description;
        // Locked rows are quieter, but must still read over a busy game behind the glass.
        const ImVec4 locked_title = Mix(t.text_dim, t.text, 0.45f);
        DrawLabel(ldl, Font::kTitle, ImVec2(tx, p.y + 14.0f), Col(done ? t.text : locked_title, ra),
                 FitText(Font::kTitle, a.label, text_w));
        DrawLabel(ldl, Font::kBody, ImVec2(tx, p.y + 39.0f), Col(t.text_dim, ra * (done ? 1.0f : 0.85f)),
                 FitText(Font::kBody, desc.empty() ? std::string("Secret") : desc, text_w));
      }
      if (!shown) {
        const char* empty = count == 0  ? "This game has no achievements."
                            : tab_ == 1 ? "Nothing unlocked yet. Go play!"
                                        : "All unlocked. Nice!";
        const ImVec2 s = MeasureText(Font::kBody, empty);
        const ImVec2 wp = ImGui::GetWindowPos();
        DrawLabel(ldl, Font::kBody, ImVec2(wp.x + (ImGui::GetWindowWidth() - s.x) * 0.5f, wp.y + 40.0f),
                 Col(t.text_faint, in), empty);
      }

    }
    ImGui::EndChild();

    // --- Footer -------------------------------------------------------------------------
    const float fy = max.y - kFooter;
    dl->AddLine(ImVec2(min.x + kPad, fy), ImVec2(max.x - kPad, fy), Col(t.hairline, in), GetScale());
    const float line_h = FontSize(Font::kBody) * 1.3f;
    const std::string hint =
        pad_hints_ ? std::string("{pad:B} Close     {pad:LB} {pad:RB} Tabs")
        : close_key_.empty() ? std::string("Close")
                             : "{" + close_key_ + "} Close";
    DrawRichLine(dl, Font::kBody, ImVec2(min.x + kPad, fy + (kFooter - line_h) * 0.5f), in, hint,
                 t.text_dim);
    const char* saved = "Progress saves automatically";
    DrawCaption(dl,
                ImVec2(max.x - kPad - CaptionWidth(saved),
                       fy + (kFooter - FontSize(Font::kCaption)) * 0.5f - 1.0f),
                Col(t.text_faint, in), saved);

    // A click outside the panel closes it too.
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows |
                                ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
        age > 0.2f && !closing_) {
      close_requested_ = true;
    }
  }
  ImGui::End();
  ImGui::PopStyleColor(4);
  ImGui::PopStyleVar(5);

  // Once: the owner removes the panel on the UI thread's next turn.
  if (close_requested_ && !close_sent_ && !closing_ && close_) {
    close_sent_ = true;
    close_();
  }
}

}  // namespace dock
