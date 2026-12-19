// Dock UI controller watching for ReX games (SDK 0.10, dock_ui_rex): finds the controller pressed
// last, so Dock UI's button prompts (dock_pad.h) show that controller's buttons even with an
// Xbox and a PlayStation pad connected together.
//
// dock::App does all of this by itself. A game that wires Dock UI's pieces by hand:
//
//   input->SetDeviceAssignment(dock::WatchPadAssignment(std::make_unique<rex::input::SlotAssignment>()));
//   dock::SetupPadWatch(input);
//   input->SetActiveCallback([] { dock::OnInputRead(); return true; });
//
// A game that sets its own device assignment wraps it the same way, after dock::App's setup:
//
//   input->SetDeviceAssignment(dock::WatchPadAssignment(std::make_unique<MyAssignment>()));
//
// How: the wrapper learns each device's name and SDL GUID (vendor and product) and which player
// each feeds. During the game's own controller reads, at most every 50 ms, each player's state
// is read and the player whose pad has a new press, or a stick or trigger newly pushed, names
// its controller to dock::ReportPad. A player fed by several pads at once (a shared assignment)
// counts only when those pads are of one family.

#pragma once

#include <memory>

namespace rex::input {
class DeviceAssignment;
class InputSystem;
}  // namespace rex::input

namespace dock {

// Wraps a device assignment so the watch knows which pads feed which player.
std::unique_ptr<rex::input::DeviceAssignment> WatchPadAssignment(
    std::unique_ptr<rex::input::DeviceAssignment> inner);
// Watches `input`'s players (dock::SetPadWatcher). Null stops it.
void SetupPadWatch(rex::input::InputSystem* input);
// Call from the input system's active callback, which the drivers ask on every controller read:
// marks the read for the performance window (dock::perf::InputRead) and runs the pad watch.
void OnInputRead();

}  // namespace dock
