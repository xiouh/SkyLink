#include "coop.h"

#include <windows.h>
#include <mmsystem.h>

namespace skylink {

Host::Host() : together_(std::make_unique<Together>(*places_[0].session)) {
  for (size_t i = 0; i < places_.size(); ++i) {
    // The game's heartbeat is written only when something came from the friend: when the line drops, the game itself
    // lets go of the friend's buttons.
    places_[i].session->on_pad = [this, i](const PadState& pad) { places_[i].pad.Write(pad); };
    // A friend who has the game too says so by sending this. Only the first place can: the game's own player 2.
    places_[i].session->on_together = [this, i, told = 0ull](const TogetherState& state) mutable {
      if (i == 0) {
        together_->Start();
        together_->Received(state);
      } else if (GetTickCount64() - told > 500) {
        told = GetTickCount64();
        TogetherState no;
        no.flags = kTogetherSeat;
        places_[i].session->SendTogether(no);
      }
    };
    if (i == 0) {
      places_[i].session->on_figure = [this](uint32_t count, const uint8_t* figure) { together_->ReceivedFigure(count, figure); };
      places_[i].session->on_loot = [this](uint32_t from, const TogetherEvent* events, size_t count) {
        together_->ReceivedLoot(from, events, count);
      };
    }
  }
  worker_ = std::thread([this] {
    Rumble last[kFriendSlots];
    int repeat[kFriendSlots] = {};
    while (!stop_) {
      for (int i = 0; i < kFriendSlots; ++i) {
        Place& place = places_[size_t(i)];
        const Phase phase = place.session->phase();
        if (phase == Phase::kConnected) {
          // On a change, and four times a second in case one was lost.
          const Rumble now = place.pad.ReadRumble();
          if (now == last[i] && ++repeat[i] < 16) continue;
          last[i] = now;
          repeat[i] = 0;
          place.session->SendRumble(now);
        } else if (phase == Phase::kEnded || phase == Phase::kLost) {
          place.pad.Disconnect();
          if (i == 0) together_->End();
        }
      }
      Sleep(15);
    }
  });
}

Host::~Host() {
  stop_ = true;
  worker_.join();
  for (Place& place : places_) {
    place.session->Close();
    place.pad.Disconnect();
  }
  together_.reset();
}

bool Host::Invite(int slot, const Network& network, std::string& why) {
  Place& place = places_[size_t(slot)];
  if (!place.pad.Open(slot)) {
    why = "The shared memory for the friend's controller couldn't be made.";
    return false;
  }
  if (place.session->phase() == Phase::kIdle && place.pad.TakenByOther()) {
    why = "Another co-op program is using this place. Close it first.";
    return false;
  }
  return place.session->StartHost(network);
}

void Host::Remove(int slot) {
  places_[size_t(slot)].session->Close();
  if (slot == 0) together_->End();
  places_[size_t(slot)].pad.Disconnect();
}

int Host::connected() const {
  int count = 0;
  for (const Place& place : places_) count += place.session->phase() == Phase::kConnected;
  return count;
}

Guest::Guest() : together_(std::make_unique<Together>(session)) {
  session.on_together = [this](const TogetherState& state) { together_->Received(state); };
  session.on_figure = [this](uint32_t count, const uint8_t* figure) { together_->ReceivedFigure(count, figure); };
  session.on_loot = [this](uint32_t from, const TogetherEvent* events, size_t count) {
    together_->ReceivedLoot(from, events, count);
  };
  session.on_rumble = [this](const Rumble& r) {
    std::lock_guard lock(mutex_);
    rumble_ = r;
    rumble_ms_ = GetTickCount64();
  };
  worker_ = std::thread([this] {
    timeBeginPeriod(1);
    LocalPad pad;
    PadState last;
    Rumble shaking;
    unsigned long long sent = 0;
    while (!stop_) {
      if (own_game_) {  // the game itself reads the controller
        const Phase phase = session.phase();
        if (phase == Phase::kEnded || phase == Phase::kLost) together_->End();
        Sleep(50);
        continue;
      }
      PadState now;
      has_controller = pad.Read(now);
      if (keyboard) now = Merge(now, ReadKeyboard());
      const bool connected = session.phase() == Phase::kConnected;
      const unsigned long long ms = GetTickCount64();
      // Every change at once, and 40 times a second anyway: a lost packet is made good, and the host sees we're there.
      if (connected && (now != last || ms - sent >= 25)) {
        session.SendPad(now);
        sent = ms;
      }
      last = now;
      Rumble want;
      {
        std::lock_guard lock(mutex_);
        shown_ = now;
        if (connected && ms - rumble_ms_ < 1000) want = rumble_;  // nothing new for a second: stop shaking
      }
      if (want != shaking) pad.Vibrate(shaking = want);
      Sleep(connected ? 2 : 15);
    }
    pad.Vibrate({});
    timeEndPeriod(1);
  });
}

Guest::~Guest() {
  stop_ = true;
  worker_.join();
  session.Close();
  together_.reset();
}

void Guest::UseOwnGame(bool own) {
  own_game_ = own;
  if (own) together_->Start();
  else together_->End();
}

PadState Guest::shown() const {
  std::lock_guard lock(mutex_);
  return shown_;
}

}  // namespace skylink
