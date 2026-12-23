#pragma once

#include <cstdint>
#include <optional>

namespace switchine {

struct RumbleCommand {
  float low = 0, high = 0;  ///< 0..1
  int duration_ms = 0;
};

/// The console sends rumble in bursts, up to 200 a second: this passes on the
/// changes, repeats a held one before it runs out, and stops when the console
/// goes quiet.
class RumbleGate {
 public:
  static constexpr int kDurationMs = 250;
  static constexpr std::int64_t kMinGapMs = 15;
  static constexpr std::int64_t kRepeatMs = 100;
  static constexpr std::int64_t kSilenceMs = 200;

  void hear(float low, float high, std::int64_t now_ms);
  /// The command to pass on now, if there is one.
  std::optional<RumbleCommand> tick(std::int64_t now_ms);

 private:
  std::optional<RumbleCommand> send(std::int64_t now_ms);

  float low_ = 0, high_ = 0;
  float sent_low_ = 0, sent_high_ = 0;
  std::int64_t heard_ms_ = 0;
  std::int64_t sent_ms_ = -1000000;
};

}  // namespace switchine
