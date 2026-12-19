// Dock UI controller watching for ReXGlue SDK 0.13; see <dock/rex13/dock_pads.h>.

#include <dock/rex13/dock_pads.h>

#include <array>
#include <cstdint>

#include <rex/hid/input_system.h>
#include <rex/hid/pad.h>

#include <dock/dock_pad.h>

namespace dock::rex13 {
namespace {

constexpr uint32_t kUsers = 4;
constexpr int kTrigger = 30;      // XInput's thresholds
constexpr int kThumb = 7849;

rex::hid::IInputSystem* g_input = nullptr;  // PollPads runs one watch at a time
std::array<uint32_t, kUsers> g_held{};
std::array<rex::hid::PadInfo, kUsers> g_info{};
std::array<bool, kUsers> g_has_info{};
bool g_seen_once = false;

uint32_t Pressed(const rex::hid::PadState& g) {
  uint32_t bits = g.buttons;
  int bit = 16;
  for (const int v : {int(g.left_trigger), int(g.right_trigger)}) {
    if (v > kTrigger) bits |= 1u << bit;
    ++bit;
  }
  for (const int v : {int(g.thumb_lx), int(g.thumb_ly), int(g.thumb_rx), int(g.thumb_ry)}) {
    if (v > kThumb) bits |= 1u << bit;
    if (v < -kThumb) bits |= 1u << (bit + 1);
    bit += 2;
  }
  return bits;
}

bool Same(const rex::hid::PadInfo& a, const rex::hid::PadInfo& b) {
  return a.type == b.type && a.vendor == b.vendor && a.product == b.product;
}

void Report(const rex::hid::PadInfo& info) {
  using T = rex::hid::PadType;
  switch (info.type) {
    case T::kPS3:
    case T::kPS4: ReportPadStyle(PadStyle::kPlayStation, false); return;
    case T::kPS5: ReportPadStyle(PadStyle::kPlayStation, true); return;
    case T::kSwitchPro:
    case T::kSwitchJoyCon: ReportPadStyle(PadStyle::kNintendo); return;
    case T::kX360:
    case T::kXOne: ReportPadStyle(PadStyle::kXbox); return;
    default: ReportPad(info.vendor, info.product); return;  // by its USB ids, Xbox when unknown
  }
}

void Watch() {
  if (!g_input) return;
  int fresh = -1;
  for (uint32_t user = 0; user < kUsers; ++user) {
    auto reading = g_input->GetState(user);
    const uint32_t now = reading ? Pressed(reading->state) : 0;
    // A press made since the last look (one held when first seen doesn't count).
    if (g_seen_once && fresh < 0 && (now & ~g_held[user]) != 0) fresh = int(user);
    g_held[user] = now;
    // The SDK follows the pad each player used last: a change is a press on the other pad,
    // seen even while a menu hides the pads from the game.
    auto info = g_input->GetPadInfo(user);
    if (info) {
      if (g_seen_once && fresh < 0 && g_has_info[user] && !Same(*info, g_info[user])) {
        fresh = int(user);
      }
      g_info[user] = *info;
    }
    g_has_info[user] = bool(info);
  }
  g_seen_once = true;
  if (fresh >= 0 && g_has_info[fresh]) Report(g_info[fresh]);
}

}  // namespace

void WatchPads(rex::hid::IInputSystem& input) {
  g_input = &input;
  g_seen_once = false;
  SetPadWatcher(&Watch);
}

void UnwatchPads() {
  SetPadWatcher({});
  g_input = nullptr;
}

}  // namespace dock::rex13
