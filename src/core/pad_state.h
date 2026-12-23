#pragma once

#include <array>
#include <cstddef>
#include <optional>

namespace switchine {

/// A controller's buttons by where they are, as SDL names them.
enum class PadButton {
  South, East, West, North,
  Back, Guide, Start,
  LeftStick, RightStick, LeftShoulder, RightShoulder,
  Up, Down, Left, Right,
  Misc, RightPaddle, LeftPaddle,
  Count
};

/// Orientation and acceleration on the console's axes, z up.
struct Motion {
  float qw = 1, qx = 0, qy = 0, qz = 0;
  float ax = 0, ay = 0, az = 1;  ///< g
};

struct PadState {
  std::array<bool, static_cast<std::size_t>(PadButton::Count)> buttons{};
  float lx = 0, ly = 0, rx = 0, ry = 0;  ///< -1..1, y up
  float lt = 0, rt = 0;                  ///< 0..1
  /// The bottom button is labelled B, as on Nintendo's own.
  bool nintendo_labels = false;
  std::optional<Motion> motion;

  bool& operator[](PadButton b) { return buttons[static_cast<std::size_t>(b)]; }
  bool operator[](PadButton b) const { return buttons[static_cast<std::size_t>(b)]; }
};

}  // namespace switchine
