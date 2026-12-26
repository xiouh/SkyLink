#include "pad_block.h"

#include <windows.h>

namespace skylink {
namespace {
constexpr uint32_t kMagic = 0x534B4E50;  // "SKNP"
constexpr uint32_t kVersion = 1;
constexpr const wchar_t* kNames[kFriendSlots] = {L"Local\\SkylandersNetworkPad", L"Local\\SkylandersNetworkPad2",
                                                 L"Local\\SkylandersNetworkPad3"};
}  // namespace

bool PadSlot::Open(int slot, const wchar_t* name) {
  if (block_) return true;
  if (slot < 0 || slot >= kFriendSlots) return false;
  mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(PadBlock), name ? name : kNames[slot]);
  if (!mapping_) return false;
  block_ = static_cast<PadBlock*>(MapViewOfFile(mapping_, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(PadBlock)));
  if (!block_) {
    CloseHandle(mapping_);
    mapping_ = nullptr;
  }
  return block_ != nullptr;
}

PadSlot::~PadSlot() {
  Disconnect();
  if (block_) UnmapViewOfFile(block_);
  if (mapping_) CloseHandle(mapping_);
}

bool PadSlot::TakenByOther() const {
  return block_ && block_->magic == kMagic && block_->connected == 1 && GetTickCount64() - block_->heartbeat_ms < 1000;
}

void PadSlot::Store(const PadState& pad, bool connected) {
  if (!block_) return;
  auto* sequence = reinterpret_cast<volatile LONG*>(&block_->sequence);
  // Odd from here on, also when a killed writer left it odd. Interlocked: a full memory barrier.
  const LONG writing = LONG((uint32_t(*sequence) + 1) | 1);
  InterlockedExchange(sequence, writing);
  block_->magic = kMagic;
  block_->version = kVersion;
  block_->connected = connected ? 1 : 0;
  block_->heartbeat_ms = GetTickCount64();
  block_->buttons = pad.buttons;
  block_->left_trigger = pad.left_trigger;
  block_->right_trigger = pad.right_trigger;
  block_->lx = pad.lx;
  block_->ly = pad.ly;
  block_->rx = pad.rx;
  block_->ry = pad.ry;
  InterlockedExchange(sequence, LONG(uint32_t(writing) + 1));
}

void PadSlot::Write(const PadState& pad) { Store(pad, true); }

void PadSlot::Disconnect() {
  if (block_ && block_->connected) Store(PadState{}, false);
}

Rumble PadSlot::ReadRumble() const {
  if (!block_) return {};
  return {*const_cast<volatile uint16_t*>(&block_->rumble_left), *const_cast<volatile uint16_t*>(&block_->rumble_right)};
}

}  // namespace skylink
