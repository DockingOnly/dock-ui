// Dock UI performance window. See dock_debug_window.h.

#include <dock/dock_debug_window.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

#include <dock/dock_perf.h>
#include <dock/dock_ui.h>

namespace dock {
namespace {

using Clock = std::chrono::steady_clock;

// Layout, in units (pixels at 1080p).
constexpr float kMargin = 24.0f;   // from the window's edges
constexpr float kPad = 20.0f;      // inside the card
constexpr float kRound = 22.0f;
constexpr float kGraphH = 84.0f;
constexpr float kRowH = 24.0f;
constexpr float kChipH = 30.0f;
constexpr float kEnter = 0.22f;
constexpr float kExit = 0.16f;
// Past this with no new frame the game counts as paused, and the rate as stale.
constexpr double kIdleSeconds = 0.5;

std::string Format(const char* fmt, double a) {
  char buf[64];
  std::snprintf(buf, sizeof(buf), fmt, a);
  return buf;
}

std::string Format(const char* fmt, double a, double b) {
  char buf[96];
  std::snprintf(buf, sizeof(buf), fmt, a, b);
  return buf;
}

std::string Percent(double share) { return Format("%.0f%%", share * 100.0); }

// The graph's top: a round number of milliseconds a little above the frames shown, at least
// twice the pace so the guide line sits halfway or lower.
float GraphTop(const perf::Snapshot& snap) {
  float top = float(std::max(snap.pace_ms * 2.0, double(snap.frame_ms_max) * 1.1));
  top = std::min(top, float(std::max(snap.pace_ms * 6.0, 50.0)));
  static constexpr float kSteps[] = {5, 10, 20, 25, 40, 50, 75, 100, 150, 200, 250};
  for (float step : kSteps) {
    if (top <= step) return step;
  }
  return 250.0f;
}

}  // namespace

struct DebugWindow::State {
  DebugWindowOptions o;
  bool open = false;
  float opened_at = -1.0f;
  float closed_at = -1.0f;
  float s = 1.0f;  // pixels per unit this frame
  const Clock::time_point epoch = Clock::now();

  // The figures as last refreshed, and the game's own lines with them.
  perf::Snapshot shown;
  std::vector<DebugRow> extra;
  float refreshed_at = -1.0f;
  float graph_top = 0.0f;  // eased, so the scale doesn't jump

  float Now() const { return std::chrono::duration<float>(Clock::now() - epoch).count(); }
  float U(float units) const { return std::round(units * s); }

  // The rows under the graph, as {label, value, gold}.
  struct Line {
    std::string label, value;
    bool warn = false;
  };
  std::vector<Line> Lines() const {
    const perf::Snapshot& p = shown;
    std::vector<Line> lines;
    if (p.frame_ms.empty()) return lines;
    lines.push_back({"Frame time", Format("%.2f ms avg", p.frame_ms_avg) +
                                       Format("  \xC2\xB7  %.1f\xE2\x80\x93%.1f", p.frame_ms_min,
                                              p.frame_ms_max)});
    lines.push_back({"1% low", Format("%.0f fps", p.low_1pct_fps)});
    lines.push_back({"Jitter", Format("%.2f ms", p.jitter_ms), p.jitter_ms > 2.0});
    std::string pacing = Percent(p.on_time) + " on time";
    if (p.early >= 0.01) pacing += "  \xC2\xB7  " + Percent(p.early) + " early";
    pacing += "  \xC2\xB7  " + Percent(p.late) + " late";
    if (p.missed > 0.0) pacing += "  \xC2\xB7  " + Percent(p.missed) + " missed";
    lines.push_back({"Pacing", pacing, p.missed >= 0.01});
    if (p.has_latency) {
      lines.push_back({p.latency_to_present ? "Input to screen" : "Input to swap",
                       Format("%.1f ms avg  \xC2\xB7  %.1f p95", p.latency_avg_ms, p.latency_p95_ms)});
    } else {
      lines.push_back({"Input latency", "No input read yet"});
    }
    if (p.has_presents && !p.frame_gen.active) {
      lines.push_back({"On screen", Format("%.0f fps", p.present_fps)});
    }
    for (const DebugRow& row : extra) lines.push_back({row.label, row.value});
    return lines;
  }

  bool HasFrameGen() const { return shown.frame_gen.active && !shown.frame_ms.empty(); }
  bool Idle() const { return shown.frames > 0 && shown.seconds_idle > kIdleSeconds; }

  float HeightUnits(size_t lines) const {
    float h = kPad;
    h += 18.0f;              // caption
    h += 40.0f;              // the frame rate
    if (HasFrameGen()) h += kChipH;
    h += 10.0f + kGraphH;    // graph
    h += 12.0f + kRowH * float(lines);
    if (!o.toggle_key.empty()) h += 8.0f + 26.0f;
    return h + kPad - 4.0f;
  }

  void DrawHeader(ImDrawList* dl, ImVec2 min, float right, float alpha, float& y) {
    const Theme& t = GetTheme();
    DrawCaption(dl, ImVec2(min.x + U(kPad), y), Col(AccentText(t.accent), alpha), "Performance");
    std::string tag;
    if (Idle()) {
      tag = "Paused";
    } else if (shown.target_fps > 0.0) {
      tag = Format("Target %.0f", shown.target_fps);
    }
    if (!tag.empty()) {
      const ImVec4 color = Idle() ? t.reward : t.text_faint;
      DrawCaption(dl, ImVec2(right - CaptionWidth(tag), y), Col(color, alpha), tag);
    }
    y += U(18.0f);

    // The frame rate, large, with the frame time beside it.
    const bool none = shown.frame_ms.empty();
    const std::string fps = none ? "\xE2\x80\x93" : Format("%.0f", shown.fps);
    const float stale = Idle() ? 0.45f : 1.0f;
    DrawLabel(dl, Font::kDisplay, ImVec2(min.x + U(kPad), y), Col(t.text, alpha * stale), fps);
    const ImVec2 big = MeasureText(Font::kDisplay, fps);
    DrawCaption(dl, ImVec2(min.x + U(kPad) + big.x + U(6.0f), y + big.y - FontSize(Font::kCaption) - U(6.0f)),
                Col(t.text_dim, alpha), "FPS");
    if (!none) {
      const std::string ms = Format("%.2f ms", shown.frame_ms_avg);
      const ImVec2 ms_size = MeasureText(Font::kTitle, ms);
      DrawLabel(dl, Font::kTitle, ImVec2(right - ms_size.x, y + U(2.0f)), Col(t.text, alpha * stale), ms);
      DrawCaption(dl, ImVec2(right - CaptionWidth("Frame time"), y + U(2.0f) + ms_size.y + U(1.0f)),
                  Col(t.text_faint, alpha), "Frame time");
    } else {
      const std::string wait = "Waiting for the first frame";
      DrawLabel(dl, Font::kBody, ImVec2(right - MeasureText(Font::kBody, wait).x, y + U(8.0f)),
                Col(t.text_dim, alpha), wait);
    }
    y += U(40.0f);
  }

  // A glass chip with the frame generation rate, in the accent.
  void DrawFrameGen(ImDrawList* dl, ImVec2 min, float right, float alpha, float& y) {
    const Theme& t = GetTheme();
    const ImVec2 a(min.x + U(kPad), y);
    const ImVec2 b(right, y + U(kChipH));
    DrawChip(dl, a, b, alpha, 1.4f);
    // A soft accent wash, so it reads as on.
    dl->AddRectFilled(a, b, Col(t.accent, alpha * 0.10f), U(kChipH) * 0.5f);
    const perf::FrameGen& fg = shown.frame_gen;
    std::string caption = "Frame gen";
    if (!fg.name.empty()) caption += "  \xC2\xB7  " + fg.name;
    caption += Format("  \xC3\x97%.0f", double(fg.multiplier));
    const float cy = a.y + (U(kChipH) - FontSize(Font::kCaption)) * 0.5f - U(1.0f);
    DrawCaption(dl, ImVec2(a.x + U(14.0f), cy), Col(AccentText(t.accent), alpha), caption);
    const std::string rate = Format("%.0f fps on screen", shown.frame_gen_fps);
    const ImVec2 size = MeasureText(Font::kBody, rate);
    DrawLabel(dl, Font::kBody, ImVec2(b.x - U(14.0f) - size.x, a.y + (U(kChipH) - size.y) * 0.5f),
              Col(t.text, alpha), rate);
    y += U(kChipH);
  }

  // Frame times as bars, newest on the right, with a guide line at the pace. Late frames turn
  // gold as they grow; missed ones are full gold.
  void DrawGraph(ImDrawList* dl, ImVec2 min, float right, float alpha, float dt, const perf::Snapshot& live,
                 float& y) {
    const Theme& t = GetTheme();
    y += U(10.0f);
    const ImVec2 a(min.x + U(kPad), y);
    const ImVec2 b(right, y + U(kGraphH));
    DrawChip(dl, a, b, alpha, 0.7f, U(12.0f));
    y = b.y;

    const float target = GraphTop(live);
    graph_top = graph_top <= 0.0f ? target : graph_top + (target - graph_top) * std::min(1.0f, dt * 6.0f);
    const float top = std::max(graph_top, 1.0f);
    const float inset = U(6.0f);
    const ImVec2 g0(a.x + inset, a.y + inset + U(4.0f));
    const ImVec2 g1(b.x - inset, b.y - inset);
    const float gh = g1.y - g0.y;
    const auto y_of = [&](float ms) { return g1.y - gh * std::clamp(ms / top, 0.0f, 1.0f); };

    const size_t n = live.frame_ms.size();
    const size_t slots = std::max<size_t>(o.history, 1);
    const float bw = (g1.x - g0.x) / float(slots);
    const float pace = float(live.pace_ms > 0.0 ? live.pace_ms : 16.7);
    for (size_t i = 0; i < n; ++i) {
      const float ms = live.frame_ms[i];
      const float x0 = g1.x - bw * float(n - i);
      const float x1 = x0 + std::max(bw - (bw > 2.5f * s ? s : 0.0f), 1.0f);
      const float y0 = y_of(ms);
      // Gold creeps in past the pace's +2 ms, and is full at a missed frame.
      const float warm = Clamp01((ms - (pace + 2.0f)) / std::max(pace * 0.5f - 2.0f, 1.0f));
      const ImVec4 c = Mix(t.accent, t.reward, warm);
      // Per-vertex gradient: bright at the bar's top, fading toward the floor (no banding).
      dl->AddRectFilledMultiColor(ImVec2(x0, y0), ImVec2(x1, g1.y), Col(c, alpha * 0.85f),
                                  Col(c, alpha * 0.85f), Col(c, alpha * 0.18f), Col(c, alpha * 0.18f));
      if (ms > top) {
        // Off the top: a cap so the spike still shows.
        dl->AddRectFilled(ImVec2(x0, g0.y), ImVec2(x1, g0.y + U(2.0f)), Col(t.reward, alpha));
      }
    }
    // The guide and scale go over the bars.
    if (live.pace_ms > 0.0) {
      const float gy = std::round(y_of(float(live.pace_ms)));
      for (float x = g0.x; x < g1.x; x += U(6.0f)) {
        dl->AddLine(ImVec2(x, gy), ImVec2(std::min(x + U(3.0f), g1.x), gy), Col(t.text, alpha * 0.55f),
                    std::max(1.0f, s));
      }
      const std::string label = Format("%.1f", live.pace_ms);
      DrawCaption(dl, ImVec2(g1.x - CaptionWidth(label) - U(2.0f), gy - FontSize(Font::kCaption) - U(3.0f)),
                  Col(t.text_dim, alpha), label);
    }
    DrawCaption(dl, ImVec2(g0.x + U(2.0f), a.y + U(5.0f)), Col(t.text_faint, alpha * 0.8f),
                Format("%.0f ms", top));
  }

  void DrawRows(ImDrawList* dl, ImVec2 min, float right, float alpha, const std::vector<Line>& lines, float& y) {
    const Theme& t = GetTheme();
    y += U(12.0f);
    const float row = U(kRowH);
    for (size_t i = 0; i < lines.size(); ++i) {
      const Line& l = lines[i];
      const float ly = y + (row - FontSize(Font::kBody) * 1.25f) * 0.5f;
      DrawLabel(dl, Font::kBody, ImVec2(min.x + U(kPad), ly), Col(t.text_dim, alpha), l.label);
      const float label_w = MeasureText(Font::kBody, l.label).x + U(14.0f);
      const float room = right - (min.x + U(kPad) + label_w);
      const std::string value = FitText(Font::kBody, l.value, room);
      DrawLabel(dl, Font::kBody, ImVec2(right - MeasureText(Font::kBody, value).x, ly),
                Col(l.warn ? t.reward : t.text, alpha), value);
      if (i + 1 < lines.size()) {
        dl->AddLine(ImVec2(min.x + U(kPad), std::round(y + row)), ImVec2(right, std::round(y + row)),
                    Col(t.hairline, alpha * 0.6f));
      }
      y += row;
    }
  }

  void DrawFooter(ImDrawList* dl, float right, float alpha, float& y) {
    if (o.toggle_key.empty()) return;
    y += U(8.0f);
    const std::string line = "{" + o.toggle_key + "} Hide";
    const float w = RichLineWidth(Font::kBody, line);
    DrawRichLine(dl, Font::kBody, ImVec2(right - w, y), alpha * 0.75f, line);
    y += U(26.0f);
  }
};

DebugWindow::DebugWindow(DebugWindowOptions options) : s_(std::make_unique<State>()) {
  s_->o = std::move(options);
  s_->o.history = std::clamp<size_t>(s_->o.history, 30, 1024);
}

DebugWindow::~DebugWindow() = default;

void DebugWindow::Open() {
  State& st = *s_;
  if (st.open) return;
  const float now = st.Now();
  // Reopening during the fade-out picks up where it was.
  if (st.closed_at >= 0.0f) {
    const float out = Clamp01((now - st.closed_at) / kExit);
    st.opened_at = now - kEnter * (1.0f - out);
  } else {
    st.opened_at = now;
  }
  st.open = true;
  st.closed_at = -1.0f;
  st.refreshed_at = -1.0f;
}

void DebugWindow::Close() {
  State& st = *s_;
  if (!st.open) return;
  st.open = false;
  st.closed_at = st.Now();
}

void DebugWindow::Toggle() {
  if (s_->open) {
    Close();
  } else {
    Open();
  }
}

bool DebugWindow::IsOpen() const { return s_->open || s_->closed_at >= 0.0f; }

bool DebugWindow::Draw(ImGuiIO& io) {
  State& st = *s_;
  if (!st.open && st.closed_at < 0.0f) return false;
  const float now = st.Now();
  float alpha = Rise(now - st.opened_at, 0.0f, kEnter);
  if (!st.open) {
    const float out = EaseInCubic(Clamp01((now - st.closed_at) / kExit));
    if (out >= 1.0f) {
      st.closed_at = -1.0f;
      return false;
    }
    alpha *= 1.0f - out;
  }

  // The graph follows every frame; the figures change a few times a second so they can be read.
  const perf::Snapshot live = perf::Read(st.o.history);
  if (st.refreshed_at < 0.0f || now - st.refreshed_at >= st.o.refresh_seconds) {
    st.refreshed_at = now;
    st.shown = live;
    st.extra.clear();
    if (st.o.extra_rows) st.o.extra_rows(st.extra);
  }
  // Pausing shows at once, not at the next refresh.
  st.shown.seconds_idle = live.seconds_idle;

  float s = st.o.scale > 0.0f ? st.o.scale : std::clamp(io.DisplaySize.y / 1080.0f, 0.75f, 2.5f);
  s = std::max(0.3f, std::min(s, (io.DisplaySize.x - 2.0f * kMargin) / st.o.width));
  st.s = s;
  ScaleScope scale(s);

  const auto lines = st.Lines();
  const float w = st.U(st.o.width);
  const float h = st.U(st.HeightUnits(lines.size()));
  const float margin = st.U(kMargin);
  const bool right_side = st.o.corner == Corner::kTopRight || st.o.corner == Corner::kBottomRight;
  const bool bottom = st.o.corner == Corner::kBottomLeft || st.o.corner == Corner::kBottomRight;
  // Arrives with a short slide from its edge.
  const float slide = (1.0f - alpha) * st.U(8.0f) * (bottom ? 1.0f : -1.0f);
  const ImVec2 min(std::round(right_side ? io.DisplaySize.x - margin - w : margin),
                   std::round((bottom ? io.DisplaySize.y - margin - h : margin) + slide));
  const ImVec2 max(min.x + w, min.y + h);
  const float right = max.x - st.U(kPad);

  ImDrawList* dl = ImGui::GetForegroundDrawList();
  DrawCard(dl, min, max, alpha, ImVec4(0, 0, 0, 0), st.U(kRound));
  float y = min.y + st.U(kPad);
  st.DrawHeader(dl, min, right, alpha, y);
  if (st.HasFrameGen()) st.DrawFrameGen(dl, min, right, alpha, y);
  st.DrawGraph(dl, min, right, alpha, io.DeltaTime, live, y);
  st.DrawRows(dl, min, right, alpha, lines, y);
  st.DrawFooter(dl, right, alpha, y);
  return true;
}

}  // namespace dock
