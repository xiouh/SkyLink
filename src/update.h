// Keeps SkyLink.exe in step with its source on the PC it is built on. A friend's copy, with no source next to it, does nothing.
#pragma once

#include <filesystem>

namespace skylink {

// The freshly built build\\SkyLink.exe (build.bat runs it with --install): puts itself in the project folder in place of the
// old one and notes which source it came from. False: the old one is still there and unchanged.
bool Install();
// At the start: when the source changed, builds it and starts the new SkyLink.exe. True: that one runs now, end this one.
bool UpdateFromSource();

std::filesystem::path SelfPath();
// Whether SkyLink's source is next to this exe.
bool HasSource();
// Puts `incoming` in `exe`'s place, also while exe runs: two renames, undone when the second fails. `incoming` is gone after.
bool Replace(const std::filesystem::path& exe, const std::filesystem::path& incoming);
// The file Replace moved out of the way, once it isn't running any more.
void RemoveOld();

}  // namespace skylink
