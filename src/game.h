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

// SkyLink runs portably when a skylink.ini sits next to SkyLink.exe: the settings, the game and the saves all travel with it,
// so one USB stick works on any PC whatever drive letter it gets. Empty when the settings live in LocalAppData instead.
std::filesystem::path PortableRoot();
// Portable: <root>\UserData, the folder the port treats as its shared base, so saves, figures, pictures and texture packs go
// on the stick instead of this PC's Documents. Empty when SkyLink isn't portable and the port keeps its own places.
std::filesystem::path UserDataFolder();
// The game itself, carried beside SkyLink.exe as SkyLink.dat by tools/make-portable.ps1 -OneFile, so that the launcher is
// the only thing to open. Empty when there is none, which is every ordinary copy of SkyLink.
std::filesystem::path GameData();

// What the port is given as --user_data_root: UserDataFolder() / "Spyro's Adventure", the name that makes the port put the
// shared folders beside it. Empty when SkyLink isn't portable.
std::filesystem::path GameUserDataRoot();
// The game path as skylink.ini keeps it, and back. A game under `root` is stored relative to it, so a new drive letter
// doesn't break the stick; anything else stays absolute. An empty `root` means not portable: both leave the path alone.
std::filesystem::path ResolveGamePath(const std::filesystem::path& root, const std::filesystem::path& stored);
std::filesystem::path StoreGamePath(const std::filesystem::path& root, const std::filesystem::path& game);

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
// Where the HD texture pack goes: on the stick when portable, else Documents\\Skylanders\\Textures. The port reads that same
// folder (its SharedBase\Textures\<game>), so the two always agree.
std::filesystem::path TexturePackFolder();
// How many textures that pack has.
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
