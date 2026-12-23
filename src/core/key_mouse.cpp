#include "key_mouse.h"

#include <switch2con.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace switchine {
namespace {

struct ActionInfo {
  const char* name;
  const char* id;
  std::uint32_t button;
  int key;
};

constexpr int kMouseSide1 = kMouseCode + 4, kMouseSide2 = kMouseCode + 5;

// In the order of Action. The keys are USB HID numbers, the same as Eden's
// where it has one.
constexpr ActionInfo kActions[] = {
    {"A", "a", S2C_BTN_A, 6},                                       // C
    {"B", "b", S2C_BTN_B, 27},                                      // X
    {"X", "x", S2C_BTN_X, 25},                                      // V
    {"Y", "y", S2C_BTN_Y, 29},                                      // Z
    {"L", "l", S2C_BTN_L, 20},                                      // Q
    {"R", "r", S2C_BTN_R, 8},                                       // E
    {"ZL", "zl", S2C_BTN_ZL, 21},                                   // R
    {"ZR", "zr", S2C_BTN_ZR, 23},                                   // T
    {"Plus", "plus", S2C_BTN_PLUS, 16},                             // M
    {"Minus", "minus", S2C_BTN_MINUS, 17},                          // N
    {"Home", "home", S2C_BTN_HOME, 11},                             // H
    {"Capture", "capture", S2C_BTN_CAPTURE, 19},                    // P
    {"C (GameChat)", "c", S2C_BTN_C, 5},                            // B
    {"GL", "gl", S2C_BTN_GL, kMouseSide1},
    {"GR", "gr", S2C_BTN_GR, kMouseSide2},
    {"Left stick press", "leftStick", S2C_BTN_L_STICK_PRESS, 9},    // F
    {"Right stick press", "rightStick", S2C_BTN_R_STICK_PRESS, 10}, // G
    {"D-pad up", "up", S2C_BTN_DPAD_UP, 82},
    {"D-pad down", "down", S2C_BTN_DPAD_DOWN, 81},
    {"D-pad left", "left", S2C_BTN_DPAD_LEFT, 80},
    {"D-pad right", "right", S2C_BTN_DPAD_RIGHT, 79},
    {"Left stick up", "leftStickUp", 0, 26},                        // W
    {"Left stick down", "leftStickDown", 0, 22},                    // S
    {"Left stick left", "leftStickLeft", 0, 4},                     // A
    {"Left stick right", "leftStickRight", 0, 7},                   // D
    {"Right stick up", "rightStickUp", 0, 12},                      // I
    {"Right stick down", "rightStickDown", 0, 14},                  // K
    {"Right stick left", "rightStickLeft", 0, 13},                  // J
    {"Right stick right", "rightStickRight", 0, 15},                // L
    {"Left stick modifier", "leftStickModifier", 0, 225},           // Left Shift
    {"Right stick modifier", "rightStickModifier", 0, 0},
};
static_assert(std::size(kActions) == kActionCount);

constexpr std::int64_t kMouseStopMs = 40;
constexpr float kFullSpeed = 2.0f;           // pixels per ms that push the stick all the way
constexpr float kStickFloor = 0.18f;         // past the dead zone games have themselves
constexpr float kRadiansPerPixel = 0.0025f;  // MouseMode::Motion
constexpr float kMaxPitch = 1.396f;          // 80 degrees

}  // namespace

const char* action_name(Action action) { return kActions[static_cast<int>(action)].name; }
const char* action_id(Action action) { return kActions[static_cast<int>(action)].id; }

KeyBindings default_bindings() {
  KeyBindings out{};
  for (int i = 0; i < kActionCount; ++i) out[i] = kActions[i].key;
  return out;
}

void rebind(KeyBindings& bindings, Action action, int code) {
  if (code < 0 || code >= kCodeCount) return;
  if (code) std::replace(bindings.begin(), bindings.end(), code, 0);
  bindings[static_cast<int>(action)] = code;
}

void KeyMouse::key(int code, bool down) {
  if (code > 0 && code < kCodeCount) down_[code] = down;
}

void KeyMouse::move(float dx, float dy, std::int64_t now_ms) {
  if (!std::isfinite(dx) || !std::isfinite(dy)) return;
  dx_ += dx;
  dy_ += dy;
  moved_ms_ = now_ms;
}

void KeyMouse::release_all() {
  down_.reset();
  dx_ = dy_ = speed_x_ = speed_y_ = 0;
}

ConsoleInput KeyMouse::sample(const KeyMouseOptions& options, std::int64_t now_ms) {
  ConsoleInput out;
  const auto held = [&](Action a) { return down_[options.bindings[static_cast<int>(a)]]; };  // 0 is never down
  for (int i = 0; i < kActionCount; ++i) {
    if (kActions[i].button && down_[options.bindings[i]]) out.buttons |= kActions[i].button;
  }
  const auto stick = [&](Action up, Action down, Action left, Action right, Action modifier, int& x, int& y) {
    x = (held(right) - held(left)) * 100;
    y = (held(up) - held(down)) * 100;
    if (x && y) {  // a diagonal is no longer than the rest
      x = x * 71 / 100;
      y = y * 71 / 100;
    }
    if (held(modifier)) {
      x = static_cast<int>(std::lround(static_cast<float>(x) * options.modifier_range));
      y = static_cast<int>(std::lround(static_cast<float>(y) * options.modifier_range));
    }
  };
  stick(Action::LeftUp, Action::LeftDown, Action::LeftLeft, Action::LeftRight, Action::LeftModifier, out.lx, out.ly);
  stick(Action::RightUp, Action::RightDown, Action::RightLeft, Action::RightRight, Action::RightModifier, out.rx, out.ry);

  const float elapsed = static_cast<float>(std::clamp<std::int64_t>(now_ms - sampled_ms_, 1, 50));
  sampled_ms_ = now_ms;
  const float dx = std::exchange(dx_, 0.0f) * options.sensitivity;
  const float dy = std::exchange(dy_, 0.0f) * options.sensitivity * (options.invert_y ? -1.0f : 1.0f);

  if (options.mouse == MouseMode::RightStick) {
    // A mouse reports in steps: the speed is evened out over about 12 ms.
    const float weight = std::min(1.0f, elapsed / 12.0f);
    speed_x_ += (dx / elapsed - speed_x_) * weight;
    speed_y_ += (dy / elapsed - speed_y_) * weight;
    const float speed = std::hypot(speed_x_, speed_y_);
    if (now_ms - moved_ms_ >= kMouseStopMs || speed < 0.005f) {
      speed_x_ = speed_y_ = 0;
    } else {
      const float length = kStickFloor + (1 - kStickFloor) * std::min(1.0f, speed / kFullSpeed);
      ConsoleInput mouse;
      mouse.rx = static_cast<int>(std::lround(speed_x_ / speed * length * 100));
      mouse.ry = static_cast<int>(std::lround(-speed_y_ / speed * length * 100));
      out = combine(out, mouse);
    }
  } else if (options.mouse == MouseMode::Motion) {
    yaw_ = std::remainder(yaw_ - dx * kRadiansPerPixel, 6.2831853f);
    pitch_ = std::clamp(pitch_ - dy * kRadiansPerPixel, -kMaxPitch, kMaxPitch);
    // On the console's axes (x away, y left, z up): turned round z, then nose up,
    // which is a negative turn round y.
    const float cy = std::cos(yaw_ / 2), sy = std::sin(yaw_ / 2);
    const float cp = std::cos(-pitch_ / 2), sp = std::sin(-pitch_ / 2);
    Motion m;
    m.qw = cy * cp;
    m.qx = -sy * sp;
    m.qy = cy * sp;
    m.qz = sy * cp;
    m.ax = std::sin(pitch_);
    m.ay = 0;
    m.az = std::cos(pitch_);
    out.motion = m;
  }
  return out;
}

ConsoleInput combine(const ConsoleInput& a, const ConsoleInput& b) {
  const auto add = [](int x, int y) { return std::clamp(x + y, -100, 100); };
  ConsoleInput out;
  out.buttons = a.buttons | b.buttons;
  out.lx = add(a.lx, b.lx);
  out.ly = add(a.ly, b.ly);
  out.rx = add(a.rx, b.rx);
  out.ry = add(a.ry, b.ry);
  out.motion = a.motion ? a.motion : b.motion;
  return out;
}

}  // namespace switchine
