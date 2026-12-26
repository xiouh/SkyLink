// New versions from SkyLink's own GitHub releases, for a SkyLink.exe without its source next to it (update.h is for the one
// with). A release holds SkyLink.exe, SkyTextures.exe and version.txt: the version, then "<sha256>  <file>" per file.
#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace skylink {

// "0.10.0" is newer than "0.9.2". False for anything that isn't three numbers.
bool NewerVersion(const std::string& a, const std::string& b);

std::string Sha256(const std::vector<uint8_t>& data);  // in hex, empty when Windows can't

class Releases {
 public:
  ~Releases();
  // Looks for a newer version in the background, downloads it, checks it and puts it in this exe's place. The one that is
  // running stays as it is until it is started again. Does nothing next to the source.
  void Start();
  // The version waiting for the next start, else empty.
  std::string ready() const;
  // Exactly this version instead, asked for because a friend has it; ready() says when it is there. Only a newer one.
  enum class Wanted { kNone, kFetching, kReady, kFailed };
  void Want(const std::string& version);
  Wanted wanted() const { return wanted_; }
  // Starts the new version; true: end this one.
  bool Restart();

  // SkyTextures.exe for a copy without the source, fetched when it is first wanted.
  enum class Tool { kNone, kFetching, kReady, kFailed };
  Tool tool() const { return tool_; }
  void FetchTool();
  static std::filesystem::path ToolFile();

 private:
  void Work();
  bool Take(const std::string& version);  // a release's SkyLink.exe into this one's place
  mutable std::mutex mutex_;
  std::mutex taking_;  // one exe swap at a time
  std::string ready_;
  std::atomic<Wanted> wanted_{Wanted::kNone};
  std::atomic<Tool> tool_{Tool::kNone};
  std::atomic<bool> stop_{false};
  std::thread update_, fetch_, want_;
};

}  // namespace skylink
