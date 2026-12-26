// SkyLinkBundle.exe: SkyLink, the PC port and your own disc files, in as few files as Windows allows.
//
//   SkyLinkBundle.exe                            lays the stick out beside itself and opens SkyLink
//   SkyLinkBundle.exe --pack <folder> <out.exe>   makes one from a folder tools\make-portable.ps1 built
//
// Under 4 GiB that is one single file. Over it, a Windows program can't be loaded at all (bundle.h, kExeLimit), so the
// payload goes in a .dat beside the program: two files that belong together, which is as close as the platform gets.
//
// A bundle is made on your own PC, from your own files, for your own stick. It is never part of a SkyLink release.
#include <windows.h>

#include <cstdio>
#include <string>

#include "bundle.h"

namespace fs = std::filesystem;
namespace bundle = skylink::bundle;

namespace {

constexpr uint64_t kSpare = 256u << 20;  // room left over for the saves and Windows' own housekeeping

fs::path SelfPath() {
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), DWORD(path.size())));
  return path;
}

std::string Utf8(const fs::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

uint64_t SizeOf(const fs::path& file) {
  std::error_code error;
  const auto size = fs::file_size(file, error);
  return error ? 0 : uint64_t(size);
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

// The payload file that goes with a program: "SkyLink portable.exe" -> "SkyLink portable.dat".
fs::path DataBeside(const fs::path& program) {
  fs::path data = program;
  data.replace_extension(L".dat");
  return data;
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

void Usage() {
  std::printf("SkyLink in one file: the launcher, the PC port and your own disc files.\n\n"
              "This copy carries nothing yet. Make a bundle from a stick that tools\\make-portable.ps1 built:\n\n"
              "    SkyLinkBundle.exe --pack E:\\SkyLink \"E:\\SkyLink portable.exe\"\n\n"
              "Opening that lays everything out beside it and starts SkyLink; opening it again just starts SkyLink.\n\n"
              "Spyro's Adventure is about 7.5 GB and a Windows program can't be larger than 4 GiB, so for a whole game\n"
              "you get two files, a small .exe and a .dat beside it. Keep them together and open the .exe.\n");
}

int Open(const fs::path& into) {
  const fs::path launcher = into / L"SkyLink.exe";
  std::error_code error;
  if (!fs::exists(launcher, error)) {
    std::printf("SkyLink.exe isn't in this bundle. Pack it again from a complete stick.\n");
    return 1;
  }
  std::wstring command = L"\"" + launcher.wstring() + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION info{};
  if (!CreateProcessW(launcher.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, into.c_str(), &startup, &info)) {
    std::printf("Windows couldn't open SkyLink (error %lu).\n", GetLastError());
    return 1;
  }
  CloseHandle(info.hThread);
  CloseHandle(info.hProcess);
  return 0;
}

void Wait() {
  std::printf("\nPress Enter to close.");
  (void)std::getchar();
}

int LayOut(const fs::path& payload) {
  const fs::path self = SelfPath(), into = self.parent_path();
  uint64_t files = 0;
  const uint64_t total = bundle::PayloadSize(payload, &files), needed = bundle::Needed(payload, into);

  if (needed == 0) {
    std::printf("Everything is already here. Starting SkyLink...\n");
    return Open(into);
  }

  std::error_code error;
  const fs::space_info space = fs::space(into, error);
  if (!error && space.available < needed + kSpare) {
    std::printf("There isn't room here for the game.\n\n"
                "  needed   %s\n  free     %s\n\n"
                "%s has to hold this bundle and the game laid out beside it. Free some space, or move the bundle to a\n"
                "bigger drive.\n",
                Size(needed + kSpare).c_str(), Size(space.available).c_str(), Utf8(into).c_str());
    Wait();
    return 1;
  }

  if (needed == total) {
    std::printf("SkyLink, the first time: laying %llu files (%s) out in\n  %s\n\n"
                "This takes a few minutes. Every time after this it starts straight away.\n\n",
                static_cast<unsigned long long>(files), Size(total).c_str(), Utf8(into).c_str());
  } else {
    // Something beside the bundle went missing or came out the wrong size: only that is fetched again.
    std::printf("Putting %s of the game back: some of it next to this bundle is missing or the wrong size.\n\n",
                Size(needed).c_str());
  }
  const std::string why = bundle::Unpack(payload, into, Tell, self);
  std::printf("\n\n");
  if (!why.empty()) {
    std::printf("%s\n\nNothing was left half-written: open it again to carry on where it stopped.\n", why.c_str());
    Wait();
    return 1;
  }
  std::printf(needed == total ? "Done. From now on this stick starts straight away.\n" : "Done: the game is whole again.\n");
  if (payload == self) {
    std::printf("To get the space back you can delete this file: the folder beside it works on its own.\n");
  } else {
    std::printf("To get the space back you can delete %s and this program: the folder works on its own.\n",
                Utf8(payload.filename()).c_str());
  }
  std::printf("\nStarting SkyLink...\n");
  return Open(into);
}

int Pack(const fs::path& folder, const fs::path& out) {
  const fs::path self = SelfPath();
  uint64_t files = 0;
  const uint64_t total = bundle::FolderSize(folder, &files);
  if (files == 0) {
    std::printf("There is nothing in %s to pack.\n", Utf8(folder).c_str());
    return 1;
  }

  // The index and trailer are small, but count them: landing a byte over the limit makes a program Windows won't load.
  const uint64_t inside = SizeOf(self) + total + files * 300 + 64;
  const bool fits = inside < bundle::kExeLimit;
  const fs::path data = fits ? out : DataBeside(out);

  std::printf("%llu files, %s.\n", static_cast<unsigned long long>(files), Size(total).c_str());
  if (fits) {
    std::printf("That fits in a program, so this is one single file.\n\n  %s\n\n", Utf8(out).c_str());
  } else {
    std::printf("A Windows program can't be larger than 4 GiB and this would be %s, so it goes in two files that\n"
                "belong together: a small program and the game beside it.\n\n  %s\n  %s\n\n",
                Size(inside).c_str(), Utf8(out).c_str(), Utf8(data).c_str());
  }

  const std::string why = bundle::Pack(folder, fits ? self : fs::path(), data, Tell);
  std::printf("\n\n");
  if (!why.empty()) {
    std::printf("%s\n", why.c_str());
    return 1;
  }

  std::error_code error;
  if (!fits) {
    fs::copy_file(self, out, fs::copy_options::overwrite_existing, error);
    if (error) {
      std::printf("The game was packed, but %s couldn't be written: %s\n", Utf8(out).c_str(), error.message().c_str());
      return 1;
    }
  }

  std::printf("Done: %s", Size(SizeOf(out)).c_str());
  if (!fits) std::printf(" + %s", Size(SizeOf(data)).c_str());
  std::printf(".\n");
  if (fits) {
    std::printf("Put that one file on the stick on its own, with nothing else next to it.\n");
  } else {
    std::printf("Put both on the stick, next to each other and nothing else, and open the .exe.\n");
  }
  return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleTitleW(L"SkyLink");
  const std::wstring first = argc > 1 ? argv[1] : L"";
  if (first == L"--pack") {
    if (argc < 4) {
      Usage();
      return 1;
    }
    return Pack(argv[2], argv[3]);
  }

  // The payload is inside this program, or in the file beside it.
  const fs::path self = SelfPath();
  if (bundle::HasPayload(self)) return LayOut(self);
  const fs::path data = DataBeside(self);
  std::error_code error;
  if (fs::exists(data, error) && bundle::HasPayload(data)) return LayOut(data);
  if (fs::exists(data, error)) {
    std::printf("%s is there but isn't a SkyLink bundle, or didn't finish being written. Pack it again.\n",
                Utf8(data.filename()).c_str());
    Wait();
    return 1;
  }
  Usage();
  return 1;
}
