#pragma once

#include "pad_state.h"

#include <cstdint>
#include <optional>

namespace switchine {

/// What the console is told: switch2con's button bits, sticks -100..100, y up.
struct ConsoleInput {
  std::uint32_t buttons = 0;
  int lx = 0, ly = 0, rx = 0, ry = 0;
  std::optional<Motion> motion;

  bool neutral() const { return buttons == 0 && !lx && !ly && !rx && !ry; }
  bool same_controls(const ConsoleInput& o) const {
    return buttons == o.buttons && lx == o.lx && ly == o.ly && rx == o.rx && ry == o.ry;
  }
};

enum class ButtonLayout {
  Position,  ///< the bottom button is the console's bottom button, B
  Label      ///< the button that says A is A
};

struct MappingOptions {
  ButtonLayout layout = ButtonLayout::Position;
  float dead_zone = 0.10f;
  float trigger_threshold = 0.30f;
  /// Back with a direction: up HOME, down Capture, right C. For pads, and
  /// streams, whose Guide button does not get here.
  bool combos = false;
};

ConsoleInput map_pad(const PadState& pad, const MappingOptions& options);

}  // namespace switchine
