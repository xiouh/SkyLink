#include "game.h"

#include <windows.h>
#include <shlobj.h>

#include <fstream>

#include "release.h"
#include "update.h"

namespace fs = std::filesystem;

namespace skylink {
namespace {

fs::path SettingsFile() {
  PWSTR folder = nullptr;
  fs::path path;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder))) path = fs::path(folder) / L"SkyLink" / L"skylink.ini";
  CoTaskMemFree(folder);
  return path;
}

std::string Utf8(const fs::path& p) {
  const auto s = p.u8string();
  return std::string(s.begin(), s.end());
}

fs::path FromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

}  // namespace

Settings Settings::Load() {
  Settings s;
  std::ifstream in(SettingsFile());
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("game=", 0) == 0) s.game = FromUtf8(line.substr(5));
    if (line.rfind("find_internet_address=", 0) == 0) s.find_internet_address = line.substr(22) != "0";
  }
  std::error_code error;
  if (s.game.empty() || !fs::exists(s.game, error)) {
    s.game.clear();
    const fs::path built = L"C:\\SSARecomp\\out\\build\\win-amd64-release\\ssarecompiled.exe";
    if (fs::exists(built, error)) s.game = built;
  }
  return s;
}

void Settings::Save() const {
  const fs::path file = SettingsFile();
  if (file.empty()) return;
  std::error_code error;
  fs::create_directories(file.parent_path(), error);
  std::ofstream out(file, std::ios::trunc);
  out << "game=" << Utf8(game) << "\nfind_internet_address=" << (find_internet_address ? 1 : 0) << "\n";
}

fs::path GameFolder(const fs::path& exe) {
  std::error_code error;
  for (fs::path folder = exe.parent_path();; folder = folder.parent_path()) {
    if (fs::exists(folder / L"rom" / L"default.xex", error)) return folder;
    if (folder == folder.parent_path()) return {};
  }
}

fs::path TextureTool() {
  std::error_code error;
  const fs::path tool = HasSource() ? SelfPath().parent_path() / L"build" / L"SkyTextures.exe" : Releases::ToolFile();
  return fs::exists(tool, error) ? tool : fs::path();
}

std::string StartTextureTool(const fs::path& game) {
  const fs::path tool = TextureTool(), folder = GameFolder(game);
  if (tool.empty()) return "SkyTextures.exe is missing. Run build.bat.";
  if (folder.empty()) return "Choose the game first: its rom folder is needed.";
  std::wstring command = L"\"" + tool.wstring() + L"\" \"" + (folder / L"rom").wstring() + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION info{};
  if (!CreateProcessW(tool.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr, &startup, &info))
    return "Windows couldn't start SkyTextures (error " + std::to_string(GetLastError()) + ").";
  CloseHandle(info.hThread);
  CloseHandle(info.hProcess);
  return {};
}

std::string Game::Start(const fs::path& exe) {
  if (Running()) return {};
  std::error_code error;
  if (exe.empty() || !fs::exists(exe, error)) return "The game wasn't found. Choose ssarecompiled.exe first.";
  const fs::path folder = GameFolder(exe);
  if (folder.empty()) return "No rom folder with default.xex was found at or above the game's folder.";
  std::wstring command = L"\"" + exe.wstring() + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION info{};
  if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &startup, &info)) {
    return "Windows couldn't start the game (error " + std::to_string(GetLastError()) + ").";
  }
  CloseHandle(info.hThread);
  process_ = info.hProcess;
  return {};
}

bool Game::Running() {
  if (!process_) return false;
  if (WaitForSingleObject(process_, 0) == WAIT_TIMEOUT) return true;
  CloseHandle(process_);
  process_ = nullptr;
  return false;
}

Game::~Game() { if (process_) CloseHandle(process_); }  // the game itself plays on

}  // namespace skylink
