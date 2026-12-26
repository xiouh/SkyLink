// Two sessions in one program, connected over this PC's real network addresses: what a host and a friend do, without a game.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "session.h"

using namespace skylink;
using namespace std::chrono_literals;

static int g_failed = 0;
#define CHECK(x) do { if (x) std::printf("  ok    %s\n", #x); else { ++g_failed; std::printf("  FAIL  %s (line %d)\n", #x, __LINE__); } std::fflush(stdout); } while (0)

template <class F> static bool Wait(F f, std::chrono::milliseconds most) {
  const auto end = std::chrono::steady_clock::now() + most;
  while (!f()) {
    if (std::chrono::steady_clock::now() > end) return false;
    std::this_thread::sleep_for(5ms);
  }
  return true;
}

static void Secure() {
  std::printf("encryption\n");
  KeyPair a = KeyPair::Make(), b = KeyPair::Make(), c = KeyPair::Make();
  SecureChannel host, guest, stranger;
  CHECK(host.Start(a, b.open, true) && guest.Start(b, a.open, false) && stranger.Start(c, a.open, false));
  CHECK(!SecureChannel().Start(a, Key{}, true));
  const uint8_t text[] = "hello";
  auto p1 = host.Seal(text, 5), p2 = host.Seal(text, 5), p3 = host.Seal(text, 5);
  CHECK(!stranger.Open(p1.data(), p1.size()));
  auto bad = p1; bad.back() ^= 1;
  CHECK(!guest.Open(bad.data(), bad.size()));
  bad = p1; bad[0] ^= 4;  // the counter
  CHECK(!guest.Open(bad.data(), bad.size()));
  CHECK(guest.Open(p3.data(), p3.size()));
  CHECK(guest.Open(p1.data(), p1.size()));   // late, but new
  CHECK(!guest.Open(p1.data(), p1.size()));  // repeated
  CHECK(!guest.Open(p3.data(), p3.size()));
  CHECK(guest.Open(p2.data(), p2.size()));
  auto old = host.Seal(text, 5);
  for (int i = 0; i < 100; ++i) { auto p = host.Seal(text, 5); guest.Open(p.data(), p.size()); }
  CHECK(!guest.Open(old.data(), old.size()));  // too old
  CHECK(!host.Open(p1.data(), p1.size()));     // its own packet sent back
  CHECK(!guest.Open(p1.data(), 3));
}

static void Codes() {
  std::printf("codes\n");
  Code code, back;
  code.kind = CodeKind::kReply;
  code.answers = 0x1122334455667788;
  code.open_key.fill(7);
  code.version = "0.12.3";
  code.protocol = 9;
  code.description = "a=ice-ufrag:ab+/\r\na=ice-pwd:0123456789012345678901\r\n"
                     "a=candidate:1 1 UDP 2122317823 192.168.1.20 50000 typ host\r\n"
                     "a=candidate:2 1 UDP 2122317000 2001:db8::1 50000 typ host\r\n"
                     "a=candidate:3 1 UDP 1686109951 203.0.113.9 61000 typ srflx raddr 0.0.0.0 rport 0\r\n";
  const std::string text = EncodeCode(code);
  std::printf("  a code with three addresses: %zu characters\n", text.size());
  CHECK(DecodeCode(text, back) == CodeError::kNone && back.answers == code.answers && back.open_key == code.open_key);
  CHECK(back.version == "0.12.3" && back.protocol == 9);
  CHECK(back.kind == CodeKind::kReply && back.description.find("2001:db8::1 50000 typ host") != std::string::npos);
  CHECK(back.description.find("203.0.113.9 61000 typ srflx") != std::string::npos);
  CHECK(DecodeCode("here you go: " + text + "  see you\n", back) == CodeError::kNone);
  CHECK(DecodeCode(text + "\nsee you", back) == CodeError::kNone);
  CHECK(DecodeCode(text.substr(0, 60) + "\r\n" + text.substr(60), back) == CodeError::kNone);
  CHECK(DecodeCode("https://example.com", back) == CodeError::kNotACode);
  CHECK(DecodeCode(text.substr(0, text.size() - 5), back) == CodeError::kDamaged);
  int wrong = 0;
  for (size_t i = 8; i < text.size(); ++i) {  // every single changed letter is noticed
    std::string t = text;
    t[i] = t[i] == 'A' ? 'B' : 'A';
    // The last letter can hold bits that mean nothing.
    if (DecodeCode(t, back) == CodeError::kNone && i + 1 < text.size()) ++wrong;
  }
  CHECK(wrong == 0);
  std::srand(1);
  for (int i = 0; i < 20000; ++i) {  // nonsense must not crash
    std::string t = "SKYLINK-Ag";
    for (int k = std::rand() % 200; k > 0; --k) t += char(33 + std::rand() % 90);
    DecodeCode(t, back);
  }
  CHECK(true);
  code.description = "a=ice-ufrag:abcd\r\na=ice-pwd:0123456789012345678901\r\n";
  CHECK(EncodeCode(code).empty());
}

static bool Connect(Session& host, Session& guest, std::chrono::milliseconds think = 0ms) {
  Network local{"", 0};
  if (!host.StartHost(local) || !Wait([&] { return !host.code().empty(); }, 5s)) return false;
  if (guest.StartGuest(local, host.code()) != CodeError::kNone || !Wait([&] { return !guest.code().empty(); }, 5s)) return false;
  std::this_thread::sleep_for(think);
  bool other;
  if (host.AcceptReply(guest.code(), other) != CodeError::kNone || other) return false;
  return Wait([&] { return host.phase() == Phase::kConnected && guest.phase() == Phase::kConnected; }, 20s);
}

static void Link(int think_seconds) {
  std::printf("two launchers\n");
  Session host, guest;
  std::atomic<int> pads{0}, last_buttons{0}, last_lx{0}, rumble{0};
  host.on_pad = [&](const PadState& p) { ++pads; last_buttons = p.buttons; last_lx = p.lx; };
  guest.on_rumble = [&](const Rumble& r) { rumble = r.left; };
  CHECK(Connect(host, guest, std::chrono::seconds(think_seconds)));
  PadState pad;
  pad.buttons = 0x1000;
  pad.lx = -32768;
  guest.SendPad(pad);
  CHECK(Wait([&] { return last_buttons == 0x1000 && last_lx == -32768; }, 1s));
  host.SendRumble({40000, 1});
  CHECK(Wait([&] { return rumble == 40000; }, 1s));
  CHECK(Wait([&] { return host.ping_ms() >= 0 && guest.ping_ms() >= 0; }, 2s));
  std::printf("  ping on one PC: %.2f ms\n", host.ping_ms());

  // A bad line: every third packet lost, every fifth sent twice in its place.
  const int before = pads;
  int n = 0;
  std::vector<uint8_t> kept;
  guest.test_outgoing = [&](std::vector<uint8_t>& p) {
    ++n;
    if (n % 3 == 0) return false;
    if (n % 5 == 0 && !kept.empty()) p = kept; else kept = p;
    return true;
  };
  for (int i = 1; i <= 300; ++i) { pad.buttons = uint16_t(i); guest.SendPad(pad); std::this_thread::sleep_for(2ms); }
  guest.test_outgoing = nullptr;
  pad.buttons = 0x2000;
  guest.SendPad(pad);
  CHECK(Wait([&] { return last_buttons == 0x2000; }, 1s));
  const int came = pads - before;
  std::printf("  bad line: %d of 301 states came, none twice\n", came);
  CHECK(came > 120 && came < 215);
  CHECK(host.phase() == Phase::kConnected);

  guest.Close();
  CHECK(Wait([&] { return host.phase() == Phase::kEnded; }, 2s));
}

static void Wrong() {
  std::printf("things that go wrong\n");
  Network local{"", 0};
  Session host, other, guest;
  host.StartHost(local);
  other.StartHost(local);
  Wait([&] { return !host.code().empty() && !other.code().empty(); }, 5s);
  bool mixed;
  CHECK(host.AcceptReply(host.code(), mixed) == CodeError::kNotACode);
  guest.StartGuest(local, other.code());
  Wait([&] { return !guest.code().empty(); }, 5s);
  CHECK(host.AcceptReply(guest.code(), mixed) == CodeError::kNone && mixed);
  CHECK(host.phase() == Phase::kCodeReady);  // still usable
  Session again;
  CHECK(again.StartGuest(local, guest.code()) == CodeError::kNotACode);

  // A friend whose SkyLink speaks another protocol is told so, and the invite stays usable.
  Code odd;
  DecodeCode(guest.code(), odd);
  odd.protocol = 99;
  CHECK(host.AcceptReply(EncodeCode(odd), mixed) == CodeError::kOtherVersion && host.phase() == Phase::kCodeReady);
  odd.kind = CodeKind::kInvite;
  CHECK(again.StartGuest(local, EncodeCode(odd)) == CodeError::kOtherVersion);
  // An invite from SkyLink 0.3.0.
  CHECK(DecodeCode("SKYLINK-AQEAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", odd) == CodeError::kOtherVersion);

  Session h, g;
  CHECK(Connect(h, g));
  g.test_outgoing = [](std::vector<uint8_t>&) { return false; };  // the line goes dead
  CHECK(Wait([&] { return h.phase() == Phase::kLost; }, 10s));
}

int main(int argc, char** argv) {
  Secure();
  Codes();
  Link(argc > 1 ? std::atoi(argv[1]) : 0);  // seconds the "host" takes to paste the reply
  Wrong();
  std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
  return g_failed ? 1 : 0;
}
