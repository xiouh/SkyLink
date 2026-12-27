// SkyLinkBundle.exe: packs a stick that tools\make-portable.ps1 built into the SkyLink.dat that goes beside SkyLink.exe.
//
//   SkyLinkBundle.exe <folder> <out.dat>
//
// The launcher lays that file out next to itself the first time it is opened, so the stick holds the launcher and its
// data and nothing else to click. A .dat and not a program with the game in it because Windows won't load a program over
// 4 GiB; src/bundle.h has the measurements.
//
// What it packs is made on your own PC, from your own files, for your own stick. It is never part of a SkyLink release:
// the workflow builds on a clean runner with no disc and uploads only SkyLink.exe, SkyTextures.exe and version.txt.
#include <windows.h>

#include <cstdio>
#include <string>

#include "bundle.h"

namespace fs = std::filesystem;
namespace bundle = skylink::bundle;

namespace {

std::string Utf8(const fs::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

std::string Size(uint64_t bytes) {
  char text[64];
  if (bytes < (1u << 20)) {
    std::snprintf(text, sizeof(text), "%.0f KB", double(bytes) / 1024.0);
  } else if (bytes < (1u << 30)) {
    std::snprintf(text, sizeof(text), "%.0f MB", double(bytes) / (1024.0 * 1024));
  } else {
    std::snprintf(text, sizeof(text), "%.1f GB", double(bytes) / (1024.0 * 1024 * 1024));
  }
  return text;
}

// One line that writes over itself.
bool Tell(uint64_t done, uint64_t total) {
  static int before = -1;
  const int percent = total ? int(done * 100 / total) : 100;
  if (percent != before) {
    before = percent;
    std::printf("\r  %3d%%   %s of %s          ", percent, Size(done).c_str(), Size(total).c_str());
    std::fflush(stdout);
  }
  return true;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleTitleW(L"SkyLink");
  if (argc < 3) {
    std::printf("Packs a SkyLink stick into the one file that goes beside SkyLink.exe.\n\n"
                "    SkyLinkBundle.exe <folder> <out.dat>\n\n"
                "tools\\make-portable.ps1 -OneFile does this for you, staging the folder first.\n");
    return 1;
  }

  const fs::path folder = argv[1], out = argv[2];
  uint64_t files = 0;
  const uint64_t total = bundle::FolderSize(folder, &files);
  if (files == 0) {
    std::printf("There is nothing in %s to pack.\n", Utf8(folder).c_str());
    return 1;
  }

  std::printf("%llu files, %s\n  %s\ninto\n  %s\n\n", static_cast<unsigned long long>(files), Size(total).c_str(),
              Utf8(folder).c_str(), Utf8(out).c_str());
  const std::string why = bundle::Pack(folder, out, Tell);
  std::printf("\n\n");
  if (!why.empty()) {
    std::printf("%s\n", why.c_str());
    return 1;
  }

  std::error_code error;
  std::printf("Done: %s.\nPut it on the stick next to SkyLink.exe, and open the launcher.\n",
              Size(uint64_t(fs::file_size(out, error))).c_str());
  return 0;
}
