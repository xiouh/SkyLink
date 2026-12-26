// Finding and starting the game, and the launcher's settings file.
#pragma once

#include <filesystem>
#include <string>

namespace skylink {

struct Settings {
  std::filesystem::path game;  // ssarecompiled.exe
  bool find_internet_address = true;
  float music_volume = 0.6f;
  bool music_muted = false;
  bool own_game = false;  // joining: play in this PC's own game
  bool welcomed = false;  // the first-time screen was answered
  static Settings Load();
  void Save() const;
};

// The folder the game has to start in: the nearest one above the exe with rom\default.xex. Empty when there is none.
std::filesystem::path GameFolder(const std::filesystem::path& exe);

// How far a host's own copy of the game is set up.
enum class Setup {
  kNoGame,     // ssarecompiled.exe isn't chosen
  kNoDisc,     // no rom folder with default.xex
  kOtherDisc,  // another default.xex than the port's disc; some pressings work anyway, the game itself decides
  kReady,
};
Setup CheckSetup(const std::filesystem::path& game);
// Where the player's own pictures for the launcher go (main.cpp kOwnNames). Only on this PC: never part of SkyLink.
std::filesystem::path LookFolder();
// Makes the folder, with a note on the names, and opens it.
void OpenLookFolder();

// Opens one of SkyLink's own pages in the browser.
enum class Page { kGameGuide, kReleases };
void OpenPage(Page page);

// SkyTextures.exe: built next to this launcher's source, or downloaded (release.h). Empty when it isn't there.
std::filesystem::path TextureTool();
// How many textures the pack in Documents\\Skylanders\\Textures has.
size_t TexturePackSize();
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
