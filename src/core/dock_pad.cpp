// Dock UI controller glyphs (see dock_pad.h).

#include <dock/dock_pad.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

#include <dock/dock_ui.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace dock {
namespace {

constexpr uint16_t kSony = 0x054C;
constexpr uint16_t kNintendo = 0x057E;
// DualSense and DualSense Edge: their Back button is Create, a DualShock 4's is Share.
bool IsDualSense(uint16_t product) { return product == 0x0CE6 || product == 0x0DF2; }

std::atomic<int> g_choice{int(PadStyle::kAuto)};
// The controller reported last (ReportPad), vendor << 16 | product; 0 for none.
std::atomic<uint32_t> g_reported{0};

// The scan's answer, kept for 2 s (UI thread).
struct Seen {
  PadStyle style = PadStyle::kXbox;
  bool dualsense = false;
};
Seen g_seen;
std::chrono::steady_clock::time_point g_scanned{};
bool g_ever_scanned = false;

Seen FromIds(uint16_t vendor, uint16_t product) {
  if (vendor == kSony) return {PadStyle::kPlayStation, IsDualSense(product)};
  if (vendor == kNintendo) return {PadStyle::kNintendo, false};
  return {PadStyle::kXbox, false};
}

// Sony first, then Nintendo, among the connected game controllers.
Seen Scan() {
  Seen found;
  auto consider = [&](uint16_t vendor, uint16_t product) {
    const Seen s = FromIds(vendor, product);
    if (s.style == PadStyle::kPlayStation ||
        (s.style == PadStyle::kNintendo && found.style == PadStyle::kXbox)) {
      found = s;
    }
  };
#ifdef _WIN32
  // Raw Input lists HID devices without a window; joysticks and gamepads only.
  UINT count = 0;
  if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) == 0 && count) {
    std::vector<RAWINPUTDEVICELIST> devices(count);
    count = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
    for (UINT i = 0; count != UINT(-1) && i < count; ++i) {
      if (devices[i].dwType != RIM_TYPEHID) continue;
      RID_DEVICE_INFO info{};
      info.cbSize = sizeof(info);
      UINT size = sizeof(info);
      if (GetRawInputDeviceInfoW(devices[i].hDevice, RIDI_DEVICEINFO, &info, &size) == UINT(-1)) {
        continue;
      }
      if (info.hid.usUsagePage == 1 && (info.hid.usUsage == 4 || info.hid.usUsage == 5)) {
        consider(uint16_t(info.hid.dwVendorId), uint16_t(info.hid.dwProductId));
      }
    }
  }
#elif defined(__linux__)
  // Joystick nodes (js*) and their USB ids.
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator("/sys/class/input", ec)) {
    if (entry.path().filename().string().rfind("js", 0) != 0) continue;
    auto read_hex = [&](const char* name) -> uint16_t {
      std::ifstream f(entry.path() / "device" / "id" / name);
      unsigned value = 0;
      f >> std::hex >> value;
      return uint16_t(value);
    };
    consider(read_hex("vendor"), read_hex("product"));
  }
#endif
  return found;
}

Seen Resolve() {
  const PadStyle choice = PadStyle(g_choice.load(std::memory_order_relaxed));
  if (choice != PadStyle::kAuto) return {choice, true};
  if (const uint32_t r = g_reported.load(std::memory_order_relaxed); r != 0) {
    return FromIds(uint16_t(r >> 16), uint16_t(r));
  }
  const auto now = std::chrono::steady_clock::now();
  if (!g_ever_scanned || now - g_scanned > std::chrono::seconds(2)) {
    g_seen = Scan();
    g_scanned = now;
    g_ever_scanned = true;
    if (g_seen.style == PadStyle::kXbox) {
      if (const char* env = std::getenv("RECOMPLAUNCHER_PAD")) {
        if (auto style = ParsePadStyle(env); style && *style != PadStyle::kAuto) {
          g_seen = {*style, true};
        }
      }
    }
  }
  return g_seen;
}

std::string Lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

struct Names {
  const char* xbox;
  const char* playstation;
  const char* nintendo;
  const char* token;
};
// Indexed by PadButton. PlayStation face buttons and Nintendo's - and + are drawn shapes; the
// names here are for sentences.
constexpr Names kNames[] = {
    {"A", "Cross", "B", "A"},         {"B", "Circle", "A", "B"},
    {"X", "Square", "Y", "X"},        {"Y", "Triangle", "X", "Y"},
    {"LB", "L1", "L", "LB"},          {"RB", "R1", "R", "RB"},
    {"LT", "L2", "ZL", "LT"},         {"RT", "R2", "ZR", "RT"},
    {"View", "Share", "Minus", "Back"}, {"Menu", "Options", "Plus", "Start"},
    {"LS", "L3", "LS", "LS"},         {"RS", "R3", "RS", "RS"},
};

bool IsFace(PadButton b) { return b <= PadButton::kY; }
bool IsRound(PadButton b, PadStyle style) {
  return IsFace(b) || (style == PadStyle::kNintendo && (b == PadButton::kBack || b == PadButton::kStart));
}

// The text drawn on a capsule cap (empty for drawn shapes).
std::string CapText(PadButton b, const Seen& seen) {
  const Names& n = kNames[int(b)];
  switch (seen.style) {
    case PadStyle::kPlayStation:
      if (IsFace(b)) return {};
      if (b == PadButton::kBack) return seen.dualsense ? "Create" : "Share";
      return n.playstation;
    case PadStyle::kNintendo:
      if (b == PadButton::kBack || b == PadButton::kStart) return {};
      return n.nintendo;
    default:
      return n.xbox;
  }
}

}  // namespace

void SetPadStyle(PadStyle style) { g_choice.store(int(style), std::memory_order_relaxed); }

std::optional<PadStyle> ParsePadStyle(std::string_view text) {
  const std::string s = Lower(text);
  if (s == "auto" || s.empty()) return PadStyle::kAuto;
  if (s == "xbox" || s == "xinput") return PadStyle::kXbox;
  if (s == "playstation" || s == "ps" || s == "ps4" || s == "ps5" || s == "dualshock" ||
      s == "dualsense") {
    return PadStyle::kPlayStation;
  }
  if (s == "nintendo" || s == "switch") return PadStyle::kNintendo;
  return std::nullopt;
}

std::string_view PadStyleName(PadStyle style) {
  switch (style) {
    case PadStyle::kXbox: return "xbox";
    case PadStyle::kPlayStation: return "playstation";
    case PadStyle::kNintendo: return "nintendo";
    default: return "auto";
  }
}

void ReportPad(uint16_t usb_vendor, uint16_t usb_product) {
  g_reported.store(uint32_t(usb_vendor) << 16 | usb_product, std::memory_order_relaxed);
}

PadStyle CurrentPadStyle() { return Resolve().style; }

std::string PadButtonName(PadButton button) {
  const Seen seen = Resolve();
  if (seen.style == PadStyle::kPlayStation && button == PadButton::kBack) {
    return seen.dualsense ? "Create" : "Share";
  }
  const Names& n = kNames[int(button)];
  return seen.style == PadStyle::kPlayStation ? n.playstation
         : seen.style == PadStyle::kNintendo  ? n.nintendo
                                              : n.xbox;
}

std::string PadToken(PadButton button) {
  return std::string("{pad:") + kNames[int(button)].token + "}";
}

std::optional<PadButton> ParsePadButton(std::string_view name) {
  const std::string s = Lower(name);
  for (int i = 0; i < int(std::size(kNames)); ++i) {
    if (s == Lower(kNames[i].token)) return PadButton(i);
  }
  if (s == "view" || s == "select") return PadButton::kBack;
  if (s == "menu") return PadButton::kStart;
  return std::nullopt;
}

float PadCapWidth(PadButton button, float height) {
  const Seen seen = Resolve();
  if (IsRound(button, seen.style)) return height;
  const std::string text = CapText(button, seen);
  return std::max(MeasureText(Font::kCaption, text).x + height * 0.6f, height * 1.25f);
}

float DrawPadCap(ImDrawList* dl, ImVec2 min, float height, PadButton button, float alpha) {
  const Seen seen = Resolve();
  const float w = PadCapWidth(button, height);
  const ImVec2 max(min.x + w, min.y + height);
  DrawChip(dl, min, max, alpha, 1.4f, height * 0.5f);
  const ImU32 ink = Col(GetTheme().text, alpha);
  const ImVec2 c(min.x + w * 0.5f, min.y + height * 0.5f);
  const float line = std::max(1.2f, height * 0.075f);
  const float s = height * 0.23f;  // half the size of a drawn shape

  if (seen.style == PadStyle::kPlayStation && IsFace(button)) {
    switch (button) {
      case PadButton::kA:  // cross
        dl->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), ink, line);
        dl->AddLine(ImVec2(c.x - s, c.y + s), ImVec2(c.x + s, c.y - s), ink, line);
        break;
      case PadButton::kB:  // circle
        dl->AddCircle(c, s * 1.05f, ink, 24, line);
        break;
      case PadButton::kX:  // square
        dl->AddRect(ImVec2(c.x - s * 0.9f, c.y - s * 0.9f), ImVec2(c.x + s * 0.9f, c.y + s * 0.9f),
                    ink, 0.0f, ImDrawFlags_None, line);
        break;
      default: {  // triangle, centred on its centroid
        const float r = s * 1.2f;
        dl->AddTriangle(ImVec2(c.x, c.y - r), ImVec2(c.x + r * 0.866f, c.y + r * 0.5f),
                        ImVec2(c.x - r * 0.866f, c.y + r * 0.5f), ink, line);
        break;
      }
    }
    return w;
  }
  if (seen.style == PadStyle::kNintendo &&
      (button == PadButton::kBack || button == PadButton::kStart)) {
    dl->AddLine(ImVec2(c.x - s, c.y), ImVec2(c.x + s, c.y), ink, line);
    if (button == PadButton::kStart) dl->AddLine(ImVec2(c.x, c.y - s), ImVec2(c.x, c.y + s), ink, line);
    return w;
  }
  const std::string text = CapText(button, seen);
  const ImVec2 size = MeasureText(Font::kCaption, text);
  DrawLabel(dl, Font::kCaption, ImVec2(std::round(c.x - size.x * 0.5f), std::round(c.y - size.y * 0.5f)),
            ink, text);
  return w;
}

}  // namespace dock
