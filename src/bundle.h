// The game in one file beside SkyLink.exe: SkyLink.dat, holding the PC port and the player's own disc files, which the
// launcher lays out next to itself the first time it is opened (main.cpp, StartUnpack). So the stick holds the launcher
// and its data, and the launcher is the only thing to open.
//
// Why a data file and not a program with the game inside it: a Windows program cannot be larger than 4 GiB. The loader
// refuses one byte over, with "not a valid application for this OS platform" -- measured, 4,292,154,880 bytes loads and
// 4,296,349,184 does not. A disc is about 7.45 GB, and even leaving out every cutscene in movies\ it is 4.30 GB, so there
// is no version of it that fits inside a program.
//
// The disc files in a bundle are the player's own. A bundle is made on their PC from their own files, for their own
// stick, and is never part of SkyLink: the release workflow builds on a clean runner and uploads only SkyLink.exe,
// SkyTextures.exe and version.txt, and .gitignore keeps game data out of the repository.
//
// In the file:
//   the files, one after another
//   the index: per file  uint16 name length, the name (UTF-8, '/' between the parts), uint64 size, uint64 offset
//   the trailer: "SKYBUNDL", uint32 version, uint64 files, uint64 index offset, uint64 total bytes
// The trailer is last so it can be found by seeking back from the end, whatever is in front of it.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace skylink::bundle {

// Bytes done out of the total. Return false to give up.
using Progress = std::function<bool(uint64_t done, uint64_t total)>;

// What is under `folder`, for the room it is going to want.
uint64_t FolderSize(const std::filesystem::path& folder, uint64_t* files = nullptr);

// Whether this file carries a payload at all: a copy of the stub on its own does not.
bool HasPayload(const std::filesystem::path& file);

// What the payload holds, for the room it is going to want. Both 0 when there is none.
uint64_t PayloadSize(const std::filesystem::path& file, uint64_t* files = nullptr);

// Of that, the bytes `Unpack` would really write: a file already in `into` with the same size is left alone, so a stick
// that has been laid out once wants nothing the next time.
uint64_t Needed(const std::filesystem::path& archive, const std::filesystem::path& into);

// Everything under `folder` into `out`. An empty string, or why it didn't work.
std::string Pack(const std::filesystem::path& folder, const std::filesystem::path& out, const Progress& progress);

// The payload of `archive` into `into`. An empty string, or why it didn't work.
// `protect` is a file the payload must not be allowed to write over, for the program doing the unpacking when the payload
// sits beside it rather than inside it.
std::string Unpack(const std::filesystem::path& archive, const std::filesystem::path& into, const Progress& progress,
                   const std::filesystem::path& protect = {});

}  // namespace skylink::bundle
