// One file for the whole stick: SkyLink, the PC port and the player's own disc files carried at the end of
// SkyLinkBundle.exe and laid out beside it the first time it is opened.
//
// The disc files in a bundle are the player's own. A bundle is made on their PC from their own files, for their own
// stick, and is never part of SkyLink: the release workflow builds on a clean runner and uploads only SkyLink.exe,
// SkyTextures.exe and version.txt, and .gitignore keeps game data out of the repository.
//
// At the end of the file, after the stub's own bytes:
//   the files, one after another
//   the index: per file  uint16 name length, the name (UTF-8, '/' between the parts), uint64 size, uint64 offset
//   the trailer: "SKYBUNDL", uint32 version, uint64 files, uint64 index offset, uint64 total bytes
// The trailer is last so it can be found by seeking to the end, whatever the stub's size.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace skylink::bundle {

// Bytes done out of the total. Return false to give up.
using Progress = std::function<bool(uint64_t done, uint64_t total)>;

// A Windows program cannot be larger than 4 GiB: the loader refuses one byte over with "not a valid application for this
// OS platform". Measured, not guessed: 4,292,154,880 bytes loads and 4,296,349,184 does not. A payload that would take a
// program past this goes in a file beside it instead of inside it; the 16 MiB is room to spare under the cliff.
inline constexpr uint64_t kExeLimit = (4ull << 30) - (16ull << 20);

// What is under `folder`, for choosing between the two shapes before writing anything.
uint64_t FolderSize(const std::filesystem::path& folder, uint64_t* files = nullptr);

// Whether this file carries a payload at all: a copy of the stub on its own does not.
bool HasPayload(const std::filesystem::path& file);

// What the payload holds, for the room it is going to want. Both 0 when there is none.
uint64_t PayloadSize(const std::filesystem::path& file, uint64_t* files = nullptr);

// Of that, the bytes `Unpack` would really write: a file already in `into` with the same size is left alone, so a stick
// that has been laid out once wants nothing the next time.
uint64_t Needed(const std::filesystem::path& archive, const std::filesystem::path& into);

// `stub`, then everything under `folder`, into `out`. An empty `stub` leaves the program out, so `out` is the payload on
// its own: that is the shape for a game too big to live inside a program. An empty string, or why it didn't work.
std::string Pack(const std::filesystem::path& folder, const std::filesystem::path& stub, const std::filesystem::path& out,
                 const Progress& progress);

// The payload of `archive` into `into`. An empty string, or why it didn't work.
// `protect` is a file the payload must not be allowed to write over, for the program doing the unpacking when the payload
// sits beside it rather than inside it.
std::string Unpack(const std::filesystem::path& archive, const std::filesystem::path& into, const Progress& progress,
                   const std::filesystem::path& protect = {});

}  // namespace skylink::bundle
