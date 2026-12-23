#include "mapping.h"

#include <switch2con.h>

#include <algorithm>
#include <cmath>

namespace switchine {
namespace {

/// Round dead zone, then the rest of the way up to 100.
void map_stick(float x, float y, float dead_zone, int& out_x, int& out_y) {
  const float length = std::hypot(x, y);
  if (!std::isfinite(length) || length <= dead_zone) return;
  const float scale = std::min(1.0f, (length - dead_zone) / (1.0f - dead_zone)) / length;
  // A stick's corner may be past 1 on both axes: keep each within its range.
  out_x = static_cast<int>(std::lround(std::clamp(x * scale, -1.0f, 1.0f) * 100));
  out_y = static_cast<int>(std::lround(std::clamp(y * scale, -1.0f, 1.0f) * 100));
}

}  // namespace

ConsoleInput map_pad(const PadState& pad, const MappingOptions& options) {
  ConsoleInput out;
  const auto press = [&](PadButton from, std::uint32_t to) {
    if (pad[from]) out.buttons |= to;
  };
  if (options.layout == ButtonLayout::Label && !pad.nintendo_labels) {
    press(PadButton::South, S2C_BTN_A);
    press(PadButton::East, S2C_BTN_B);
    press(PadButton::West, S2C_BTN_X);
    press(PadButton::North, S2C_BTN_Y);
  } else {
    press(PadButton::South, S2C_BTN_B);
    press(PadButton::East, S2C_BTN_A);
    press(PadButton::West, S2C_BTN_Y);
    press(PadButton::North, S2C_BTN_X);
  }
  press(PadButton::Back, S2C_BTN_MINUS);
  press(PadButton::Start, S2C_BTN_PLUS);
  press(PadButton::Guide, S2C_BTN_HOME);
  press(PadButton::Misc, S2C_BTN_CAPTURE);
  press(PadButton::LeftStick, S2C_BTN_L_STICK_PRESS);
  press(PadButton::RightStick, S2C_BTN_R_STICK_PRESS);
  press(PadButton::LeftShoulder, S2C_BTN_L);
  press(PadButton::RightShoulder, S2C_BTN_R);
  press(PadButton::LeftPaddle, S2C_BTN_GL);
  press(PadButton::RightPaddle, S2C_BTN_GR);
  if (pad.lt > options.trigger_threshold) out.buttons |= S2C_BTN_ZL;
  if (pad.rt > options.trigger_threshold) out.buttons |= S2C_BTN_ZR;

  std::uint32_t combo = 0;
  if (options.combos && pad[PadButton::Back]) {
    if (pad[PadButton::Up]) combo |= S2C_BTN_HOME;
    if (pad[PadButton::Down]) combo |= S2C_BTN_CAPTURE;
    if (pad[PadButton::Right]) combo |= S2C_BTN_C;
  }
  if (combo) {
    out.buttons = (out.buttons & ~static_cast<std::uint32_t>(S2C_BTN_MINUS)) | combo;
  } else {
    press(PadButton::Up, S2C_BTN_DPAD_UP);
    press(PadButton::Down, S2C_BTN_DPAD_DOWN);
    press(PadButton::Left, S2C_BTN_DPAD_LEFT);
    press(PadButton::Right, S2C_BTN_DPAD_RIGHT);
  }

  map_stick(pad.lx, pad.ly, options.dead_zone, out.lx, out.ly);
  map_stick(pad.rx, pad.ry, options.dead_zone, out.rx, out.ry);
  out.motion = pad.motion;
  return out;
}

}  // namespace switchine
