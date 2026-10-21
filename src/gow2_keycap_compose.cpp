// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
#include "gow2_keycap_compose.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

#include "gow2_keycap_layout.inc"

namespace rex::glue::keycap {
namespace {

uint32_t Le32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }

enum class Codec { kBc1, kBc2, kBc3, kRgba, kBgra, kUnknown };

void Expand565(uint16_t v, uint8_t* rgb) {
  rgb[0] = uint8_t((((v >> 11) & 31) * 255 + 15) / 31);
  rgb[1] = uint8_t((((v >> 5) & 63) * 255 + 31) / 63);
  rgb[2] = uint8_t(((v & 31) * 255 + 15) / 31);
}

// The colour half of a BC1/BC2/BC3 block into a 4x4 of RGBA. BC2 and BC3 always use the four-colour mode.
void DecodeColor(const uint8_t* b, bool bc1, uint8_t out[16][4]) {
  const uint16_t c0 = uint16_t(b[0] | (b[1] << 8)), c1 = uint16_t(b[2] | (b[3] << 8));
  uint8_t pal[4][4] = {};
  Expand565(c0, pal[0]);
  Expand565(c1, pal[1]);
  pal[0][3] = pal[1][3] = 255;
  if (c0 > c1 || !bc1) {
    for (int c = 0; c < 3; ++c) {
      pal[2][c] = uint8_t((2 * pal[0][c] + pal[1][c]) / 3);
      pal[3][c] = uint8_t((pal[0][c] + 2 * pal[1][c]) / 3);
    }
    pal[2][3] = pal[3][3] = 255;
  } else {
    for (int c = 0; c < 3; ++c) pal[2][c] = uint8_t((pal[0][c] + pal[1][c]) / 2);
    pal[2][3] = 255;
    pal[3][0] = pal[3][1] = pal[3][2] = pal[3][3] = 0;  // transparent black
  }
  const uint32_t bits = Le32(b + 4);
  for (int i = 0; i < 16; ++i) std::memcpy(out[i], pal[(bits >> (2 * i)) & 3], 4);
}

void DecodeBc3Alpha(const uint8_t* b, uint8_t out[16]) {
  uint8_t a[8];
  a[0] = b[0];
  a[1] = b[1];
  if (a[0] > a[1]) {
    for (int k = 1; k <= 6; ++k) a[1 + k] = uint8_t(((7 - k) * a[0] + k * a[1]) / 7);
  } else {
    for (int k = 1; k <= 4; ++k) a[1 + k] = uint8_t(((5 - k) * a[0] + k * a[1]) / 5);
    a[6] = 0;
    a[7] = 255;
  }
  uint64_t bits = 0;
  for (int i = 0; i < 6; ++i) bits |= uint64_t(b[2 + i]) << (8 * i);
  for (int i = 0; i < 16; ++i) out[i] = a[(bits >> (3 * i)) & 7];
}

bool DecodeBlocks(Codec codec, const uint8_t* data, size_t size, int width, int height, atlas::Image* out) {
  out->width = width;
  out->height = height;
  out->rgba.assign(size_t(width) * height * 4, 0);
  if (codec == Codec::kRgba || codec == Codec::kBgra) {
    if (size < out->rgba.size()) return false;
    std::memcpy(out->rgba.data(), data, out->rgba.size());
    if (codec == Codec::kBgra)
      for (size_t i = 0; i < out->rgba.size(); i += 4) std::swap(out->rgba[i], out->rgba[i + 2]);
    return true;
  }
  const size_t block_bytes = codec == Codec::kBc1 ? 8 : 16;
  const int bw = (width + 3) / 4, bh = (height + 3) / 4;
  if (size < size_t(bw) * bh * block_bytes) return false;
  for (int by = 0; by < bh; ++by) {
    for (int bx = 0; bx < bw; ++bx) {
      const uint8_t* b = data + (size_t(by) * bw + bx) * block_bytes;
      uint8_t px[16][4];
      DecodeColor(codec == Codec::kBc1 ? b : b + 8, codec == Codec::kBc1, px);
      uint8_t alpha[16];
      for (int i = 0; i < 16; ++i) alpha[i] = px[i][3];
      if (codec == Codec::kBc2) {
        for (int i = 0; i < 16; ++i) alpha[i] = uint8_t(((b[i / 2] >> (4 * (i & 1))) & 15) * 17);
      } else if (codec == Codec::kBc3) {
        DecodeBc3Alpha(b, alpha);
      }
      for (int i = 0; i < 16; ++i) {
        const int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
        if (x >= width || y >= height) continue;
        uint8_t* q = &out->rgba[(size_t(y) * width + x) * 4];
        q[0] = px[i][0];
        q[1] = px[i][1];
        q[2] = px[i][2];
        q[3] = alpha[i];
      }
    }
  }
  return true;
}

double Sinc(double x) {
  if (std::fabs(x) < 1e-9) return 1.0;
  const double px = 3.14159265358979323846 * x;
  return std::sin(px) / px;
}
double Lanczos3(double x) { return std::fabs(x) >= 3.0 ? 0.0 : Sinc(x) * Sinc(x / 3.0); }

// (sx, sy, sw, sh) of `src` to dw x dh with Lanczos-3 on premultiplied colour, the kernel cut at the edge of the region. Upscaling only
// matters here, but it works the other way too: the kernel widens with the reduction.
atlas::Image ResizeRegion(const atlas::Image& src, int sx, int sy, int sw, int sh, int dw, int dh) {
  struct Tap {
    int index;
    float weight;
  };
  const auto taps = [](int src_size, int dst_size) {
    std::vector<std::vector<Tap>> all(static_cast<size_t>(dst_size));
    const double scale = double(src_size) / dst_size, support = std::max(scale, 1.0) * 3.0;
    for (int d = 0; d < dst_size; ++d) {
      const double center = (d + 0.5) * scale - 0.5;
      double sum = 0;
      for (int i = int(std::floor(center - support)) + 1; i <= int(std::floor(center + support)); ++i) {
        const double w = Lanczos3((i - center) / std::max(scale, 1.0));
        if (w == 0 || i < 0 || i >= src_size) continue;  // the kernel is cut at the edge and renormalised, like the pack tool's
        all[size_t(d)].push_back({i, float(w)});
        sum += w;
      }
      for (Tap& t : all[size_t(d)]) t.weight = float(t.weight / sum);
    }
    return all;
  };
  const auto tx = taps(sw, dw), ty = taps(sh, dh);
  std::vector<float> mid(size_t(dw) * sh * 4);  // premultiplied, 0..1
  for (int y = 0; y < sh; ++y)
    for (int x = 0; x < dw; ++x) {
      float acc[4] = {0, 0, 0, 0};
      for (const Tap& t : tx[size_t(x)]) {
        const uint8_t* p = &src.rgba[(size_t(sy + y) * src.width + sx + t.index) * 4];
        const float a = p[3] / 255.0f;
        acc[0] += t.weight * p[0] / 255.0f * a;
        acc[1] += t.weight * p[1] / 255.0f * a;
        acc[2] += t.weight * p[2] / 255.0f * a;
        acc[3] += t.weight * a;
      }
      std::memcpy(&mid[(size_t(y) * dw + x) * 4], acc, sizeof(acc));
    }
  atlas::Image out;
  out.width = dw;
  out.height = dh;
  out.rgba.assign(size_t(dw) * dh * 4, 0);
  for (int y = 0; y < dh; ++y)
    for (int x = 0; x < dw; ++x) {
      float acc[4] = {0, 0, 0, 0};
      for (const Tap& t : ty[size_t(y)])
        for (int c = 0; c < 4; ++c) acc[c] += t.weight * mid[(size_t(t.index) * dw + x) * 4 + c];
      const float a = std::clamp(acc[3], 0.0f, 1.0f);
      uint8_t* q = &out.rgba[(size_t(y) * dw + x) * 4];
      for (int c = 0; c < 3; ++c) q[c] = a > 1e-4f ? uint8_t(std::lround(std::clamp(acc[c] / a, 0.0f, 1.0f) * 255.0f)) : 0;
      q[3] = uint8_t(std::lround(a * 255.0f));
    }
  return out;
}

bool FindDump(const std::filesystem::path& dir, const char* hash, std::filesystem::path* out) {
  std::error_code ec;
  const std::string prefix = std::string(hash) + "_";
  for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().string();
    if (name.rfind(prefix, 0) == 0 && it->path().extension() == ".dds") {
      *out = it->path();
      return true;
    }
  }
  return false;
}

}  // namespace

bool ReadDump(const std::filesystem::path& path, atlas::Image* out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (bytes.size() < 128 || std::memcmp(bytes.data(), "DDS ", 4) != 0) return false;
  const int height = int(Le32(&bytes[12])), width = int(Le32(&bytes[16]));
  if (width <= 0 || height <= 0 || width > 16384 || height > 16384) return false;
  const uint32_t fourcc = Le32(&bytes[84]);
  size_t offset = 128;
  Codec codec = Codec::kUnknown;
  if (fourcc == 0x30315844) {  // DX10
    if (bytes.size() < 148) return false;
    offset = 148;
    switch (Le32(&bytes[128])) {
      case 71: case 72: codec = Codec::kBc1; break;
      case 74: case 75: codec = Codec::kBc2; break;
      case 77: case 78: codec = Codec::kBc3; break;
      case 28: case 29: codec = Codec::kRgba; break;
      case 87: case 91: codec = Codec::kBgra; break;
      default: break;
    }
  } else if (fourcc == 0x31545844) {
    codec = Codec::kBc1;
  } else if (fourcc == 0x33545844) {
    codec = Codec::kBc2;
  } else if (fourcc == 0x35545844) {
    codec = Codec::kBc3;
  }
  if (codec == Codec::kUnknown) return false;
  return DecodeBlocks(codec, bytes.data() + offset, bytes.size() - offset, width, height, out);
}

bool DumpPresent(const std::filesystem::path& dump_dir, const char* hash) {
  std::filesystem::path unused;
  return FindDump(dump_dir, hash, &unused);
}

bool ComposePage(int page, const atlas::Image& dump, const atlas::Image& overlay, atlas::Image* out) {
  if (dump.width != 256 || dump.height != 256 || overlay.width != overlay.height || overlay.width % 256 != 0 ||
      overlay.width == 0)
    return false;
  const int scale = overlay.width / 256;
  atlas::Image result;
  result.width = result.height = overlay.width;
  result.rgba.assign(overlay.rgba.size(), 0);
  for (const KeepCell& c : kKeepCells) {
    if (c.page != page || c.u < 0 || c.v < 0 || c.w <= 0 || c.h <= 0 || c.u + c.w > dump.width || c.v + c.h > dump.height)
      continue;
    const atlas::Image big = ResizeRegion(dump, c.u, c.v, c.w, c.h, c.w * scale, c.h * scale);
    for (int y = 0; y < big.height; ++y)
      std::memcpy(&result.rgba[(size_t(c.v * scale + y) * result.width + c.u * scale) * 4], &big.rgba[size_t(y) * big.width * 4],
                  size_t(big.width) * 4);
  }
  atlas::Blit(result, overlay, 0, 0, overlay.width, overlay.height, 0, 0, overlay.width, overlay.height);
  *out = std::move(result);
  return true;
}

bool EraseAtlasButtons(atlas::Image* image) {
  if (image->width != 512 || image->height != 512 || image->rgba.size() != size_t(512) * 512 * 4) return false;
  const int w = image->width, h = image->height;
  std::vector<int> label(size_t(w) * h, 0);
  struct Box {
    int x0, y0, x1, y1;
  };
  std::vector<Box> boxes(1);  // label n is boxes[n]
  std::vector<int> stack;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const size_t at = size_t(y) * w + x;
      if (image->rgba[at * 4 + 3] <= 24 || label[at]) continue;
      const int n = int(boxes.size());
      boxes.push_back({x, y, x, y});
      label[at] = n;
      stack.assign(1, int(at));
      while (!stack.empty()) {
        const int cur = stack.back();
        stack.pop_back();
        const int cy = cur / w, cx = cur % w;
        Box& b = boxes[size_t(n)];
        b.x0 = std::min(b.x0, cx); b.x1 = std::max(b.x1, cx); b.y0 = std::min(b.y0, cy); b.y1 = std::max(b.y1, cy);
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx) {
            const int ny = cy + dy, nx = cx + dx;
            if (ny < 0 || ny >= h || nx < 0 || nx >= w) continue;
            const size_t nat = size_t(ny) * w + nx;
            if (image->rgba[nat * 4 + 3] <= 24 || label[nat]) continue;
            label[nat] = n;
            stack.push_back(int(nat));
          }
      }
    }
  std::vector<int> erase;  // the component of each sprite
  for (const AtlasSprite& s : kAtlasSprites) {
    int hit = 0, hits = 0;
    for (size_t n = 1; n < boxes.size(); ++n)
      if (boxes[n].x0 == s.box[0] && boxes[n].y0 == s.box[1] && boxes[n].x1 == s.box[2] && boxes[n].y1 == s.box[3]) {
        hit = int(n);
        ++hits;
      }
    if (hits != 1) return false;
    erase.push_back(hit);
  }
  for (size_t i = 0; i < erase.size(); ++i) {
    const AtlasSprite& s = kAtlasSprites[i];
    // The sprite and the faint halo round it that belongs to no other sprite.
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t at = size_t(y) * w + x;
        const bool in_window = x >= std::max(s.box[0] - 3, 0) && x < s.box[2] + 4 && y >= std::max(s.box[1] - 3, 0) && y < s.box[3] + 4;
        if (label[at] == erase[i] || (in_window && label[at] == 0)) std::memset(&image->rgba[at * 4], 0, 4);
      }
  }
  return true;
}

std::vector<uint8_t> PackHeader(int width, int height) {
  std::vector<uint8_t> hd(148, 0);
  const auto put = [&](size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) hd[at + size_t(i)] = uint8_t(v >> (8 * i));
  };
  std::memcpy(hd.data(), "DDS ", 4);
  put(4, 124);
  put(8, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000);  // caps, height, width, pixel format, mip count
  put(12, uint32_t(height));
  put(16, uint32_t(width));
  put(20, uint32_t(width) * 4);
  put(24, 1);
  put(28, uint32_t(atlas::MipCount(width, height)));
  put(76, 32);
  put(80, 0x4);
  put(84, 0x30315844);  // DX10
  put(108, 0x1000 | 0x8 | 0x400000);
  put(128, 28);  // R8G8B8A8_UNORM
  put(132, 3);   // 2D
  put(140, 1);
  return hd;
}

PackStatus BuildPack(const PackPaths& paths, OverlayLoader load_overlay) {
  PackStatus status;
  std::filesystem::path dump_file[2], atlas_file;
  for (int i = 0; i < 2; ++i)
    if (!FindDump(paths.dump, kPageHash[i], &dump_file[i])) {
      status.result = PackResult::kNeedsDump;
      status.note = std::string("the dump lacks the font page ") + kPageHash[i];
      return status;
    }
  atlas::Image page[2];
  for (int i = 0; i < 2; ++i) {
    atlas::Image dump, overlay;
    if (!ReadDump(dump_file[i], &dump)) {
      status.note = "the dump of the font page cannot be read: " + dump_file[i].string();
      return status;
    }
    if (!load_overlay(paths.overlay / ("overlay" + std::to_string(i) + ".png"), &overlay)) {
      status.result = PackResult::kNoOverlay;
      status.note = "the keycap artwork is missing: " + (paths.overlay / ("overlay" + std::to_string(i) + ".png")).string();
      return status;
    }
    if (!ComposePage(i, dump, overlay, &page[i])) {
      status.note = "the font page or the artwork has an unexpected size";
      return status;
    }
  }
  for (int i = 0; i < 2; ++i)
    if (!atlas::WriteDds(paths.replace / (std::string(kPageHash[i]) + ".dds"), PackHeader(page[i].width, page[i].height), page[i])) {
      status.note = "the pack cannot be written to " + paths.replace.string();
      return status;
    }
  {
    std::ofstream id(paths.replace / "keycaps.id", std::ios::trunc);  // last: its presence says the pages are complete
    id << kLayoutId << "\n";
    if (!id) {
      status.note = "keycaps.id cannot be written";
      return status;
    }
  }
  status.pages = true;
  atlas::Image atlas_image;
  if (FindDump(paths.dump, kAtlasHash, &atlas_file) && ReadDump(atlas_file, &atlas_image) && EraseAtlasButtons(&atlas_image) &&
      atlas::WriteDds(paths.kbd_base / (std::string(kAtlasHash) + ".dds"), PackHeader(atlas_image.width, atlas_image.height),
                      atlas_image))
    status.atlas = true;
  status.result = PackResult::kBuilt;
  return status;
}

}  // namespace rex::glue::keycap
