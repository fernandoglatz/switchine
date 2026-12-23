#include "pro_controller.h"

#include "input_pacer.h"

#include <switch2con.h>

#include <algorithm>
#include <cmath>
#include <cstring>

// The protocol as documented in dekuNukem's Nintendo_Switch_Reverse_Engineering.

namespace switchine {
namespace {

constexpr float kStickReach = 1536;      // of 2048, each way from the middle
constexpr float kAccelUnits = 4096;      // per g
constexpr float kGyroUnits = 13371.0f / 936.0f;  // per degree a second
constexpr float kDegrees = 57.29578f;
constexpr std::size_t kAnswerData = 15;  // where an answer's data starts in a report

void put12(std::uint8_t* to, int x, int y) {
  to[0] = static_cast<std::uint8_t>(x & 0xff);
  to[1] = static_cast<std::uint8_t>((x >> 8) | ((y & 0x0f) << 4));
  to[2] = static_cast<std::uint8_t>(y >> 4);
}

void put16(std::uint8_t* to, float value) {
  const auto v = static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(std::clamp(value, -32767.0f, 32767.0f))));
  to[0] = static_cast<std::uint8_t>(v & 0xff);
  to[1] = static_cast<std::uint8_t>(v >> 8);
}

int stick(int percent) {
  return 2048 + static_cast<int>(std::lround(static_cast<float>(std::clamp(percent, -100, 100)) * kStickReach / 100));
}

/// What the controller's memory holds: the parts the console asks for, 0xff elsewhere.
std::uint8_t memory(std::uint32_t address) {
  struct Part {
    std::uint32_t at;
    std::uint8_t size;
    std::uint8_t bytes[24];
  };
  static constexpr Part kParts[] = {
      // Motion: nothing to correct, and the units used in put_motion.
      {0x6020, 24, {0, 0, 0, 0, 0, 0, 0x00, 0x40, 0x00, 0x40, 0x00, 0x40, 0, 0, 0, 0, 0, 0, 0x3b, 0x34, 0x3b, 0x34, 0x3b, 0x34}},
      // Sticks, two 12-bit numbers in three bytes: 0x800 in the middle, 0x600 (kStickReach) each way.
      // Left: above the middle, the middle, below. Right: middle, below, above.
      {0x603d, 9, {0x00, 0x06, 0x60, 0x00, 0x08, 0x80, 0x00, 0x06, 0x60}},
      {0x6046, 9, {0x00, 0x08, 0x80, 0x00, 0x06, 0x60, 0x00, 0x06, 0x60}},
      // Colours: body, buttons.
      {0x6050, 6, {0x2d, 0x2d, 0x2d, 0xe6, 0xe6, 0xe6}},
      // What the accelerometer says lying flat, then the sticks' dead zone and range.
      {0x6080, 6, {0x00, 0x00, 0x00, 0x00, 0x00, 0x10}},
      {0x6086, 18, {0x0f, 0x30, 0x61, 0x96, 0x30, 0xf3, 0xd4, 0x14, 0x54, 0x41, 0x15, 0x54, 0xc7, 0x79, 0x9c, 0x33, 0x36, 0x63}},
      {0x6098, 18, {0x0f, 0x30, 0x61, 0x96, 0x30, 0xf3, 0xd4, 0x14, 0x54, 0x41, 0x15, 0x54, 0xc7, 0x79, 0x9c, 0x33, 0x36, 0x63}},
  };
  for (const Part& part : kParts) {
    if (address >= part.at && address - part.at < part.size) return part.bytes[address - part.at];
  }
  return 0xff;
}

float amplitude(int code) {
  if (code <= 0) return 0;
  const auto c = static_cast<float>(code);
  if (code >= 32) return std::min(1.0f, std::exp2(c / 32) / 8.7f);
  if (code >= 16) return std::exp2(c / 16) / 17;
  return c * 0.0073f;
}

}  // namespace

float rumble_strength(const std::uint8_t* data) {
  // Two tones at once: the stronger is the one to be felt.
  const int high = data[1] >> 1;
  const int low = (data[3] - 0x40) * 2 + (data[2] >> 7);
  return std::max(amplitude(high), amplitude(low));
}

std::optional<ProController::Rumble> ProController::receive(std::uint8_t id, const std::uint8_t* data, std::size_t size) {
  heard_ = true;
  if ((id != 0x01 && id != 0x10) || size < 9) return std::nullopt;
  if (id == 0x01 && size >= 10) command(data[9], data + 10, size - 10);
  return Rumble{rumble_strength(data + 1), rumble_strength(data + 5)};
}

void ProController::command(std::uint8_t id, const std::uint8_t* data, std::size_t size) {
  const auto arg = [&](std::size_t i) { return i < size ? data[i] : std::uint8_t{0}; };
  Answer a;
  a.command = id;
  switch (id) {
    case 0x02: {  // who are you: firmware, Pro Controller, address, colours in memory
      a.ack = 0x82;
      const std::uint8_t head[] = {0x03, 0x8b, 0x03, 0x02};
      std::copy(std::begin(head), std::end(head), a.data.begin());
      std::copy(address_.begin(), address_.end(), a.data.begin() + 4);
      a.data[10] = 0x01;
      a.data[11] = 0x01;
      break;
    }
    case 0x04:  // how long the pairing buttons were held: not at all
      a.ack = 0x83;
      break;
    case 0x10: {  // read memory
      a.ack = 0x90;
      const std::uint32_t from = arg(0) | arg(1) << 8 | arg(2) << 16 | static_cast<std::uint32_t>(arg(3)) << 24;
      const auto count = std::min<std::uint8_t>(arg(4), 0x1d);
      for (std::size_t i = 0; i < 4; ++i) a.data[i] = arg(i);
      a.data[4] = count;
      for (std::uint8_t i = 0; i < count; ++i) a.data[5 + i] = memory(from + i);
      break;
    }
    case 0x21: {  // NFC, which it does not have to offer
      a.ack = 0xa0;
      const std::uint8_t state[] = {0x01, 0x00, 0xff, 0x00, 0x08, 0x00, 0x1b, 0x01};
      std::copy(std::begin(state), std::end(state), a.data.begin());
      a.data[33] = 0xc8;
      break;
    }
    case 0x30:  // player lights, lit or blinking
      player_ = arg(0);
      break;
    case 0x31:
      a.ack = 0xb0;
      a.data[0] = player_;
      break;
    case 0x40:
      motion_on_ = arg(0) != 0;
      last_motion_.reset();
      break;
    case 0x48:
      a.ack = 0x82;
      break;
    case 0x50:  // battery, in units of 2.5 mV: full
      a.ack = 0xd0;
      a.data[0] = 0x90;
      a.data[1] = 0x06;
      break;
    default:
      break;
  }
  // The console asks again for what it got no answer to: this is only a guard.
  if (answers_.size() < 32) answers_.push_back(a);
}

void ProController::input(const ConsoleInput& input, std::int64_t now_ms) {
  if (!input.same_controls(input_)) changed_ = true;
  pressed_ |= input.buttons;
  input_ = input;
  input_ms_ = now_ms;
}

bool ProController::due(std::int64_t now_ms) const {
  if (!answers_.empty()) return true;
  const std::int64_t since = now_ms - sent_ms_;
  if (!heard_) return since >= kFirstMs;
  if (!ready()) return since >= kIdleMs;
  const bool held_too_long = !input_.neutral() && now_ms - input_ms_ > kLeaseMs;
  return since >= (motion_on_ || changed_ || held_too_long ? kReportMs : kIdleMs);
}

ProController::Report ProController::next(std::int64_t now_ms) {
  Report report{};
  if (!answers_.empty()) {
    const Answer& a = answers_.front();
    report[0] = 0x21;
    report[13] = a.ack;
    report[14] = a.command;
    std::copy(a.data.begin(), a.data.end(), report.begin() + kAnswerData);
    answers_.pop_front();
    put_input(report, now_ms);
    return report;
  }
  report[0] = 0x30;
  put_input(report, now_ms);
  if (motion_on_) put_motion(report, now_ms);
  sent_ms_ = now_ms;
  return report;
}

void ProController::put_input(Report& report, std::int64_t now_ms) {
  // An app that stopped talking must not leave a button held.
  if (now_ms - input_ms_ > kLeaseMs) {
    const auto motion = input_.motion;
    input_ = {};
    input_.motion = motion;
  }
  const std::uint32_t down = input_.buttons | pressed_;
  pressed_ = 0;
  changed_ = false;

  report[1] = static_cast<std::uint8_t>(now_ms / 5);
  report[2] = 0x90;  // battery full
  struct Bit {
    std::uint32_t button;
    std::uint8_t byte, bit;
  };
  static constexpr Bit kBits[] = {
      {S2C_BTN_Y, 3, 0x01}, {S2C_BTN_X, 3, 0x02}, {S2C_BTN_B, 3, 0x04}, {S2C_BTN_A, 3, 0x08},
      {S2C_BTN_R, 3, 0x40}, {S2C_BTN_ZR, 3, 0x80},
      {S2C_BTN_MINUS, 4, 0x01}, {S2C_BTN_PLUS, 4, 0x02}, {S2C_BTN_R_STICK_PRESS, 4, 0x04},
      {S2C_BTN_L_STICK_PRESS, 4, 0x08}, {S2C_BTN_HOME, 4, 0x10}, {S2C_BTN_CAPTURE, 4, 0x20},
      {S2C_BTN_DPAD_DOWN, 5, 0x01}, {S2C_BTN_DPAD_UP, 5, 0x02}, {S2C_BTN_DPAD_RIGHT, 5, 0x04},
      {S2C_BTN_DPAD_LEFT, 5, 0x08}, {S2C_BTN_L, 5, 0x40}, {S2C_BTN_ZL, 5, 0x80},
  };
  for (const Bit& b : kBits) {
    if (down & b.button) report[b.byte] |= b.bit;
  }
  put12(&report[6], stick(input_.lx), stick(input_.ly));
  put12(&report[9], stick(input_.rx), stick(input_.ry));
  report[12] = 0x80;
}

void ProController::put_motion(Report& report, std::int64_t now_ms) {
  const Motion now = input_.motion.value_or(Motion{});
  float turn[3] = {0, 0, 0};
  const std::int64_t gap = now_ms - last_motion_ms_;
  if (last_motion_ && gap > 0 && gap <= 100) {
    // How far it turned since the last report, on its own axes: the console adds
    // the reports up, so nothing between two of them is lost.
    const Motion& p = *last_motion_;
    float w = p.qw * now.qw + p.qx * now.qx + p.qy * now.qy + p.qz * now.qz;
    float v[3] = {p.qw * now.qx - p.qx * now.qw - p.qy * now.qz + p.qz * now.qy,
        p.qw * now.qy + p.qx * now.qz - p.qy * now.qw - p.qz * now.qx,
        p.qw * now.qz - p.qx * now.qy + p.qy * now.qx - p.qz * now.qw};
    if (w < 0) {
      w = -w;
      for (float& f : v) f = -f;
    }
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    const float angle = 2 * std::atan2(length, w);
    const float rate = angle * kDegrees * 1000 / static_cast<float>(gap);
    // Faster than it can say is no turn: the motion was recentred.
    if (length > 1e-7f && rate < 2000) {
      for (int i = 0; i < 3; ++i) turn[i] = v[i] / length * rate;
    }
  }
  last_motion_ = now;
  last_motion_ms_ = now_ms;
  const float accel[3] = {now.ax, now.ay, now.az};
  for (std::size_t sample = 0; sample < 3; ++sample) {
    std::uint8_t* to = &report[13 + sample * 12];
    for (std::size_t i = 0; i < 3; ++i) {
      put16(to + i * 2, accel[i] * kAccelUnits);
      put16(to + 6 + i * 2, turn[i] * kGyroUnits);
    }
  }
}

}  // namespace switchine
