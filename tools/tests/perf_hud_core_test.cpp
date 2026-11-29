// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
// Host-side test of the performance overlay's arithmetic (no SDK).
#include "gow2_perf_hud_core.h"

#include <cmath>
#include <cstdio>
#include <string_view>

using namespace rex::glue::perfhud;

int g_checks = 0;
int g_failures = 0;
void Expect(bool ok, std::string_view what) { ++g_checks; if (ok) return; ++g_failures; std::printf("FAIL: %.*s\n", int(what.size()), what.data()); }
bool Near(double got, double want, double tol) { return std::fabs(got - want) <= tol; }

Frame Make(int64_t frame_us, int64_t gpu_us = -1) {
  Frame f;
  f.frame_us = frame_us;
  f.gpu_span_us = gpu_us;
  return f;
}

// Feeds `count` frames of one length; returns the clock after them.
int64_t Feed(Stats& s, int64_t now, int count, int64_t frame_us, int64_t gpu_us = -1) {
  for (int i = 0; i < count; ++i) {
    now += frame_us;
    s.Add(Make(frame_us, gpu_us), now);
  }
  return now;
}

int main() {
  {
    Stats s;
    Expect(!s.Summarize(0).valid, "no frames: nothing to show");
    Feed(s, 0, 600, 10000, 4000);
    const Summary sum = s.Summarize(0);
    Expect(sum.valid && Near(sum.fps, 100, 0.01), "steady 10 ms frames are 100 fps");
    Expect(Near(sum.low1_fps, 100, 0.01), "steady frames: the 1% low equals the average");
    Expect(Near(sum.frame_ms, 10, 0.001) && Near(sum.gpu_ms, 4, 0.001), "frame and GPU time");
    Expect(sum.limit == Limit::kCpu, "GPU at 40% of the frame: the CPU side limits");
    Expect(s.Summarize(100).limit == Limit::kCap, "at the cap: the cap limits");
    Expect(s.hitches().empty(), "steady frames: no slow frames");
  }
  {
    Stats s;
    Feed(s, 0, 300, 10000, 9500);
    Expect(s.Summarize(0).limit == Limit::kGpu, "GPU at 95% of the frame: the GPU limits");
  }
  {
    Stats s;
    Feed(s, 0, 300, 10000);
    Expect(s.Summarize(0).gpu_ms < 0, "untimed GPU reads as not measured");
    Expect(s.Summarize(0).limit == Limit::kCpu, "untimed GPU: not called GPU-limited");
  }
  {
    // 990 frames of 10 ms and 10 of 50 ms in ten seconds: the slowest 1% are the 50 ms ones.
    Stats s;
    int64_t now = 0;
    for (int block = 0; block < 10; ++block) {
      now = Feed(s, now, 94, 10000);
      now += 50000;
      Frame slow = Make(50000);
      slow.pipelines = 2;
      slow.texture_loads = 3;
      slow.texture_kb = 2048;
      s.Add(slow, now);
    }
    const Summary sum = s.Summarize(0);
    Expect(Near(sum.low1_fps, 20, 0.5), "the 1% low is the rate of the slowest frames");
    Expect(sum.fps > 60, "the average stays high");
    Expect(s.hitches().size() == 10, "each 50 ms frame among 10 ms ones is a slow frame");
    Expect(Describe(s.hitches().back().frame) == "2 pipelines, 3 textures (2.0 MB)", "what the slow frame did");
    // A minute later they are forgotten.
    Feed(s, now, 7000, 10000);
    Expect(s.hitches().empty(), "slow frames older than a minute are dropped");
  }
  {
    // A lasting drop to half the frame rate is the new normal, not an endless run of slow frames.
    Stats s;
    int64_t now = Feed(s, 0, 300, 10000);
    Feed(s, now, 600, 25000);
    Expect(s.hitches().size() < 40, "a lasting slowdown stops counting as slow frames");
    Expect(Near(s.Summarize(0).fps, 40, 0.5), "and the rate follows it");
  }
  {
    // A loading screen is not a frame.
    Stats s;
    int64_t now = Feed(s, 0, 300, 10000);
    now += 3'000'000;
    s.Add(Make(3'000'000), now);
    Expect(s.hitches().empty(), "a three-second frame is a break, not a slow frame");
    Expect(!s.Summarize(0).valid, "and the numbers start over after it");
    Feed(s, now, 200, 5000);
    Expect(Near(s.Summarize(0).fps, 200, 0.5), "frames after the break count again");
  }
  {
    Frame f = Make(40000, 38000);
    Expect(Describe(f) == "GPU", "nothing loaded and the GPU busy: GPU");
    f.gpu_span_us = 5000;
    Expect(Describe(f) == "game (CPU)", "nothing loaded and the GPU idle: the game");
    f.shared_memory_kb = 8192;
    Expect(Describe(f) == "8 MB upload", "a large upload is named");
    f.shaders = 1;
    Expect(Describe(f) == "1 shader, 8 MB upload", "singular and joined");
  }
  std::printf("perf_hud_core_test: %d checks, %d failures\n", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
