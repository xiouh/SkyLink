// Finding and starting the game, and the launcher's settings file.
#pragma once

#include <filesystem>
#include <string>

namespace skylink {

struct Settings {
  std::filesystem::path game;  // ssarecompiled.exe
  bool find_internet_address = true;
  static Settings Load();
  void Save() const;
};

// The folder the game has to start in: the nearest one above the exe with rom\default.xex. Empty when there is none.
std::filesystem::path GameFolder(const std::filesystem::path& exe);

// SkyTextures.exe: built next to this launcher's source, or downloaded (release.h). Empty when it isn't there.
std::filesystem::path TextureTool();
// Opens it for this game's disc files. An empty string, or why not.
std::string StartTextureTool(const std::filesystem::path& game);

class Game {
 public:
  ~Game();
  // An empty string, or why it didn't start.
  std::string Start(const std::filesystem::path& exe);
  bool Running();

 private:
  void* process_ = nullptr;
};

}  // namespace skylink
