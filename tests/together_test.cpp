// "Both have the game" from end to end on one PC: two launchers, and two stand-ins that read and write the shared memory the
// way the port does. Windows only.
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "coop.h"
#include "games_network_pad_block.h"

using namespace skylink;
namespace game = skylanders;

static int g_failed = 0;
#define CHECK(x) do { if (x) std::printf("  ok    %s\n", #x); else { ++g_failed; std::printf("  FAIL  %s\n", #x); } std::fflush(stdout); } while (0)

template <class F> static bool Wait(F f, int ms) {
  for (int i = 0; i < ms / 5; ++i) { if (f()) return true; Sleep(5); }
  return f();
}

// A game, as together_hook.cpp, network_pad.cpp and network_figures.cpp see the memory.
struct StandIn {
  TogetherBlock* block = nullptr;
  game::NetworkPadBlock* pad = nullptr;
  uint32_t* figure = nullptr;
  TogetherSide mine{};
  template <class T> static T* View(const wchar_t* name) {
    const HANDLE m = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name);
    return m ? static_cast<T*>(MapViewOfFile(m, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0)) : nullptr;
  }
  bool Find(const Together::Names& n) {
    block = View<TogetherBlock>(n.block);
    pad = View<game::NetworkPadBlock>(n.pad);
    figure = View<uint32_t>(n.figure);
    return block && pad && figure && block->magic == kTogetherMagic && figure[0] == 0x534B4E46 && figure[1] == 2;
  }
  void Frame() {
    mine.heartbeat_ms = GetTickCount64();
    auto* s = reinterpret_cast<volatile LONG*>(&block->mine.sequence);
    const LONG w = (*s + 1) | 1;
    InterlockedExchange(s, w);
    mine.sequence = uint32_t(w);
    std::memcpy(&block->mine, &mine, sizeof(mine));
    InterlockedExchange(s, w + 1);
  }
};

static void Drift() {
  const float me[3] = {0, 0, 0};
  const auto moves = [&](TogetherDrift& d, uint64_t from, uint64_t to, float off, float speed) {
    int n = 0;
    for (uint64_t t = from; t < to; t += 16) {
      const float there[3] = {5 + speed * float(t % 1000) / 1000, 0, 0}, here[3] = {there[0] + off, 0, 0};
      n += d.Move(t, there, here, me);
    }
    return n;
  };
  { TogetherDrift d; CHECK(moves(d, 1000, 11000, 1.0f, 6) == 0); }        // running, a little behind: the line's delay
  { TogetherDrift d; CHECK(moves(d, 1000, 1800, 3.0f, 6) == 0); }         // off for a moment only
  { TogetherDrift d; CHECK(moves(d, 1000, 2100, 3.0f, 6) == 1); }
  { TogetherDrift d; CHECK(moves(d, 1000, 1500, 12.0f, 6) == 1); }        // far: sooner
  { TogetherDrift d; CHECK(moves(d, 1000, 2100, 1.0f, 0) == 1); }         // stands still: put right exactly
  { TogetherDrift d; CHECK(moves(d, 1000, 6000, 0.4f, 0) == 0); }
  { TogetherDrift d; const int n = moves(d, 1000, 11000, 12.0f, 6); std::printf("  %d moves in 10 s when it never helps\n", n); CHECK(n >= 3 && n <= 6); }
  { TogetherDrift d; const float there[3] = {40, 0, 0}, here[3] = {1, 0, 0}; int n = 0; for (uint64_t t = 0; t < 5000; t += 16) n += d.Move(t + 1, there, here, me); CHECK(n == 0); }
}

int main() {
  Drift();
  const Together::Names a{L"Local\\TestTogetherA", L"Local\\TestPadA", L"Local\\TestFigureA"}, b{L"Local\\TestTogetherB", L"Local\\TestPadB", L"Local\\TestFigureB"};
  Session host, guest;
  Together at_host(host, &a), at_guest(guest, &b);
  int dropped = 0, count = 0;
  const auto lossy = [&](std::vector<uint8_t>&) { if (++count % 5 == 0) { ++dropped; return false; } return true; };
  host.test_outgoing = guest.test_outgoing = lossy;  // every fifth packet is lost
  host.on_together = [&](const TogetherState& s) { at_host.Start(); at_host.Received(s); };
  host.on_figure = [&](uint32_t n, const uint8_t* f) { at_host.ReceivedFigure(n, f); };
  guest.on_together = [&](const TogetherState& s) { at_guest.Received(s); };
  guest.on_figure = [&](uint32_t n, const uint8_t* f) { at_guest.ReceivedFigure(n, f); };
  host.on_loot = [&](uint32_t from, const TogetherEvent* e, size_t n) { at_host.ReceivedLoot(from, e, n); };
  guest.on_loot = [&](uint32_t from, const TogetherEvent* e, size_t n) { at_guest.ReceivedLoot(from, e, n); };
  const Network local{"", 0};
  CHECK(host.StartHost(local));
  CHECK(Wait([&] { return !host.code().empty(); }, 5000));
  at_guest.Start();
  CHECK(guest.StartGuest(local, host.code()) == CodeError::kNone);
  CHECK(Wait([&] { return !guest.code().empty(); }, 5000));
  bool other;
  CHECK(host.AcceptReply(guest.code(), other) == CodeError::kNone && !other);
  CHECK(Wait([&] { return at_host.status().on && at_guest.status().on; }, 20000));
  CHECK(!at_host.status().my_game && !at_host.status().their_game);

  StandIn x, y;  // the host's game, the friend's game
  CHECK(x.Find(a) && y.Find(b));
  const uint32_t level = 0x9D0BA2B5;
  x.mine.flags = y.mine.flags = kTogetherGame | kTogetherLevel | kTogetherPlaced;
  x.mine.level = level; y.mine.level = level + 1;
  x.mine.x = 1.5f; y.mine.x = -2.25f; y.mine.y = 7; y.mine.z = 3;
  y.mine.buttons = 0x1000 | 0x0010 | 0x0020 | 0x0400; y.mine.lx = 12345;
  x.mine.buttons = 0x4000; x.mine.right_trigger = 200;
  for (size_t i = 0; i < kFigureBytes; ++i) { x.mine.figure[i] = uint8_t(i * 7); y.mine.figure[i] = uint8_t(i * 13 + 1); }
  x.mine.figure_count = 1; y.mine.figure_count = 3;
  const auto run = [&](auto until, int ms) { return Wait([&] { x.Frame(); y.Frame(); return until(); }, ms); };
  CHECK(run([&] { return at_host.status().their_level && at_guest.status().their_level; }, 2000));
  run([] { return false; }, 200);
  CHECK(!at_host.status().same && x.pad->connected == 1 && x.pad->buttons == 0 && x.pad->thumb_lx == 0);  // another level: plugged in, still
  y.mine.level = level;
  CHECK(run([&] { return x.pad->buttons == 0x1000 && x.pad->thumb_lx == 12345; }, 1000));  // without Start, Back and the Xbox button
  CHECK(run([&] { return y.pad->buttons == 0x4000 && y.pad->right_trigger == 200; }, 1000));
  CHECK(x.block->theirs.x == -2.25f && x.block->theirs.z == 3 && x.block->theirs.level == level && TogetherSame(x.mine, x.block->theirs));
  CHECK(run([&] { return x.figure[4] == 1 && y.figure[4] == 1; }, 5000));
  CHECK(!std::memcmp(x.figure + 5, y.mine.figure, kFigureBytes) && !std::memcmp(y.figure + 5, x.mine.figure, kFigureBytes));
  const uint32_t request = x.figure[3];
  run([] { return false; }, 1500);
  CHECK(x.figure[3] == request);  // the same Skylander isn't put on again
  for (auto& f : y.mine.figure) f ^= 0x55;
  ++y.mine.figure_count;
  CHECK(run([&] { return x.figure[3] == request + 1; }, 5000) && !std::memcmp(x.figure + 5, y.mine.figure, kFigureBytes));
  // The loot one game's player took reaches the friend's game, in order, and is taken in only once.
  CHECK(TogetherEventPut(y.mine, level, "Chest_2_") && TogetherEventPut(y.mine, level, "gem_emerald_3_"));
  CHECK(run([&] { return x.block->theirs.event_count == 2; }, 5000));
  CHECK(!std::strcmp(TogetherEventAt(x.block->theirs, 0).name, "Chest_2_"));
  CHECK(TogetherEventAt(x.block->theirs, 1).level == level &&
        !std::strcmp(TogetherEventAt(x.block->theirs, 1).name, "gem_emerald_3_"));
  run([] { return false; }, 700);
  CHECK(x.block->theirs.event_count == 2);  // sent again until the other side has it, but taken in once
  CHECK(y.block->theirs.event_count == 0);  // and only the way it was sent
  char too_long[kTogetherEventName + 8];
  std::memset(too_long, 'a', sizeof(too_long) - 1);
  too_long[sizeof(too_long) - 1] = '\0';
  CHECK(!TogetherEventPut(y.mine, level, too_long) && y.mine.event_count == 2);  // left out, not cut short
  // Past the ring's end only the last ones are still there, and a side that starts afresh is read from its own start.
  TogetherSide ring{};
  for (uint32_t i = 0; i < kTogetherEvents + 5; ++i) TogetherEventPut(ring, level, "Chest_1_");
  CHECK(TogetherEventFrom(ring, 0) == 5 && TogetherEventFrom(ring, 7) == 7);
  CHECK(TogetherEventFrom(ring, ring.event_count) == ring.event_count);
  CHECK(TogetherEventFrom(ring, ring.event_count + 9) == 5);

  y.mine.flags |= kTogetherScene;
  CHECK(run([&] { return x.pad->buttons == 0; }, 1000));  // a cutscene in one game only
  y.mine.flags &= ~uint32_t(kTogetherScene);
  CHECK(run([&] { return x.pad->buttons == 0x1000; }, 1000));
  // The friend's game is closed, the line stays.
  CHECK(Wait([&] { x.Frame(); return !at_host.status().their_game && !game::NetworkPadConnected(*x.pad, GetTickCount64()); }, 3000));
  CHECK(run([&] { return x.pad->buttons == 0x1000; }, 2000));
  guest.Close();
  at_guest.End();
  CHECK(Wait([&] { return host.phase() == Phase::kEnded; }, 3000));
  at_host.End();
  CHECK(x.pad->connected == 0 && x.figure[4] == 0 && x.block->theirs.flags == 0);
  CHECK(dropped > 20);

  // The real launcher objects: a friend with the game in the second place is told no.
  Host h;
  Guest g;
  std::string why;
  CHECK(h.Invite(1, local, why) && Wait([&] { return !h.friend_at(1).code().empty(); }, 5000));
  g.UseOwnGame(true);
  CHECK(g.session.StartGuest(local, h.friend_at(1).code()) == CodeError::kNone && Wait([&] { return !g.session.code().empty(); }, 5000));
  CHECK(h.friend_at(1).AcceptReply(g.session.code(), other) == CodeError::kNone);
  CHECK(Wait([&] { return g.together().refused; }, 20000) && !h.together().on);
  std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
  return g_failed ? 1 : 0;
}
