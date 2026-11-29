// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// The arithmetic of the performance overlay (gow2_perf_hud): frames per second, the 1% low, what
// limits the frame rate, and the slow frames with what the renderer did in them. Fed with the
// renderer's own per-frame records (SDK patch 0028). Header only, no SDK, so a host test covers it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

namespace rex::glue::perfhud {

// The SDK's rex::graphics::perf::RecentFrame, field for field (rex_perf_recent_frames fills these).
struct Frame {
  uint64_t sequence = 0;
  int64_t frame_us = -1;
  int64_t gpu_span_us = -1;
  int64_t gpu_idle_us = -1;
  uint64_t fence_wait_us = 0;
  uint32_t draws = 0, draws_skipped = 0, pipelines = 0, shaders = 0, texture_loads = 0,
           texture_kb = 0, shared_memory_kb = 0;
  uint32_t submissions = 0;
};

enum class Limit { kUnknown, kCap, kGpu, kCpu };

struct Summary {
  bool valid = false;
  double fps = 0;        // over the last second
  double low1_fps = 0;   // the frame rate of the slowest 1% of frames of the last ten seconds
  double frame_ms = 0;
  double gpu_ms = -1;    // -1: the GPU was not timed
  Limit limit = Limit::kUnknown;
};

struct Hitch {
  int64_t at_us = 0;
  Frame frame;
};

// What the renderer did in a slow frame, most likely cause first. It names what happened in that
// frame, which is not proof of the cause.
inline std::string Describe(const Frame& f) {
  std::string out;
  char part[48];
  const auto add = [&](const char* text) {
    if (!out.empty()) out += ", ";
    out += text;
  };
  if (f.pipelines) {
    std::snprintf(part, sizeof(part), "%u pipeline%s", f.pipelines, f.pipelines == 1 ? "" : "s");
    add(part);
  }
  if (f.shaders) {
    std::snprintf(part, sizeof(part), "%u shader%s", f.shaders, f.shaders == 1 ? "" : "s");
    add(part);
  }
  if (f.texture_loads) {
    std::snprintf(part, sizeof(part), "%u texture%s (%.1f MB)", f.texture_loads,
                  f.texture_loads == 1 ? "" : "s", f.texture_kb / 1024.0);
    add(part);
  }
  if (f.shared_memory_kb >= 4096) {
    std::snprintf(part, sizeof(part), "%.0f MB upload", f.shared_memory_kb / 1024.0);
    add(part);
  }
  if (out.empty()) {
    const bool gpu = f.gpu_span_us >= 0 && f.frame_us > 0 && f.gpu_span_us * 100 >= f.frame_us * 85;
    out = gpu ? "GPU" : "game (CPU)";
  }
  return out;
}

class Stats {
 public:
  static constexpr int64_t kFpsWindowUs = 1'000'000;
  static constexpr int64_t kLowWindowUs = 10'000'000;
  static constexpr int64_t kHitchMemoryUs = 60'000'000;
  // A frame this long is a loading screen or a pause, not a frame.
  static constexpr int64_t kBreakUs = 1'000'000;
  static constexpr size_t kShownHitches = 3;

  void Add(const Frame& f, int64_t now_us) {
    if (f.frame_us <= 0) return;
    if (f.frame_us >= kBreakUs) {
      frames_.clear();
      window_us_ = 0;
      return;
    }
    // Slow against what the game has been doing: twice the usual frame and 8 ms more than it.
    if (usual_us_ > 0 && f.frame_us > 2 * usual_us_ && f.frame_us > usual_us_ + 8000) {
      hitches_.push_back({now_us, f});
    }
    // The usual frame time follows a lasting change within a second or two, not one slow frame.
    const double seen = usual_us_ > 0 ? std::min<double>(f.frame_us, 2 * usual_us_) : f.frame_us;
    usual_us_ = usual_us_ > 0 ? usual_us_ + 0.05 * (seen - usual_us_) : seen;
    frames_.push_back(f);
    window_us_ += f.frame_us;
    while (window_us_ - frames_.front().frame_us >= kLowWindowUs) {
      window_us_ -= frames_.front().frame_us;
      frames_.pop_front();
    }
    while (!hitches_.empty() && now_us - hitches_.front().at_us > kHitchMemoryUs) {
      hitches_.pop_front();
    }
  }

  // `cap_fps`: the frame rate the game is held to (the fps cap, or 30 with the lock on), 0 = none.
  Summary Summarize(int cap_fps) const {
    Summary s;
    if (frames_.size() < 2) return s;
    int64_t us = 0, gpu_us = 0;
    size_t count = 0, gpu_count = 0;
    for (auto it = frames_.rbegin(); it != frames_.rend() && us < kFpsWindowUs; ++it) {
      us += it->frame_us;
      ++count;
      if (it->gpu_span_us >= 0) {
        gpu_us += it->gpu_span_us;
        ++gpu_count;
      }
    }
    s.valid = true;
    s.fps = count * 1'000'000.0 / us;
    s.frame_ms = us / 1000.0 / count;
    if (gpu_count) s.gpu_ms = gpu_us / 1000.0 / gpu_count;
    std::vector<int64_t> sorted;
    sorted.reserve(frames_.size());
    for (const Frame& f : frames_) sorted.push_back(f.frame_us);
    const size_t slowest = std::max<size_t>(1, sorted.size() / 100);
    std::nth_element(sorted.begin(), sorted.end() - slowest, sorted.end());
    int64_t slow_us = 0;
    for (size_t i = sorted.size() - slowest; i < sorted.size(); ++i) slow_us += sorted[i];
    s.low1_fps = slowest * 1'000'000.0 / slow_us;
    if (cap_fps > 0 && s.fps >= cap_fps * 0.97) {
      s.limit = Limit::kCap;
    } else if (s.gpu_ms >= 0 && s.gpu_ms >= 0.85 * s.frame_ms) {
      s.limit = Limit::kGpu;
    } else {
      s.limit = Limit::kCpu;
    }
    return s;
  }

  // The slow frames of the last minute, oldest first.
  const std::deque<Hitch>& hitches() const { return hitches_; }

 private:
  std::deque<Frame> frames_;
  int64_t window_us_ = 0;
  double usual_us_ = 0;
  std::deque<Hitch> hitches_;
};

}  // namespace rex::glue::perfhud
