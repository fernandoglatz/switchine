#pragma once

#include "mapping.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>

namespace switchine {

/// The first Switch's Pro Controller as the console sees it: answers what the
/// console asks and says when a report is due. It knows nothing of Bluetooth.
class ProController {
 public:
  /// A HID report, its id first.
  using Report = std::array<std::uint8_t, 49>;
  struct Rumble {
    float left = 0, right = 0;  ///< 0..1
  };

  /// The console sums the motion of a report over this time.
  static constexpr std::int64_t kReportMs = 15;
  static constexpr std::int64_t kIdleMs = 66;
  /// Until the console says something: it is easily overrun at first.
  static constexpr std::int64_t kFirstMs = 1000;

  explicit ProController(const std::array<std::uint8_t, 6>& address = {}) : address_(address) {}

  /// A new connection: the console starts from the beginning.
  void connected() { *this = ProController(address_); }
  /// The console has given it a player number, and listens to its buttons.
  bool ready() const { return player_ != 0; }

  /// A report from the console, without its id. Returns the vibration in it.
  std::optional<Rumble> receive(std::uint8_t id, const std::uint8_t* data, std::size_t size);
  void input(const ConsoleInput& input, std::int64_t now_ms);

  bool due(std::int64_t now_ms) const;
  /// The report to send now: an answer when there is one, else the input.
  Report next(std::int64_t now_ms);

 private:
  struct Answer {
    std::uint8_t ack = 0x80, command = 0;
    std::array<std::uint8_t, 34> data{};
  };

  void command(std::uint8_t id, const std::uint8_t* data, std::size_t size);
  void put_input(Report& report, std::int64_t now_ms);
  void put_motion(Report& report, std::int64_t now_ms);

  std::array<std::uint8_t, 6> address_;
  std::deque<Answer> answers_;
  bool heard_ = false;
  bool motion_on_ = false;
  std::uint8_t player_ = 0;

  ConsoleInput input_;
  std::int64_t input_ms_ = 0;
  std::uint32_t pressed_ = 0;  ///< since the last report, even if let go again
  bool changed_ = false;

  std::int64_t sent_ms_ = -kFirstMs;
  std::optional<Motion> last_motion_;
  std::int64_t last_motion_ms_ = 0;
};

/// How strong four bytes of HD rumble are, 0..1.
float rumble_strength(const std::uint8_t* data);

}  // namespace switchine
