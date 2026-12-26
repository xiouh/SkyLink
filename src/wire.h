// What travels between two SkyLink launchers, before encryption. Little-endian, fixed sizes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

namespace skylink {

// Raise when a message changes: two different versions refuse each other with a clear text.
inline constexpr uint16_t kProtocolVersion = 2;  // 2: both have the game (0.8.0)

enum class Msg : uint8_t { kHello = 1, kPad = 2, kRumble = 3, kPing = 4, kPong = 5, kBye = 6, kTogether = 7, kFigure = 8 };

// A controller, with XINPUT_GAMEPAD's fields and button bits.
struct PadState {
  uint16_t buttons = 0;
  uint8_t left_trigger = 0, right_trigger = 0;
  int16_t lx = 0, ly = 0, rx = 0, ry = 0;
  bool operator==(const PadState&) const = default;
};

struct Rumble {
  uint16_t left = 0, right = 0;
  bool operator==(const Rumble&) const = default;
};

// One player in their own game, for the friend's (together_block.h says what the flags are).
struct TogetherState {
  uint32_t flags = 0, level = 0;
  float x = 0, y = 0, z = 0;
  PadState pad;
  uint32_t figure_count = 0;  // which Skylander is on; its data goes in a message of its own
  uint32_t have_figure = 0;   // the other side's count this side has the data of
};
inline constexpr size_t kFigureBytes = 1024;

class Writer {
 public:
  explicit Writer(Msg type) { U8(uint8_t(type)); }
  void U8(uint8_t v) { if (size_ < sizeof(data_)) data_[size_++] = v; }
  void U16(uint16_t v) { U8(uint8_t(v)); U8(uint8_t(v >> 8)); }
  void U32(uint32_t v) { U16(uint16_t(v)); U16(uint16_t(v >> 16)); }
  void U64(uint64_t v) { U32(uint32_t(v)); U32(uint32_t(v >> 32)); }
  void F32(float v) { uint32_t bits; std::memcpy(&bits, &v, 4); U32(bits); }
  const uint8_t* data() const { return data_; }
  size_t size() const { return size_; }

 private:
  uint8_t data_[8 + kFigureBytes] = {};  // under one packet's size on any line
  size_t size_ = 0;
};

// Reads past the end give 0 and clear ok(): a short packet is dropped, never read beyond.
class Reader {
 public:
  Reader(const uint8_t* data, size_t size) : data_(data), size_(size) {}
  uint8_t U8() {
    if (at_ >= size_) { ok_ = false; return 0; }
    return data_[at_++];
  }
  uint16_t U16() { const uint16_t a = U8(); return uint16_t(a | (uint16_t(U8()) << 8)); }
  uint32_t U32() { const uint32_t a = U16(); return a | (uint32_t(U16()) << 16); }
  uint64_t U64() { const uint64_t a = U32(); return a | (uint64_t(U32()) << 32); }
  float F32() { const uint32_t bits = U32(); float v; std::memcpy(&v, &bits, 4); return v; }
  bool ok() const { return ok_; }

 private:
  const uint8_t* data_;
  size_t size_, at_ = 0;
  bool ok_ = true;
};

inline void PutPad(Writer& w, const PadState& pad) {
  w.U16(pad.buttons);
  w.U8(pad.left_trigger);
  w.U8(pad.right_trigger);
  w.U16(uint16_t(pad.lx));
  w.U16(uint16_t(pad.ly));
  w.U16(uint16_t(pad.rx));
  w.U16(uint16_t(pad.ry));
}

inline Writer PackPad(uint32_t sequence, const PadState& pad) {
  Writer w(Msg::kPad);
  w.U32(sequence);
  PutPad(w, pad);
  return w;
}

inline PadState TakePad(Reader& r) {
  PadState pad;
  pad.buttons = r.U16();
  pad.left_trigger = r.U8();
  pad.right_trigger = r.U8();
  pad.lx = int16_t(r.U16());
  pad.ly = int16_t(r.U16());
  pad.rx = int16_t(r.U16());
  pad.ry = int16_t(r.U16());
  return pad;
}

// After the type byte.
inline std::optional<PadState> UnpackPad(Reader& r, uint32_t& sequence) {
  sequence = r.U32();
  const PadState pad = TakePad(r);
  if (!r.ok()) return std::nullopt;
  return pad;
}

inline Writer PackTogether(uint32_t sequence, const TogetherState& s) {
  Writer w(Msg::kTogether);
  w.U32(sequence);
  w.U32(s.flags);
  w.U32(s.level);
  w.F32(s.x);
  w.F32(s.y);
  w.F32(s.z);
  PutPad(w, s.pad);
  w.U32(s.figure_count);
  w.U32(s.have_figure);
  return w;
}

inline std::optional<TogetherState> UnpackTogether(Reader& r, uint32_t& sequence) {
  sequence = r.U32();
  TogetherState s;
  s.flags = r.U32();
  s.level = r.U32();
  s.x = r.F32();
  s.y = r.F32();
  s.z = r.F32();
  s.pad = TakePad(r);
  s.figure_count = r.U32();
  s.have_figure = r.U32();
  if (!r.ok()) return std::nullopt;
  return s;
}

}  // namespace skylink
