// Hosting and joining: the sessions plus the controllers at both ends, apart from the window.
#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "local_pad.h"
#include "pad_block.h"
#include "session.h"
#include "together.h"

namespace skylink {

// The host's side: up to three friends, each with a session and a place in the game.
class Host {
 public:
  Host();
  ~Host();
  // False with the reason when the place can't be used.
  bool Invite(int slot, const Network& network, std::string& why);
  void Remove(int slot);
  Session& friend_at(int slot) { return *places_[size_t(slot)].session; }
  int connected() const;
  // The first friend has the game too and plays in it.
  TogetherStatus together() const { return together_->status(); }

 private:
  struct Place {
    std::unique_ptr<Session> session = std::make_unique<Session>();
    PadSlot pad;
  };
  std::array<Place, kFriendSlots> places_;
  std::unique_ptr<Together> together_;
  std::atomic<bool> stop_{false};
  std::thread worker_;
};

// The friend's side.
class Guest {
 public:
  Guest();
  ~Guest();
  Session session;
  std::atomic<bool> keyboard{false};  // the launcher's window is in front, so its keys count
  std::atomic<bool> has_controller{false};
  PadState shown() const;  // what is being sent, for the picture
  // The friend's own game instead of the host's picture. Before the session starts.
  void UseOwnGame(bool own);
  bool own_game() const { return own_game_; }
  TogetherStatus together() const { return together_->status(); }

 private:
  mutable std::mutex mutex_;
  PadState shown_;
  Rumble rumble_;
  std::unique_ptr<Together> together_;
  std::atomic<bool> own_game_{false};
  std::atomic<unsigned long long> rumble_ms_{0};
  std::atomic<bool> stop_{false};
  std::thread worker_;
};

}  // namespace skylink
