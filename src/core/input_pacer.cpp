#include "input_pacer.h"

namespace switchine {

bool InputPacer::due(const ConsoleInput& input, std::int64_t now_ms) {
  const std::int64_t age = now_ms - last_ms_;
  const bool due = !sent_ || !input.same_controls(last_) || input.motion.has_value() != last_.motion.has_value()
      || (input.motion && age >= kMotionMs) || (!input.neutral() && age >= kRefreshMs);
  if (due) {
    last_ = input;
    last_ms_ = now_ms;
    sent_ = true;
  }
  return due;
}

}  // namespace switchine
