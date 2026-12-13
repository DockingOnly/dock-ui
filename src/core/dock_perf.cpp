// Dock UI frame timing. See dock_perf.h.

#include <dock/dock_perf.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>

namespace dock::perf {
namespace {

using Clock = std::chrono::steady_clock;

constexpr size_t kCapacity = 1024;

int64_t NowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch())
      .count();
}

struct Frame {
  int64_t swap_ns = 0;
  float frame_ms = 0.0f;
  float latency_ms = -1.0f;
};

// The first input read since the last swap, 0 for none yet. Written by any thread.
std::atomic<int64_t> g_first_input{0};
// Whether InputRead was ever called: a host that can't see input reads shows no latency row.
std::atomic<bool> g_inputs_seen{false};

std::mutex g_mutex;  // guards everything below
std::array<Frame, kCapacity> g_frames;
size_t g_next = 0;       // where the next frame goes
size_t g_count = 0;      // frames held, up to kCapacity
uint64_t g_total = 0;    // frames since the start
int64_t g_last_swap = 0;
// The swap a present has yet to close, with the input that frame started from.
bool g_awaiting_present = false;
size_t g_awaiting_slot = 0;
int64_t g_awaiting_input = 0;
bool g_has_presents = false;
std::array<int64_t, kCapacity> g_presents{};  // present times, a ring
size_t g_present_next = 0, g_present_count = 0;
double g_target_fps = 0.0;
FrameGen g_frame_gen;

double Ms(int64_t ns) { return double(ns) / 1e6; }

}  // namespace

void FrameSwapped() {
  const int64_t now = NowNs();
  const int64_t input = g_first_input.exchange(0, std::memory_order_acq_rel);
  std::lock_guard lock(g_mutex);
  Frame f;
  f.swap_ns = now;
  if (g_last_swap != 0) {
    f.frame_ms = float(Ms(now - g_last_swap));
  }
  if (input != 0 && input <= now && !g_has_presents) {
    f.latency_ms = float(Ms(now - input));
  }
  g_last_swap = now;
  const size_t slot = g_next;
  g_frames[slot] = f;
  g_next = (g_next + 1) % kCapacity;
  g_count = std::min(g_count + 1, kCapacity);
  ++g_total;
  if (g_has_presents) {
    g_awaiting_present = input != 0;
    g_awaiting_slot = slot;
    g_awaiting_input = input;
  }
}

void InputRead() {
  g_inputs_seen.store(true, std::memory_order_relaxed);
  int64_t expected = 0;
  // Only the first read after a swap counts; later ones leave it be.
  if (g_first_input.load(std::memory_order_relaxed) == 0) {
    g_first_input.compare_exchange_strong(expected, NowNs(), std::memory_order_acq_rel);
  }
}

void FramePresented() {
  const int64_t now = NowNs();
  std::lock_guard lock(g_mutex);
  g_has_presents = true;
  g_presents[g_present_next] = now;
  g_present_next = (g_present_next + 1) % kCapacity;
  g_present_count = std::min(g_present_count + 1, kCapacity);
  if (g_awaiting_present) {
    g_awaiting_present = false;
    // The ring may have moved on past that frame since; only close it if it is still there.
    Frame& f = g_frames[g_awaiting_slot];
    if (f.swap_ns != 0 && g_awaiting_input <= now && f.swap_ns >= g_awaiting_input) {
      f.latency_ms = float(Ms(now - g_awaiting_input));
    }
  }
}

void SetTargetFps(double fps) {
  std::lock_guard lock(g_mutex);
  g_target_fps = std::max(0.0, fps);
}

void SetFrameGen(FrameGen frame_gen) {
  std::lock_guard lock(g_mutex);
  frame_gen.multiplier = std::max(1, frame_gen.multiplier);
  g_frame_gen = std::move(frame_gen);
}

void Reset() {
  g_first_input.store(0, std::memory_order_relaxed);
  std::lock_guard lock(g_mutex);
  g_frames = {};
  g_next = g_count = 0;
  g_total = 0;
  g_last_swap = 0;
  g_awaiting_present = false;
  g_presents = {};
  g_present_next = g_present_count = 0;
}

Snapshot Read(size_t history) {
  history = std::clamp<size_t>(history, 1, kCapacity);
  Snapshot s;
  s.inputs_seen = g_inputs_seen.load(std::memory_order_relaxed);
  const int64_t now = NowNs();
  std::vector<int64_t> swaps;
  {
    std::lock_guard lock(g_mutex);
    s.frames = g_total;
    s.target_fps = g_target_fps;
    s.frame_gen = g_frame_gen;
    s.has_presents = g_has_presents;
    s.seconds_idle = g_last_swap ? double(now - g_last_swap) / 1e9 : 0.0;
    // The first frame has no time of its own (nothing came before it).
    const size_t usable = g_total < g_count + 1 ? g_count - std::min<size_t>(g_count, 1) : g_count;
    const size_t n = std::min(history, usable);
    s.frame_ms.reserve(n);
    s.latency_ms.reserve(n);
    swaps.reserve(n);
    for (size_t i = 0; i < n; ++i) {
      const Frame& f = g_frames[(g_next + kCapacity - n + i) % kCapacity];
      s.frame_ms.push_back(f.frame_ms);
      s.latency_ms.push_back(f.latency_ms);
      swaps.push_back(f.swap_ns);
    }
    // Presents over the last second.
    if (g_has_presents) {
      int presents = 0;
      int64_t oldest = now;
      for (size_t i = 0; i < g_present_count; ++i) {
        const int64_t t = g_presents[(g_present_next + kCapacity - 1 - i) % kCapacity];
        if (now - t > 1'000'000'000) break;
        ++presents;
        oldest = t;
      }
      if (presents > 1 && now > oldest) {
        s.present_fps = (presents - 1) / (double(now - oldest) / 1e9);
      }
    }
  }
  const size_t n = s.frame_ms.size();
  if (n == 0) {
    return s;
  }

  // The last second: the rate and average the window leads with. Paused games go stale here,
  // so the window checks seconds_idle.
  double sum = 0.0;
  size_t recent = 0;
  for (size_t i = n; i-- > 0;) {
    if (now - swaps[i] > 1'000'000'000 && recent > 0) break;
    sum += s.frame_ms[i];
    ++recent;
  }
  s.frame_ms_avg = sum / double(recent);
  s.fps = s.frame_ms_avg > 0.0 ? 1000.0 / s.frame_ms_avg : 0.0;

  // The whole history: spread, lows and pacing.
  std::vector<float> sorted(s.frame_ms);
  std::sort(sorted.begin(), sorted.end());
  s.frame_ms_min = sorted.front();
  s.frame_ms_max = sorted.back();
  const double median = sorted[n / 2];
  // The slowest 1% (at least one frame), as a frame rate.
  const size_t worst = std::max<size_t>(1, n / 100);
  double worst_sum = 0.0;
  for (size_t i = n - worst; i < n; ++i) worst_sum += sorted[i];
  s.low_1pct_fps = worst_sum > 0.0 ? 1000.0 / (worst_sum / double(worst)) : 0.0;
  double all = 0.0, all_sq = 0.0;
  for (float ms : s.frame_ms) {
    all += ms;
    all_sq += double(ms) * ms;
  }
  const double mean = all / double(n);
  s.jitter_ms = std::sqrt(std::max(0.0, all_sq / double(n) - mean * mean));

  s.pace_ms = s.target_fps > 0.0 ? 1000.0 / s.target_fps : median;
  size_t on_time = 0, early = 0, late = 0, missed = 0;
  for (float ms : s.frame_ms) {
    if (ms < s.pace_ms - 2.0) {
      ++early;
    } else if (ms <= s.pace_ms + 2.0) {
      ++on_time;
    } else if (ms < s.pace_ms * 1.5) {
      ++late;
    } else {
      ++missed;
    }
  }
  s.on_time = double(on_time) / double(n);
  s.early = double(early) / double(n);
  s.late = double(late) / double(n);
  s.missed = double(missed) / double(n);

  std::vector<float> latency;
  latency.reserve(n);
  for (float ms : s.latency_ms) {
    if (ms >= 0.0f) latency.push_back(ms);
  }
  if (!latency.empty()) {
    s.has_latency = true;
    s.latency_to_present = s.has_presents;
    double lsum = 0.0;
    for (float ms : latency) lsum += ms;
    s.latency_avg_ms = lsum / double(latency.size());
    std::sort(latency.begin(), latency.end());
    s.latency_p95_ms = latency[std::min(latency.size() - 1, latency.size() * 95 / 100)];
  }

  if (s.frame_gen.active) {
    s.frame_gen_fps = s.has_presents && s.present_fps > 0.0
                          ? s.present_fps
                          : s.fps * double(std::max(1, s.frame_gen.multiplier));
  }
  return s;
}

}  // namespace dock::perf
