// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Performance overlay (gow2_perf_hud, F9): presented frames per second with the 1% low, frame and
// GPU time, what limits the frame rate, and the slow frames with what the renderer did in them.
// The numbers come from the renderer's own per-frame records (SDK patch 0028, D3D12).
#pragma once

#include <memory>

namespace rex::ui {
class ImGuiDialog;
class ImGuiDrawer;
}  // namespace rex::ui

namespace rex::glue {

std::unique_ptr<rex::ui::ImGuiDialog> CreatePerfHud(rex::ui::ImGuiDrawer* drawer);

}  // namespace rex::glue
