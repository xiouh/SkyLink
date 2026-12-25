// The encryption between two launchers. Each session makes a fresh X25519 key pair; the public halves travel in the
// invite and the reply code. Packets are XChaCha20-Poly1305 with a counter: changed, forged and repeated ones are dropped.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace skylink {

using Key = std::array<uint8_t, 32>;

// The system's random numbers; ends the program when there are none (never a weak key).
void RandomBytes(void* out, size_t size);
// A short fingerprint: which invite a reply belongs to, and the codes' check sum.
uint64_t Fingerprint(const uint8_t* data, size_t size);

struct KeyPair {
  Key secret{}, open{};
  static KeyPair Make();
  void Wipe();
};

class SecureChannel {
 public:
  static constexpr size_t kOverhead = 8 + 16;  // the counter and the tag

  // Works out both directions' keys; false for a public key that gives no secret.
  bool Start(const KeyPair& own, const Key& theirs, bool host);
  ~SecureChannel();

  // Send side: one thread at a time.
  std::vector<uint8_t> Seal(const uint8_t* data, size_t size);
  // Receive side: one thread at a time.
  std::optional<std::vector<uint8_t>> Open(const uint8_t* packet, size_t size);

 private:
  Key send_{}, receive_{};
  uint64_t send_counter_ = 0;
  uint64_t highest_ = 0;  // the newest counter seen
  uint64_t seen_ = 0;     // bit n: highest_ - n was seen
};

}  // namespace skylink
