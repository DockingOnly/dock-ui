// Dock UI controller watching for ReXGlue SDK 0.13 (dock_ui_rex13): finds the controller pressed
// last, so Dock UI's button prompts (dock_pad.h) show that controller's buttons even with an
// Xbox and a PlayStation pad connected together.
//
//   dock::rex13::WatchPads(GetInput());   // once, after the input system exists
//   dock::PollPads();                      // once a frame or more (the game's swap hook)
//   dock::rex13::UnwatchPads();            // before the input system goes
//
// How: at most every 50 ms, each player's state is read, and the player whose pad has a new
// press, or a stick or trigger newly pushed, names its pad through the SDK's GetPadInfo (which
// follows the pad that player used last, so a player fed by two pads counts too). While a
// menu hides the pads from the game the SDK reads them as idle, so the prompts keep the pad
// pressed before the menu opened, and follow a change of pad within one player.

#pragma once

namespace rex::hid {
class IInputSystem;
}  // namespace rex::hid

namespace dock::rex13 {

void WatchPads(rex::hid::IInputSystem& input);
void UnwatchPads();

}  // namespace dock::rex13
