// Dock UI performance window: a small glass card in a corner of the screen with the frame rate,
// a frame time graph, frame timing (lows, jitter, pacing), input latency, and the frame
// generation rate when frame generation is on. It reads dock::perf (dock_perf.h), which the
// game feeds.
//
// Core layer: needs only ImGui, so it works on any host. ReX games on dock::App get it on F9
// with nothing to write beyond feeding dock::perf (see dock_app.h).
//
//   dock::DebugWindow window({.toggle_key = "F9"});
//   window.Open();
//   // every frame while it shows:
//   if (!window.Draw(io)) { /* it has faded out */ }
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

struct DebugWindowOptions {
  Corner corner = Corner::kTopLeft;
  // The key that shows and hides it, drawn as a key cap in the footer. Empty: no footer.
  std::string toggle_key = "F9";
  // Frames the graph and the figures cover.
  size_t history = 240;
  // How often the figures change, in seconds, so they can be read. The graph moves every frame.
  float refresh_seconds = 0.25f;
  // The game's own lines, asked for each time the figures change.
  std::function<void(std::vector<DebugRow>& rows)> extra_rows;
  // Width in Dock UI units (pixels at 1080p).
  float width = 360.0f;
  // Pixels per unit. 0: the window's height over 1080 (at least 0.75).
  float scale = 0.0f;
};

class DebugWindow {
 public:
  explicit DebugWindow(DebugWindowOptions options = {});
  ~DebugWindow();
  DebugWindow(const DebugWindow&) = delete;
  DebugWindow& operator=(const DebugWindow&) = delete;

  void Open();
  // Starts the fade-out; Draw returns false once it ends.
  void Close();
  void Toggle();
  // Open, or still fading out.
  bool IsOpen() const;

  // Draws into the current ImGui frame (the foreground draw list). False once closed and faded.
  bool Draw(ImGuiIO& io);

 private:
  struct State;
  std::unique_ptr<State> s_;
};

}  // namespace dock
