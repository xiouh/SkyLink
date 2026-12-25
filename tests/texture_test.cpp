// texture_test <archive.str>...: the textures of real archives (from your own disc), with a plain enlargement in the
// upscaler's place. Prints "hash family width height worth name" for each, and checks what Finish makes of it.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "texture_work.h"

using namespace skylink::tex;

static Image Four(const Image& in) {
  Image out{in.width * 4, in.height * 4, {}};
  out.px.resize(in.px.size() * 16);
  for (int y = 0; y < out.height; ++y) for (int x = 0; x < out.width; ++x) std::memcpy(out.at(x, y), in.at(x / 4, y / 4), 4);
  return out;
}

int main(int argc, char** argv) {
  int bad = 0, made = 0;
  double worst = 0;
  std::string worst_name;
  for (int i = 1; i < argc; ++i) {
    if (!ReadArchive(argv[i], [&](Texture&& t) {
          const Image image = Decode(t);
          const bool worth = Worth(t, image);
          std::printf("%016llX %d %d %d %d %s\n", (unsigned long long)t.hash, t.family, t.width, t.height, int(worth), t.name.c_str());
          if (!worth) return;
          Prepared p = Prepare(t, image);
          const auto dds = Finish(t, image, Four(p.color), p.alpha.px.empty() ? Image{} : Four(p.alpha));
          ++made;
          // Read the top level back and compare it with the game's, texel by texel.
          Texture top;
          top.family = t.family;
          top.width = t.width * ScaleFor(t);
          top.height = t.height * ScaleFor(t);
          const size_t size = size_t(top.width / 4) * size_t(top.height / 4) * (t.family == 0 ? 8 : 16);
          if (dds.size() < 128 + size) { ++bad; std::printf("BAD size %s\n", t.name.c_str()); return; }
          top.blocks.assign(dds.begin() + 128, dds.begin() + 128 + std::ptrdiff_t(size));
          const Image back = Decode(top);
          double sum = 0;
          long count = 0, holes = 0;
          const int s = ScaleFor(t);
          for (int y = 0; y < back.height; ++y) for (int x = 0; x < back.width; ++x) {
            const uint8_t *a = back.at(x, y), *b = image.at(x / s, y / s);
            if (t.family == 0 && (a[3] < 128) != (b[3] < 128)) { ++holes; continue; }
            for (int k = 0; k < 4; ++k) sum += std::abs(int(a[k]) - int(b[k]));
            count += 4;
          }
          const double error = sum / double(std::max(1L, count));
          if (error > worst) { worst = error; worst_name = t.name; }
          if (error > 12 || holes) { ++bad; std::printf("BAD error %.1f, %ld texels' holes differ: %s\n", error, holes, t.name.c_str()); }
        })) {
      ++bad;
      std::printf("BAD archive %s\n", argv[i]);
    }
  }
  std::printf("%d made, %d bad, worst average difference %.2f (%s)\n", made, bad, worst, worst_name.c_str());
  return bad ? 1 : 0;
}
