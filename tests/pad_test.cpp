// A friend's controller all the way: a guest session -> a host session -> the shared memory -> read the way the game reads it,
// with the game's own header. Windows only.
#include <windows.h>

#include <cstddef>
#include <cstdio>
#include <cstring>

#include "coop.h"
#include "games_network_pad_block.h"

using namespace skylink;
namespace game = skylanders;

static_assert(sizeof(PadBlock) == sizeof(game::NetworkPadBlock) && kFriendSlots == game::kNetworkPadSlots);
static_assert(offsetof(PadBlock, heartbeat_ms) == offsetof(game::NetworkPadBlock, heartbeat_ms));
static_assert(offsetof(PadBlock, buttons) == offsetof(game::NetworkPadBlock, buttons));
static_assert(offsetof(PadBlock, ry) == offsetof(game::NetworkPadBlock, thumb_ry));
static_assert(offsetof(PadBlock, rumble_sequence) == offsetof(game::NetworkPadBlock, rumble_sequence));

static int g_failed = 0;
#define CHECK(x) do { if (x) std::printf("  ok    %s\n", #x); else { ++g_failed; std::printf("  FAIL  %s\n", #x); } std::fflush(stdout); } while (0)

template <class F> static bool Wait(F f, int ms) {
  for (int i = 0; i < ms / 5; ++i) { if (f()) return true; Sleep(5); }
  return f();
}

int main() {
  Host host;
  Session guest;
  Rumble felt;
  guest.on_rumble = [&](const Rumble& r) { felt = r; };
  Network local{"", 0};
  std::string why;
  CHECK(host.Invite(1, local, why));
  CHECK(Wait([&] { return !host.friend_at(1).code().empty(); }, 5000));
  CHECK(guest.StartGuest(local, host.friend_at(1).code()) == CodeError::kNone);
  CHECK(Wait([&] { return !guest.code().empty(); }, 5000));
  bool other;
  CHECK(host.friend_at(1).AcceptReply(guest.code(), other) == CodeError::kNone && !other);
  CHECK(Wait([&] { return guest.phase() == Phase::kConnected && host.connected() == 1; }, 20000));

  // The game's side.
  HANDLE mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, game::kNetworkPadBlockNames[1]);
  CHECK(mapping != nullptr);
  auto* view = static_cast<game::NetworkPadBlock*>(MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(game::NetworkPadBlock)));
  const auto read = [&](game::NetworkPadBlock& out) {
    const uint32_t before = *reinterpret_cast<volatile uint32_t*>(&view->sequence);
    MemoryBarrier();
    std::memcpy(&out, view, sizeof(out));
    MemoryBarrier();
    return !(before & 1) && before == *reinterpret_cast<volatile uint32_t*>(&view->sequence);
  };
  game::NetworkPadBlock b{};
  int torn = 0, seen = 0;
  bool matched = true;
  for (int i = 1; i <= 400; ++i) {
    PadState pad;
    pad.buttons = uint16_t(i);
    pad.lx = pad.ly = pad.rx = pad.ry = int16_t(i);
    guest.SendPad(pad);
    for (int k = 0; k < 20; ++k) {
      if (!read(b)) { ++torn; continue; }
      if (b.connected) { ++seen; matched = matched && b.buttons == uint16_t(b.thumb_lx) && b.thumb_lx == b.thumb_ry; }
    }
    Sleep(1);
  }
  std::printf("  %d clean copies, %d taken in the middle of a write and refused\n", seen, torn);
  CHECK(seen > 1000 && matched);
  CHECK(Wait([&] { return read(b) && b.buttons == 400 && game::NetworkPadConnected(b, GetTickCount64()); }, 1000));
  view->rumble_left = 1234; view->rumble_right = 99;
  CHECK(Wait([&] { return felt.left == 1234 && felt.right == 99; }, 1000));
  Sleep(400);  // the friend's line is quiet
  CHECK(read(b) && game::NetworkPadConnected(b, GetTickCount64()) && game::NetworkPadQuiet(b, GetTickCount64()));
  guest.Close();
  CHECK(Wait([&] { return read(b) && !game::NetworkPadConnected(b, GetTickCount64()) && b.buttons == 0; }, 2000));
  // A new friend in the same place, while the game still has the old block open.
  CHECK(host.Invite(1, local, why));
  std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
  return g_failed ? 1 : 0;
}
