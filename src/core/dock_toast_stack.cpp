// Dock UI toast stack. See dock_toast_stack.h.

#include <dock/dock_toast_stack.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <dock/dock_ui.h>

namespace dock {
namespace {

using Clock = std::chrono::steady_clock;

constexpr int kMaxVisible = 3;
constexpr float kGap = 10.0f;
constexpr float kEnter = 0.45f;
constexpr float kExit = 0.35f;
constexpr float kAchievementSeconds = 6.0f;
constexpr float kAchievementWidth = 400.0f;
constexpr float kAchievementHeight = 76.0f;

const Clock::time_point g_epoch = Clock::now();
float Now() { return std::chrono::duration<float>(Clock::now() - g_epoch).count(); }

std::vector<std::string_view> Lines(std::string_view text) {
  std::vector<std::string_view> lines;
  size_t at = 0;
  while (true) {
    const size_t nl = text.find('\n', at);
    lines.push_back(text.substr(at, nl == std::string_view::npos ? nl : nl - at));
    if (nl == std::string_view::npos) {
      return lines;
    }
    at = nl + 1;
  }
}

float LineHeight() { return std::round(FontSize(Font::kBody) * 1.3f); }
float CaptionHeight() { return std::round(FontSize(Font::kCaption) * 1.3f); }

ImVec2 NoticeSize(const Notice& n) {
  const auto lines = Lines(n.text);
  float width = n.caption.empty() ? 0.0f : CaptionWidth(n.caption);
  for (const auto line : lines) {
    width = std::max(width, RichLineWidth(Font::kBody, line));
  }
  const float height = 15.0f + (n.caption.empty() ? 0.0f : CaptionHeight() + 3.0f) +
                       LineHeight() * float(lines.size()) + 15.0f;
  return ImVec2(std::max(240.0f, std::round(width) + 24.0f + 24.0f), height);
}

// The bar along the bottom edge that runs down with the toast's time.
void DrawTimeBar(ImDrawList* dl, ImVec2 min, ImVec2 max, float left, ImVec4 color, float alpha) {
  // A short capsule centred on the bottom edge that draws in from both ends.
  const float full = std::min(120.0f, (max.x - min.x) * 0.3f);
  const float half = full * 0.5f * Clamp01(left);
  const float cx = (min.x + max.x) * 0.5f;
  const float y = max.y - 6.0f;
  if (half > 1.0f) {
    dl->AddRectFilled(ImVec2(cx - half, y), ImVec2(cx + half, y + 2.0f), Col(color, alpha * 0.55f),
                      1.0f);
  }
}

// The glass arrives like a drop settling: it springs out from a little smaller than its slot
// while the content fades in just behind it, and shrinks a touch as it leaves.
struct Morph {
  float glass;    // card opacity
  float content;  // text and icon opacity
  float scale_x, scale_y;
};

Morph MorphAt(float life, float seconds) {
  const float spring = Spring(life);
  const float out = EaseInCubic((life - seconds) / kExit);
  Morph m;
  m.glass = Rise(life, 0.0f, 0.22f) * (1.0f - out);
  m.content = Rise(life, 0.10f, 0.30f) * (1.0f - Clamp01(out * 1.6f));
  m.scale_x = (0.90f + 0.10f * spring) * (1.0f - 0.05f * out);
  m.scale_y = (0.78f + 0.22f * spring) * (1.0f - 0.08f * out);
  return m;
}

void DrawMorphedCard(ImDrawList* dl, ImVec2 min, ImVec2 max, const Morph& m, ImVec4 tint,
                     float rounding) {
  const ImVec2 c((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
  const ImVec2 h((max.x - min.x) * 0.5f * m.scale_x, (max.y - min.y) * 0.5f * m.scale_y);
  DrawCard(dl, ImVec2(c.x - h.x, c.y - h.y), ImVec2(c.x + h.x, c.y + h.y), m.glass, tint, rounding);
}

}  // namespace

float ToastStack::Seconds(const Item& item) {
  return item.unlock ? kAchievementSeconds : item.notice.seconds;
}

void ToastStack::DrawUnlock(ImDrawList* dl, const Item& item, ImVec2 min, float life,
                            ImTextureID texture) {
  const Theme& t = GetTheme();
  const Unlock& a = item.achievement;
  const ImVec2 max(min.x + kAchievementWidth, min.y + kAchievementHeight);
  // Corners concentric with the icon's: 14 padding + the icon's 12.
  const Morph m = MorphAt(life, kAchievementSeconds);
  DrawMorphedCard(dl, min, max, m, t.reward, 26.0f);
  const float alpha = m.content;

  // The icon pops in, with a ring of the reward colour spreading out behind it.
  const float icon = 48.0f;
  const ImVec2 icon_center(min.x + 14.0f + icon * 0.5f, min.y + kAchievementHeight * 0.5f);
  const float ping = Clamp01((life - 0.15f) / 0.8f);
  if (ping > 0.0f && ping < 1.0f) {
    dl->AddCircle(icon_center, icon * 0.5f + 22.0f * EaseOutCubic(ping),
                  Col(t.reward, alpha * 0.55f * (1.0f - ping)), 48, 2.0f);
  }
  const float pop = 0.86f + 0.14f * Rise(life, 0.05f, 0.5f);
  const float size = icon * pop;
  DrawIcon(dl, texture, ImVec2(icon_center.x - size * 0.5f, icon_center.y - size * 0.5f), size,
           alpha);

  // Gamerscore pill on the right.
  const std::string points = std::to_string(a.gamerscore);
  const float pw = MeasureText(Font::kTitle, points).x + 3.0f + CaptionWidth("G") + 20.0f;
  const ImVec2 p1(max.x - 18.0f, min.y + kAchievementHeight * 0.5f + 13.0f);
  const ImVec2 p0(p1.x - pw, p1.y - 26.0f);
  DrawChip(dl, p0, p1, alpha, 1.3f);
  const float th = MeasureText(Font::kTitle, points).y;
  DrawLabel(dl, Font::kTitle, ImVec2(p0.x + 10.0f, p0.y + (26.0f - th) * 0.5f - 1.0f),
           Col(t.reward, alpha), points);
  DrawCaption(dl,
              ImVec2(p0.x + 10.0f + MeasureText(Font::kTitle, points).x + 3.0f,
                     p0.y + (26.0f - FontSize(Font::kCaption)) * 0.5f),
              Col(t.reward, alpha * 0.8f), "G");

  const float tx = min.x + 14.0f + icon + 14.0f;
  const float text_w = p0.x - 12.0f - tx;
  const float block = CaptionHeight() + 2.0f + FontSize(Font::kTitle) * 1.25f;
  const float ty = min.y + (kAchievementHeight - block) * 0.5f;
  DrawCaption(dl, ImVec2(tx, ty), Col(t.reward, alpha), "Achievement unlocked");
  DrawLabel(dl, Font::kTitle, ImVec2(tx, ty + CaptionHeight() + 2.0f), Col(t.text, alpha),
           FitText(Font::kTitle, a.label, text_w));

  DrawSheen(dl, min, max, (life - 0.3f) / 1.1f, 0.10f, 26.0f);
  DrawTimeBar(dl, min, max, 1.0f - life / kAchievementSeconds, t.reward, alpha);
}

void ToastStack::DrawNotice(ImDrawList* dl, const Item& item, ImVec2 min, float life) {
  const Theme& t = GetTheme();
  const Notice& n = item.notice;
  const ImVec2 size = NoticeSize(n);
  const ImVec2 max(min.x + size.x, min.y + size.y);
  const ImVec4 color = n.reward ? t.reward : t.accent;
  const Morph m = MorphAt(life, n.seconds);
  DrawMorphedCard(dl, min, max, m, color, -1.0f);
  const float alpha = m.content;
  float y = min.y + 15.0f;
  const float x = min.x + 24.0f;
  if (!n.caption.empty()) {
    DrawCaption(dl, ImVec2(x, y), Col(AccentText(color), alpha), n.caption);
    y += CaptionHeight() + 3.0f;
  }
  for (const auto line : Lines(n.text)) {
    DrawRichLine(dl, Font::kBody, ImVec2(x, y), alpha, line);
    y += LineHeight();
  }
  if (n.reward) {
    DrawSheen(dl, min, max, (life - 0.3f) / 1.1f, 0.08f);
  }
  DrawTimeBar(dl, min, max, 1.0f - life / n.seconds, color, alpha);
}

void ToastStack::SetClock(std::function<double()> clock) {
  std::lock_guard lock(mutex_);
  clock_ = std::move(clock);
}

void ToastStack::Push(Notice notice) {
  Item item;
  item.notice = std::move(notice);
  item.notice.seconds = std::max(1.0f, item.notice.seconds);
  std::lock_guard lock(mutex_);
  items_.push_back(std::move(item));
}

void ToastStack::Push(Unlock unlock) {
  Item item;
  item.unlock = true;
  item.achievement = std::move(unlock);
  std::lock_guard lock(mutex_);
  items_.push_back(std::move(item));
}

bool ToastStack::Empty() const {
  std::lock_guard lock(mutex_);
  return items_.empty();
}

void ToastStack::Clear() {
  std::lock_guard lock(mutex_);
  items_.clear();
}

bool ToastStack::Draw(ImGuiIO& io, bool ready,
                      const std::function<ImTextureID(const Unlock&)>& icon) {
  std::lock_guard lock(mutex_);
  const float now = clock_ ? float(clock_()) : Now();

  // Start the first few; a toast that came up together with another waits a beat.
  float last_start = -1.0f;
  for (int i = 0; i < int(items_.size()) && i < kMaxVisible; ++i) {
    Item& item = items_[i];
    if (item.start < 0.0f && ready) {
      item.start = std::max(now, last_start + 0.15f);
    }
    last_start = item.start;
  }
  // Drop the finished ones.
  std::erase_if(items_, [&](const Item& item) {
    return item.start >= 0.0f && now - item.start > Seconds(item) + kExit;
  });
  if (items_.empty()) {
    return false;
  }

  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const float follow = 1.0f - std::exp(-io.DeltaTime * 14.0f);
  float slot = std::round(io.DisplaySize.y * 0.035f);
  for (int i = 0; i < int(items_.size()) && i < kMaxVisible; ++i) {
    Item& item = items_[i];
    if (item.start < 0.0f || now < item.start) {
      continue;
    }
    const ImVec2 size =
        item.unlock ? ImVec2(kAchievementWidth, kAchievementHeight) : NoticeSize(item.notice);
    if (!item.placed) {
      item.y = slot;
      item.placed = true;
    } else {
      item.y += (slot - item.y) * follow;
    }
    const float seconds = Seconds(item);
    const float life = now - item.start;
    const float in = Rise(life, 0.0f, kEnter);
    const float out = EaseInCubic((life - seconds) / kExit);
    const float lift = (1.0f - in) * -10.0f - out * 6.0f;
    const ImVec2 min(std::round((io.DisplaySize.x - size.x) * 0.5f), std::round(item.y + lift));
    // Each card fades by its own morph (MorphAt).
    if (item.unlock) {
      DrawUnlock(dl, item, min, life, icon ? icon(item.achievement) : ImTextureID{});
    } else {
      DrawNotice(dl, item, min, life);
    }
    // The ones below move up as this one leaves.
    slot += (size.y + kGap) * (1.0f - out);
  }
  return true;
}

}  // namespace dock
