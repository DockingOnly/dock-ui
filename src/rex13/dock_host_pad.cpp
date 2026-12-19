// Dock UI on SDK 0.13: the controller as Dock UI's panels read it. See dock_host_pad.h.
//
// The same reads as the settings menu (dock_settings_menu.cpp), which keeps its own copy for its
// cursor and logging.

#include "dock_host_pad.h"

#include <algorithm>
#include <cstdlib>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <xinput.h>
#endif

namespace dock::rex13::host {
namespace {

constexpr int kStickActive = 12000;  // past XInput's suggested dead zones (7849 left, 8689 right)
constexpr int kTriggerActive = 60;

bool Active(const Pad& p) {
  const auto past = [](int16_t v) { return std::abs(int(v)) > kStickActive; };
  return p.buttons != 0 || past(p.lx) || past(p.ly) || past(p.rx) || past(p.ry) ||
         p.lt > kTriggerActive || p.rt > kTriggerActive;
}

#ifdef _WIN32
struct SdlPads {
  uint32_t* (*get_gamepads)(int*) = nullptr;
  void* (*gamepad_from_id)(uint32_t) = nullptr;
  int (*gamepad_type)(void*) = nullptr;
  bool (*gamepad_button)(void*, int) = nullptr;
  int16_t (*gamepad_axis)(void*, int) = nullptr;
  void (*free)(void*) = nullptr;

  bool Ok() const {
    return get_gamepads && gamepad_from_id && gamepad_type && gamepad_button && gamepad_axis && free;
  }
};

template <typename Fn>
void Load(HMODULE m, Fn& fn, const char* name) {
  fn = reinterpret_cast<Fn>(GetProcAddress(m, name));
}

// Through the SDL the SDK already loaded.
const SdlPads& Sdl() {
  static const SdlPads sdl = [] {
    SdlPads api;
    for (const wchar_t* dll : {L"SDL3rd.dll", L"SDL3.dll", L"SDL3d.dll"}) {
      if (HMODULE m = GetModuleHandleW(dll)) {
        Load(m, api.get_gamepads, "SDL_GetGamepads");
        Load(m, api.gamepad_from_id, "SDL_GetGamepadFromID");
        Load(m, api.gamepad_type, "SDL_GetGamepadType");
        Load(m, api.gamepad_button, "SDL_GetGamepadButton");
        Load(m, api.gamepad_axis, "SDL_GetGamepadAxis");
        Load(m, api.free, "SDL_free");
        break;
      }
    }
    return api;
  }();
  return sdl;
}

// SDL3's SDL_gamepad.h values.
enum : int { kSdlPs3 = 4, kSdlPs4 = 5, kSdlPs5 = 6, kSdlSwitchPro = 7, kSdlJoyConLeft = 8,
             kSdlJoyConRight = 9, kSdlJoyConPair = 10 };
enum : int { kSdlSouth, kSdlEast, kSdlWest, kSdlNorth, kSdlBack, kSdlGuide, kSdlStart,
             kSdlLeftStick, kSdlRightStick, kSdlLeftShoulder, kSdlRightShoulder, kSdlDpadUp,
             kSdlDpadDown, kSdlDpadLeft, kSdlDpadRight };
enum : int { kSdlLeftX, kSdlLeftY, kSdlRightX, kSdlRightY, kSdlLeftTrigger, kSdlRightTrigger };

PadStyle GlyphsFor(int sdl_type) {
  switch (sdl_type) {
    case kSdlPs3:
    case kSdlPs4:
    case kSdlPs5: return PadStyle::kPlayStation;
    case kSdlSwitchPro:
    case kSdlJoyConLeft:
    case kSdlJoyConRight:
    case kSdlJoyConPair: return PadStyle::kNintendo;
    default: return PadStyle::kXbox;
  }
}

void ReadSdl(std::vector<OpenPad>& out) {
  const SdlPads& sdl = Sdl();
  if (!sdl.Ok()) return;
  int count = 0;
  uint32_t* ids = sdl.get_gamepads(&count);
  if (!ids) return;
  static constexpr std::pair<int, uint16_t> kButtons[] = {
      {kSdlSouth, XINPUT_GAMEPAD_A},
      {kSdlEast, XINPUT_GAMEPAD_B},
      {kSdlWest, XINPUT_GAMEPAD_X},
      {kSdlNorth, XINPUT_GAMEPAD_Y},
      {kSdlBack, XINPUT_GAMEPAD_BACK},
      {kSdlStart, XINPUT_GAMEPAD_START},
      {kSdlLeftStick, XINPUT_GAMEPAD_LEFT_THUMB},
      {kSdlRightStick, XINPUT_GAMEPAD_RIGHT_THUMB},
      {kSdlLeftShoulder, XINPUT_GAMEPAD_LEFT_SHOULDER},
      {kSdlRightShoulder, XINPUT_GAMEPAD_RIGHT_SHOULDER},
      {kSdlDpadUp, XINPUT_GAMEPAD_DPAD_UP},
      {kSdlDpadDown, XINPUT_GAMEPAD_DPAD_DOWN},
      {kSdlDpadLeft, XINPUT_GAMEPAD_DPAD_LEFT},
      {kSdlDpadRight, XINPUT_GAMEPAD_DPAD_RIGHT},
  };
  // SDL's sticks have down positive; XInput's have up positive.
  const auto up = [](int16_t v) { return int16_t(std::clamp(-int(v), -32767, 32767)); };
  const auto trigger = [](int16_t v) { return uint8_t(std::clamp(int(v), 0, 32767) * 255 / 32767); };
  for (int i = 0; i < count; ++i) {
    void* gp = sdl.gamepad_from_id(ids[i]);
    if (!gp) continue;  // not opened (yet) by the SDK's driver
    Pad p;
    p.connected = true;
    for (const auto& [button, bit] : kButtons) {
      if (sdl.gamepad_button(gp, button)) p.buttons |= bit;
    }
    p.lx = int16_t(std::max(int(sdl.gamepad_axis(gp, kSdlLeftX)), -32767));
    p.ly = up(sdl.gamepad_axis(gp, kSdlLeftY));
    p.rx = int16_t(std::max(int(sdl.gamepad_axis(gp, kSdlRightX)), -32767));
    p.ry = up(sdl.gamepad_axis(gp, kSdlRightY));
    p.lt = trigger(sdl.gamepad_axis(gp, kSdlLeftTrigger));
    p.rt = trigger(sdl.gamepad_axis(gp, kSdlRightTrigger));
    const int type = sdl.gamepad_type(gp);
    p.glyphs = GlyphsFor(type);
    p.dualsense = type == kSdlPs5;
    out.push_back({ids[i], p});
  }
  sdl.free(ids);
}

using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

void ReadXInput(std::vector<OpenPad>& out) {
  static const XInputGetStateFn get = [] {
    for (const wchar_t* dll : {L"xinput1_4.dll", L"xinput9_1_0.dll"}) {
      if (HMODULE m = LoadLibraryW(dll)) {
        return reinterpret_cast<XInputGetStateFn>(GetProcAddress(m, "XInputGetState"));
      }
    }
    return static_cast<XInputGetStateFn>(nullptr);
  }();
  if (!get) return;
  for (DWORD i = 0; i < 4; ++i) {
    XINPUT_STATE state = {};
    if (get(i, &state) == ERROR_SUCCESS) {
      const XINPUT_GAMEPAD& g = state.Gamepad;
      Pad p;
      p.connected = true;
      p.buttons = g.wButtons;
      p.lx = g.sThumbLX;
      p.ly = g.sThumbLY;
      p.rx = g.sThumbRX;
      p.ry = g.sThumbRY;
      p.lt = g.bLeftTrigger;
      p.rt = g.bRightTrigger;
      out.push_back({0x80000000u | uint32_t(i), p});
    }
  }
}
#endif

}  // namespace

std::vector<OpenPad> ReadPads() {
  std::vector<OpenPad> pads;
#ifdef _WIN32
  ReadSdl(pads);
  if (pads.empty()) ReadXInput(pads);
#endif
  return pads;
}

Pad ReadPad() {
  Pad best;
  for (const OpenPad& open : ReadPads()) {
    if (!best.connected || (Active(open.pad) && !Active(best))) best = open.pad;
  }
  return best;
}

PadState ToPadState(const Pad& p) {
  PadState pad;
  pad.connected = p.connected;
  pad.buttons = p.buttons;
  pad.left_x = p.lx;
  pad.left_y = p.ly;
  return pad;
}

bool PadUsed(const Pad& p, uint16_t& last) {
  const bool pressed = (p.buttons & ~last) != 0;
  last = p.buttons;
  Pad sticks = p;
  sticks.buttons = 0;
  return pressed || Active(sticks);
}

}  // namespace dock::rex13::host
