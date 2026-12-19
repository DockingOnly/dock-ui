// Dock UI achievements sheet. See dock_achievements_sheet.h.
//
// The look is the SDK 0.10 panel's (src/rex/dock_achievements.cpp), drawn in units times the
// sheet's scale for hosts that hand ImGui the window's real pixels, with the list scrolled by
// hand as the settings sheet does, so the two sheets move alike.

#include <dock/dock_achievements_sheet.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include <dock/dock_ui.h>

namespace dock {
namespace {

// Units are pixels at 1080p. Padding, tabs, footer and the close button match the settings sheet.
constexpr float kWidth = 680.0f;
constexpr float kHeight = 640.0f;
constexpr float kPad = 32.0f;
constexpr float kHeader = 124.0f;
constexpr float kTabs = 36.0f;
constexpr float kTabsGap = 20.0f;
constexpr float kFooter = 58.0f;
constexpr float kThumbWash = 0.14f;
constexpr float kRow = 72.0f;
constexpr float kRowGap = 8.0f;
constexpr float kIcon = 48.0f;
constexpr float kRounding = 32.0f;

// Controller feel, as the SDK 0.10 panel: stick dead zone (fraction of full tilt), top stick
// scroll speed in units/s, D-pad hold delay and repeat, and how fast steps glide into place.
constexpr float kStickDeadZone = 0.24f;
constexpr float kStickSpeed = 1400.0f;
constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatEvery = 0.08f;
constexpr float kGlide = 14.0f;
constexpr float kExit = 0.2f;

// The keyboard's keys went down this frame (raw state: ImGui's nav owns the arrows).
bool Pressed(ImGuiKey key) {
  if (key < ImGuiKey_NamedKey_BEGIN || key >= ImGuiKey_NamedKey_END) return false;
  const ImGuiIO& io = ImGui::GetIO();
  const ImGuiKeyData& data = io.KeysData[key - ImGuiKey_NamedKey_BEGIN];
  if (!data.Down) return false;
  const float t = data.DownDuration, prev = t - io.DeltaTime;
  if (t == 0.0f) return true;
  if (t <= io.KeyRepeatDelay || io.KeyRepeatRate <= 0.0f) return false;
  const int now = int((t - io.KeyRepeatDelay) / io.KeyRepeatRate);
  const int before = int((prev - io.KeyRepeatDelay) / io.KeyRepeatRate);
  return prev < io.KeyRepeatDelay || now > before;
}

// "Dec 9, 2026" from a FILETIME; empty if unknown.
std::string FormatDay(uint64_t filetime) {
  constexpr uint64_t kUnixEpoch = 116444736000000000ull;
  if (filetime <= kUnixEpoch) return {};
  const std::time_t time = std::time_t((filetime - kUnixEpoch) / 10000000ull);
  std::tm local{};
#ifdef _WIN32
  if (localtime_s(&local, &time)) return {};
#else
  if (!localtime_r(&time, &local)) return {};
#endif
  static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  return std::string(kMonths[local.tm_mon]) + " " + std::to_string(local.tm_mday) + ", " +
         std::to_string(local.tm_year + 1900);
}

}  // namespace

struct AchievementsSheet::State {
  AchievementsSheetOptions o;
  std::vector<AchievementItem> list;
  bool stale = true;  // read the list at the next Draw
  float s = 1.0f;  // pixels per unit this frame
  float opened = -1.0f;
  float last_frame = -1.0f;
  bool closing = false;
  float closed_at = -1.0f;
  int tab = 0;  // 0 all, 1 unlocked, 2 locked
  float tab_x = -1.0f, tab_w = 0.0f;  // the selected tab's chip, gliding (units from the left)
  float scroll = 0.0f, scroll_to = 0.0f;  // units
  bool pad_hints = false;
  PadState pad;
  uint16_t pad_last = 0xFFFF;
  float pad_repeat_at = 0.0f;
  std::deque<SheetInput> sent;

  float U(float units) const { return units * s; }

  void Close() {
    if (closing) return;
    closing = true;
    closed_at = -1.0f;
    if (o.on_close) o.on_close();
  }
  void SelectTab(int index) {
    index = std::clamp(index, 0, 2);
    if (index == tab) return;
    tab = index;
    scroll = scroll_to = 0.0f;
  }
  void Handle(SheetInput in) {
    switch (in) {
      case SheetInput::kUp: scroll_to -= kRow + kRowGap; break;
      case SheetInput::kDown: scroll_to += kRow + kRowGap; break;
      case SheetInput::kLeft:
      case SheetInput::kPrevSection: SelectTab(tab - 1); break;
      case SheetInput::kRight:
      case SheetInput::kNextSection: SelectTab(tab + 1); break;
      case SheetInput::kClose: Close(); break;
      default: break;
    }
  }

  // Keys, the host's pad and a script; returns the stick's scroll this frame, in units.
  float HandleInput(float dt) {
    using I = SheetInput;
    const std::pair<ImGuiKey, I> keys[] = {
        {ImGuiKey_UpArrow, I::kUp},       {ImGuiKey_DownArrow, I::kDown},
        {ImGuiKey_LeftArrow, I::kLeft},   {ImGuiKey_RightArrow, I::kRight},
        {ImGuiKey_PageUp, I::kPrevSection}, {ImGuiKey_PageDown, I::kNextSection},
        {ImGuiKey_Escape, I::kClose},
    };
    for (const auto& [key, input] : keys) {
      if (Pressed(key)) {
        pad_hints = false;
        Handle(input);
      }
    }
    if (Pressed(ImGuiKey_Tab)) {
      pad_hints = false;
      Handle(ImGui::GetIO().KeyShift ? I::kPrevSection : I::kNextSection);
    }

    // The host's pad. Buttons held at open act once let go.
    const float now = float(ImGui::GetTime());
    const uint16_t held = pad.connected ? pad.buttons : 0;
    pad_last &= held;
    const uint16_t down = held & ~pad_last;
    pad_last = held;
    if (down) pad_hints = true;
    if (down & (PadState::kB | PadState::kBack)) Handle(I::kClose);
    if (down & (PadState::kLB | PadState::kLeft)) Handle(I::kPrevSection);
    if (down & (PadState::kRB | PadState::kRight)) Handle(I::kNextSection);
    if (const uint16_t dir = held & (PadState::kUp | PadState::kDown)) {
      const bool fresh = (down & (PadState::kUp | PadState::kDown)) != 0;
      if (fresh || now >= pad_repeat_at) {
        pad_repeat_at = now + (fresh ? kRepeatDelay : kRepeatEvery);
        Handle(dir & PadState::kDown ? I::kDown : I::kUp);
      }
    }
    while (!sent.empty()) {
      const I in = sent.front();
      sent.pop_front();
      pad_hints = true;
      Handle(in);
    }
    // The stick: speed grows with the square of the tilt past the dead zone.
    const float stick = pad.connected ? std::clamp(float(pad.left_y) / 32767.0f, -1.0f, 1.0f) : 0.0f;
    if (std::abs(stick) <= kStickDeadZone) return 0.0f;
    pad_hints = true;
    const float tilt = (std::abs(stick) - kStickDeadZone) / (1.0f - kStickDeadZone);
    return -std::copysign(tilt * tilt, stick) * kStickSpeed * dt;
  }

  void DrawPoints(ImDrawList* dl, float right, float y, uint32_t points, ImU32 color) const {
    const std::string text = std::to_string(points);
    const float g = CaptionWidth("G");
    const float w = MeasureText(Font::kTitle, text).x;
    DrawLabel(dl, Font::kTitle, ImVec2(right - g - U(3.0f) - w, y), color, text);
    DrawCaption(dl, ImVec2(right - g, y + FontSize(Font::kTitle) - FontSize(Font::kCaption) - U(2.0f)),
                color, "G");
  }
};

AchievementsSheet::AchievementsSheet(AchievementsSheetOptions options)
    : s_(std::make_unique<State>()) {
  s_->o = std::move(options);
}
AchievementsSheet::~AchievementsSheet() = default;

void AchievementsSheet::Open() {
  State& st = *s_;
  st.opened = st.last_frame = st.closed_at = -1.0f;
  st.closing = false;
  st.tab = 0;
  st.tab_x = -1.0f;
  st.scroll = st.scroll_to = 0.0f;
  st.pad_last = 0xFFFF;
  st.sent.clear();
  Refresh();
}

void AchievementsSheet::Close() { s_->Close(); }
bool AchievementsSheet::closing() const { return s_->closing; }
// Read at the next Draw, inside the host's frame: a list that makes icon textures needs ImGui's
// context, which a host may only set while it draws.
void AchievementsSheet::Refresh() { s_->stale = true; }
void AchievementsSheet::SetPad(const PadState& pad) { s_->pad = pad; }
void AchievementsSheet::SetPadHints(bool pad) { s_->pad_hints = pad; }
void AchievementsSheet::Send(SheetInput input) { s_->sent.push_back(input); }

bool AchievementsSheet::Draw(ImGuiIO& io) {
  State& st = *s_;
  const Theme& t = GetTheme();
  const float now = float(ImGui::GetTime());
  if (st.stale) {
    st.stale = false;
    if (st.o.list) st.list = st.o.list();
  }
  if (st.opened < 0.0f) st.opened = now;
  const float age = now - st.opened;
  const float dt = st.last_frame < 0.0f ? 0.0f : std::min(now - st.last_frame, 0.1f);
  st.last_frame = now;

  float out = 0.0f;
  if (st.closing) {
    if (st.closed_at < 0.0f) st.closed_at = now;
    out = EaseInCubic(Clamp01((now - st.closed_at) / kExit));
    if (out >= 1.0f) return false;
  }
  const float in = Rise(age, 0.05f, 0.3f) * (1.0f - Clamp01(out * 1.6f));  // content
  const float glass_in = Rise(age, 0.0f, 0.2f) * (1.0f - out);
  const float spring = Spring(age);

  float s = st.o.scale > 0.0f ? st.o.scale : std::clamp(io.DisplaySize.y / 1080.0f, 0.9f, 2.5f);
  s = std::min({s, (io.DisplaySize.y - 24.0f) / kHeight, (io.DisplaySize.x - 24.0f) / kWidth});
  s = std::max(s, 0.3f);
  st.s = s;
  ScaleScope scale(s);

  if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) st.pad_hints = false;
  const float stick_scroll = st.closing ? 0.0f : st.HandleInput(dt);

  const float w = std::round(kWidth * s);
  const float h = std::round(kHeight * s);
  const ImVec2 pos(std::round((io.DisplaySize.x - w) * 0.5f),
                   std::round((io.DisplaySize.y - h) * 0.5f + (1.0f - in) * 8.0f * s));
  const ImVec2 min = pos;
  const ImVec2 max(pos.x + w, pos.y + h);

  if (st.o.dim) {
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize,
                                                  Col(ImVec4(0.0f, 0.01f, 0.03f, 0.45f), glass_in));
  }

  // The counts.
  int unlocked = 0;
  uint32_t earned = 0, total = 0;
  for (const AchievementItem& a : st.list) {
    total += a.gamerscore;
    if (a.unlocked) {
      ++unlocked;
      earned += a.gamerscore;
    }
  }
  const int count = int(st.list.size());
  const float fraction = count ? float(unlocked) / float(count) : 0.0f;

  ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  constexpr ImGuiWindowFlags kFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
  bool close_clicked = false;
  if (ImGui::Begin("##dock_achievements_sheet", nullptr, kFlags)) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // The sheet springs open from a little smaller, and shrinks a touch as it leaves.
    {
      const float sc = (0.94f + 0.06f * spring) * (1.0f - 0.04f * out);
      const ImVec2 c((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
      const ImVec2 hs(w * 0.5f * sc, h * 0.5f * sc);
      const ImVec2 a(c.x - hs.x, c.y - hs.y), b(c.x + hs.x, c.y + hs.y);
      dl->PushClipRectFullScreen();  // the shadow reaches past the window
      DrawSheet(dl, a, b, glass_in, st.U(kRounding));
      dl->PopClipRect();
      if (!st.closing && ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows)) {
        DrawGlint(dl, a, b, io.MousePos, st.U(260.0f), 0.8f * in, st.U(kRounding));
      }
    }

    // --- Header: game, title, summary; the ring on the right ---------------------------------
    float y = min.y + st.U(26.0f);
    if (!t.product.empty()) {
      DrawCaption(dl, ImVec2(min.x + st.U(kPad), y), Col(AccentText(t.accent), in), t.product);
    }
    y += FontSize(Font::kCaption) * 1.3f + st.U(1.0f);
    DrawLabel(dl, Font::kDisplay, ImVec2(min.x + st.U(kPad - 1.0f), y), Col(t.text, in), "Achievements");
    y += FontSize(Font::kDisplay) * 1.3f + st.U(4.0f);
    {
      float x = min.x + st.U(kPad);
      const std::string a = std::to_string(unlocked) + " of " + std::to_string(count) + " unlocked";
      DrawLabel(dl, Font::kBody, ImVec2(x, y), Col(t.text_dim, in), a);
      x += MeasureText(Font::kBody, a).x;
      const char* dot = "   \xE2\x80\xA2   ";
      DrawLabel(dl, Font::kBody, ImVec2(x, y), Col(t.text_faint, in), dot);
      x += MeasureText(Font::kBody, dot).x;
      DrawLabel(dl, Font::kBody, ImVec2(x, y), Col(t.reward, in),
                std::to_string(earned) + " / " + std::to_string(total) + " G");
    }
    const ImVec2 ring(max.x - st.U(kPad + 34.0f + 40.0f), min.y + st.U(kHeader * 0.5f + 4.0f));
    DrawChip(dl, ImVec2(ring.x - st.U(46.0f), ring.y - st.U(46.0f)),
             ImVec2(ring.x + st.U(46.0f), ring.y + st.U(46.0f)), in, 0.9f);
    DrawRing(dl, ring, st.U(34.0f), st.U(5.0f), fraction * Rise(age, 0.1f, 0.9f), t.accent, in);
    {
      const std::string pct = std::to_string(int(std::round(fraction * 100.0f))) + "%";
      const ImVec2 sz = MeasureText(Font::kTitle, pct);
      DrawLabel(dl, Font::kTitle, ImVec2(ring.x - sz.x * 0.5f, ring.y - sz.y * 0.5f - st.U(1.0f)),
                Col(t.text, in), pct);
    }
    // Close button.
    {
      const ImVec2 c(max.x - st.U(30.0f), min.y + st.U(30.0f));
      const float r = st.U(14.0f);
      ImGui::SetCursorScreenPos(ImVec2(c.x - r, c.y - r));
      close_clicked = ImGui::InvisibleButton("##close", ImVec2(2 * r, 2 * r));
      const bool hovered = ImGui::IsItemHovered();
      DrawChip(dl, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), in, hovered ? 2.2f : 1.0f);
      DrawCross(dl, c, st.U(8.0f), Col(hovered ? t.text : t.text_dim, in), st.U(1.6f));
    }

    // --- Tabs: a glass segmented control; the selection glides ---------------------------------
    const float tabs_y = min.y + st.U(kHeader);
    {
      const int counts[] = {count, unlocked, count - unlocked};
      static constexpr const char* kNames[] = {"All", "Unlocked", "Locked"};
      float widths[3];
      float total_w = 0.0f;
      for (int i = 0; i < 3; ++i) {
        widths[i] = MeasureText(Font::kBody, kNames[i]).x + st.U(7.0f) +
                    CaptionWidth(std::to_string(counts[i])) + st.U(32.0f);
        total_w += widths[i];
      }
      const ImVec2 track0(min.x + st.U(kPad), tabs_y - st.U(4.0f));
      const ImVec2 track1(track0.x + total_w + st.U(8.0f), tabs_y + st.U(kTabs + 4.0f));
      DrawChip(dl, track0, track1, in, 0.8f);
      float x = track0.x + st.U(4.0f);
      float sel_x = x, sel_w = widths[0];
      for (int i = 0; i < 3; ++i) {
        if (st.tab == i) {
          sel_x = x;
          sel_w = widths[i];
        }
        x += widths[i];
      }
      if (st.tab_x < 0.0f) {
        st.tab_x = (sel_x - min.x) / s;
        st.tab_w = sel_w / s;
      }
      const float follow = 1.0f - std::exp(-dt * 16.0f);
      st.tab_x += ((sel_x - min.x) / s - st.tab_x) * follow;
      st.tab_w += (sel_w / s - st.tab_w) * follow;
      DrawChip(dl, ImVec2(min.x + st.U(st.tab_x), tabs_y),
               ImVec2(min.x + st.U(st.tab_x + st.tab_w), tabs_y + st.U(kTabs)), in, 2.2f, -1.0f,
               ImVec4(t.accent.x, t.accent.y, t.accent.z, kThumbWash));
      x = track0.x + st.U(4.0f);
      for (int i = 0; i < 3; ++i) {
        ImGui::SetCursorScreenPos(ImVec2(x, tabs_y));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", ImVec2(widths[i], st.U(kTabs))) && !st.closing) {
          st.pad_hints = false;
          st.SelectTab(i);
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool on = st.tab == i;
        const float lx = x + st.U(16.0f);
        const float ty = tabs_y + (st.U(kTabs) - FontSize(Font::kBody) * 1.3f) * 0.5f;
        DrawLabel(dl, Font::kBody, ImVec2(lx, ty), Col(on || hovered ? t.text : t.text_dim, in), kNames[i]);
        DrawCaption(dl, ImVec2(lx + MeasureText(Font::kBody, kNames[i]).x + st.U(7.0f), ty + st.U(4.0f)),
                    Col(on ? t.text : t.text_dim, in * (on ? 0.8f : 1.0f)), std::to_string(counts[i]));
        x += widths[i];
      }
    }

    // --- The list, scrolled by hand ---------------------------------------------------------------
    std::vector<const AchievementItem*> shown;
    for (const AchievementItem& a : st.list) {
      if ((st.tab == 1 && !a.unlocked) || (st.tab == 2 && a.unlocked)) continue;
      shown.push_back(&a);
    }
    const float list_top = tabs_y + st.U(kTabs + kTabsGap);
    const float list_bottom = max.y - st.U(kFooter + 4.0f);
    const float list_units = (list_bottom - list_top) / s;
    const float step = kRow + kRowGap;
    const float content = shown.empty() ? 0.0f : float(shown.size()) * step - kRowGap;
    const float most = std::max(0.0f, content - list_units);
    const float x0 = min.x + st.U(kPad);
    const float x1 = max.x - st.U(kPad);
    const bool over_list = io.MousePos.x >= x0 && io.MousePos.x < x1 && io.MousePos.y >= list_top &&
                           io.MousePos.y < list_bottom;
    if (over_list && io.MouseWheel != 0.0f && !st.closing) st.scroll_to -= io.MouseWheel * step;
    st.scroll_to = std::clamp(st.scroll_to + stick_scroll, 0.0f, most);
    st.scroll += (st.scroll_to - st.scroll) * std::min(1.0f, dt * kGlide);
    if (std::abs(st.scroll_to - st.scroll) < 0.05f || stick_scroll != 0.0f) st.scroll = st.scroll_to;

    dl->PushClipRect(ImVec2(x0 - st.U(4.0f), list_top - st.U(2.0f)), ImVec2(x1 + st.U(4.0f), list_bottom), true);
    const float row_w = x1 - x0 - (most > 0.0f ? st.U(10.0f) : 0.0f);
    for (size_t k = 0; k < shown.size(); ++k) {
      const AchievementItem& a = *shown[k];
      const float top = list_top + st.U(float(k) * step - st.scroll);
      if (top > list_bottom || top + st.U(kRow) < list_top) continue;
      // Rows arrive one after another when the sheet opens.
      const float ra = Rise(age, 0.06f + float(std::min<size_t>(k, 10)) * 0.03f, 0.35f) * in;
      const ImVec2 p(x0 + (1.0f - ra) * st.U(12.0f), top);
      const ImVec2 q(x0 + row_w, top + st.U(kRow));
      const bool hovered = !st.closing && io.MousePos.x >= p.x && io.MousePos.x < q.x &&
                           io.MousePos.y >= std::max(p.y, list_top) &&
                           io.MousePos.y < std::min(q.y, list_bottom);
      DrawChip(dl, p, q, ra, (a.unlocked ? 1.25f : 0.8f) * (hovered ? 1.45f : 1.0f), st.U(24.0f));
      if (hovered) DrawGlint(dl, p, q, io.MousePos, st.U(90.0f), ra, st.U(24.0f));

      const ImVec2 icon(p.x + st.U(12.0f), p.y + st.U((kRow - kIcon) * 0.5f));
      DrawIcon(dl, a.icon, icon, st.U(kIcon), ra, a.unlocked ? 0.0f : 1.0f);
      DrawBadge(dl, ImVec2(icon.x + st.U(kIcon - 3.0f), icon.y + st.U(kIcon - 3.0f)), st.U(8.0f),
                a.unlocked, ra);

      const float right = q.x - st.U(18.0f);
      st.DrawPoints(dl, right, p.y + st.U(15.0f), a.gamerscore, Col(a.unlocked ? t.reward : t.text_dim, ra));
      float right_w = st.U(60.0f);
      if (a.unlocked) {
        const std::string day = FormatDay(a.unlock_time);
        if (!day.empty()) {
          const float dw = CaptionWidth(day);
          DrawCaption(dl, ImVec2(right - dw, p.y + st.U(43.0f)), Col(t.text_dim, ra * 0.8f), day);
          right_w = std::max(right_w, dw);
        }
      }
      const float tx = icon.x + st.U(kIcon + 14.0f);
      const float text_w = right - right_w - st.U(16.0f) - tx;
      const std::string& desc =
          a.unlocked || a.locked_description.empty() ? a.description : a.locked_description;
      const ImVec4 locked_title = Mix(t.text_dim, t.text, 0.45f);
      DrawLabel(dl, Font::kTitle, ImVec2(tx, p.y + st.U(14.0f)), Col(a.unlocked ? t.text : locked_title, ra),
                FitText(Font::kTitle, a.label, text_w));
      DrawLabel(dl, Font::kBody, ImVec2(tx, p.y + st.U(39.0f)), Col(t.text_dim, ra * (a.unlocked ? 1.0f : 0.85f)),
                FitText(Font::kBody, desc.empty() ? std::string("Secret") : desc, text_w));
    }
    if (shown.empty()) {
      const char* empty = count == 0     ? "This game has no achievements."
                          : st.tab == 1 ? "Nothing unlocked yet. Go play!"
                                        : "All unlocked. Nice!";
      const ImVec2 sz = MeasureText(Font::kBody, empty);
      DrawLabel(dl, Font::kBody, ImVec2((min.x + max.x - sz.x) * 0.5f, list_top + st.U(40.0f)),
                Col(t.text_faint, in), empty);
    }
    dl->PopClipRect();
    if (most > 0.0f) {  // a thin thumb right of the list
      const float list_h = list_bottom - list_top;
      const float thumb_h = std::max(st.U(24.0f), list_h * list_units / content);
      const float thumb_y = list_top + (list_h - thumb_h) * (st.scroll / most);
      dl->AddRectFilled(ImVec2(x1 - st.U(3.0f), thumb_y), ImVec2(x1, thumb_y + thumb_h),
                        Col(ImVec4(1, 1, 1, 0.22f), in), st.U(1.5f));
    }

    // --- Footer --------------------------------------------------------------------------------
    const float fy = max.y - st.U(kFooter);
    dl->AddLine(ImVec2(min.x + st.U(kPad), fy), ImVec2(max.x - st.U(kPad), fy), Col(t.hairline, in), s);
    const float line_h = FontSize(Font::kBody) * 1.3f;
    const std::string hint = st.pad_hints        ? std::string("{pad:B} Close     {pad:LB} {pad:RB} Tabs")
                             : st.o.close_key.empty() ? std::string("{Esc} Close     {Tab} Tabs")
                                                      : "{" + st.o.close_key + "} Close     {Tab} Tabs";
    DrawRichLine(dl, Font::kBody, ImVec2(min.x + st.U(kPad), fy + (st.U(kFooter) - line_h) * 0.5f), in,
                 hint, t.text_dim);
    const char* saved = "Progress saves automatically";
    DrawCaption(dl,
                ImVec2(max.x - st.U(kPad) - CaptionWidth(saved),
                       fy + (st.U(kFooter) - FontSize(Font::kCaption)) * 0.5f - st.U(1.0f)),
                Col(t.text_faint, in), saved);
  }
  ImGui::End();
  ImGui::PopStyleVar(3);

  // The close button, or a click outside the sheet.
  if (!st.closing && age > 0.2f &&
      (close_clicked ||
       (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && io.MousePos.x >= 0.0f &&
        (io.MousePos.x < min.x || io.MousePos.x > max.x || io.MousePos.y < min.y || io.MousePos.y > max.y)))) {
    st.Close();
  }
  return true;
}

}  // namespace dock
