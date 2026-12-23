#pragma once

#include "mapping.h"

#include <cstdint>

namespace switchine {

/// How long the console may hold an input it hears nothing more about.
constexpr int kLeaseMs = 200;

/// Says when an input has to go to the console: each change at once, a held one
/// often enough to keep its lease, motion no faster than the Bluetooth link.
class InputPacer {
 public:
  static constexpr std::int64_t kRefreshMs = 50;
  static constexpr std::int64_t kMotionMs = 5;

  bool due(const ConsoleInput& input, std::int64_t now_ms);
  /// The console heard nothing of what was sent: start over.
  void reset() { sent_ = false; }

 private:
  ConsoleInput last_;
  std::int64_t last_ms_ = 0;
  bool sent_ = false;
};

}  // namespace switchine
