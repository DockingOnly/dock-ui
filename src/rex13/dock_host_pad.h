// Dock UI on SDK 0.13: the controller as Dock UI's panels read it, inside dock_ui_rex13.
//
// Every pad SDL has opened (Xbox, DualSense, DualShock, Switch Pro), and what kind each is, for
// the button names; XInput when SDL's calls aren't there. SDL is called on the UI thread only,
// where the SDK pumps its events. Never through the SDK: its GetState can wait on the UI thread
// while it holds the input lock (it deadlocked NHL Legacy's menu, from the UI thread against a
// game thread holding the lock).

#pragma once

#include <cstdint>
#include <vector>

#include <dock/dock_pad.h>
#include <dock/dock_settings.h>

namespace dock::rex13::host {

// XInput's button bits and axes (up is positive), and whose names its buttons go by.
struct Pad {
  bool connected = false;
  uint16_t buttons = 0;
  int16_t lx = 0, ly = 0, rx = 0, ry = 0;
  uint8_t lt = 0, rt = 0;
  PadStyle glyphs = PadStyle::kXbox;
  bool dualsense = false;
};

// A connected pad, with an id that stays its own while it stays connected (SDL's gamepad id; the
// XInput slot, high bit set, when SDL's calls aren't there).
struct OpenPad {
  uint32_t id = 0;
  Pad pad;
};

// UI thread. Every connected pad.
std::vector<OpenPad> ReadPads();
// UI thread. The pad in use: the first one with anything held, else the first one.
Pad ReadPad();
// The sheet's view of it.
PadState ToPadState(const Pad& pad);
// A new press, or a stick or trigger past its dead zone, since `last` (the buttons the caller
// saw last time, which this updates).
bool PadUsed(const Pad& pad, uint16_t& last);

}  // namespace dock::rex13::host
