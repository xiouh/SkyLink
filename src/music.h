// The launcher's music. The game's title theme when this PC has it from the player's own disc: the port writes it to
// Documents\Skylanders\Pictures when it runs, or on request. SkyLink never carries it. Otherwise SkyLink's own tune.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <thread>

namespace skylink {

class Music {
 public:
  Music();
  ~Music();
  // `tune`: SkyLink's own, an MP3 in memory that outlives this. `game`: ssarecompiled.exe when it is set up, else empty.
  void Start(const uint8_t* tune, size_t size, const std::filesystem::path& game);
  void SetVolume(float volume, bool muted);  // 0..1
  // Fades out while the game runs or a friend is played with, and back in after. Call it every frame.
  void Update(bool quiet);
  bool theme() const;  // the title theme plays, not the own tune
  bool works() const;  // false without a sound device

 private:
  struct Sound;
  void Play(const std::filesystem::path& file);
  std::unique_ptr<Sound> sound_;
  std::atomic<bool> stop_{false}, exported_{false};
  std::filesystem::path exporting_;
  std::thread worker_;
};

}  // namespace skylink
