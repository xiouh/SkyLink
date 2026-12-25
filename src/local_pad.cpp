#include "local_pad.h"

#include <windows.h>
#include <xinput.h>

#include <cstdlib>

namespace skylink {
namespace {
using GetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using SetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_VIBRATION*);

bool Pressed(const XINPUT_GAMEPAD& p) {
  return p.wButtons || p.bLeftTrigger > 60 || p.bRightTrigger > 60 || std::abs(int(p.sThumbLX)) > 16000 ||
         std::abs(int(p.sThumbLY)) > 16000;
}
}  // namespace

LocalPad::LocalPad() {
  for (const wchar_t* name : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
    HMODULE dll = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) continue;
    get_state_ = reinterpret_cast<void*>(GetProcAddress(dll, "XInputGetState"));
    set_state_ = reinterpret_cast<void*>(GetProcAddress(dll, "XInputSetState"));
    if (get_state_ && set_state_) return;
  }
  get_state_ = set_state_ = nullptr;
}

bool LocalPad::Read(PadState& out) {
  out = {};
  if (!get_state_) return false;
  const auto get = reinterpret_cast<GetStateFn>(get_state_);
  // Asking for a controller that isn't there is slow, so the empty places are looked at every two seconds only.
  const unsigned long long now = GetTickCount64();
  const bool scan = now >= next_scan_ms_;
  if (scan) next_scan_ms_ = now + 2000;
  XINPUT_STATE states[4] = {};
  for (DWORD i = 0; i < 4; ++i) {
    if (!present_[i] && !scan) continue;
    present_[i] = get(i, &states[i]) == ERROR_SUCCESS;
  }
  if (current_ >= 0 && !present_[current_]) current_ = -1;
  for (int i = 0; i < 4; ++i) {
    if (!present_[i]) continue;
    const bool idle = current_ < 0 || !Pressed(states[current_].Gamepad);
    if (current_ < 0 || (i != current_ && idle && Pressed(states[i].Gamepad))) current_ = i;
  }
  if (current_ < 0) return false;
  const XINPUT_GAMEPAD& p = states[current_].Gamepad;
  out = {p.wButtons, p.bLeftTrigger, p.bRightTrigger, p.sThumbLX, p.sThumbLY, p.sThumbRX, p.sThumbRY};
  return true;
}

void LocalPad::Vibrate(const Rumble& rumble) {
  if (!set_state_ || current_ < 0) return;
  XINPUT_VIBRATION v{rumble.left, rumble.right};
  reinterpret_cast<SetStateFn>(set_state_)(DWORD(current_), &v);
}

PadState ReadKeyboard() {
  const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
  const auto axis = [&](int minus, int plus) { return int16_t((down(plus) ? 32767 : 0) - (down(minus) ? 32767 : 0)); };
  PadState p;
  const struct { int key; uint16_t button; } keys[] = {
      {VK_SPACE, XINPUT_GAMEPAD_A}, {VK_BACK, XINPUT_GAMEPAD_B},       {'L', XINPUT_GAMEPAD_X},
      {'P', XINPUT_GAMEPAD_Y},      {VK_TAB, XINPUT_GAMEPAD_BACK},     {VK_RETURN, XINPUT_GAMEPAD_START},
      {'1', XINPUT_GAMEPAD_LEFT_SHOULDER}, {'3', XINPUT_GAMEPAD_RIGHT_SHOULDER}};
  for (const auto& k : keys) if (down(k.key)) p.buttons |= k.button;
  if (down('Q')) p.left_trigger = 255;
  if (down('E')) p.right_trigger = 255;
  p.lx = axis('A', 'D');
  p.ly = axis('S', 'W');
  if (down(VK_SHIFT)) {
    if (down(VK_UP)) p.buttons |= XINPUT_GAMEPAD_DPAD_UP;
    if (down(VK_DOWN)) p.buttons |= XINPUT_GAMEPAD_DPAD_DOWN;
    if (down(VK_LEFT)) p.buttons |= XINPUT_GAMEPAD_DPAD_LEFT;
    if (down(VK_RIGHT)) p.buttons |= XINPUT_GAMEPAD_DPAD_RIGHT;
  } else {
    p.rx = axis(VK_LEFT, VK_RIGHT);
    p.ry = axis(VK_DOWN, VK_UP);
  }
  return p;
}

PadState Merge(const PadState& a, const PadState& b) {
  const auto further = [](int16_t x, int16_t y) { return std::abs(int(x)) >= std::abs(int(y)) ? x : y; };
  PadState p;
  p.buttons = uint16_t(a.buttons | b.buttons);
  p.left_trigger = a.left_trigger > b.left_trigger ? a.left_trigger : b.left_trigger;
  p.right_trigger = a.right_trigger > b.right_trigger ? a.right_trigger : b.right_trigger;
  p.lx = further(a.lx, b.lx);
  p.ly = further(a.ly, b.ly);
  p.rx = further(a.rx, b.rx);
  p.ry = further(a.ry, b.ry);
  return p;
}

}  // namespace skylink
