// Dock UI controller glyphs: button prompts that match the controller in the player's hands.
//
// Buttons are named by their place on an Xbox pad (dock::PadButton::kA is the bottom face
// button), which is how XInput, SDL 3 and ImGui's gamepad keys read them. They are drawn as that
// controller shows them:
//
//   Xbox         A B X Y        LB RB  LT RT  View Menu   LS RS
//   PlayStation  ✕ ○ □ △        L1 R1  L2 R2  Share/Create Options  L3 R3
//   Nintendo     B A Y X        L R    ZL ZR  − +         LS RS
//
// (By place: Nintendo's bottom button is B, so the "accept" button reads B on a Switch pad.)
//
// In text, a prompt is a key cap written {pad:A}, {pad:LB}, {pad:Start}...: "{pad:B} Close".
// Every Dock UI hint uses them, so the settings sheet, the achievements panel and the toasts
// follow the controller by themselves.
//
// Which controller: PadStyle::kAuto (the default) looks at the connected controllers at most
// every 2 s: a Sony one gives PlayStation, a Nintendo one Nintendo, anything else Xbox. A host
// that knows better says so: SetPadStyle with the player's choice, or ReportPad with the USB ids
// of the controller last used. RECOMPLAUNCHER_PAD (xbox, playstation, nintendo), which
// RecompLauncher sets, counts when no Sony or Nintendo controller is seen (Steam Input can hide
// one behind a virtual Xbox pad).

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <imgui.h>

namespace dock {

enum class PadStyle { kAuto, kXbox, kPlayStation, kNintendo };

// By place on an Xbox pad.
enum class PadButton { kA, kB, kX, kY, kLB, kRB, kLT, kRT, kBack, kStart, kLS, kRS };

// The player's choice; kAuto follows the controllers. Any thread.
void SetPadStyle(PadStyle style);
// "auto", "xbox", "playstation" (or "ps"), "nintendo" (or "switch"); case ignored.
std::optional<PadStyle> ParsePadStyle(std::string_view text);
std::string_view PadStyleName(PadStyle style);  // "auto", "xbox", "playstation", "nintendo"
// The controller the player used last, by its USB vendor and product ids (an SDL host has them:
// SDL_GetGamepadVendor / SDL_GetGamepadProduct). Wins over the scan in kAuto. Any thread.
void ReportPad(uint16_t usb_vendor, uint16_t usb_product);
// The style prompts are drawn in now (never kAuto). UI thread.
PadStyle CurrentPadStyle();

// "Triangle", "Y", "X"...: a button's name in the current style, for sentences.
std::string PadButtonName(PadButton button);
// "{pad:Y}": the token that draws it in a line of text.
std::string PadToken(PadButton button);
// Reads "A", "LB", "Start"... (what follows "pad:" in a token); case ignored.
std::optional<PadButton> ParsePadButton(std::string_view name);

// A prompt `height` pixels tall, as a glass chip: round for face buttons (the PlayStation
// shapes are drawn, not typed), a capsule for the rest. Returns its width.
float PadCapWidth(PadButton button, float height);
float DrawPadCap(ImDrawList* dl, ImVec2 min, float height, PadButton button, float alpha);

}  // namespace dock
