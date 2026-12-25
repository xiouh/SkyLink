#include "secure.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "monocypher.h"

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <sys/random.h>
#endif

namespace skylink {

void RandomBytes(void* out, size_t size) {
#ifdef _WIN32
  if (BCryptGenRandom(nullptr, static_cast<PUCHAR>(out), ULONG(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0) return;
#else
  if (getrandom(out, size, 0) == ssize_t(size)) return;
#endif
  std::fputs("SkyLink: no random numbers from the system\n", stderr);
  std::abort();
}

uint64_t Fingerprint(const uint8_t* data, size_t size) {
  uint8_t hash[8];
  crypto_blake2b(hash, sizeof(hash), data, size);
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v |= uint64_t(hash[i]) << (8 * i);
  return v;
}

KeyPair KeyPair::Make() {
  KeyPair pair;
  RandomBytes(pair.secret.data(), pair.secret.size());
  crypto_x25519_public_key(pair.open.data(), pair.secret.data());
  return pair;
}

void KeyPair::Wipe() { crypto_wipe(secret.data(), secret.size()); }

bool SecureChannel::Start(const KeyPair& own, const Key& theirs, bool host) {
  uint8_t shared[32];
  crypto_x25519(shared, own.secret.data(), theirs.data());
  const uint8_t zero[32] = {};
  if (crypto_verify32(shared, zero) == 0) return false;

  // Both public keys go into the hash, the host's first, so the keys belong to this pair of codes only.
  uint8_t keys[64];
  crypto_blake2b_ctx ctx;
  crypto_blake2b_init(&ctx, sizeof(keys));
  const char label[] = "SkyLink v1";
  crypto_blake2b_update(&ctx, reinterpret_cast<const uint8_t*>(label), sizeof(label));
  crypto_blake2b_update(&ctx, shared, sizeof(shared));
  crypto_blake2b_update(&ctx, host ? own.open.data() : theirs.data(), 32);
  crypto_blake2b_update(&ctx, host ? theirs.data() : own.open.data(), 32);
  crypto_blake2b_final(&ctx, keys);
  std::memcpy((host ? send_ : receive_).data(), keys, 32);
  std::memcpy((host ? receive_ : send_).data(), keys + 32, 32);
  crypto_wipe(keys, sizeof(keys));
  crypto_wipe(shared, sizeof(shared));
  send_counter_ = highest_ = seen_ = 0;
  return true;
}

SecureChannel::~SecureChannel() {
  crypto_wipe(send_.data(), send_.size());
  crypto_wipe(receive_.data(), receive_.size());
}

std::vector<uint8_t> SecureChannel::Seal(const uint8_t* data, size_t size) {
  std::vector<uint8_t> packet(kOverhead + size);
  const uint64_t counter = ++send_counter_;  // never 0, never the same twice with this key
  uint8_t nonce[24] = {};
  for (int i = 0; i < 8; ++i) packet[i] = nonce[i] = uint8_t(counter >> (8 * i));
  crypto_aead_lock(packet.data() + kOverhead, packet.data() + 8, send_.data(), nonce, nullptr, 0, data, size);
  return packet;
}

std::optional<std::vector<uint8_t>> SecureChannel::Open(const uint8_t* packet, size_t size) {
  if (size < kOverhead) return std::nullopt;
  uint8_t nonce[24] = {};
  uint64_t counter = 0;
  for (int i = 0; i < 8; ++i) {
    nonce[i] = packet[i];
    counter |= uint64_t(packet[i]) << (8 * i);
  }
  if (counter == 0) return std::nullopt;
  if (counter <= highest_) {
    const uint64_t age = highest_ - counter;
    if (age >= 64 || (seen_ >> age) & 1) return std::nullopt;
  }
  std::vector<uint8_t> plain(size - kOverhead);
  if (crypto_aead_unlock(plain.data(), packet + 8, receive_.data(), nonce, nullptr, 0, packet + kOverhead,
                         plain.size()) != 0) {
    return std::nullopt;
  }
  // Only a genuine packet moves the window.
  if (counter > highest_) {
    const uint64_t step = counter - highest_;
    seen_ = step >= 64 ? 1 : (seen_ << step) | 1;
    highest_ = counter;
  } else {
    seen_ |= uint64_t(1) << (highest_ - counter);
  }
  return plain;
}

}  // namespace skylink
