// Dock UI toasts, the part every host shares: the stack of short cards at the top centre of the
// window (up to three at a time, the rest wait), sliding in and fading out, with a thin bar along
// the bottom that runs down as the toast's time passes. Achievement unlocks get the reward
// colour, their icon and a sweep of light; notices get the game's accent.
//
// It needs only ImGui and Dock UI's core. A host draws it from one of its ImGui dialogs each
// frame while it has toasts: the ReX layer's dock_toasts.h on SDK 0.10, rex13/dock_toasts.h on
// SDK 0.13.

#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>

#include <imgui.h>

#include <dock/dock_ui.h>

namespace dock {

struct Notice {
  // Small capitals above the text ("SCREENSHOT SAVED"); may be empty.
  std::string caption;
  // One or more lines; {F7} draws a key cap.
  std::string text;
  float seconds = 5.0f;
  // Reward colour and a light sweep, for unlocks.
  bool reward = false;
};

// An achievement unlock, as the toast shows it. The rest says which icon it has, for the host.
struct Unlock {
  std::string label;
  uint32_t gamerscore = 0;
  uint32_t id = 0;
  uint32_t image_id = 0;
  std::string icon_path;
};

class ToastStack {
 public:
  // Any thread.
  void Push(Notice notice);
  void Push(Unlock unlock);
  bool Empty() const;
  void Clear();
  // Seconds from any fixed point, for the toasts' timing. Null (the default): the steady clock, so
  // toasts keep time while the game stalls. Tests pass ImGui::GetTime. Before the first Draw.
  void SetClock(std::function<double()> clock);

  // Draws the toasts into the foreground. `ready`: whether the game has shown its first frame
  // (until then toasts wait, so none is spent on a black window). `icon` gives an unlock's icon
  // texture, or none (a plain badge shows). Returns false once nothing is left to draw. UI thread.
  bool Draw(ImGuiIO& io, bool ready, const std::function<IconTexture(const Unlock&)>& icon = {});

 private:
  struct Item {
    Notice notice;
    bool unlock = false;
    Unlock achievement;
    float start = -1.0f;  // when it came up; -1 while waiting
    float y = 0.0f;       // current top, eased towards its slot
    bool placed = false;
  };
  mutable std::mutex mutex_;
  std::deque<Item> items_;
  std::function<double()> clock_;

  static float Seconds(const Item& item);
  static void DrawNotice(ImDrawList* dl, const Item& item, ImVec2 min, float life);
  static void DrawUnlock(ImDrawList* dl, const Item& item, ImVec2 min, float life,
                         IconTexture texture);
};

}  // namespace dock
