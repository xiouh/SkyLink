#include "codes.h"

#include <cstdlib>
#include <cstring>
#include <sstream>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace skylink {
namespace {

constexpr char kPrefix[] = "SKYLINK-";
constexpr uint8_t kCodeVersion = 2;  // 2 (SkyLink 0.4.0): with the version and the protocol
constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
constexpr size_t kMaxCandidates = 20;

struct Candidate {
  uint8_t family = 4;  // 4 or 6
  bool from_outside = false;  // the router's address (srflx), else one of this PC's own
  uint8_t address[16] = {};
  uint16_t port = 0;
  uint32_t priority = 0;
};

int Value(char c) {
  const char* at = c ? std::strchr(kAlphabet, c) : nullptr;
  return at ? int(at - kAlphabet) : -1;
}

std::string ToText(const std::vector<uint8_t>& data) {
  std::string out;
  uint32_t bits = 0;
  int count = 0;
  for (uint8_t b : data) {
    bits = (bits << 8) | b;
    count += 8;
    while (count >= 6) out += kAlphabet[(bits >> (count -= 6)) & 63];
  }
  if (count) out += kAlphabet[(bits << (6 - count)) & 63];
  return out;
}

class Bytes {
 public:
  explicit Bytes(std::vector<uint8_t> d) : data(std::move(d)) {}
  bool Take(void* out, size_t size) {
    if (data.size() - at < size) return false;
    std::memcpy(out, data.data() + at, size);
    at += size;
    return true;
  }
  bool Number(uint64_t& out, int size) {
    uint8_t raw[8];
    if (!Take(raw, size_t(size))) return false;
    out = 0;
    for (int i = 0; i < size; ++i) out |= uint64_t(raw[i]) << (8 * i);
    return true;
  }
  bool Text(std::string& out) {
    uint64_t size;
    if (!Number(size, 1) || data.size() - at < size) return false;
    out.assign(reinterpret_cast<const char*>(data.data()) + at, size_t(size));
    at += size_t(size);
    return true;
  }
  bool done() const { return at == data.size(); }

 private:
  std::vector<uint8_t> data;
  size_t at = 0;
};

void Put(std::vector<uint8_t>& out, uint64_t v, int size) {
  for (int i = 0; i < size; ++i) out.push_back(uint8_t(v >> (8 * i)));
}

bool Plain(const std::string& s) {  // the characters ICE allows in its user name and password
  for (char c : s) {
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+' || c == '/')) return false;
  }
  return s.size() >= 4 && s.size() <= 128;
}

// Digits and dots only: it comes from the other side and is shown and compared.
bool IsVersion(const std::string& s) {
  int dots = 0;
  for (char c : s) {
    if (c == '.') ++dots;
    else if (c < '0' || c > '9') return false;
  }
  return s.size() >= 5 && s.size() <= 14 && dots == 2;
}

}  // namespace

std::string EncodeCode(const Code& code) {
  std::string ufrag, pwd, line;
  std::vector<Candidate> candidates;
  std::istringstream lines(code.description);
  while (std::getline(lines, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("a=ice-ufrag:", 0) == 0) ufrag = line.substr(12);
    if (line.rfind("a=ice-pwd:", 0) == 0) pwd = line.substr(10);
    if (line.rfind("a=candidate:", 0) != 0 || candidates.size() >= kMaxCandidates) continue;
    std::istringstream words(line.substr(12));
    std::string foundation, component, transport, priority, address, port, typ, type;
    if (!(words >> foundation >> component >> transport >> priority >> address >> port >> typ >> type)) continue;
    if (transport != "UDP" || (type != "host" && type != "srflx")) continue;
    Candidate c;
    c.from_outside = type == "srflx";
    if (inet_pton(AF_INET, address.c_str(), c.address) == 1) c.family = 4;
    else if (inet_pton(AF_INET6, address.c_str(), c.address) == 1) c.family = 6;
    else continue;
    c.port = uint16_t(std::strtoul(port.c_str(), nullptr, 10));
    c.priority = uint32_t(std::strtoul(priority.c_str(), nullptr, 10));
    if (c.port) candidates.push_back(c);
  }
  if (!Plain(ufrag) || !Plain(pwd) || candidates.empty() || !IsVersion(code.version)) return {};

  std::vector<uint8_t> data{kCodeVersion, uint8_t(code.kind)};
  data.insert(data.end(), code.open_key.begin(), code.open_key.end());
  Put(data, code.answers, 8);
  Put(data, code.protocol, 2);
  for (const std::string* s : {&code.version, static_cast<const std::string*>(&ufrag), static_cast<const std::string*>(&pwd)}) {
    data.push_back(uint8_t(s->size()));
    data.insert(data.end(), s->begin(), s->end());
  }
  data.push_back(uint8_t(candidates.size()));
  for (const Candidate& c : candidates) {
    data.push_back(uint8_t(c.family | (c.from_outside ? 0x80 : 0)));
    data.insert(data.end(), c.address, c.address + (c.family == 4 ? 4 : 16));
    Put(data, c.port, 2);
    Put(data, c.priority, 4);
  }
  Put(data, Fingerprint(data.data(), data.size()), 4);
  return kPrefix + ToText(data);
}

namespace {

// `join`: a line break doesn't end the code (a chat broke the long line).
CodeError Decode(const std::string& text, bool join, Code& out) {
  const size_t start = text.find(kPrefix);
  if (start == std::string::npos) return CodeError::kNotACode;
  std::vector<uint8_t> raw;
  uint32_t bits = 0;
  int count = 0;
  for (size_t i = start + sizeof(kPrefix) - 1; i < text.size(); ++i) {
    if (join && (text[i] == '\r' || text[i] == '\n')) continue;
    const int v = Value(text[i]);
    if (v < 0) break;
    bits = (bits << 6) | uint32_t(v);
    if ((count += 6) >= 8) raw.push_back(uint8_t(bits >> (count -= 8)));
    if (raw.size() > 2048) return CodeError::kDamaged;
  }
  if (raw.empty()) return CodeError::kDamaged;
  if (raw[0] != kCodeVersion) return CodeError::kOtherVersion;
  if (raw.size() < 8) return CodeError::kDamaged;
  uint32_t sum = 0;
  for (int i = 0; i < 4; ++i) sum |= uint32_t(raw[raw.size() - 4 + size_t(i)]) << (8 * i);
  raw.resize(raw.size() - 4);
  if (sum != uint32_t(Fingerprint(raw.data(), raw.size()))) return CodeError::kDamaged;

  Bytes in(std::move(raw));
  uint64_t version, kind, answers, protocol, candidates;
  std::string ufrag, pwd;
  Code code;
  if (!in.Number(version, 1) || !in.Number(kind, 1) || (kind != 1 && kind != 2) || !in.Take(code.open_key.data(), 32) ||
      !in.Number(answers, 8) || !in.Number(protocol, 2) || !in.Text(code.version) || !IsVersion(code.version) || !in.Text(ufrag) || !in.Text(pwd) || !Plain(ufrag) || !Plain(pwd) ||
      !in.Number(candidates, 1) || candidates == 0 || candidates > kMaxCandidates) {
    return CodeError::kDamaged;
  }
  code.kind = CodeKind(kind);
  code.answers = answers;
  code.protocol = uint16_t(protocol);
  std::ostringstream sdp;
  sdp << "a=ice-ufrag:" << ufrag << "\r\na=ice-pwd:" << pwd << "\r\n";
  for (uint64_t i = 0; i < candidates; ++i) {
    uint64_t flags, port, priority;
    uint8_t address[16] = {};
    if (!in.Number(flags, 1)) return CodeError::kDamaged;
    const int family = int(flags & 0x7F);
    if ((family != 4 && family != 6) || !in.Take(address, family == 4 ? 4 : 16) || !in.Number(port, 2) ||
        !in.Number(priority, 4)) {
      return CodeError::kDamaged;
    }
    char name[64];
    if (!inet_ntop(family == 4 ? AF_INET : AF_INET6, address, name, sizeof(name))) return CodeError::kDamaged;
    sdp << "a=candidate:" << (i + 1) << " 1 UDP " << priority << ' ' << name << ' ' << port << " typ "
        << ((flags & 0x80) ? "srflx raddr 0.0.0.0 rport 0" : "host") << "\r\n";
  }
  if (!in.done()) return CodeError::kDamaged;
  sdp << "a=end-of-candidates\r\na=ice-options:ice2\r\n";
  code.description = sdp.str();
  out = std::move(code);
  return CodeError::kNone;
}

}  // namespace

CodeError DecodeCode(const std::string& text, Code& out) {
  const CodeError error = Decode(text, false, out);
  if (error != CodeError::kDamaged) return error;
  return Decode(text, true, out);
}

}  // namespace skylink
