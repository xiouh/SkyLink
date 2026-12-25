// New versions from SkyLink's own GitHub releases, for a SkyLink.exe without its source next to it (update.h is for the one
// with). A release holds SkyLink.exe, SkyTextures.exe and version.txt: the version, then "<sha256>  <file>" per file.
#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace skylink {

// "0.10.0" is newer than "0.9.2". False for anything that isn't three numbers.
bool NewerVersion(const std::string& a, const std::string& b);

class Releases {
 public:
  ~Releases();
  // Looks for a newer version in the background, downloads it, checks it and puts it in this exe's place. The one that is
  // running stays as it is until it is started again. Does nothing next to the source.
  void Start();
  // The version waiting for the next start, else empty.
  std::string ready() const;
  // Starts the new version; true: end this one.
  bool Restart();

  // SkyTextures.exe for a copy without the source, fetched when it is first wanted.
  enum class Tool { kNone, kFetching, kReady, kFailed };
  Tool tool() const { return tool_; }
  void FetchTool();
  static std::filesystem::path ToolFile();

 private:
  void Work();
  mutable std::mutex mutex_;
  std::string ready_;
  std::atomic<Tool> tool_{Tool::kNone};
  std::atomic<bool> stop_{false};
  std::thread update_, fetch_;
};

}  // namespace skylink
