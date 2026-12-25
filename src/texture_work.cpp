#include "texture_work.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>

#define XXH_INLINE_ALL
#include "xxhash.h"
#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"
#include "stb_image.h"

namespace skylink::tex {
namespace {

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

// The Xbox 360's order of a 2D texture's blocks (as in skylanders-portal src/alchemy/xenos_dxt.cpp, MIT).
uint32_t Tiled(uint32_t x, uint32_t y, uint32_t pitch, uint32_t log2) {
  pitch = (pitch + 31) & ~31u;
  const uint32_t macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (log2 + 7);
  const uint32_t micro = ((x & 7) + ((y & 0xE) << 2)) << log2;
  const uint32_t off = macro + ((micro & ~0xFu) << 1) + (micro & 0xF) + ((y & 1) << 4);
  return ((off & ~0x1FFu) << 3) + ((y & 16) << 7) + ((off & 0x1C0) << 2) + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (off & 0x3F);
}

const uint8_t* Find(const uint8_t* from, const uint8_t* to, const char* what, size_t size) {
  const auto* w = reinterpret_cast<const uint8_t*>(what);
  const uint8_t* p = std::search(from, to, w, w + size);
  return p == to ? nullptr : p;
}

bool ReadPackage(const uint8_t* r, size_t size, Texture& t) {
  const uint8_t* end = r + size;
  const uint8_t* img = Find(r, end, "GMI", 3);
  const uint8_t* phys = Find(r, end, "SYHP", 4);
  const uint8_t* fetch = Find(r, end, "\xFF\xFF\0\0\xFF\xFF\0\0", 8);
  if (!img || !phys || !fetch || end - fetch < 32 || end - phys < 20) return false;
  const uint32_t d0 = Be32(fetch + 8), d1 = Be32(fetch + 12), d2 = Be32(fetch + 16);
  const uint32_t format = d1 & 63;
  if (format < 18 || format > 20 || ((d1 >> 6) & 3) != 1) return false;
  t.family = int(format - 18);
  t.width = int(d2 & 0x1FFF) + 1;
  t.height = int((d2 >> 13) & 0x1FFF) + 1;
  if (t.width < 32 || t.height < 32 || t.width > 4096 || t.height > 4096) return false;
  const uint32_t offset = Be32(phys + 8), bytes = Be32(phys + 16);
  if (uint64_t(offset) + bytes > size) return false;
  const uint8_t* name_end = img;
  while (name_end > r && name_end[-1] == 0) --name_end;
  const uint8_t* name = name_end;
  while (name > r && name[-1] != 0) --name;
  t.name.assign(name, name_end);
  for (char& c : t.name) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c;

  const uint32_t log2 = t.family == 0 ? 3 : 4, block = 1u << log2;
  const uint32_t bx = uint32_t(t.width + 3) / 4, by = uint32_t(t.height + 3) / 4;
  const uint32_t pitch = std::max(((d0 >> 22) & 0x1FF) * 32 / 4, bx);
  const uint32_t row = (pitch * block + 255) & ~255u;
  t.blocks.resize(size_t(bx) * by * block);
  for (uint32_t y = 0; y < by; ++y) {
    for (uint32_t x = 0; x < bx; ++x) {
      const uint32_t at = (d0 >> 31) ? Tiled(x, y, pitch, log2) : y * row + x * block;
      if (uint64_t(at) + block > bytes) return false;
      std::memcpy(&t.blocks[(size_t(y) * bx + x) * block], r + offset + at, block);
    }
  }
  for (size_t i = 0; i + 1 < t.blocks.size(); i += 2) std::swap(t.blocks[i], t.blocks[i + 1]);
  t.hash = XXH3_64bits_withSeed(t.blocks.data(), t.blocks.size(),
                                uint64_t(t.family) | uint64_t(t.width) << 8 | uint64_t(t.height) << 24);
  return true;
}

void DecodeColor(const uint8_t* b, bool dxt1, uint8_t out[16][4]) {
  const int c[2] = {b[0] | b[1] << 8, b[2] | b[3] << 8};
  int p[4][4];
  for (int i = 0; i < 2; ++i) {
    p[i][0] = ((c[i] >> 11) & 31) * 255 / 31;
    p[i][1] = ((c[i] >> 5) & 63) * 255 / 63;
    p[i][2] = (c[i] & 31) * 255 / 31;
    p[i][3] = 255;
  }
  const bool four = !dxt1 || c[0] > c[1];
  for (int k = 0; k < 3; ++k) {
    p[2][k] = four ? (2 * p[0][k] + p[1][k]) / 3 : (p[0][k] + p[1][k]) / 2;
    p[3][k] = four ? (p[0][k] + 2 * p[1][k]) / 3 : 0;
  }
  p[2][3] = 255;
  p[3][3] = four ? 255 : 0;
  const uint32_t bits = uint32_t(b[4]) | uint32_t(b[5]) << 8 | uint32_t(b[6]) << 16 | uint32_t(b[7]) << 24;
  for (int i = 0; i < 16; ++i) for (int k = 0; k < 4; ++k) out[i][k] = uint8_t(p[(bits >> (2 * i)) & 3][k]);
}

void DecodeAlpha(const uint8_t* b, int family, uint8_t out[16][4]) {
  if (family == 1) {
    for (int i = 0; i < 16; ++i) out[i][3] = uint8_t(((b[i / 2] >> (4 * (i & 1))) & 15) * 17);
    return;
  }
  int a[8] = {b[0], b[1]};
  if (a[0] > a[1]) for (int i = 1; i < 7; ++i) a[i + 1] = ((7 - i) * a[0] + i * a[1]) / 7;
  else { for (int i = 1; i < 5; ++i) a[i + 1] = ((5 - i) * a[0] + i * a[1]) / 5; a[6] = 0; a[7] = 255; }
  uint64_t bits = 0;
  for (int i = 0; i < 6; ++i) bits |= uint64_t(b[2 + i]) << (8 * i);
  for (int i = 0; i < 16; ++i) out[i][3] = uint8_t(a[(bits >> (3 * i)) & 7]);
}

// A DXT1 block with holes: two colours, their middle, and "nothing" (which is also black).
void EncodeHoles(const uint8_t px[16][4], uint8_t* out) {
  int lo = -1, hi = -1;
  const auto luma = [&](int i) { return 2 * px[i][0] + 5 * px[i][1] + px[i][2]; };
  for (int i = 0; i < 16; ++i) {
    if (px[i][3] < 128) continue;
    if (lo < 0 || luma(i) < luma(lo)) lo = i;
    if (hi < 0 || luma(i) > luma(hi)) hi = i;
  }
  const auto pack = [&](int i) {
    return i < 0 ? 0 : ((px[i][0] * 31 + 127) / 255) << 11 | ((px[i][1] * 63 + 127) / 255) << 5 | ((px[i][2] * 31 + 127) / 255);
  };
  int c0 = pack(lo), c1 = pack(hi);
  if (c0 > c1) std::swap(c0, c1);  // not above: that is what makes it the kind with holes
  uint8_t head[8] = {uint8_t(c0), uint8_t(c0 >> 8), uint8_t(c1), uint8_t(c1 >> 8), 0, 0, 0, 0}, shown[16][4];
  int colors[3][3];
  for (int n = 0; n < 3; ++n) {
    head[4] = uint8_t(n);
    DecodeColor(head, true, shown);
    for (int k = 0; k < 3; ++k) colors[n][k] = shown[0][k];
  }
  uint32_t bits = 0;
  for (int i = 0; i < 16; ++i) {
    int best = 3, distance = 1 << 30;
    for (int n = 0; n < 3 && px[i][3] >= 128; ++n) {
      int d = 0;
      for (int k = 0; k < 3; ++k) d += (px[i][k] - colors[n][k]) * (px[i][k] - colors[n][k]);
      if (d < distance) { distance = d; best = n; }
    }
    bits |= uint32_t(best) << (2 * i);
  }
  std::memcpy(out, head, 4);
  for (int i = 0; i < 4; ++i) out[4 + i] = uint8_t(bits >> (8 * i));
}

void Encode(const Image& image, int family, std::vector<uint8_t>& out) {
  for (int y = 0; y < image.height; y += 4) {
    for (int x = 0; x < image.width; x += 4) {
      uint8_t px[16][4], block[16];
      bool holes = false;
      for (int i = 0; i < 16; ++i) {
        std::memcpy(px[i], image.at(std::min(x + i % 4, image.width - 1), std::min(y + i / 4, image.height - 1)), 4);
        holes = holes || px[i][3] < 128;
      }
      if (family == 0) {
        if (holes) EncodeHoles(px, block);
        else stb_compress_dxt_block(block, px[0], 0, STB_DXT_HIGHQUAL);
      } else if (family == 1) {
        for (int i = 0; i < 8; ++i) block[i] = uint8_t((px[2 * i][3] + 8) / 17 | ((px[2 * i + 1][3] + 8) / 17) << 4);
        stb_compress_dxt_block(block + 8, px[0], 0, STB_DXT_HIGHQUAL);
      } else {
        stb_compress_dxt_block(block, px[0], 1, STB_DXT_HIGHQUAL);
      }
      out.insert(out.end(), block, block + (family == 0 ? 8 : 16));
    }
  }
}

// Averages blocks of texels; colours count by how much they show only for DXT1's holes, whose colour means nothing.
Image Shrink(const Image& in, int width, int height, bool holes) {
  Image out{width, height, std::vector<uint8_t>(size_t(width) * size_t(height) * 4)};
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const int x0 = x * in.width / width, x1 = std::max(x0 + 1, (x + 1) * in.width / width);
      const int y0 = y * in.height / height, y1 = std::max(y0 + 1, (y + 1) * in.height / height);
      int sum[4] = {}, count = 0, shown = 0;
      for (int v = y0; v < y1; ++v) for (int u = x0; u < x1; ++u) {
        const uint8_t* p = in.at(u, v);
        ++count;
        sum[3] += p[3];
        if (holes && p[3] < 128) continue;
        ++shown;
        for (int k = 0; k < 3; ++k) sum[k] += p[k];
      }
      uint8_t* q = out.at(x, y);
      for (int k = 0; k < 3; ++k) q[k] = uint8_t(shown ? (sum[k] + shown / 2) / shown : 0);
      q[3] = uint8_t((sum[3] + count / 2) / count);
    }
  }
  return out;
}

bool HasHoles(const Texture& t, const Image& image) {
  if (t.family != 0) return false;
  for (size_t i = 3; i < image.px.size(); i += 4) if (image.px[i] < 128) return true;
  return false;
}

// DXT1's "nothing" is black too, and some textures use it as a plain black. Those have dark texels round it; a real
// cut-out shape has its own colour there.
bool HolesAreBlack(const Image& image) {
  long dark = 0, edge = 0;
  for (int y = 0; y < image.height; ++y) for (int x = 0; x < image.width; ++x) {
    if (image.at(x, y)[3] >= 128) continue;
    for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
      const int u = x + dx, v = y + dy;
      if (u < 0 || v < 0 || u >= image.width || v >= image.height) continue;
      const uint8_t* p = image.at(u, v);
      if (p[3] < 128) continue;
      ++edge;
      dark += 2 * p[0] + 5 * p[1] + p[2] < 8 * 40;
    }
  }
  return edge == 0 || dark * 10 > edge * 7;
}

// The colour next to a hole goes on into it, so that no dark rim is drawn round the shape.
void FillHoles(Image& image) {
  std::vector<uint8_t> known(size_t(image.width) * size_t(image.height));
  for (size_t i = 0; i < known.size(); ++i) known[i] = image.px[i * 4 + 3] >= 128;
  for (int pass = 0; pass < 24; ++pass) {
    std::vector<uint8_t> next = known;
    bool any = false;
    for (int y = 0; y < image.height; ++y) for (int x = 0; x < image.width; ++x) {
      const size_t i = size_t(y) * size_t(image.width) + size_t(x);
      if (known[i]) continue;
      int sum[3] = {}, count = 0;
      for (int v = std::max(0, y - 1); v <= std::min(image.height - 1, y + 1); ++v)
        for (int u = std::max(0, x - 1); u <= std::min(image.width - 1, x + 1); ++u) {
          if (!known[size_t(v) * size_t(image.width) + size_t(u)]) continue;
          ++count;
          for (int k = 0; k < 3; ++k) sum[k] += image.at(u, v)[k];
        }
      if (!count) continue;
      for (int k = 0; k < 3; ++k) image.at(x, y)[k] = uint8_t(sum[k] / count);
      next[i] = 1;
      any = true;
    }
    known.swap(next);
    if (!any) break;
  }
}

// Whether opposite edges fit together.
bool Tiles(const Image& m, bool across) {
  const int n = across ? m.height : m.width, last = (across ? m.width : m.height) - 1;
  const auto diff = [&](int a, int b) {
    long sum = 0;
    for (int i = 0; i < n; ++i) for (int k = 0; k < 4; ++k) {
      const uint8_t* p = across ? m.at(a, i) : m.at(i, a);
      const uint8_t* q = across ? m.at(b, i) : m.at(i, b);
      sum += std::abs(int(p[k]) - int(q[k]));
    }
    return double(sum) / n;
  };
  const double inside = (diff(0, 1) + diff(last - 1, last) + diff(last / 2, last / 2 + 1)) / 3;
  return diff(0, last) <= inside * 2 + 12;
}

Image Pad(const Image& in, bool tiles_x, bool tiles_y) {
  Image out{in.width + 2 * kPad, in.height + 2 * kPad, {}};
  out.px.resize(size_t(out.width) * size_t(out.height) * 4);
  const auto place = [](int i, int n, bool tiles) {
    if (tiles) return (i % n + n) % n;
    return i < 0 ? -i - 1 : i >= n ? 2 * n - 1 - i : i;
  };
  for (int y = 0; y < out.height; ++y) for (int x = 0; x < out.width; ++x)
    std::memcpy(out.at(x, y), in.at(place(x - kPad, in.width, tiles_x), place(y - kPad, in.height, tiles_y)), 4);
  return out;
}

}  // namespace

bool ReadArchive(const std::filesystem::path& file, const std::function<void(Texture&&)>& found) {
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  if (!in) return false;
  std::vector<uint8_t> data(size_t(std::max<std::streamoff>(0, in.tellg())));
  in.seekg(0);
  if (data.size() < 22 || !in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size())) ||
      std::memcmp(data.data(), "strm", 4) != 0) {
    return false;
  }
  int size = 0;
  char* out = stbi_zlib_decode_malloc_guesssize_headerflag(reinterpret_cast<const char*>(data.data() + 20), int(data.size() - 20),
                                                           int(std::min<size_t>(data.size() * 4, 1u << 30)), &size, 1);
  if (!out) return false;
  const auto* d = reinterpret_cast<const uint8_t*>(out);
  const uint8_t* end = d + size;
  for (const uint8_t* p = d + 4; p < end && (p = Find(p, end, "APKF", 4)) != nullptr; p += 4) {
    const uint32_t bytes = Be32(p - 4);
    if (bytes < 0x100 || bytes > uint64_t(end - p)) continue;
    Texture t;
    if (ReadPackage(p, bytes, t)) found(std::move(t));
  }
  std::free(out);
  return true;
}

Image Decode(const Texture& t) {
  Image image{t.width, t.height, std::vector<uint8_t>(size_t(t.width) * size_t(t.height) * 4)};
  const int bx = (t.width + 3) / 4, bytes = t.family == 0 ? 8 : 16;
  for (int y = 0; y < t.height; y += 4) for (int x = 0; x < t.width; x += 4) {
    const uint8_t* b = &t.blocks[size_t((y / 4) * bx + x / 4) * size_t(bytes)];
    uint8_t px[16][4];
    DecodeColor(t.family == 0 ? b : b + 8, t.family == 0, px);
    if (t.family != 0) DecodeAlpha(b, t.family, px);
    for (int i = 0; i < 16; ++i)
      if (x + i % 4 < t.width && y + i / 4 < t.height) std::memcpy(image.at(x + i % 4, y + i / 4), px[i], 4);
  }
  return image;
}

int ScaleFor(const Texture& t) { return std::max(t.width, t.height) <= 512 ? 4 : 2; }

bool Worth(const Texture& t, const Image& image) {
  if (std::max(t.width, t.height) > 1024 || t.width % 4 || t.height % 4) return false;
  if (t.name.find("\\effects\\") != std::string::npos) return false;
  const size_t slash = t.name.find_last_of("\\/");
  std::string file = slash == std::string::npos ? t.name : t.name.substr(slash + 1);
  if (const size_t dot = file.rfind('.'); dot != std::string::npos) file.resize(dot);
  const auto ends = [&](const char* s) { const size_t n = std::strlen(s); return file.size() >= n && file.compare(file.size() - n, n, s) == 0; };
  if (ends("_n") || ends("_nm")) return false;
  for (const char* word : {"nrm", "normal", "env", "cubemap", "lightmap", "rim", "gradient", "distort"})
    if (file.find(word) != std::string::npos) return false;
  // By content too: a normal map is mostly the blue of "straight up"; and a texture of nearly one colour gains nothing.
  double sum[3] = {};
  int low[4] = {255, 255, 255, 255}, high[4] = {};
  for (size_t i = 0; i < image.px.size(); ++i) {
    if (i % 4 < 3) sum[i % 4] += image.px[i];
    low[i % 4] = std::min<int>(low[i % 4], image.px[i]);
    high[i % 4] = std::max<int>(high[i % 4], image.px[i]);
  }
  const double n = double(image.px.size() / 4);
  if (std::abs(sum[0] / n - 128) < 14 && std::abs(sum[1] / n - 128) < 14 && sum[2] / n > 215) return false;
  int range = 0;
  for (int k = 0; k < 4; ++k) range = std::max(range, high[k] - low[k]);
  return range >= 16;
}

Prepared Prepare(const Texture& t, const Image& image) {
  const bool tx = Tiles(image, true), ty = Tiles(image, false);
  Image color = image;
  uint8_t low = 255, high = 0;
  for (size_t i = 3; i < image.px.size(); i += 4) { low = std::min(low, image.px[i]); high = std::max(high, image.px[i]); }
  if (HasHoles(t, image) && !HolesAreBlack(image)) FillHoles(color);
  Prepared p;
  if (high - low > 8) {
    Image grey = image;
    for (size_t i = 0; i < grey.px.size(); i += 4) grey.px[i] = grey.px[i + 1] = grey.px[i + 2] = grey.px[i + 3];
    p.alpha = Pad(grey, tx, ty);
  }
  p.color = Pad(color, tx, ty);
  return p;
}

std::vector<uint8_t> Finish(const Texture& t, const Image& original, const Image& color4x, const Image& alpha4x) {
  const int w = t.width, h = t.height, pw = (w + 2 * kPad) * 4, ph = (h + 2 * kPad) * 4;
  if (color4x.width != pw || color4x.height != ph) return {};
  const bool alpha = !alpha4x.px.empty();
  if (alpha && (alpha4x.width != pw || alpha4x.height != ph)) return {};
  const bool holes = HasHoles(t, original);

  // Its own average for each of the game's texels is taken back to the game's colour: the upscaler adds detail, never a tint.
  Image reference = original;
  if (holes && !HolesAreBlack(original)) FillHoles(reference);
  const auto channel = [&](int k) {  // colour from color4x, alpha from the grey picture
    std::vector<float> off(size_t(w) * size_t(h));
    const Image& from = k == 3 ? alpha4x : color4x;
    const int c = k == 3 ? 0 : k;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
      int sum = 0;
      for (int v = 0; v < 4; ++v) for (int u = 0; u < 4; ++u) sum += from.at((x + kPad) * 4 + u, (y + kPad) * 4 + v)[c];
      off[size_t(y) * size_t(w) + size_t(x)] = float(reference.at(x, y)[k]) - float(sum) / 16.0f;
    }
    return off;
  };
  Image big{w * 4, h * 4, std::vector<uint8_t>(size_t(w) * size_t(h) * 64)};
  for (int k = 0; k < 4; ++k) {
    if (k == 3 && !alpha) {
      for (size_t i = 0; i < big.px.size(); i += 4) big.px[i + 3] = original.px[3];
      break;
    }
    const std::vector<float> off = channel(k);
    const Image& from = k == 3 ? alpha4x : color4x;
    for (int y = 0; y < big.height; ++y) for (int x = 0; x < big.width; ++x) {
      const float fx = std::clamp((float(x) + 0.5f) / 4 - 0.5f, 0.0f, float(w - 1)), fy = std::clamp((float(y) + 0.5f) / 4 - 0.5f, 0.0f, float(h - 1));
      const int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
      const float ax = fx - float(x0), ay = fy - float(y0);
      const auto o = [&](int u, int v) { return off[size_t(v) * size_t(w) + size_t(u)]; };
      const float add = (o(x0, y0) * (1 - ax) + o(x1, y0) * ax) * (1 - ay) + (o(x0, y1) * (1 - ax) + o(x1, y1) * ax) * ay;
      const float value = float(from.at(x + kPad * 4, y + kPad * 4)[k == 3 ? 0 : k]) + add;
      big.at(x, y)[k] = uint8_t(std::clamp(value + 0.5f, 0.0f, 255.0f));
    }
  }
  if (holes) for (size_t i = 0; i < big.px.size(); i += 4) big.px[i + 3] = big.px[i + 3] >= 128 ? 255 : 0;

  const int scale = ScaleFor(t);
  if (scale != 4) big = Shrink(big, w * scale, h * scale, holes);
  uint32_t mips = 0;
  std::vector<uint8_t> data;
  Image level = big;
  for (int mw = big.width, mh = big.height;; mw = std::max(1, mw / 2), mh = std::max(1, mh / 2)) {
    // From the game's own size down, its own picture: from afar nothing changes.
    if (mw == w && mh == h) {
      data.insert(data.end(), t.blocks.begin(), t.blocks.end());
      level = original;
    } else {
      if (level.width != mw || level.height != mh) level = Shrink(level, mw, mh, holes);
      Encode(level, t.family, data);
    }
    ++mips;
    if (mw == 1 && mh == 1) break;
  }
  const uint32_t top = uint32_t((big.width + 3) / 4 * ((big.height + 3) / 4) * (t.family == 0 ? 8 : 16));
  uint32_t head[32] = {};
  std::memcpy(&head[0], "DDS ", 4);
  head[1] = 124;
  head[2] = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000;
  head[3] = uint32_t(big.height);
  head[4] = uint32_t(big.width);
  head[5] = top;
  head[7] = mips;
  head[19] = 32;
  head[20] = 0x4;
  std::memcpy(&head[21], t.family == 0 ? "DXT1" : t.family == 1 ? "DXT3" : "DXT5", 4);
  head[27] = 0x1000 | 0x400000 | 0x8;
  std::vector<uint8_t> out(sizeof(head) + data.size());
  std::memcpy(out.data(), head, sizeof(head));
  std::memcpy(out.data() + sizeof(head), data.data(), data.size());
  return out;
}

}  // namespace skylink::tex
