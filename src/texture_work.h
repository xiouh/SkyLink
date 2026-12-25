// The parts of an HD texture pack that need no window, network or upscaler: reading the game's textures out of its
// archives, their names as the port knows them, and writing the larger versions.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace skylink::tex {

struct Image {  // RGBA, 8 bits each
  int width = 0, height = 0;
  std::vector<uint8_t> px;
  uint8_t* at(int x, int y) { return &px[(size_t(y) * size_t(width) + size_t(x)) * 4]; }
  const uint8_t* at(int x, int y) const { return &px[(size_t(y) * size_t(width) + size_t(x)) * 4]; }
};

struct Texture {
  std::string name;  // the file it was made from, lower case
  int family = 0;    // 0 DXT1, 1 DXT3, 2 DXT5
  int width = 0, height = 0;
  std::vector<uint8_t> blocks;  // the top level, untiled, little-endian
  uint64_t hash = 0;            // the port's name for it (rexglue-sdk texture_cache.cpp, DumpOrReplaceTexture)
};

// Every texture in one of the game's .str archives; false when it can't be read.
bool ReadArchive(const std::filesystem::path& file, const std::function<void(Texture&&)>& found);

Image Decode(const Texture& t);
// Whether a larger version helps, and is safe: no normal, reflection or light maps, no soft effects, nothing flat or big already.
bool Worth(const Texture& t, const Image& image);
int ScaleFor(const Texture& t);  // 4, or 2 for those of 1024

// What goes to the upscaler: the colours, and the alpha as a grey picture when it has a shape (else empty). With kPad texels
// around, from the opposite edge where the texture tiles, so that no seam appears.
inline constexpr int kPad = 8;
struct Prepared { Image color, alpha; };
Prepared Prepare(const Texture& t, const Image& image);

// The finished DDS from the upscaler's 4x pictures (alpha may be empty); empty when their size is wrong.
std::vector<uint8_t> Finish(const Texture& t, const Image& original, const Image& color4x, const Image& alpha4x);

}  // namespace skylink::tex
