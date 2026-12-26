// How a friend's controller gets into the game. The recompiled games (skylanders-portal, src/portal/network_pad_block.h,
// MIT, by TheBiemGamer and tsapZ) look for a small block of shared memory per guest and read it as one more controller:
// slot 0 plays as player 2, slots 1 and 2 as players 3 and 4. This is the writing side; the layout must stay the same as theirs.
#pragma once

#include <cstdint>

#include "wire.h"

namespace skylink {

inline constexpr int kFriendSlots = 3;

struct PadBlock {
  uint32_t magic;
  uint32_t version;
  uint32_t sequence;      // odd while being written
  uint32_t connected;
  uint64_t heartbeat_ms;  // GetTickCount64; the game lets go of everything after 250 ms without one, and unplugs after 1 s
  uint16_t buttons;
  uint8_t left_trigger;
  uint8_t right_trigger;
  int16_t lx, ly, rx, ry;
  uint16_t rumble_left;   // written by the game
  uint16_t rumble_right;
  uint32_t rumble_sequence;
};
static_assert(sizeof(PadBlock) == 48);

class PadSlot {
 public:
  PadSlot() = default;
  ~PadSlot();
  PadSlot(const PadSlot&) = delete;
  PadSlot& operator=(const PadSlot&) = delete;

  // Keeps the block until the launcher ends: the game opens it once and never looks for a new one.
  // `name`: tests only.
  bool Open(int slot, const wchar_t* name = nullptr);
  // Another program (Core of Light's Play together) feeds this slot right now.
  bool TakenByOther() const;
  void Write(const PadState& pad);
  void Disconnect();
  Rumble ReadRumble() const;

 private:
  void Store(const PadState& pad, bool connected);
  void* mapping_ = nullptr;
  PadBlock* block_ = nullptr;
};

}  // namespace skylink
