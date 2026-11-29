// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
// The persistent PC Options dialog and its entry points.
#pragma once

#include <cstdint>
#include <memory>
#include "gow2_options_values.h"

struct ImFont;
struct ImFontAtlas;
namespace rex::ui { class ImGuiDialog; class ImGuiDrawer; }

namespace rex::glue::options {
enum class OpenSource : uint8_t { kShortcut, kChord, kGear, kGameMenu };
void AddOptionsFonts(ImFontAtlas* atlas);
// The menu's text font for other overlays; null when the system font was not found.
ImFont* OptionsFont();
std::unique_ptr<rex::ui::ImGuiDialog> CreateOptionsOverlay(
    rex::ui::ImGuiDrawer* drawer, const GamePaths& paths, bool touch_controls);
void TogglePcOptions(OpenSource source);
void UpdatePcOptionsPaths(const GamePaths& paths);
void ClosePcOptionsForShutdown();
}
