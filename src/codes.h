// The invite and reply codes: one line of text that fits into a chat message. It holds the addresses this PC can be
// reached at, the connection's one-time password and the public key. Nobody but the friend should get it.
#pragma once

#include <cstdint>
#include <string>

#include "secure.h"

namespace skylink {

enum class CodeKind : uint8_t { kInvite = 1, kReply = 2 };

struct Code {
  CodeKind kind = CodeKind::kInvite;
  Key open_key{};
  uint64_t answers = 0;     // a reply: the fingerprint of the invite's key
  std::string version;      // the SkyLink that made it, "0.4.0"
  uint16_t protocol = 0;    // wire.h kProtocolVersion: only equal ones understand each other
  std::string description;  // libjuice's local description
};

enum class CodeError { kNone, kNotACode, kDamaged, kOtherVersion };

// Empty when the description has nothing usable in it.
std::string EncodeCode(const Code& code);
// Finds the code in the text (spaces, line breaks and words around it don't matter).
CodeError DecodeCode(const std::string& text, Code& out);

}  // namespace skylink
