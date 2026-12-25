#include "update.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "secure.h"

namespace fs = std::filesystem;

namespace skylink {
namespace {

fs::path StampFile(const fs::path& folder) { return folder / L"build" / L"built.txt"; }

// Names, sizes and times of everything that goes into the exe; empty without the source.
std::string SourceState(const fs::path& folder) {
  std::error_code error;
  if (!fs::exists(folder / L"build.bat", error) || !fs::exists(folder / L"src" / L"main.cpp", error)) return {};
  std::vector<std::string> lines;
  const auto add = [&](const fs::path& file) {
    std::error_code e;
    const auto name = file.lexically_relative(folder).generic_u8string();
    const auto size = fs::file_size(file, e);
    const auto time = fs::last_write_time(file, e).time_since_epoch().count();
    lines.push_back(std::string(name.begin(), name.end()) + "|" + std::to_string(size) + "|" + std::to_string(time));
  };
  add(folder / L"CMakeLists.txt");
  for (const wchar_t* part : {L"src", L"thirdparty"}) {
    for (fs::recursive_directory_iterator it(folder / part, error), end; !error && it != end; it.increment(error)) {
      std::error_code e;
      if (it->is_regular_file(e)) add(it->path());
    }
  }
  if (error) return {};  // couldn't read all of it: no guess
  std::sort(lines.begin(), lines.end());
  std::string all;
  for (const std::string& line : lines) all += line + "\n";
  return std::to_string(Fingerprint(reinterpret_cast<const uint8_t*>(all.data()), all.size()));
}

bool Run(std::wstring command, const fs::path& folder, bool wait, DWORD& exit_code) {
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION info{};
  if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, wait ? CREATE_NEW_CONSOLE : 0, nullptr, folder.c_str(),
                      &startup, &info)) {
    return false;
  }
  if (wait) {
    WaitForSingleObject(info.hProcess, INFINITE);
    GetExitCodeProcess(info.hProcess, &exit_code);
  }
  CloseHandle(info.hThread);
  CloseHandle(info.hProcess);
  return true;
}

}  // namespace

fs::path SelfPath() {
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), DWORD(path.size())));
  return path;
}

bool HasSource() {
  std::error_code error;
  const fs::path folder = SelfPath().parent_path();
  return fs::exists(folder / L"build.bat", error) && fs::exists(folder / L"src" / L"main.cpp", error);
}

namespace {
fs::path OldName(const fs::path& exe) { return exe.parent_path() / (exe.stem().wstring() + L".old.exe"); }
}  // namespace

bool Replace(const fs::path& exe, const fs::path& incoming) {
  const fs::path old = OldName(exe);
  bool moved = false;
  if (GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES) {
    // An open program can't be overwritten, but it can be renamed.
    moved = MoveFileExW(exe.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!moved) {
      DeleteFileW(incoming.c_str());
      return false;
    }
  }
  if (!MoveFileExW(incoming.c_str(), exe.c_str(), 0)) {
    if (moved) MoveFileExW(old.c_str(), exe.c_str(), 0);
    DeleteFileW(incoming.c_str());
    return false;
  }
  return true;
}

void RemoveOld() { DeleteFileW(OldName(SelfPath()).c_str()); }

bool Install() {
  const fs::path fresh = SelfPath(), folder = fresh.parent_path().parent_path();
  const std::string state = SourceState(folder);
  if (state.empty()) return false;
  const fs::path incoming = folder / L"SkyLink.new.exe";
  // The whole copy first, so that the change itself is two renames.
  if (!CopyFileW(fresh.c_str(), incoming.c_str(), FALSE) || !Replace(folder / L"SkyLink.exe", incoming)) return false;
  std::ofstream(StampFile(folder), std::ios::trunc) << state;
  return true;
}

bool UpdateFromSource() {
  const fs::path exe = SelfPath(), folder = exe.parent_path();
  const std::string state = SourceState(folder);
  if (state.empty()) return false;
  std::string built;
  std::ifstream(StampFile(folder)) >> built;
  if (built == state) return false;

  // Two launchers opened quickly after each other: one builds, the other opens as it is.
  HANDLE once = CreateMutexW(nullptr, FALSE, L"Local\\SkyLinkUpdate");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    if (once) CloseHandle(once);
    return false;
  }
  DWORD code = 1, ignored = 0;
  const bool ran = Run(L"cmd.exe /c \"\"" + (folder / L"build.bat").wstring() + L"\" auto\"", folder, true, code);
  bool started = false;
  if (ran && code == 0) {
    started = Run(L"\"" + (folder / L"SkyLink.exe").wstring() + L"\" --updated", folder, false, ignored);
  } else {
    MessageBoxW(nullptr, L"The project changed, but the new version couldn't be built. The last working version opens instead.\n\n"
                         L"Run build.bat to see the error.", L"SkyLink", MB_ICONWARNING);
  }
  if (once) CloseHandle(once);
  return started;
}

}  // namespace skylink
