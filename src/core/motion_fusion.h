#pragma once

#include "pad_state.h"

#include <cstdint>

namespace switchine {

/// Turns a pad's gyroscope and accelerometer into the orientation the console
/// takes. In: SDL's axes and units (x right, y up, z towards the player, rad/s,
/// m/s²). Out: the Switch's axes (x away from the player, y left, z up) and g.
class MotionFusion {
 public:
  void accel(float x, float y, float z);
  void gyro(float x, float y, float z, std::uint64_t timestamp_ns);
  Motion sample() const { return motion_; }
  void reset() { *this = MotionFusion{}; }

 private:
  Motion motion_;
  std::uint64_t last_ns_ = 0;
  bool have_accel_ = false;
  float bias_[3] = {0, 0, 0};
  float still_s_ = 0;
};

}  // namespace switchine
