#include "rumble_gate.h"

#include <algorithm>
#include <cmath>

namespace switchine {
namespace {

float strength(float v) {
  return std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f;
}

}  // namespace

void RumbleGate::hear(float low, float high, std::int64_t now_ms) {
  low_ = strength(low);
  high_ = strength(high);
  heard_ms_ = now_ms;
}

std::optional<RumbleCommand> RumbleGate::tick(std::int64_t now_ms) {
  if (now_ms - heard_ms_ >= kSilenceMs) low_ = high_ = 0;
  const bool quiet = low_ == 0 && high_ == 0;
  const bool was_quiet = sent_low_ == 0 && sent_high_ == 0;
  if (quiet) return was_quiet ? std::nullopt : send(now_ms);
  const std::int64_t age = now_ms - sent_ms_;
  const bool changed = std::abs(low_ - sent_low_) > 0.02f || std::abs(high_ - sent_high_) > 0.02f;
  if ((changed && (was_quiet || age >= kMinGapMs)) || age >= kRepeatMs) return send(now_ms);
  return std::nullopt;
}

std::optional<RumbleCommand> RumbleGate::send(std::int64_t now_ms) {
  sent_low_ = low_;
  sent_high_ = high_;
  sent_ms_ = now_ms;
  return RumbleCommand{low_, high_, low_ == 0 && high_ == 0 ? 0 : kDurationMs};
}

}  // namespace switchine
