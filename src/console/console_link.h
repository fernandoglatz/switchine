#pragma once

#include "adapter.h"
#include "core/console_model.h"
#include "core/mapping.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace switchine {

enum class Phase {
  Off,          ///< not asked to connect
  NoAdapter,
  NoAccess,
  NoFirmware,
  Starting,
  Pairing,      ///< waiting for a console on its Change Grip/Order screen
  Searching,    ///< waiting for the console it knows
  Connected,
  Failed
};

struct ConsoleStatus {
  Phase phase = Phase::Off;
  std::string error;        ///< when Failed
  bool paired = false;
  float interval_ms = 0;    ///< of the Bluetooth link, when connected
};

struct RumbleSample {
  float left = 0, right = 0;
};

/// The Bluetooth stack as this app needs it, for one kind of console:
/// s2c_backend.cpp, switch1_backend.cpp, or a fake one in the tests. Calls may block; submit() may come from any thread.
class ConsoleBackend {
 public:
  struct State {
    bool ready = false;
    bool paired = false;
    float interval_ms = 0;
  };
  virtual ~ConsoleBackend() = default;
  virtual AdapterInfo find_adapter() = 0;
  virtual bool prepare_firmware() = 0;
  /// Each returns an error for the user, empty when it went well.
  virtual std::string start(const AdapterInfo& adapter) = 0;
  virtual std::string pair() = 0;
  virtual std::string wake() = 0;
  virtual void stop() = 0;
  virtual State state() = 0;
  virtual void submit(const ConsoleInput& input) = 0;
  /// Waits a short while; false when there was none.
  virtual bool next_rumble(RumbleSample& out) = 0;
};

/// Keeps the console connected, on threads of its own: it looks for the adapter
/// until there is one, and again when it is unplugged.
class ConsoleLink {
 public:
  /// One for each ConsoleModel, in its order. Only one runs at a time: they
  /// share the adapter.
  using Backends = std::array<std::unique_ptr<ConsoleBackend>, kConsoleModels>;
  explicit ConsoleLink(Backends backends, int poll_ms = 100, int search_ms = 1000);
  ~ConsoleLink();
  ConsoleLink(const ConsoleLink&) = delete;
  ConsoleLink& operator=(const ConsoleLink&) = delete;

  /// Which console to play. When connected or trying to, it goes on with this one.
  void use(ConsoleModel model);
  void connect() { post(Command::Connect); }
  /// Forgets the console it knows and waits for one to pair with.
  void pair() { post(Command::Pair); }
  void wake() { post(Command::Wake); }
  void disconnect() { post(Command::Disconnect); }

  bool ready() const { return ready_.load(); }
  ConsoleStatus status() const;
  void submit(const ConsoleInput& input);
  /// Called on the link's thread; a last sample of zero comes when it drops.
  void on_rumble(std::function<void(RumbleSample)> handler);

 private:
  enum class Command { Use, Connect, Pair, Wake, Disconnect };

  void post(Command command);
  void run();
  void listen();
  void handle(Command command);
  void bring_up();
  void shut_down();
  void refresh();
  void set(Phase phase, std::string error = {});
  void rumble(RumbleSample sample);

  Backends backends_;
  std::atomic<ConsoleBackend*> backend_;
  std::atomic<ConsoleModel> model_{ConsoleModel::Switch2};
  const int poll_ms_, search_ms_;

  mutable std::mutex mutex_;
  std::condition_variable wake_up_;
  std::deque<Command> commands_;
  ConsoleStatus status_;
  bool stop_ = false;

  std::atomic<bool> ready_{false};
  std::atomic<bool> running_{false};
  std::mutex rumble_mutex_;
  std::function<void(RumbleSample)> rumble_handler_;
  bool rumbling_ = false;

  // The worker's own.
  bool wanted_ = false;
  bool pair_wanted_ = false;
  bool pairing_ = false;

  std::thread listener_, worker_;
};

}  // namespace switchine
