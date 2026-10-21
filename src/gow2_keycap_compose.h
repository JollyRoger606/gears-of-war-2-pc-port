// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
// Makes the keycap texture pack inside the game, from the player's own dump of the font pages and the keycap artwork shipped
// with the port (assets/keycaps/overlay*.png). What tools/keycaps/pack.py does with Python, without it. Pure functions over
// RGBA images, tested on the host (tools/tests/keycap_compose_test.cpp); the files and the game hooks are in
// gow2_keycap_pack.cpp.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "gow2_atlas_image.h"

namespace rex::glue::keycap {

// Mip 0 of a DDS dump of the port's texture dump (BC1, BC2, BC3 or R8G8B8A8, DX10 or legacy header) as straight RGBA.
bool ReadDump(const std::filesystem::path& path, atlas::Image* out);

// The pack's page: `dump` is the player's 256x256 page, `overlay` the caps alone at the pack's resolution (a multiple of 256).
// The cells that keep the game's art are copied from the dump (Lanczos, premultiplied) and the caps go over them.
bool ComposePage(int page, const atlas::Image& dump, const atlas::Image& overlay, atlas::Image* out);

// The tutorial pictograms without the Xbox button sprites painted into them. False when the texture is not the retail one (a
// sprite's outline is not where it should be); `image` is left alone then.
bool EraseAtlasButtons(atlas::Image* image);

// A DX10 R8G8B8A8 header of the size the pack tools write, for atlas::WriteDds.
std::vector<uint8_t> PackHeader(int width, int height);

struct PackPaths {
  std::filesystem::path dump;      // <textures>/4D53082D/dump
  std::filesystem::path replace;   // <textures>/4D53082D/replace
  std::filesystem::path kbd_base;  // <textures>/4D53082D/replace_kbd_base
  std::filesystem::path overlay;   // the folder holding overlay0.png and overlay1.png
};

enum class PackResult { kBuilt, kNeedsDump, kNoOverlay, kFailed };

struct PackStatus {
  PackResult result = PackResult::kFailed;
  bool pages = false;  // the two font pages are in the pack
  bool atlas = false;  // the keyboard base of the tutorial pictograms is in the pack
  std::string note;
};

// `load_overlay` reads overlay<i>.png as RGBA (the game's image decoder; tests pass their own).
using OverlayLoader = bool (*)(const std::filesystem::path& file, atlas::Image* out);

PackStatus BuildPack(const PackPaths& paths, OverlayLoader load_overlay);

// True when the dump folder holds a file of the texture with this content hash (<hash>_<format>_<size>.dds).
bool DumpPresent(const std::filesystem::path& dump_dir, const char* hash);

}  // namespace rex::glue::keycap
