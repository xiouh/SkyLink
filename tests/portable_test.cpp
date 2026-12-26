// Portable mode's paths: what skylink.ini keeps for the game, and what comes back on a PC that hands the stick another drive
// letter. The pure half of game.cpp; the rest wants a real SkyLink.exe beside a real stick. Windows only.
#include <cstdio>
#include <filesystem>

#include "game.h"

using namespace skylink;
namespace fs = std::filesystem;

static int g_failed = 0;
#define CHECK(x) do { if (x) std::printf("  ok    %s\n", #x); else { ++g_failed; std::printf("  FAIL  %s\n", #x); } std::fflush(stdout); } while (0)

int main() {
  const fs::path stick = L"E:\\SkyLink";
  const fs::path game = fs::path(L"E:\\SkyLink") / L"Game" / L"ssarecompiled.exe";
  const fs::path inside = fs::path(L"Game") / L"ssarecompiled.exe";

  // Not portable: the settings keep the whole path, as they always have.
  CHECK(StoreGamePath({}, game) == game);
  CHECK(ResolveGamePath({}, game) == game);

  // On the stick: kept relative, so no drive letter goes into skylink.ini at all.
  CHECK(StoreGamePath(stick, game) == inside);
  CHECK(ResolveGamePath(stick, inside) == game);

  // The same stick comes up as F: on the next PC, and the game is still found.
  CHECK(ResolveGamePath(L"F:\\SkyLink", StoreGamePath(stick, game)) == fs::path(L"F:\\SkyLink") / L"Game" / L"ssarecompiled.exe");

  // A game elsewhere on the PC stays absolute: no relative path would reach it from the stick.
  const fs::path elsewhere = fs::path(L"C:\\SSARecomp") / L"out" / L"build" / L"win-amd64-release" / L"ssarecompiled.exe";
  CHECK(StoreGamePath(stick, elsewhere) == elsewhere);
  CHECK(ResolveGamePath(stick, elsewhere) == elsewhere);

  // Above the stick's own folder, on its drive: ".." would break the moment the stick is plugged in elsewhere.
  const fs::path above = fs::path(L"E:\\Game") / L"ssarecompiled.exe";
  CHECK(StoreGamePath(stick, above) == above);

  // An absolute path is never resolved against the root, portable or not.
  CHECK(ResolveGamePath(stick, game) == game);

  // Nothing chosen yet.
  CHECK(StoreGamePath(stick, {}).empty());
  CHECK(ResolveGamePath(stick, {}).empty());

  // Where the stick keeps what the game writes. Not portable: empty, and the game keeps its own places.
  CHECK(UserDataFolder().empty() == PortableRoot().empty());
  CHECK(GameUserDataRoot().empty() == PortableRoot().empty());
  if (!PortableRoot().empty()) CHECK(GameUserDataRoot().parent_path() == UserDataFolder());

  std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
  return g_failed ? 1 : 0;
}
