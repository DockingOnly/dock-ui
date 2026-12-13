// Dock UI controller watching for ReX games (SDK 0.10); see dock_input.h.

#include <dock/dock_input.h>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <rex/input/device_assignment.h>
#include <rex/input/input_system.h>
#include <rex/input/state_merge.h>

#include <dock/dock_pad.h>
#include <dock/dock_perf.h>

namespace dock {
namespace {

using rex::input::DeviceId;
using rex::input::DeviceInfo;
using rex::input::X_INPUT_GAMEPAD;
using rex::input::X_INPUT_STATE;

constexpr uint32_t kUsers = rex::input::kMaxGuestUsers;

struct Known {
  std::string name;
  uint16_t vendor = 0;
  uint16_t product = 0;
  bool synthetic = false;
};

// What the wrapper has seen: every device, and the devices each player was last given.
std::mutex g_mutex;
std::unordered_map<uint64_t, Known> g_devices;
std::array<std::vector<DeviceId>, kUsers> g_users;
uint64_t g_reported = 0;  // the device reported last, so its unplugging clears the report

rex::input::InputSystem* g_input = nullptr;
std::array<uint32_t, kUsers> g_held{};  // each player's pressed bits at the last look
bool g_seen_once = false;
thread_local bool t_watching = false;  // the watch's own reads come back through the callback

// SDL's GUID text: 16 bytes in hex; bytes 4-5 hold the USB vendor and 8-9 the product, little
// endian, for USB and Bluetooth devices.
void IdsFromGuid(std::string_view guid, uint16_t& vendor, uint16_t& product) {
  vendor = product = 0;
  if (guid.size() != 32) return;
  auto byte = [&](size_t i) -> unsigned {
    return unsigned(std::strtoul(std::string(guid.substr(i * 2, 2)).c_str(), nullptr, 16));
  };
  vendor = uint16_t(byte(4) | byte(5) << 8);
  product = uint16_t(byte(8) | byte(9) << 8);
}

class WatchedAssignment final : public rex::input::DeviceAssignment {
 public:
  explicit WatchedAssignment(std::unique_ptr<rex::input::DeviceAssignment> inner)
      : inner_(std::move(inner)) {}

  void OnDevicesChanged(const std::vector<DeviceInfo>& devices) override {
    {
      std::lock_guard lock(g_mutex);
      g_devices.clear();
      for (const DeviceInfo& d : devices) {
        Known k{.name = d.name, .synthetic = d.synthetic};
        IdsFromGuid(d.guid, k.vendor, k.product);
        g_devices[uint64_t(d.id)] = std::move(k);
      }
      // The pad pressed last is gone: back to the connected ones until another is pressed.
      if (g_reported != 0 && !g_devices.count(g_reported)) {
        g_reported = 0;
        ReportPadStyle(PadStyle::kAuto);
      }
    }
    if (inner_) inner_->OnDevicesChanged(devices);
  }

  void DevicesForUser(uint32_t user_index, std::vector<DeviceId>& out) const override {
    const size_t first = out.size();
    if (inner_) inner_->DevicesForUser(user_index, out);
    if (user_index < kUsers) {
      std::lock_guard lock(g_mutex);
      g_users[user_index].assign(out.begin() + first, out.end());
    }
  }

 private:
  std::unique_ptr<rex::input::DeviceAssignment> inner_;
};

// A player's pressed bits: the buttons, and each trigger and stick axis pushed past XInput's
// thresholds.
uint32_t Pressed(const X_INPUT_GAMEPAD& g) {
  uint32_t bits = uint16_t(g.buttons);
  int bit = 16;
  for (const int v : {int(uint8_t(g.left_trigger)), int(uint8_t(g.right_trigger))}) {
    if (v > rex::input::kTriggerThreshold) bits |= 1u << bit;
    ++bit;
  }
  for (const int v : {int(int16_t(g.thumb_lx)), int(int16_t(g.thumb_ly)), int(int16_t(g.thumb_rx)),
                      int(int16_t(g.thumb_ry))}) {
    if (v > rex::input::kThumbDeadzone) bits |= 1u << bit;
    if (v < -rex::input::kThumbDeadzone) bits |= 1u << (bit + 1);
    bit += 2;
  }
  return bits;
}

// Reports the pads feeding `user`, when they are of one family.
void ReportUser(uint32_t user) {
  std::lock_guard lock(g_mutex);
  const Known* chosen = nullptr;
  uint64_t chosen_id = 0;
  PadStyle style = PadStyle::kAuto;
  for (DeviceId id : g_users[user]) {
    auto it = g_devices.find(uint64_t(id));
    if (it == g_devices.end() || it->second.synthetic) continue;
    const Known& k = it->second;
    PadStyle s = PadStyleFromName(k.name);
    if (s == PadStyle::kAuto) {
      s = k.vendor == 0x054C ? PadStyle::kPlayStation
          : k.vendor == 0x057E ? PadStyle::kNintendo
                               : PadStyle::kXbox;
    }
    if (chosen && s != style) return;  // two families: can't tell which was pressed
    chosen = &k;
    chosen_id = uint64_t(id);
    style = s;
  }
  if (chosen) {
    ReportPad(chosen->vendor, chosen->product, chosen->name);
    g_reported = chosen_id;
  }
}

void Watch() {
  if (!g_input) return;
  t_watching = true;
  int fresh_user = -1;
  for (uint32_t user = 0; user < kUsers; ++user) {
    X_INPUT_STATE state = {};
    const uint32_t now =
        g_input->GetState(user, &state) == 0 /* X_ERROR_SUCCESS */ ? Pressed(state.gamepad) : 0;
    // Held when first seen doesn't count: only a press made since.
    if (g_seen_once && fresh_user < 0 && (now & ~g_held[user]) != 0) fresh_user = int(user);
    g_held[user] = now;
  }
  g_seen_once = true;
  t_watching = false;
  if (fresh_user >= 0) ReportUser(uint32_t(fresh_user));
}

}  // namespace

std::unique_ptr<rex::input::DeviceAssignment> WatchPadAssignment(
    std::unique_ptr<rex::input::DeviceAssignment> inner) {
  return std::make_unique<WatchedAssignment>(std::move(inner));
}

void SetupPadWatch(rex::input::InputSystem* input) {
  g_input = input;
  g_seen_once = false;
  SetPadWatcher(input ? std::function<void()>(&Watch) : std::function<void()>());
}

void OnInputRead() {
  if (t_watching) return;  // the watch's own reads
  perf::InputRead();
  PollPads();
}

}  // namespace dock
