#include "motion_fusion.h"

#include <cmath>

namespace switchine {
namespace {

constexpr float kGravity = 9.80665f;
constexpr float kTiltGain = 1.0f;        // per second: how fast gravity levels the pad
constexpr float kStillRate = 0.035f;     // rad/s, 2 degrees a second
constexpr float kStillAfter = 0.5f;      // seconds
constexpr float kBiasGain = 0.5f;        // per second
constexpr float kMaxStep = 0.05f;        // seconds; a longer gap is no turn

}  // namespace

void MotionFusion::accel(float x, float y, float z) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
  motion_.ax = -z / kGravity;
  motion_.ay = -x / kGravity;
  motion_.az = y / kGravity;
  have_accel_ = true;
}

void MotionFusion::gyro(float x, float y, float z, std::uint64_t timestamp_ns) {
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
  const std::uint64_t last = last_ns_;
  last_ns_ = timestamp_ns;
  if (last == 0 || timestamp_ns <= last) return;
  const float dt = static_cast<float>(timestamp_ns - last) * 1e-9f;
  if (dt > kMaxStep) return;

  float w[3] = {-z, -x, y};
  float a[3] = {motion_.ax, motion_.ay, motion_.az};
  const float norm = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
  const bool only_gravity = have_accel_ && std::abs(norm - 1.0f) < 0.1f;

  // Lying still, what the gyroscope still says is its own error.
  float off[3];
  float rate = 0;
  for (int i = 0; i < 3; ++i) {
    off[i] = w[i] - bias_[i];
    rate += off[i] * off[i];
  }
  still_s_ = only_gravity && std::sqrt(rate) < kStillRate ? still_s_ + dt : 0;
  for (int i = 0; i < 3; ++i) {
    if (still_s_ > kStillAfter) bias_[i] += off[i] * kBiasGain * dt;
    w[i] -= bias_[i];
  }

  float& qw = motion_.qw;
  float& qx = motion_.qx;
  float& qy = motion_.qy;
  float& qz = motion_.qz;
  if (only_gravity) {
    // Where the orientation says up is, against where the pad feels it.
    const float up[3] = {2 * (qx * qz - qw * qy), 2 * (qw * qx + qy * qz), qw * qw - qx * qx - qy * qy + qz * qz};
    for (float& v : a) v /= norm;
    w[0] += kTiltGain * (a[1] * up[2] - a[2] * up[1]);
    w[1] += kTiltGain * (a[2] * up[0] - a[0] * up[2]);
    w[2] += kTiltGain * (a[0] * up[1] - a[1] * up[0]);
  }

  const float turn = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
  if (turn > 1e-9f) {
    const float s = std::sin(turn * dt / 2) / turn;
    const float c = std::cos(turn * dt / 2);
    const float x1 = w[0] * s, y1 = w[1] * s, z1 = w[2] * s;
    const float nw = qw * c - qx * x1 - qy * y1 - qz * z1;
    const float nx = qw * x1 + qx * c + qy * z1 - qz * y1;
    const float ny = qw * y1 - qx * z1 + qy * c + qz * x1;
    const float nz = qw * z1 + qx * y1 - qy * x1 + qz * c;
    const float n = std::sqrt(nw * nw + nx * nx + ny * ny + nz * nz);
    qw = nw / n;
    qx = nx / n;
    qy = ny / n;
    qz = nz / n;
  }
}

}  // namespace switchine
