#include "console_link.h"

#include <chrono>
#include <utility>

namespace switchine {

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

ConsoleLink::ConsoleLink(std::unique_ptr<ConsoleBackend> backend, int poll_ms, int search_ms)
    : backend_(std::move(backend)), poll_ms_(poll_ms), search_ms_(search_ms) {
  listener_ = std::thread([this] { listen(); });
  worker_ = std::thread([this] { run(); });
}

ConsoleLink::~ConsoleLink() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  wake_up_.notify_all();
  worker_.join();
  listener_.join();
}

ConsoleStatus ConsoleLink::status() const {
  std::lock_guard lock(mutex_);
  return status_;
}

void ConsoleLink::submit(const ConsoleInput& input) {
  if (ready_.load()) backend_->submit(input);
}

void ConsoleLink::on_rumble(std::function<void(RumbleSample)> handler) {
  std::lock_guard lock(rumble_mutex_);
  rumble_handler_ = std::move(handler);
}

void ConsoleLink::rumble(RumbleSample sample) {
  std::lock_guard lock(rumble_mutex_);
  const bool on = sample.left > 0 || sample.right > 0;
  // Checked under the lock: a late sample must not follow the one that ended it.
  if (on ? !ready_ : !rumbling_) return;
  rumbling_ = on;
  if (rumble_handler_) rumble_handler_(sample);
}

void ConsoleLink::post(Command command) {
  {
    std::lock_guard lock(mutex_);
    commands_.push_back(command);
  }
  wake_up_.notify_all();
}

void ConsoleLink::set(Phase phase, std::string error) {
  ready_.store(phase == Phase::Connected);
  if (phase != Phase::Connected) rumble({});
  std::lock_guard lock(mutex_);
  status_.phase = phase;
  status_.error = std::move(error);
  if (phase != Phase::Connected) status_.interval_ms = 0;
}

void ConsoleLink::run() {
  auto next_search = Clock::now();
  for (;;) {
    std::optional<Command> command;
    {
      std::unique_lock lock(mutex_);
      wake_up_.wait_for(lock, milliseconds(poll_ms_), [this] { return stop_ || !commands_.empty(); });
      if (stop_) break;
      if (!commands_.empty()) {
        command = commands_.front();
        commands_.pop_front();
      }
    }
    if (command) {
      handle(*command);
      next_search = Clock::now() + milliseconds(search_ms_);
      continue;
    }
    if (Clock::now() >= next_search) {
      next_search = Clock::now() + milliseconds(search_ms_);
      if (running_ && backend_->find_adapter().state == AdapterState::Missing) {
        shut_down();
        set(Phase::NoAdapter);
      } else if (wanted_ && !running_) {
        bring_up();
      }
    }
    if (running_) refresh();
  }
  shut_down();
}

void ConsoleLink::handle(Command command) {
  switch (command) {
    case Command::Connect:
      wanted_ = true;
      if (!running_) bring_up();
      break;
    case Command::Pair:
      wanted_ = true;
      pair_wanted_ = true;
      if (!running_) {
        bring_up();
      } else {
        pair_wanted_ = false;
        const std::string error = backend_->pair();
        if (!error.empty()) return set(Phase::Failed, error);
        pairing_ = true;
        refresh();
      }
      break;
    case Command::Wake: {
      wanted_ = true;
      if (!running_) bring_up();
      if (!running_) break;
      // Without a pairing there is no console to wake, only one to wait for.
      if (const auto state = backend_->state(); state.ready || !state.paired) break;
      const std::string error = backend_->wake();
      if (!error.empty()) set(Phase::Failed, error);
      break;
    }
    case Command::Disconnect:
      wanted_ = false;
      pair_wanted_ = false;
      shut_down();
      set(Phase::Off);
      break;
  }
}

void ConsoleLink::bring_up() {
  const AdapterInfo adapter = backend_->find_adapter();
  if (adapter.state == AdapterState::Missing) return set(Phase::NoAdapter);
  if (adapter.state == AdapterState::NoAccess) return set(Phase::NoAccess);
  if (!backend_->prepare_firmware()) return set(Phase::NoFirmware);
  set(Phase::Starting);
  std::string error = backend_->start(adapter);
  if (error.empty()) {
    running_ = true;
    pairing_ = std::exchange(pair_wanted_, false) || !backend_->state().paired;
    if (pairing_) error = backend_->pair();
  }
  if (!error.empty()) {
    // Not tried again by itself: it would fail the same way every second.
    wanted_ = false;
    shut_down();
    return set(Phase::Failed, error);
  }
  refresh();
}

void ConsoleLink::shut_down() {
  ready_ = false;
  rumble({});
  if (running_.exchange(false)) backend_->stop();
}

void ConsoleLink::refresh() {
  const ConsoleBackend::State state = backend_->state();
  if (state.ready) pairing_ = false;
  set(state.ready ? Phase::Connected : pairing_ ? Phase::Pairing : Phase::Searching);
  std::lock_guard lock(mutex_);
  status_.paired = state.paired;
  status_.interval_ms = state.interval_ms;
}

void ConsoleLink::listen() {
  for (;;) {
    {
      std::unique_lock lock(mutex_);
      if (stop_) return;
      if (!running_) {
        wake_up_.wait_for(lock, milliseconds(50), [this] { return stop_; });
        continue;
      }
    }
    RumbleSample sample;
    if (backend_->next_rumble(sample)) rumble(sample);
  }
}

}  // namespace switchine
