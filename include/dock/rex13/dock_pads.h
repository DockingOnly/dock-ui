// Dock UI controller watching for ReXGlue SDK 0.13 (dock_ui_rex13): finds the controller pressed
// last, so Dock UI's button prompts (dock_pad.h) show that controller's buttons even with an
// Xbox and a PlayStation pad connected together.
//
//   dock::rex13::WatchPads(ui);    // once, with the SDK's IUISystem
//   dock::PollPads();              // once a frame or more (the game's swap hook), any thread
//   dock::rex13::UnwatchPads();    // before the UI system goes
//
// How: at most every 50 ms, PollPads posts one look to the UI thread, which reads every connected
// pad through the SDL the SDK loaded (XInput when SDL's calls aren't there), as the settings menu
// and the achievements panel do. The pad with a new press, or a stick or trigger newly pushed,
// gives the prompts its kind; when that pad is unplugged they go back to the connected
// controllers. Pads are read as they are, so a menu that hides them from the game doesn't hide
// them here.
//
// Never through the SDK's IInputSystem::GetState: it can wait on the UI thread while a game
// thread holds the input lock (NHL Legacy's deadlock, LOG 2026-12-14). Windows only for now: SDL
// is found by its DLL.

#pragma once

namespace rex::ui {
class IUISystem;
}  // namespace rex::ui

namespace dock::rex13 {

void WatchPads(rex::ui::IUISystem& ui);
void UnwatchPads();

}  // namespace dock::rex13
