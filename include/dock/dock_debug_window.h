// Dock UI performance overlay, in two sizes that one key cycles through:
//
//   Counter: a small glass capsule in a corner with the frame rate and frame time (and the
//            frame generation rate when it is on). For playing with it up.
//   Window:  a compact card with the frame rate and frame time, a frame time graph and the
//            frame timing (range, 1% low, pacing), and frame generation when it is on.
//   Details: the window with its details section dropped open below: jitter, input latency,
//            the rate on screen and the game's own lines (extra_rows).
//
// Both read dock::perf (dock_perf.h), which the game feeds. Core layer: needs only ImGui, so
// it works on any host. ReX games on dock::App get it on F9 with nothing to write beyond
// feeding dock::perf (see dock_app.h).
//
//   dock::DebugWindow overlay({.toggle_key = "F9"});
//   overlay.Cycle();   // on the key: off -> counter -> window -> details -> off
//   // every frame while it shows:
//   if (!overlay.Draw(io)) { /* hidden and faded out */ }
//
// It never takes the mouse or the keyboard: the game plays on underneath.
//
// Style: docs/STYLE.md, "Performance window".

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

namespace dock {

// A line the game adds under the window's own ("Resolution", "2560 x 1440").
struct DebugRow {
  std::string label;
  std::string value;
};

enum class Corner { kTopLeft, kTopRight, kBottomLeft, kBottomRight };

enum class DebugMode { kHidden, kCounter, kWindow, kDetails };

struct DebugWindowOptions {
  Corner corner = Corner::kTopLeft;
  // The key that cycles it, drawn as a key cap in the window's footer. Empty: no footer.
  std::string toggle_key = "F9";
  // Frames the graph and the figures cover.
  size_t history = 240;
  // How often the figures change, in seconds, so they can be read. The graph moves every frame.
  float refresh_seconds = 0.25f;
  // The game's own lines, in the details section, asked for each time the figures change while
  // it is open.
  std::function<void(std::vector<DebugRow>& rows)> extra_rows;
  // Width of the window in Dock UI units (pixels at 1080p); the counter sizes to its text.
  float width = 260.0f;
  // Pixels per unit. 0: grows with the square root of the window's height, 0.85 at 1080p, 1.2
  // at 2160p (0.7 to 2).
  float scale = 0.0f;
};

class DebugWindow {
 public:
  explicit DebugWindow(DebugWindowOptions options = {});
  ~DebugWindow();
  DebugWindow(const DebugWindow&) = delete;
  DebugWindow& operator=(const DebugWindow&) = delete;

  // Shows the counter, the window (its details folded or open), or nothing. The one going
  // crossfades into the one coming; the details drop open and fold away.
  void SetMode(DebugMode mode);
  DebugMode mode() const;
  // Off -> counter -> window -> details -> off: what the key does.
  void Cycle();

  // The window (Open), and hidden (Close), for hosts that only want the window.
  void Open() { SetMode(DebugMode::kWindow); }
  void Close() { SetMode(DebugMode::kHidden); }
  // Showing something, or still fading out.
  bool IsOpen() const;

  // Draws into the current ImGui frame (the foreground draw list). False once hidden and faded.
  bool Draw(ImGuiIO& io);

 private:
  struct State;
  std::unique_ptr<State> s_;
};

}  // namespace dock
