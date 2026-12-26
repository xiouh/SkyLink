// "Both have the game": carries one player between their own game and the friend's connection (together_block.h says how
// the two games share it). The same on both PCs. Needs the port with together_hook.cpp in it (SSARecomp, prodbyxiouh edition).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>

#include "pad_block.h"
#include "session.h"
#include "together_block.h"

namespace skylink {

struct TogetherStatus {
  bool on = false;          // both launchers do this
  bool refused = false;     // the host has this friend in another place than the first
  bool my_game = false, their_game = false;    // runs, with the part for this in it
  bool my_level = false, their_level = false;  // in a level
  bool same = false;        // the same level: the friend can move
  bool friend_here = false;  // the friend's Skylander is in this PC's game
  bool my_figure = false, their_figure = false;
  uint32_t moves = 0;
};

class Together {
 public:
  // `names`: tests only, other names for the three pieces of shared memory.
  struct Names { const wchar_t* block; const wchar_t* pad; const wchar_t* figure; };
  explicit Together(Session& session, const Names* names = nullptr);
  ~Together();
  Together(const Together&) = delete;
  Together& operator=(const Together&) = delete;

  // This PC wants it (the friend's choice), or the other side asked for it (the host).
  void Start();
  bool on() const { return on_; }
  void End();
  // From the session, on its network thread.
  void Received(const TogetherState& state);
  void ReceivedFigure(uint32_t count, const uint8_t* figure);
  // Loot the friend's player took, their `from`-th event on: this game takes the same pieces away.
  void ReceivedLoot(uint32_t from, const TogetherEvent* events, size_t count);
  TogetherStatus status() const;

 private:
  bool Open();
  bool ReadMine(TogetherSide& out) const;
  void Run();
  void WriteTheirs();              // mutex_ held
  void PutFigure(bool present);    // mutex_ held

  Session& session_;
  Names names_;
  mutable std::mutex mutex_;
  std::atomic<bool> on_{false}, stop_{false};
  PadSlot pad_;
  void *mapping_ = nullptr, *figure_mapping_ = nullptr;
  TogetherBlock* block_ = nullptr;
  uint8_t* figure_block_ = nullptr;
  TogetherSide theirs_{};
  bool heard_ = false, refused_ = false;
  uint32_t have_mine_ = 0;  // the figure count the friend says they have of ours
  uint32_t have_loot_ = 0;  // how much of this game's lost loot the friend says they have
  uint32_t their_next_ = 0;  // the friend's next piece of loot this side is waiting for
  std::thread worker_;
};

}  // namespace skylink
