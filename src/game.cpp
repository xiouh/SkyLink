#include "game.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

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
    if (line.rfind("music_volume=", 0) == 0) s.music_volume = float(std::clamp(std::atoi(line.c_str() + 13), 0, 100)) / 100;
    if (line.rfind("music_muted=", 0) == 0) s.music_muted = line.substr(12) == "1";
    if (line.rfind("own_game=", 0) == 0) s.own_game = line.substr(9) == "1";
    if (line.rfind("welcomed=", 0) == 0) s.welcomed = line.substr(9) == "1";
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
  out << "game=" << Utf8(game) << "\nfind_internet_address=" << (find_internet_address ? 1 : 0) << "\nmusic_volume=" << int(music_volume * 100 + 0.5f) << "\nmusic_muted=" << (music_muted ? 1 : 0)
      << "\nown_game=" << (own_game ? 1 : 0) << "\nwelcomed=" << (welcomed ? 1 : 0) << "\n";
}

fs::path GameFolder(const fs::path& exe) {
  std::error_code error;
  for (fs::path folder = exe.parent_path();; folder = folder.parent_path()) {
    if (fs::exists(folder / L"rom" / L"default.xex", error)) return folder;
    if (folder == folder.parent_path()) return {};
  }
}

Setup CheckSetup(const fs::path& game) {
  std::error_code error;
  if (game.empty() || !fs::exists(game, error)) return Setup::kNoGame;
  const fs::path folder = GameFolder(game);
  if (folder.empty()) return Setup::kNoDisc;
  // The disc the port is made for: docs/game/default.xex.sha256 in SSARecomp.
  constexpr char kDisc[] = "e195f5130c1e23fb4654baf7c383ef97d02c89aeb7d4389705ae31235646ef7b";
  const fs::path xex = folder / L"rom" / L"default.xex";
  if (fs::file_size(xex, error) > (64u << 20) || error) return Setup::kOtherDisc;
  std::ifstream in(xex, std::ios::binary);
  std::vector<uint8_t> data(size_t(fs::file_size(xex, error)));
  in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()));
  return in && Sha256(data) == kDisc ? Setup::kReady : Setup::kOtherDisc;
}

fs::path LookFolder() {
  const fs::path file = SettingsFile();
  return file.empty() ? fs::path() : file.parent_path() / L"Look";
}

void OpenLookFolder() {
  const fs::path folder = LookFolder();
  if (folder.empty()) return;
  std::error_code error;
  fs::create_directories(folder, error);
  const fs::path note = folder / L"READ ME.txt";
  if (!fs::exists(note, error)) {
    std::ofstream(note) << "Your own pictures for SkyLink. PNG or JPG, up to 8192 pixels wide.\n"
                           "They stay on this PC: SkyLink never uploads them or passes them on.\n\n"
                           "play     behind the Play page\n"
                           "host     behind the Host page\n"
                           "join     behind the Join page\n"
                           "other    behind HD textures, Set up and Settings\n"
                           "title    instead of the title on the Play page (a PNG with a see-through background looks best)\n"
                           "stand    instead of the player stand (the same)\n\n"
                           "For example: play.jpg or title.png. Then choose \"Load my pictures\" in SkyLink's settings.\n"
                           "To get SkyLink's own picture back, take yours out and load again.\n";
  }
  ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenPage(Page page) {
  ShellExecuteW(nullptr, L"open", page == Page::kGameGuide ? L"https://github.com/xiouh/SSARecomp#getting-started" : L"https://github.com/xiouh/SkyLink/releases/latest",
                nullptr, nullptr, SW_SHOWNORMAL);
}

fs::path TextureTool() {
  std::error_code error;
  const fs::path tool = HasSource() ? SelfPath().parent_path() / L"build" / L"SkyTextures.exe" : Releases::ToolFile();
  return fs::exists(tool, error) ? tool : fs::path();
}

size_t TexturePackSize() {
  PWSTR folder = nullptr;
  fs::path pack;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &folder))) pack = fs::path(folder) / L"Skylanders" / L"Textures" / L"Spyro's Adventure";
  CoTaskMemFree(folder);
  size_t count = 0;
  std::error_code error;
  for (fs::directory_iterator it(pack, error), end; !error && it != end; it.increment(error)) count += it->path().extension() == L".dds";
  return count;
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
