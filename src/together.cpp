#include "together.h"

#include <windows.h>

#include <cstddef>
#include <cstring>

namespace skylink {
namespace {

constexpr Together::Names kNames = {kTogetherName, nullptr, L"Local\\SkylandersNetworkFigures"};

// The port's block for a guest's Skylander (skylanders-portal src/portal/network_figures.h, MIT, by TheBiemGamer and tsapZ):
// the layout must stay the same as theirs. What the game writes back into it (gold, level) isn't taken: the friend's own
// game counts for their own Skylander.
struct FigureBlock {
  uint32_t magic, version, sequence, request, present;
  uint8_t figure[1024];
  uint32_t written_sequence;
  uint8_t written[1024];
  uint32_t list_sequence, list_count;
  uint8_t list[256 * 64];
  uint32_t pick_sequence;
  int32_t pick_index;
};
static_assert(sizeof(FigureBlock) == 18472);
constexpr uint32_t kFigureMagic = 0x534B4E46, kFigureVersion = 2;

// Start, Back and the Xbox button open menus. A friend's stay in their own game.
constexpr uint16_t kMenuButtons = 0x0010 | 0x0020 | 0x0400;

void* Share(const wchar_t* name, size_t size, void*& mapping) {
  mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, DWORD(size), name);
  void* view = mapping ? MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, size) : nullptr;
  if (!view && mapping) { CloseHandle(mapping); mapping = nullptr; }
  return view;
}

// The writer's half of a sequence: odd while `write` runs.
template <class F> void Guarded(uint32_t& at, F write) {
  auto* sequence = reinterpret_cast<volatile LONG*>(&at);
  const LONG writing = LONG((uint32_t(*sequence) + 1) | 1);
  InterlockedExchange(sequence, writing);
  write(uint32_t(writing));
  InterlockedExchange(sequence, LONG(uint32_t(writing) + 1));
}

}  // namespace

Together::Together(Session& session, const Names* names) : session_(session), names_(names ? *names : kNames) {}

Together::~Together() {
  End();
  stop_ = true;
  if (worker_.joinable()) worker_.join();
  if (block_) UnmapViewOfFile(block_);
  if (figure_block_) UnmapViewOfFile(figure_block_);
  if (mapping_) CloseHandle(mapping_);
  if (figure_mapping_) CloseHandle(figure_mapping_);
}

bool Together::Open() {
  if (!block_) {
    block_ = static_cast<TogetherBlock*>(Share(names_.block, sizeof(TogetherBlock), mapping_));
    if (!block_) return false;
    block_->version = kTogetherVersion;
    MemoryBarrier();
    block_->magic = kTogetherMagic;
  }
  if (!figure_block_) figure_block_ = static_cast<uint8_t*>(Share(names_.figure, sizeof(FigureBlock), figure_mapping_));
  return figure_block_ && pad_.Open(0, names_.pad);
}

void Together::Start() {
  std::lock_guard lock(mutex_);
  if (on_ || !Open()) return;
  auto* figure = reinterpret_cast<FigureBlock*>(figure_block_);
  if (figure->magic != kFigureMagic) {
    Guarded(figure->sequence, [&](uint32_t) { figure->present = 0; });
    figure->pick_index = -1;
    figure->version = kFigureVersion;
    MemoryBarrier();
    figure->magic = kFigureMagic;
  }
  on_ = true;
  if (!worker_.joinable()) worker_ = std::thread([this] { Run(); });
}

void Together::End() {
  std::lock_guard lock(mutex_);
  if (!on_.exchange(false)) return;
  pad_.Disconnect();
  if (theirs_.figure_count) PutFigure(false);
  theirs_ = {};
  WriteTheirs();
  heard_ = refused_ = false;
  have_mine_ = have_loot_ = their_next_ = 0;
}

bool Together::ReadMine(TogetherSide& out) const {
  if (!block_) return false;
  auto* sequence = reinterpret_cast<volatile LONG*>(&block_->mine.sequence);
  for (int tries = 0; tries < 4; ++tries) {
    const LONG before = *sequence;
    MemoryBarrier();
    std::memcpy(&out, &block_->mine, sizeof(out));
    MemoryBarrier();
    if (!(before & 1) && before == *sequence) return TogetherFresh(out, GetTickCount64());
  }
  return false;
}

void Together::WriteTheirs() {
  if (!block_) return;
  Guarded(block_->theirs.sequence, [&](uint32_t writing) {
    theirs_.sequence = writing;
    std::memcpy(&block_->theirs, &theirs_, sizeof(theirs_));
  });
}

void Together::PutFigure(bool present) {
  auto* block = reinterpret_cast<FigureBlock*>(figure_block_);
  if (!block) return;
  Guarded(block->sequence, [&](uint32_t) {
    ++block->request;
    block->present = present ? 1 : 0;
    if (present) std::memcpy(block->figure, theirs_.figure, sizeof(block->figure));
  });
}

void Together::Received(const TogetherState& s) {
  std::lock_guard lock(mutex_);
  if (!on_) return;
  heard_ = true;
  refused_ = (s.flags & kTogetherSeat) != 0;
  if (refused_) return;
  have_mine_ = s.have_figure;
  have_loot_ = s.have_loot;
  theirs_.flags = s.flags;
  theirs_.heartbeat_ms = GetTickCount64();
  theirs_.level = s.level;
  theirs_.x = s.x, theirs_.y = s.y, theirs_.z = s.z;
  theirs_.buttons = uint16_t(s.pad.buttons & ~kMenuButtons);
  theirs_.left_trigger = s.pad.left_trigger, theirs_.right_trigger = s.pad.right_trigger;
  theirs_.lx = s.pad.lx, theirs_.ly = s.pad.ly, theirs_.rx = s.pad.rx, theirs_.ry = s.pad.ry;
  WriteTheirs();
  // The pad stays plugged in, but does something only while it means the same in both games.
  TogetherSide mine;
  PadState pad;
  if (ReadMine(mine) && TogetherSame(mine, theirs_) && (s.flags & kTogetherPlaced)) {
    pad = s.pad;
    pad.buttons = theirs_.buttons;
  }
  if (s.flags & kTogetherGame) pad_.Write(pad);
  else pad_.Disconnect();
}

void Together::ReceivedLoot(uint32_t from, const TogetherEvent* events, size_t count) {
  std::lock_guard lock(mutex_);
  if (!on_ || refused_) return;
  bool any = false;
  for (size_t at = 0; at < count; ++at) {
    const uint32_t which = from + uint32_t(at);
    if (which < their_next_) continue;  // this side has it already; it was sent again because of a lost packet
    if (TogetherEventPut(theirs_, events[at].level, events[at].name)) any = true;
    their_next_ = which + 1;  // a gap means those pieces are gone for good: better on than stuck
  }
  if (any) WriteTheirs();
}

void Together::ReceivedFigure(uint32_t count, const uint8_t* figure) {
  std::lock_guard lock(mutex_);
  if (!on_ || refused_ || count == 0 || count == theirs_.figure_count) return;
  theirs_.figure_count = count;
  std::memcpy(theirs_.figure, figure, sizeof(theirs_.figure));
  PutFigure(true);
}

void Together::Run() {
  PadState last;
  uint64_t sent = 0, figure_sent = 0, loot_sent = 0;
  while (!stop_) {
    Sleep(4);
    if (!on_ || session_.phase() != Phase::kConnected) continue;
    TogetherSide mine;
    if (!ReadMine(mine)) mine = {};
    TogetherState s;
    uint32_t they_have, they_have_loot;
    {
      std::lock_guard lock(mutex_);
      if (refused_) continue;
      s.have_figure = theirs_.figure_count;
      s.have_loot = their_next_;
      they_have = have_mine_;
      they_have_loot = have_loot_;
    }
    s.flags = mine.flags;
    s.level = mine.level;
    s.x = mine.x, s.y = mine.y, s.z = mine.z;
    s.pad = {mine.buttons, mine.left_trigger, mine.right_trigger, mine.lx, mine.ly, mine.rx, mine.ry};
    s.figure_count = mine.figure_count;
    s.loot_count = mine.event_count;
    const uint64_t now = GetTickCount64();
    if (s.pad != last || now - sent >= 16) {
      session_.SendTogether(s);
      last = s.pad;
      sent = now;
    }
    // Until they say they have it: a packet may be lost.
    if (mine.figure_count && mine.figure_count != they_have && now - figure_sent >= 500) {
      session_.SendFigure(mine.figure_count, mine.figure);
      figure_sent = now;
    }
    // The loot this game's player took, the same way: again and again until the friend says they have it.
    if (mine.event_count > they_have_loot && now - loot_sent >= 300) {
      const uint32_t from = TogetherEventFrom(mine, they_have_loot);
      TogetherEvent events[kLootAtOnce] = {};
      size_t count = 0;
      for (uint32_t n = from; n != mine.event_count && count < kLootAtOnce; ++n, ++count) {
        events[count] = TogetherEventAt(mine, n);
      }
      session_.SendLoot(from, events, count);
      loot_sent = now;
    }
  }
}

TogetherStatus Together::status() const {
  TogetherStatus s;
  std::lock_guard lock(mutex_);
  TogetherSide mine;
  s.on = on_ && heard_;
  s.refused = refused_;
  s.my_game = on_ && ReadMine(mine);
  s.their_game = on_ && TogetherFresh(theirs_, GetTickCount64());
  s.my_level = s.my_game && (mine.flags & kTogetherLevel);
  s.their_level = s.their_game && (theirs_.flags & kTogetherLevel);
  s.same = s.my_level && s.their_level && mine.level == theirs_.level;
  s.friend_here = s.my_game && (mine.flags & kTogetherOther);
  s.my_figure = s.my_game && mine.figure_count;
  s.their_figure = theirs_.figure_count != 0;
  s.moves = block_ ? block_->moves : 0;
  return s;
}

}  // namespace skylink
