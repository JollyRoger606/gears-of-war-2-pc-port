// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
// Host-side test of the in-game keycap pack maker (src/gow2_keycap_compose.cpp): the BC decoders, the page composition, the
// atlas button eraser and the DDS header the pack is written with. No SDK, no game data.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "gow2_keycap_compose.h"
#include "gow2_keycap_layout.inc"

using namespace rex::glue;
namespace fs = std::filesystem;

static int g_checks = 0, g_failures = 0;
static void Expect(bool ok, const char* what) {
  ++g_checks;
  if (!ok) {
    ++g_failures;
    std::printf("FAIL: %s\n", what);
  }
}

static void PutLe32(std::vector<uint8_t>& v, size_t at, uint32_t x) {
  for (int i = 0; i < 4; ++i) v[at + size_t(i)] = uint8_t(x >> (8 * i));
}

// A DDS with a DX10 header of the given DXGI format and the payload after it.
static std::vector<uint8_t> Dds(int w, int h, uint32_t dxgi, const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> f(148, 0);
  std::memcpy(f.data(), "DDS ", 4);
  PutLe32(f, 4, 124);
  PutLe32(f, 12, uint32_t(h));
  PutLe32(f, 16, uint32_t(w));
  PutLe32(f, 84, 0x30315844);
  PutLe32(f, 128, dxgi);
  f.insert(f.end(), payload.begin(), payload.end());
  return f;
}

static void Save(const fs::path& p, const std::vector<uint8_t>& b) {
  std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}

int main() {
  const fs::path dir = fs::temp_directory_path() / "gow2_keycap_compose_test";
  fs::remove_all(dir);
  fs::create_directories(dir);

  // BC3: opaque-colour block (c0 = pure red 565, c1 = black, index 0 everywhere) with the alpha endpoints 255 and 0 and every alpha
  // index 0 (= alpha0). One 4x4 texture is one block.
  {
    const std::vector<uint8_t> block = {255, 0, 0, 0, 0, 0, 0, 0, 0x00, 0xF8, 0, 0, 0, 0, 0, 0};
    atlas::Image im;
    Save(dir / "bc3.dds", Dds(4, 4, 77, block));
    Expect(keycap::ReadDump(dir / "bc3.dds", &im) && im.width == 4 && im.height == 4, "bc3 reads");
    Expect(im.rgba[0] == 255 && im.rgba[1] == 0 && im.rgba[2] == 0 && im.rgba[3] == 255, "bc3 colour and alpha of pixel 0");
    Expect(im.rgba[15 * 4 + 3] == 255, "bc3 alpha of the last pixel");
  }
  // BC1: c0 < c1 is the three-colour mode with transparent black at index 3.
  {
    std::vector<uint8_t> block = {0x00, 0x00, 0xFF, 0xFF, 0x03, 0x00, 0x00, 0x00};  // c0 = black, c1 = white; pixel 0 has index 3, the rest 0
    atlas::Image im;
    Save(dir / "bc1.dds", Dds(4, 4, 71, block));
    Expect(keycap::ReadDump(dir / "bc1.dds", &im), "bc1 reads");
    Expect(im.rgba[3] == 0, "bc1 index 3 of the three-colour mode is transparent");
    Expect(im.rgba[4 + 3] == 255, "bc1 other pixels are opaque");
  }
  // R8G8B8A8 and garbage.
  {
    std::vector<uint8_t> px(2 * 2 * 4, 77);
    atlas::Image im;
    Save(dir / "rgba.dds", Dds(2, 2, 28, px));
    Expect(keycap::ReadDump(dir / "rgba.dds", &im) && im.rgba[0] == 77, "rgba reads");
    Save(dir / "short.dds", Dds(256, 256, 77, std::vector<uint8_t>(100)));
    Expect(!keycap::ReadDump(dir / "short.dds", &im), "a half-written dump is refused");
    Expect(!keycap::ReadDump(dir / "none.dds", &im), "a missing dump is refused");
  }

  // The header the pack is written with.
  {
    const std::vector<uint8_t> h = keycap::PackHeader(1024, 1024);
    atlas::Image img;
    img.width = img.height = 4;
    img.rgba.assign(4 * 4 * 4, 9);
    Expect(h.size() == 148 && std::memcmp(h.data(), "DDS ", 4) == 0, "pack header size");
    Expect(atlas::WriteDds(dir / "w.dds", keycap::PackHeader(4, 4), img), "pack file written");
    atlas::Image back;
    Expect(atlas::ReadDds(dir / "w.dds", &back, nullptr) && back.rgba == img.rgba, "pack file reads back");
  }

  // ComposePage: a flat grey page, an overlay that is clear except for one red pixel. The kept cells are copied from the page at
  // four times the size, the red pixel stays, and everything outside the cells is clear.
  {
    atlas::Image dump;
    dump.width = dump.height = 256;
    dump.rgba.assign(size_t(256) * 256 * 4, 0);
    for (size_t i = 0; i < dump.rgba.size(); i += 4) dump.rgba[i] = dump.rgba[i + 1] = dump.rgba[i + 2] = dump.rgba[i + 3] = 200;
    atlas::Image overlay;
    overlay.width = overlay.height = 1024;
    overlay.rgba.assign(size_t(1024) * 1024 * 4, 0);
    // A pixel inside the first kept cell of page 0 (so the cap lands over copied art) and one far from any cell.
    const keycap::KeepCell* first = nullptr;
    for (const keycap::KeepCell& c : keycap::kKeepCells)
      if (c.page == 0) { first = &c; break; }
    Expect(first != nullptr, "the layout keeps cells on page 0");
    if (first) {
      const int ox = first->u * 4 + 1, oy = first->v * 4 + 1;
      overlay.rgba[(size_t(oy) * 1024 + ox) * 4 + 0] = 255;
      overlay.rgba[(size_t(oy) * 1024 + ox) * 4 + 3] = 255;
      atlas::Image out;
      Expect(keycap::ComposePage(0, dump, overlay, &out) && out.width == 1024, "page composed");
      const uint8_t* mid = &out.rgba[(size_t((first->v + first->h / 2) * 4) * 1024 + (first->u + first->w / 2) * 4) * 4];
      Expect(mid[0] > 190 && mid[0] < 210 && mid[3] > 190 && mid[3] < 210, "the kept cell is the player's art, upscaled");
      Expect(out.rgba[(size_t(oy) * 1024 + ox) * 4 + 0] == 255 && out.rgba[(size_t(oy) * 1024 + ox) * 4 + 3] == 255,
             "the cap is over the art");
    }
    // Bad sizes are refused.
    atlas::Image big;
    Expect(!keycap::ComposePage(0, overlay, overlay, &big), "a dump that is not 256x256 is refused");
    atlas::Image odd = overlay;
    odd.width = 1000;
    Expect(!keycap::ComposePage(0, dump, odd, &big), "an overlay that is not a multiple of 256 is refused");
  }

  // The atlas: with no sprites in the picture it is refused and left alone.
  {
    atlas::Image blank;
    blank.width = blank.height = 512;
    blank.rgba.assign(size_t(512) * 512 * 4, 0);
    Expect(!keycap::EraseAtlasButtons(&blank), "a texture without the button sprites is not the retail atlas");
    // Draw filled boxes exactly where the sprites are expected plus one unrelated shape: the sprites go, the shape stays.
    atlas::Image art = blank;
    for (const keycap::AtlasSprite& s : keycap::kAtlasSprites)
      for (int y = s.box[1]; y <= s.box[3]; ++y)
        for (int x = s.box[0]; x <= s.box[2]; ++x) art.rgba[(size_t(y) * 512 + x) * 4 + 3] = 255;
    for (int y = 10; y < 20; ++y)
      for (int x = 10; x < 20; ++x) art.rgba[(size_t(y) * 512 + x) * 4 + 3] = 255;
    Expect(keycap::EraseAtlasButtons(&art), "the sprites are found");
    const keycap::AtlasSprite& s0 = keycap::kAtlasSprites[0];
    Expect(art.rgba[(size_t(s0.box[1]) * 512 + s0.box[0]) * 4 + 3] == 0, "a sprite is erased");
    Expect(art.rgba[(size_t(15) * 512 + 15) * 4 + 3] == 255, "other art stays");
  }

  std::printf("keycap_compose_test: %d checks, %d failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
