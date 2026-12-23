#include "s2c_backend.h"

#include "core/input_pacer.h"
#include "firmware.h"

#include <nlohmann/json.hpp>
#include <switch2con.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <system_error>
#include <thread>

namespace switchine {
namespace {

/// How long a console that is awake has to answer before it is woken.
constexpr int kWakeAfterMs = 3000;

class S2cBackend final : public ConsoleBackend {
 public:
  explicit S2cBackend(BackendPaths paths) : paths_(std::move(paths)) {
    const std::string firmware = firmware_dir().string();
    const std::string pairing = (paths_.data / "pairing").string();
    const std::string log = (paths_.data / "bluetooth.log").string();
    // It is only ever added to: keep this run's and the one before.
    std::error_code ec;
    std::filesystem::rename(log, paths_.data / "bluetooth.old.log", ec);
    s2c_options options{};
    options.firmware_dir = firmware.c_str();
    options.tlv_dir = pairing.c_str();
    options.log_path = log.c_str();
    options.allow_pairing = 0;
    options.wake_console = 1;
    options.wake_delay_ms = kWakeAfterMs;
    s2c_create(&options, &session_);
  }
  ~S2cBackend() override {
    if (!session_) return;
    s2c_stop(session_);
    s2c_destroy(session_);
  }

  AdapterInfo find_adapter() override { return switchine::find_adapter(); }
  bool prepare_firmware() override { return switchine::prepare_firmware(paths_.firmware, firmware_dir()); }

  std::string start(const AdapterInfo& adapter) override {
    if (!session_) return "The Bluetooth stack could not be created.";
    select_adapter(adapter);
    const int code = s2c_start(session_);
    if (code == S2C_ERR_TIMEOUT) {
      return "The Bluetooth adapter did not answer. Unplug it, plug it back in and try again.";
    }
    return result(code);
  }
  std::string pair() override { return result(s2c_resume(session_, 1, 0, 0)); }
  std::string wake() override {
    const int code = s2c_wake(session_);
    return code == S2C_ERR_ALREADY_CONNECTED ? std::string{} : result(code);
  }
  void stop() override { s2c_stop(session_); }

  State state() override {
    State out;
    char text[8192];
    if (!session_ || s2c_get_status_json(session_, text, sizeof(text)) != S2C_OK) return out;
    const auto j = nlohmann::json::parse(text, nullptr, false);
    if (!j.is_object()) return out;
    out.ready = j.value("inputReady", false);
    out.paired = j.value("pairingLtkReady", false);
    if (const auto t = j.find("connectionTiming"); t != j.end() && t->is_object()) {
      if (const auto i = t->find("actualIntervalMs"); i != t->end() && i->is_number()) out.interval_ms = i->get<float>();
    }
    return out;
  }

  void submit(const ConsoleInput& input) override {
    s2c_input in{};
    in.buttons = input.buttons;
    in.lx = static_cast<std::int16_t>(input.lx);
    in.ly = static_cast<std::int16_t>(input.ly);
    in.rx = static_cast<std::int16_t>(input.rx);
    in.ry = static_cast<std::int16_t>(input.ry);
    in.lease_ms = input.neutral() ? 0 : kLeaseMs;
    s2c_imu imu{};
    if (input.motion) {
      const Motion& m = *input.motion;
      imu.enabled = 1;
      imu.qw = m.qw;
      imu.qx = m.qx;
      imu.qy = m.qy;
      imu.qz = m.qz;
      imu.accel_x = m.ax;
      imu.accel_y = m.ay;
      imu.accel_z = m.az;
    }
    s2c_submit_input_ex(session_, &in, input.motion ? &imu : nullptr, "switchine");
  }

  bool next_rumble(RumbleSample& out) override {
    s2c_rumble_event events[64];
    int count = 0;
    if (s2c_wait_rumble_events(session_, events, 64, 50, &count) != S2C_OK) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      return false;
    }
    if (count <= 0) return false;
    // A burst holds several moments: the strongest is the one to be felt.
    for (int i = 0; i < count; ++i) {
      out.left = std::max(out.left, static_cast<float>(events[i].left_motor));
      out.right = std::max(out.right, static_cast<float>(events[i].right_motor));
    }
    return true;
  }

 private:
  std::filesystem::path firmware_dir() const { return paths_.data / "firmware"; }

  std::string result(int code) {
    if (code == S2C_OK) return {};
    char text[512] = {};
    s2c_get_last_error(session_, text, sizeof(text));
    return *text ? text : "Bluetooth error " + std::to_string(code) + ".";
  }

  BackendPaths paths_;
  s2c_session_t session_ = nullptr;
};

}  // namespace

std::unique_ptr<ConsoleBackend> make_s2c_backend(BackendPaths paths) {
  return std::make_unique<S2cBackend>(std::move(paths));
}

}  // namespace switchine
