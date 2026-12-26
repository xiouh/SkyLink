// One direct connection between two launchers: the host's side or the friend's. No server of ours is in between; a
// public STUN server, when one is set, only tells each PC its own address on the internet.
//
//   Host:   StartHost() -> code() is the invite -> AcceptReply(the friend's code) -> kConnected
//   Friend: StartGuest(the invite) -> code() is the reply -> kConnected once the host has pasted it
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "codes.h"
#include "secure.h"
#include "wire.h"

typedef struct juice_agent juice_agent_t;

namespace skylink {

enum class Phase {
  kIdle,
  kPreparing,   // finding this PC's addresses
  kCodeReady,   // the code is there; waiting for the other side
  kConnecting,  // host: the reply is in, trying to reach the friend
  kConnected,
  kEnded,       // the other side left on purpose
  kLost,        // was connected, nothing came for a while
  kFailed,      // never connected
};

struct Network {
  std::string stun_host = "stun.l.google.com";  // empty: none (same network, or a VPN)
  uint16_t stun_port = 19302;
};

class Session {
 public:
  Session() = default;
  ~Session() { Close(); }
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  // What came from the other side, on a network thread. Set before Start.
  std::function<void(const PadState&)> on_pad;
  std::function<void(const Rumble&)> on_rumble;
  std::function<void(const TogetherState&)> on_together;  // both sides
  std::function<void(uint32_t, const uint8_t*)> on_figure;  // kFigureBytes of it
  std::function<void(uint32_t, const TogetherEvent*, size_t)> on_loot;  // loot the friend took, from that one on

  bool StartHost(const Network& network);
  CodeError StartGuest(const Network& network, const std::string& invite);
  // The host pastes the friend's reply. kNotACode also for an invite; `other_invite` when it answers another one.
  CodeError AcceptReply(const std::string& reply, bool& other_invite);
  void Close();  // tells the other side, too

  Phase phase() const;
  std::string code() const;    // empty until kCodeReady
  std::string reason() const;  // for kFailed and kLost, a sentence for the player
  double ping_ms() const;      // below 0: not measured yet
  bool outside_address() const;  // whether the code has an address from the internet side

  void SendPad(const PadState& pad);
  void SendRumble(const Rumble& rumble);
  void SendTogether(const TogetherState& state);
  void SendFigure(uint32_t count, const uint8_t* figure);
  void SendLoot(uint32_t from, const TogetherEvent* events, size_t count);

  // Tests only: every outgoing encrypted packet passes here first, false drops it.
  std::function<bool(std::vector<uint8_t>&)> test_outgoing;

 private:
  using Clock = std::chrono::steady_clock;
  bool Open(const Network& network, bool host);
  void Send(const Writer& message);
  void Tick();
  void Received(const uint8_t* data, size_t size);
  void MakeCode();
  void SetEnd(Phase phase, const std::string& reason);

  mutable std::mutex mutex_;
  juice_agent_t* agent_ = nullptr;
  bool host_ = false;
  Phase phase_ = Phase::kIdle;
  std::string code_, reason_;
  bool outside_ = false;
  KeyPair keys_;
  Key invite_key_{};
  SecureChannel channel_;
  bool secure_ = false, path_open_ = false;
  double ping_ms_ = -1;
  uint32_t pad_sent_ = 0, pad_seen_ = 0, rumble_sent_ = 0, rumble_seen_ = 0, together_sent_ = 0, together_seen_ = 0;
  Clock::time_point opened_{}, connecting_since_{}, last_heard_{};

  std::thread ticker_;
  std::condition_variable wake_;
  bool stop_ = false;
};

}  // namespace skylink
