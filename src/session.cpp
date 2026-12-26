#include "session.h"

#include <vector>

#include "juice/juice.h"

namespace skylink {
namespace {

constexpr auto kConnectWait = std::chrono::seconds(30);  // the host, once the reply is in
constexpr auto kAddressWait = std::chrono::seconds(5);    // for the address server
constexpr auto kSilence = std::chrono::seconds(6);       // connected, and nothing at all came
constexpr auto kTick = std::chrono::milliseconds(200);   // hello until answered, then pings

uint64_t NowUs() {
  return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                      std::chrono::steady_clock::now().time_since_epoch()).count());
}

// Newer, also over the counter's end.
bool Newer(uint32_t a, uint32_t b) { return int32_t(a - b) > 0; }

}  // namespace

// Lock rule: mutex_ is never held while calling into libjuice, because libjuice calls back into us with its own lock.

bool Session::Open(const Network& network, bool host) {
  host_ = host;
  keys_ = KeyPair::Make();
  juice_set_log_level(JUICE_LOG_LEVEL_NONE);
  juice_config_t config{};
  config.concurrency_mode = JUICE_CONCURRENCY_MODE_THREAD;
  if (!network.stun_host.empty()) {
    config.stun_server_host = network.stun_host.c_str();
    config.stun_server_port = network.stun_port;
  }
  config.user_ptr = this;
  config.cb_state_changed = [](juice_agent_t*, juice_state_t state, void* user) {
    auto* self = static_cast<Session*>(user);
    if (state == JUICE_STATE_CONNECTED || state == JUICE_STATE_COMPLETED) {
      std::lock_guard lock(self->mutex_);
      self->path_open_ = true;
      self->wake_.notify_all();  // the hello goes out at once
    } else if (state == JUICE_STATE_FAILED) {
      const bool was = self->phase() == Phase::kConnected;
      self->SetEnd(was ? Phase::kLost : Phase::kFailed,
                   was ? "The connection was lost." : "The two PCs could not reach each other.");
    }
  };
  config.cb_gathering_done = [](juice_agent_t*, void* user) { static_cast<Session*>(user)->MakeCode(); };
  config.cb_recv = [](juice_agent_t*, const char* data, size_t size, void* user) {
    static_cast<Session*>(user)->Received(reinterpret_cast<const uint8_t*>(data), size);
  };
  juice_agent_t* agent = juice_create(&config);
  std::lock_guard lock(mutex_);
  agent_ = agent;
  opened_ = Clock::now();
  phase_ = agent ? Phase::kPreparing : Phase::kFailed;
  if (!agent) reason_ = "The network could not be started.";
  return agent != nullptr;
}

// The code from the addresses found so far: once all are in, or when the address server takes too long.
void Session::MakeCode() {
  char description[JUICE_MAX_SDP_STRING_LEN];
  const bool got = juice_get_local_description(agent_, description, sizeof(description)) == JUICE_ERR_SUCCESS;
  {
    std::lock_guard lock(mutex_);
    if (phase_ != Phase::kPreparing) return;
    Code code;
    code.kind = host_ ? CodeKind::kInvite : CodeKind::kReply;
    code.open_key = keys_.open;
    code.version = SKYLINK_VERSION;
    code.protocol = kProtocolVersion;
    if (!host_) code.answers = Fingerprint(invite_key_.data(), invite_key_.size());
    if (got) code.description = description;
    outside_ = code.description.find("typ srflx") != std::string::npos;
    code_ = EncodeCode(code);
    if (!code_.empty()) {
      phase_ = Phase::kCodeReady;
      return;
    }
  }
  SetEnd(Phase::kFailed, "This PC has no network connection.");
}

bool Session::StartHost(const Network& network) {
  Close();
  if (!Open(network, true)) return false;
  ticker_ = std::thread([this] { Tick(); });
  if (juice_gather_candidates(agent_) != JUICE_ERR_SUCCESS) {
    SetEnd(Phase::kFailed, "This PC's network addresses could not be read.");
    return false;
  }
  return true;
}

CodeError Session::StartGuest(const Network& network, const std::string& text) {
  Code invite;
  const CodeError error = DecodeCode(text, invite);
  if (error != CodeError::kNone) return error;
  if (invite.kind != CodeKind::kInvite) return CodeError::kNotACode;
  if (invite.protocol != kProtocolVersion) return CodeError::kOtherVersion;
  Close();
  if (!Open(network, false)) return CodeError::kNone;
  {
    std::lock_guard lock(mutex_);
    invite_key_ = invite.open_key;
    secure_ = channel_.Start(keys_, invite.open_key, false);
    keys_.Wipe();
  }
  if (!secure_) {
    SetEnd(Phase::kFailed, "That code can't be used. Ask for a new one.");
    return CodeError::kNone;
  }
  ticker_ = std::thread([this] { Tick(); });
  // The host's description first: the host is the ICE side that decides, whoever gathers first.
  if (juice_set_remote_description(agent_, invite.description.c_str()) != JUICE_ERR_SUCCESS ||
      juice_gather_candidates(agent_) != JUICE_ERR_SUCCESS) {
    SetEnd(Phase::kFailed, "That code can't be used. Ask for a new one.");
  }
  return CodeError::kNone;
}

CodeError Session::AcceptReply(const std::string& text, bool& other_invite) {
  other_invite = false;
  Code reply;
  const CodeError error = DecodeCode(text, reply);
  if (error != CodeError::kNone) return error;
  if (reply.kind != CodeKind::kReply) return CodeError::kNotACode;
  if (reply.protocol != kProtocolVersion) return CodeError::kOtherVersion;
  {
    std::lock_guard lock(mutex_);
    if (!host_ || phase_ != Phase::kCodeReady) return CodeError::kNotACode;
    if (reply.answers != Fingerprint(keys_.open.data(), keys_.open.size())) {
      other_invite = true;
      return CodeError::kNone;
    }
    if (!channel_.Start(keys_, reply.open_key, true)) return CodeError::kDamaged;
    keys_.Wipe();
    secure_ = true;
    phase_ = Phase::kConnecting;
    connecting_since_ = Clock::now();
  }
  if (juice_set_remote_description(agent_, reply.description.c_str()) != JUICE_ERR_SUCCESS) {
    SetEnd(Phase::kFailed, "The reply code can't be used. Make a new invite.");
  }
  return CodeError::kNone;
}

void Session::Close() {
  bool say_bye;
  {
    std::lock_guard lock(mutex_);
    say_bye = phase_ == Phase::kConnected;
  }
  if (say_bye) {
    for (int i = 0; i < 3; ++i) Send(Writer(Msg::kBye));  // no answer is waited for: three, in case one is lost
  }
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  wake_.notify_all();
  if (ticker_.joinable()) ticker_.join();
  if (agent_) juice_destroy(agent_);
  std::lock_guard lock(mutex_);
  agent_ = nullptr;
  phase_ = Phase::kIdle;
  code_.clear();
  reason_.clear();
  outside_ = secure_ = path_open_ = stop_ = false;
  ping_ms_ = -1;
  pad_sent_ = pad_seen_ = rumble_sent_ = rumble_seen_ = together_sent_ = together_seen_ = 0;
}

void Session::SetEnd(Phase phase, const std::string& reason) {
  std::lock_guard lock(mutex_);
  if (phase_ == Phase::kEnded || phase_ == Phase::kLost || phase_ == Phase::kFailed || phase_ == Phase::kIdle) return;
  phase_ = phase;
  reason_ = reason;
}

void Session::Send(const Writer& message) {
  std::vector<uint8_t> packet;
  {
    std::lock_guard lock(mutex_);
    if (!secure_ || !path_open_) return;
    packet = channel_.Seal(message.data(), message.size());
  }
  if (test_outgoing && !test_outgoing(packet)) return;
  juice_send(agent_, reinterpret_cast<const char*>(packet.data()), packet.size());
}

void Session::Tick() {
  std::unique_lock lock(mutex_);
  while (!stop_) {
    wake_.wait_for(lock, kTick);
    if (stop_) break;
    const auto now = Clock::now();
    const Phase phase = phase_;
    const bool open = path_open_ && secure_;
    if (phase == Phase::kPreparing && now - opened_ > kAddressWait) {
      lock.unlock();
      MakeCode();
      lock.lock();
      continue;
    }
    if (phase == Phase::kConnecting && now - connecting_since_ > kConnectWait) {
      phase_ = Phase::kFailed;
      reason_ = "The two PCs could not reach each other.";
      continue;
    }
    if (phase == Phase::kConnected && now - last_heard_ > kSilence) {
      phase_ = Phase::kLost;
      reason_ = "The connection was lost.";
      continue;
    }
    if (!open || phase == Phase::kEnded || phase == Phase::kLost || phase == Phase::kFailed) continue;
    lock.unlock();
    // The hello goes on while connected too, in case the other side missed the first ones.
    Writer hello(Msg::kHello);
    hello.U16(kProtocolVersion);
    Send(hello);
    if (phase == Phase::kConnected) {
      Writer ping(Msg::kPing);
      ping.U64(NowUs());
      Send(ping);
    }
    lock.lock();
  }
}

void Session::Received(const uint8_t* data, size_t size) {
  std::optional<std::vector<uint8_t>> plain;
  {
    std::lock_guard lock(mutex_);
    if (!secure_ || phase_ == Phase::kEnded || phase_ == Phase::kLost || phase_ == Phase::kFailed) return;
    plain = channel_.Open(data, size);
    if (!plain || plain->empty()) return;
    last_heard_ = Clock::now();
  }
  Reader r(plain->data(), plain->size());
  const Msg type = Msg(r.U8());
  if (type == Msg::kHello) {
    const uint16_t version = r.U16();
    if (!r.ok()) return;
    if (version != kProtocolVersion) {
      SetEnd(Phase::kFailed, "The two launchers have different versions. Update both.");
      return;
    }
    std::lock_guard lock(mutex_);
    if (phase_ == Phase::kCodeReady || phase_ == Phase::kConnecting) phase_ = Phase::kConnected;
    return;
  }
  if (phase() != Phase::kConnected) return;
  switch (type) {
    case Msg::kPad: {
      uint32_t sequence;
      const auto pad = UnpackPad(r, sequence);
      if (!host_ || !pad) return;
      {
        std::lock_guard lock(mutex_);
        if (!Newer(sequence, pad_seen_)) return;  // an older one that came late
        pad_seen_ = sequence;
      }
      if (on_pad) on_pad(*pad);
      return;
    }
    case Msg::kRumble: {
      const uint32_t sequence = r.U32();
      Rumble rumble;
      rumble.left = r.U16();
      rumble.right = r.U16();
      if (host_ || !r.ok()) return;
      {
        std::lock_guard lock(mutex_);
        if (!Newer(sequence, rumble_seen_)) return;
        rumble_seen_ = sequence;
      }
      if (on_rumble) on_rumble(rumble);
      return;
    }
    case Msg::kTogether: {
      uint32_t sequence;
      const auto state = UnpackTogether(r, sequence);
      if (!state) return;
      {
        std::lock_guard lock(mutex_);
        if (!Newer(sequence, together_seen_)) return;
        together_seen_ = sequence;
      }
      if (on_together) on_together(*state);
      return;
    }
    case Msg::kFigure: {
      const uint32_t count = r.U32();
      if (!r.ok() || plain->size() != 5 + kFigureBytes) return;
      if (on_figure) on_figure(count, plain->data() + 5);
      return;
    }
    case Msg::kLoot: {
      uint32_t from = 0;
      size_t count = 0;
      TogetherEvent events[kLootAtOnce] = {};
      if (!UnpackLoot(r, from, events, count)) return;
      if (on_loot && count) on_loot(from, events, count);
      return;
    }
    case Msg::kPing: {
      const uint64_t stamp = r.U64();
      if (!r.ok()) return;
      Writer pong(Msg::kPong);
      pong.U64(stamp);
      Send(pong);
      return;
    }
    case Msg::kPong: {
      const uint64_t stamp = r.U64();
      const uint64_t now = NowUs();
      if (!r.ok() || stamp > now) return;
      const double ms = double(now - stamp) / 1000.0;
      std::lock_guard lock(mutex_);
      ping_ms_ = ping_ms_ < 0 ? ms : ping_ms_ * 0.8 + ms * 0.2;
      return;
    }
    case Msg::kBye:
      SetEnd(Phase::kEnded, "The other player left.");
      return;
    default:
      return;
  }
}

void Session::SendPad(const PadState& pad) {
  uint32_t sequence;
  {
    std::lock_guard lock(mutex_);
    if (phase_ != Phase::kConnected || host_) return;
    sequence = ++pad_sent_;
  }
  Send(PackPad(sequence, pad));
}

void Session::SendRumble(const Rumble& rumble) {
  uint32_t sequence;
  {
    std::lock_guard lock(mutex_);
    if (phase_ != Phase::kConnected || !host_) return;
    sequence = ++rumble_sent_;
  }
  Writer w(Msg::kRumble);
  w.U32(sequence);
  w.U16(rumble.left);
  w.U16(rumble.right);
  Send(w);
}

void Session::SendTogether(const TogetherState& state) {
  uint32_t sequence;
  {
    std::lock_guard lock(mutex_);
    if (phase_ != Phase::kConnected) return;
    sequence = ++together_sent_;
  }
  Send(PackTogether(sequence, state));
}

void Session::SendFigure(uint32_t count, const uint8_t* figure) {
  if (phase() != Phase::kConnected) return;
  Writer w(Msg::kFigure);
  w.U32(count);
  for (size_t i = 0; i < kFigureBytes; ++i) w.U8(figure[i]);
  Send(w);
}

void Session::SendLoot(uint32_t from, const TogetherEvent* events, size_t count) {
  if (phase() != Phase::kConnected || count == 0) return;
  Send(PackLoot(from, events, count));
}

Phase Session::phase() const { std::lock_guard lock(mutex_); return phase_; }
std::string Session::code() const { std::lock_guard lock(mutex_); return code_; }
std::string Session::reason() const { std::lock_guard lock(mutex_); return reason_; }
double Session::ping_ms() const { std::lock_guard lock(mutex_); return ping_ms_; }
bool Session::outside_address() const { std::lock_guard lock(mutex_); return outside_; }

}  // namespace skylink
