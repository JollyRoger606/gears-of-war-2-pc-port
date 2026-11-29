// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors

#include "gow2_perf_hud.h"
#include "gow2_perf_hud_core.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/keybinds.h>

#include "gow2_options_overlay.h"

#ifdef _WIN32
#include <windows.h>
#endif

REXCVAR_DEFINE_INT32(gow2_perf_hud, 0, "UI",
                     "Performance overlay: 0 off, 1 one line (fps, 1% low, frame time), 2 the panel "
                     "(also GPU time, what limits the frame rate, the slow frames of the last "
                     "minute and what the renderer did in them). F9 cycles it")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace rex::glue {

namespace {

using perfhud::Frame;
using perfhud::Limit;
using perfhud::Summary;

constexpr float kInset = 0.015f;
constexpr float kTextHeight = 0.021f;
constexpr float kPadding = 0.35f;  // of the text height
constexpr ImU32 kWhite = IM_COL32(242, 242, 242, 255);
constexpr ImU32 kGray = IM_COL32(190, 190, 190, 255);
constexpr ImU32 kAmber = IM_COL32(224, 160, 48, 255);
constexpr ImU32 kBack = IM_COL32(0, 0, 0, 150);

int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// The renderer's reader of finished frames (SDK patch 0028), found by name because the game is
// linked against the stock SDK. Null with another renderer or an SDK build without the patch.
using RecentFramesFn = uint32_t (*)(uint64_t after_sequence, void* out, uint32_t max);

RecentFramesFn FindRecentFrames() {
#ifdef _WIN32
  const HMODULE gpu = GetModuleHandleW(L"rexgpu-xenos.dll");
  if (!gpu) return nullptr;
  return reinterpret_cast<RecentFramesFn>(GetProcAddress(gpu, "rex_perf_recent_frames"));
#else
  return nullptr;
#endif
}

int Level() { return REXCVAR_GET(gow2_perf_hud); }

void CycleLevel() {
  const int next = (Level() + 1) % 3;
  REXCVAR_SET(gow2_perf_hud, next);
  REXLOG_INFO("PERFHUD level {}", next);
}

struct Line {
  std::string text;
  ImU32 colour;
};

const char* LimitText(const Summary& s, int cap_fps, bool vsync, char* buffer, size_t size) {
  switch (s.limit) {
    case Limit::kCap:
      std::snprintf(buffer, size, "limited by: %d fps %s", cap_fps, cap_fps == 30 ? "lock" : "cap");
      return buffer;
    case Limit::kGpu:
      return "limited by: GPU";
    case Limit::kCpu:
      return vsync ? "limited by: CPU or vsync" : "limited by: CPU";
    default:
      return "";
  }
}

class PerfHud final : public rex::ui::ImGuiDialog {
 public:
  explicit PerfHud(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {
    rex::ui::RegisterBind("bind_perf_hud", "F9", "Cycle the performance overlay", [] { CycleLevel(); });
  }
  ~PerfHud() override { rex::ui::UnregisterBind("bind_perf_hud"); }

 protected:
  void OnDraw(ImGuiIO& io) override {
    // The launcher draws before the runtime exists.
    if (!rex::Runtime::instance()) return;
    const int level = Level();
    if (level != recording_level_) {
      // The renderer only measures while someone is looking.
      rex::cvar::SetFlagByName("perf_frame_overlay", level ? "true" : "false");
      recording_level_ = level;
    }
    if (level == 0 || io.DisplaySize.y <= 0) return;
    Pull();
    Draw(io, level);
  }

 private:
  void Pull() {
    if (!recent_frames_ && !looked_) {
      recent_frames_ = FindRecentFrames();
      looked_ = recent_frames_ != nullptr || ++lookups_ > 600;  // the GPU plugin loads after the window
    }
    if (!recent_frames_) return;
    static_assert(sizeof(Frame) == 72, "must match the SDK's RecentFrame");
    Frame frames[128];
    const uint32_t count = recent_frames_(last_sequence_, frames, 128);
    const int64_t now = NowUs();
    for (uint32_t i = 0; i < count; ++i) {
      stats_.Add(frames[i], now);
      last_sequence_ = frames[i].sequence;
    }
  }

  std::vector<Line> Lines(int level) const {
    std::vector<Line> lines;
    if (!recent_frames_) {
      lines.push_back({looked_ ? "performance overlay: needs the D3D12 renderer with SDK patch 0028"
                               : "performance overlay: waiting for the renderer",
                       kGray});
      return lines;
    }
    const int cap = rex::cvar::Query<bool>("gow2_unlock_fps") ? rex::cvar::Query<int32_t>("gow2_fps_cap") : 30;
    const Summary s = stats_.Summarize(cap);
    if (!s.valid) {
      lines.push_back({"-- fps", kGray});
      return lines;
    }
    char text[96];
    const ImU32 low_colour = s.low1_fps < 0.6 * s.fps ? kAmber : kWhite;
    if (level == 1) {
      std::snprintf(text, sizeof(text), "%.0f fps   1%% low %.0f   %.1f ms", s.fps, s.low1_fps, s.frame_ms);
      lines.push_back({text, low_colour});
      return lines;
    }
    std::snprintf(text, sizeof(text), "%.0f fps   1%% low %.0f", s.fps, s.low1_fps);
    lines.push_back({text, low_colour});
    if (s.gpu_ms >= 0) {
      std::snprintf(text, sizeof(text), "frame %.1f ms   GPU %.1f ms", s.frame_ms, s.gpu_ms);
    } else {
      std::snprintf(text, sizeof(text), "frame %.1f ms", s.frame_ms);
    }
    lines.push_back({text, kWhite});
    lines.push_back({LimitText(s, cap, rex::cvar::Query<bool>("vsync"), text, sizeof(text)), kGray});
    const auto& hitches = stats_.hitches();
    std::snprintf(text, sizeof(text), "slow frames, last minute: %zu", hitches.size());
    lines.push_back({text, hitches.empty() ? kGray : kAmber});
    const int64_t now = NowUs();
    const size_t first = hitches.size() > perfhud::Stats::kShownHitches ? hitches.size() - perfhud::Stats::kShownHitches : 0;
    for (size_t i = hitches.size(); i-- > first;) {
      const auto& h = hitches[i];
      std::snprintf(text, sizeof(text), "  %.0f ms, %lld s ago: %s", h.frame.frame_us / 1000.0,
                    static_cast<long long>((now - h.at_us) / 1'000'000), perfhud::Describe(h.frame).c_str());
      lines.push_back({text, kGray});
    }
    return lines;
  }

  void Draw(const ImGuiIO& io, int level) const {
    const std::vector<Line> lines = Lines(level);
    ImFont* font = options::OptionsFont();
    if (!font) font = ImGui::GetFont();
    const float size = io.DisplaySize.y * kTextHeight;
    const float pad = size * kPadding;
    float width = 0;
    for (const Line& line : lines) {
      width = std::max(width, font->CalcTextSizeA(size, FLT_MAX, 0.0f, line.text.c_str()).x);
    }
    const ImVec2 origin(io.DisplaySize.y * kInset, io.DisplaySize.y * kInset);
    ImDrawList* list = ImGui::GetForegroundDrawList();
    list->AddRectFilled(origin, ImVec2(origin.x + width + 2 * pad, origin.y + lines.size() * size * 1.15f + 2 * pad),
                        kBack, pad);
    float y = origin.y + pad;
    for (const Line& line : lines) {
      list->AddText(font, size, ImVec2(origin.x + pad, y), line.colour, line.text.c_str());
      y += size * 1.15f;
    }
  }

  perfhud::Stats stats_;
  RecentFramesFn recent_frames_ = nullptr;
  bool looked_ = false;
  int lookups_ = 0;
  uint64_t last_sequence_ = 0;
  int recording_level_ = -1;
};

}  // namespace

std::unique_ptr<rex::ui::ImGuiDialog> CreatePerfHud(rex::ui::ImGuiDrawer* drawer) {
  if (!drawer) return nullptr;
  return std::make_unique<PerfHud>(drawer);
}

}  // namespace rex::glue
