// Two games as one session ("Both have the game"): what SkyLink and the port tell each other through shared memory, and the
// rule for when the friend's Skylander is set right. Plain C++, no Windows and no game in it, so it is unit-tested.
//
// The same file is in the port (SSARecomp src/hooks/together_block.h) and in SkyLink (src/together_block.h): keep them equal.
// Copyright (c) 2026 prodbyxiouh. MIT License.
//
// Each PC runs its own game. On each of them the PC's own player is player 1 and the friend is player 2, so nobody waits for
// the other's PC. The two games aren't in lockstep: enemies and loot are each game's own. Only the friend's controller, place
// and Skylander travel.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace skylink {

inline constexpr const wchar_t* kTogetherName = L"Local\\SkyLinkTogether";
inline constexpr uint32_t kTogetherMagic = 0x544C4B53;  // "SKLT"
inline constexpr uint32_t kTogetherVersion = 2;
inline constexpr uint32_t kTogetherFigure = 1024;
inline constexpr uint32_t kTogetherEventName = 56;  // the longest loot name on the disc is 49 characters
inline constexpr uint32_t kTogetherEvents = 32;     // how many of this side's last events are there to be read

enum TogetherFlags : uint32_t {
  kTogetherGame = 1,    // a game with this part in it runs
  kTogetherLevel = 2,   // in a level or the hub
  kTogetherScene = 4,   // in a cutscene
  kTogetherHeld = 8,    // the portal screen, a cannon, a ride, an arena: nobody is moved
  kTogetherPlaced = 16,  // player 1 stands somewhere: x, y, z count
  kTogetherOther = 32,  // the friend's Skylander is in this game as player 2
  kTogetherSeat = 64,   // SkyLink only: the friend isn't in the first place, which alone can do this
};

// Something a game's own world lost that the friend's should lose too: a piece of loot one of them took. Each game finds
// it again by the name the level's own data gives it, which is the same name in both games.
struct TogetherEvent {
  uint32_t level;                 // the game's hash of the level's name: the same name in another level is another thing
  char name[kTogetherEventName];  // NUL-terminated
};

// One player as their own game has them. `sequence` is odd while it is being written.
struct TogetherSide {
  uint32_t sequence;
  uint32_t flags;
  uint64_t heartbeat_ms;  // GetTickCount64; older than a second: gone
  uint32_t level;         // the game's hash of the level's name
  float x, y, z;
  uint16_t buttons;       // XINPUT_GAMEPAD's fields
  uint8_t left_trigger, right_trigger;
  int16_t lx, ly, rx, ry;
  uint32_t figure_count;  // counts up when `figure` is another Skylander; 0: none yet
  uint8_t figure[kTogetherFigure];
  uint32_t event_count;                   // how many events this side has had in all; a reader keeps its own count
  TogetherEvent events[kTogetherEvents];  // event n is at n % kTogetherEvents, so only the last ones are still there
};

struct TogetherBlock {
  uint32_t magic;
  uint32_t version;
  TogetherSide mine;    // written by the game
  TogetherSide theirs;  // written by SkyLink
  uint32_t moves;       // written by the game: how often the friend's Skylander was set right
  float apart;          // and how far it is from where the friend has it now; below 0: not known
};
static_assert(sizeof(TogetherEvent) == 60 && sizeof(TogetherSide) == 3000 && sizeof(TogetherBlock) == 6016);

// Puts one event in. A name that doesn't fit is left out, and says so, rather than being cut short into another name.
inline bool TogetherEventPut(TogetherSide& side, uint32_t level, const char* name) {
  const size_t length = name ? std::strlen(name) : 0;
  if (length == 0 || length >= kTogetherEventName) return false;
  TogetherEvent& event = side.events[side.event_count % kTogetherEvents];
  event.level = level;
  std::memset(event.name, 0, sizeof(event.name));
  std::memcpy(event.name, name, length);
  ++side.event_count;
  return true;
}

// The first event a reader that has seen `seen` of them can still read: what came before has been written over, and a
// side that started afresh (fewer than the reader has seen) is read from its own start.
inline uint32_t TogetherEventFrom(const TogetherSide& side, uint32_t seen) {
  if (seen > side.event_count) return side.event_count > kTogetherEvents ? side.event_count - kTogetherEvents : 0;
  return side.event_count - seen > kTogetherEvents ? side.event_count - kTogetherEvents : seen;
}

inline const TogetherEvent& TogetherEventAt(const TogetherSide& side, uint32_t n) {
  return side.events[n % kTogetherEvents];
}

inline bool TogetherFresh(const TogetherSide& s, uint64_t now_ms) {
  return (s.flags & kTogetherGame) && (s.heartbeat_ms >= now_ms || now_ms - s.heartbeat_ms < 1000);
}

// Both in the same level and either both in a cutscene or neither: only then do the friend's buttons mean the same here.
inline bool TogetherSame(const TogetherSide& a, const TogetherSide& b) {
  constexpr uint32_t both = kTogetherGame | kTogetherLevel;
  return (a.flags & both) == both && (b.flags & both) == both && a.level == b.level && a.level != 0 &&
         (a.flags & kTogetherScene) == (b.flags & kTogetherScene);
}

// When the friend's Skylander is moved to where the friend has it. The controller alone keeps it close; what adds up is put
// right once it is off for a while, sooner the further. A friend who stands still is put right exactly.
class TogetherDrift {
 public:
  // Every frame. `there`: the friend's own place, `here`: their Skylander's in this game, `me`: this PC's player.
  bool Move(uint64_t now_ms, const float (&there)[3], const float (&here)[3], const float (&me)[3]) {
    apart = Distance(there, here);
    if (!known_ || Distance(there, rest_) > 0.05f) {
      for (int i = 0; i < 3; ++i) rest_[i] = there[i];
      rest_ms_ = now_ms;
      known_ = true;
    }
    const bool still = now_ms - rest_ms_ > 300;
    Since(far_ms_, apart > 8, now_ms);
    Since(off_ms_, apart > 2, now_ms);
    Since(near_ms_, still && apart > 0.6f, now_ms);
    if (now_ms < wait_ms_) return false;
    // The game keeps two players together itself: one far from player 1 would only be pulled back, again and again.
    if (Distance(there, me) > 25) return false;
    if (!Due(far_ms_, 400, now_ms) && !Due(off_ms_, 900, now_ms) && !Due(near_ms_, 500, now_ms)) return false;
    far_ms_ = off_ms_ = near_ms_ = 0;
    // Three in a row didn't help: something here holds them, so leave them be for a while.
    row_ = now_ms - last_ms_ < 3000 ? row_ + 1 : 1;
    last_ms_ = now_ms;
    wait_ms_ = now_ms + (row_ >= 3 ? 6000 : 700);
    if (row_ >= 3) row_ = 0;
    return true;
  }
  void Reset() { *this = TogetherDrift(); }
  float apart = -1;

 private:
  static float Distance(const float (&a)[3], const float (&b)[3]) {
    float sum = 0;
    for (int i = 0; i < 3; ++i) sum += (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt(sum);
  }
  static void Since(uint64_t& since, bool on, uint64_t now) { since = !on ? 0 : since ? since : now; }
  static bool Due(uint64_t since, uint64_t after, uint64_t now) { return since && now - since >= after; }
  bool known_ = false;
  float rest_[3] = {};
  uint64_t rest_ms_ = 0, far_ms_ = 0, off_ms_ = 0, near_ms_ = 0, wait_ms_ = 0, last_ms_ = 0;
  int row_ = 0;
};

}  // namespace skylink
