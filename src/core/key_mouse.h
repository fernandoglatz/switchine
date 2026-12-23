#pragma once

#include "mapping.h"

#include <array>
#include <bitset>
#include <cstdint>

namespace switchine {

/// What a key or mouse button does on the console.
enum class Action {
  A, B, X, Y, L, R, ZL, ZR, Plus, Minus, Home, Capture, C, GL, GR, LeftStick, RightStick,
  Up, Down, Left, Right,
  LeftUp, LeftDown, LeftLeft, LeftRight,
  RightUp, RightDown, RightLeft, RightRight,
  LeftModifier, RightModifier,  ///< held, the stick's keys tilt it part of the way
  Count
};
constexpr int kActionCount = static_cast<int>(Action::Count);

/// A code is a key's USB HID number (SDL's scancode), or kMouseCode plus a mouse
/// button (1 left, 2 middle, 3 right, 4 and 5 on the side). 0 is none.
constexpr int kMouseCode = 512;
constexpr int kCodeCount = kMouseCode + 16;

const char* action_name(Action action);  ///< for the screen
const char* action_id(Action action);    ///< for the settings file

using KeyBindings = std::array<int, kActionCount>;
KeyBindings default_bindings();
/// Gives @p action a key, 0 for none. A key does one thing: it is taken from
/// what it did before.
void rebind(KeyBindings& bindings, Action action, int code);

enum class MouseMode { Off, RightStick, Motion };

struct KeyMouseOptions {
  KeyBindings bindings = default_bindings();
  MouseMode mouse = MouseMode::RightStick;
  float sensitivity = 1.0f;
  bool invert_y = false;
  float modifier_range = 0.5f;
};

/// The keyboard and the mouse as a controller.
class KeyMouse {
 public:
  void key(int code, bool down);
  /// Mouse movement in pixels, y down, while the app holds the pointer.
  void move(float dx, float dy, std::int64_t now_ms);
  /// The window lost the keyboard: what is held will not be seen going up.
  void release_all();
  ConsoleInput sample(const KeyMouseOptions& options, std::int64_t now_ms);
  /// Point straight ahead again (MouseMode::Motion).
  void recenter() { yaw_ = pitch_ = 0; }

 private:
  std::bitset<kCodeCount> down_;
  float dx_ = 0, dy_ = 0;            // since the last sample
  float speed_x_ = 0, speed_y_ = 0;  // pixels per ms, smoothed
  std::int64_t moved_ms_ = -1000000;
  std::int64_t sampled_ms_ = 0;
  float yaw_ = 0, pitch_ = 0;        // radians
};

/// Two controllers as one: the buttons of both, the sticks added up. The motion
/// is the first one's, if it has any.
ConsoleInput combine(const ConsoleInput& a, const ConsoleInput& b);

}  // namespace switchine
