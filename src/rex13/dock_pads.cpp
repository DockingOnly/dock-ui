// Dock UI controller watching for ReXGlue SDK 0.13; see <dock/rex13/dock_pads.h>.

#include <dock/rex13/dock_pads.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <vector>

#include <rex/ui/ui_system.h>

#include <dock/dock_pad.h>

#include "dock_host_pad.h"

namespace dock::rex13 {
namespace {

constexpr int kTrigger = 30;  // XInput's thresholds
constexpr int kThumb = 7849;

// Set by WatchPads and UnwatchPads; read by Watch (any thread) and Look (UI thread).
std::atomic<rex::ui::IUISystem*> g_ui{nullptr};
// One look waiting at a time: a busy UI thread doesn't collect a queue of them.
std::atomic<bool> g_posted{false};

// UI thread only.
struct Held {
  uint32_t id = 0;
  uint32_t bits = 0;
};
std::vector<Held> g_held;  // each connected pad, as the last look saw it
uint32_t g_reported = 0;   // the pad that gave the prompts their kind
bool g_has_reported = false;

// A pad's pressed bits: the buttons, and each trigger and stick axis past XInput's thresholds.
uint32_t Pressed(const host::Pad& p) {
  uint32_t bits = p.buttons;
  int bit = 16;
  for (const int v : {int(p.lt), int(p.rt)}) {
    if (v > kTrigger) bits |= 1u << bit;
    ++bit;
  }
  for (const int v : {int(p.lx), int(p.ly), int(p.rx), int(p.ry)}) {
    if (v > kThumb) bits |= 1u << bit;
    if (v < -kThumb) bits |= 1u << (bit + 1);
    bit += 2;
  }
  return bits;
}

// UI thread.
void Look() {
  g_posted = false;
  if (!g_ui.load()) return;
  const std::vector<host::OpenPad> pads = host::ReadPads();
  std::vector<Held> now;
  now.reserve(pads.size());
  const host::OpenPad* fresh = nullptr;
  bool reported_here = false;
  for (const host::OpenPad& open : pads) {
    const uint32_t bits = Pressed(open.pad);
    const auto before = std::find_if(g_held.begin(), g_held.end(),
                                     [&](const Held& h) { return h.id == open.id; });
    // A press made since the last look (one held when the pad is first seen doesn't count).
    if (!fresh && before != g_held.end() && (bits & ~before->bits) != 0) fresh = &open;
    if (g_has_reported && open.id == g_reported) reported_here = true;
    now.push_back({open.id, bits});
  }
  g_held = std::move(now);
  if (fresh) {
    ReportPadStyle(fresh->pad.glyphs, fresh->pad.dualsense);
    g_reported = fresh->id;
    g_has_reported = true;
  } else if (g_has_reported && !reported_here) {
    // The pad pressed last is gone: back to the connected ones until another is pressed.
    g_has_reported = false;
    ReportPadStyle(PadStyle::kAuto);
  }
}

// PollPads' watcher, on any thread: the reads go to the UI thread, where SDL's are safe.
// UnwatchPads waits for a running watcher (SetPadWatcher), so `ui` outlives this call.
void Watch() {
  rex::ui::IUISystem* ui = g_ui.load();
  if (ui && !g_posted.exchange(true)) ui->PostTask(&Look);
}

}  // namespace

void WatchPads(rex::ui::IUISystem& ui) {
  g_posted = false;
  g_ui = &ui;
  SetPadWatcher(&Watch);
}

void UnwatchPads() {
  SetPadWatcher({});
  g_ui = nullptr;
}

}  // namespace dock::rex13
