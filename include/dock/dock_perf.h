// Dock UI frame timing: what the performance window (dock_debug_window.h) shows, recorded from
// wherever the game's frames and input pass. Core layer: needs only the C++ standard library.
//
// The game tells it three things, from any thread:
//
//   dock::perf::FrameSwapped();   // once per frame, where the game hands it to the GPU
//                                 // (its D3D swap hook, the one VdSwap is called from)
//   dock::perf::InputRead();      // where the game reads its controllers (dock::App does this
//                                 // for every ReX game: see App::OnPostSetup)
//   dock::perf::FramePresented(); // optional: each frame the host puts on screen, generated
//                                 // ones included, for hosts with their own present hook
//
// and, when it knows them, its frame rate target and any frame generation:
//
//   dock::perf::SetTargetFps(60.0);
//   dock::perf::SetFrameGen({.active = true, .name = "FSR 3", .multiplier = 2});
//
// Input latency is measured, not guessed: for each frame, from the first input read after the
// previous frame was swapped (the oldest input that frame can have acted on) to its own swap.
// That is the part of the latency the game itself adds. With FramePresented it runs to the
// first present after the swap instead. The display's own scan-out and the controller's
// polling come on top, and neither is visible to the game. A host that never calls InputRead
// (it can't see the reads) gets no latency row.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dock::perf {

// Once per game frame, as the frame is handed to the GPU. Any thread (normally the game's
// render thread); safe to call from several.
void FrameSwapped();
// Each time the game reads its input. Cheap enough to call per controller per read.
void InputRead();
// Each frame the host presents, generated frames included. Optional.
void FramePresented();

// The frame rate the game aims for, for the pacing figures and the graph's guide line. 0 (the
// default) for none: pacing is then measured against the median frame time.
void SetTargetFps(double fps);

struct FrameGen {
  bool active = false;
  // What makes the frames ("DLSS FG", "FSR 3", "Smooth Motion"), shown in the window.
  std::string name;
  // Frames shown per frame the game makes (2 for one generated frame between each pair). The
  // rate on screen is the game's times this, unless FramePresented measures it.
  int multiplier = 2;
};
// Frame generation the host knows about. Generation done outside the game (a driver's, or
// Lossless Scaling) can't be seen from inside it; the window shows only what is set here.
void SetFrameGen(FrameGen frame_gen);

// Forgets every frame recorded (a level load, a mode change). The figures start again.
void Reset();

// What the window draws, worked out over the recent frames.
struct Snapshot {
  // Frame times in milliseconds, oldest first, up to the history asked for.
  std::vector<float> frame_ms;
  // Input latency for the same frames, milliseconds; negative where none was measured.
  std::vector<float> latency_ms;

  uint64_t frames = 0;         // swapped since the start (or Reset)
  double seconds_idle = 0;     // since the last swap; large while the game is paused
  double fps = 0;              // over the last second
  double frame_ms_avg = 0;     // over the last second
  double frame_ms_min = 0, frame_ms_max = 0;
  double low_1pct_fps = 0;     // the frame rate of the slowest 1% of the history
  double jitter_ms = 0;        // standard deviation of the frame times
  double target_fps = 0;       // as set, or 0
  double pace_ms = 0;          // what pacing is measured against: the target's period, or the median
  // Shares of the history, 0-1: within 2 ms of pace_ms, early (over 2 ms short), late (over
  // 2 ms long but under 1.5x) and missed (1.5x or more: a frame skipped).
  double on_time = 0, early = 0, late = 0, missed = 0;

  bool inputs_seen = false;    // InputRead has been called (the game reports its input reads)
  bool has_latency = false;
  bool latency_to_present = false;  // measured to the present rather than the swap
  double latency_avg_ms = 0, latency_p95_ms = 0;

  bool has_presents = false;   // FramePresented is being called
  double present_fps = 0;      // presents over the last second

  FrameGen frame_gen;
  double frame_gen_fps = 0;    // on screen with frame generation: measured, or fps x multiplier
};

// The recent frames and their figures, `history` frames deep (at most 1024).
Snapshot Read(size_t history = 240);

}  // namespace dock::perf
