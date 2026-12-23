#include "core/input_pacer.h"
#include "core/pro_controller.h"

#include <doctest.h>
#include <switch2con.h>

#include <cmath>
#include <vector>

using namespace switchine;

namespace {

using Bytes = std::vector<std::uint8_t>;
constexpr std::uint8_t kQuiet[] = {0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40};

struct Console {
  ProController pad{{0x11, 0x22, 0x33, 0x44, 0x55, 0x66}};
  std::int64_t now = 100000;

  ProController::Report ask(std::uint8_t command, Bytes args = {}) {
    Bytes data{0};
    data.insert(data.end(), std::begin(kQuiet), std::end(kQuiet));
    data.push_back(command);
    data.insert(data.end(), args.begin(), args.end());
    pad.receive(0x01, data.data(), data.size());
    REQUIRE(pad.due(now));
    const auto report = pad.next(now);
    CHECK(report[0] == 0x21);
    CHECK((report[13] & 0x80) != 0);
    CHECK(report[14] == command);
    return report;
  }
  Bytes read(std::uint32_t address, std::uint8_t size) {
    const auto r = ask(0x10, {static_cast<std::uint8_t>(address), static_cast<std::uint8_t>(address >> 8), 0, 0, size});
    CHECK(r[13] == 0x90);
    CHECK(r[15] == (address & 0xff));
    CHECK(r[16] == address >> 8);
    CHECK(r[19] == size);
    return {r.begin() + 20, r.begin() + 20 + size};
  }
  /// The wait for the next report that is no answer.
  std::int64_t wait() {
    const auto from = now;
    while (!pad.due(now)) ++now;
    return now - from;
  }
};

int s16(const ProController::Report& r, std::size_t at) { return static_cast<std::int16_t>(r[at] | r[at + 1] << 8); }
int low12(const std::uint8_t* b) { return b[0] | (b[1] & 0x0f) << 8; }
int high12(const std::uint8_t* b) { return b[1] >> 4 | b[2] << 4; }

ConsoleInput pressing(std::uint32_t buttons) {
  ConsoleInput in;
  in.buttons = buttons;
  return in;
}

/// Turned by so many degrees around z.
Motion yaw(float degrees) {
  Motion m;
  m.qw = std::cos(degrees / 2 / 57.29578f);
  m.qz = std::sin(degrees / 2 / 57.29578f);
  return m;
}

}  // namespace

TEST_CASE("it says it is a Pro Controller, with the adapter's address") {
  Console c;
  const auto r = c.ask(0x02);
  CHECK(r[13] == 0x82);
  CHECK(r[17] == 0x03);
  CHECK(Bytes(r.begin() + 19, r.begin() + 25) == Bytes{0x11, 0x22, 0x33, 0x44, 0x55, 0x66});
}

TEST_CASE("every command is answered once, in order, also the unknown and the cut short") {
  Console c;
  for (int command = 0; command < 256; ++command) c.ask(static_cast<std::uint8_t>(command));
  Bytes data(10);
  for (const std::uint8_t command : {0x03, 0x48}) {
    data[9] = command;
    c.pad.receive(0x01, data.data(), data.size());
  }
  CHECK(c.pad.next(c.now)[14] == 0x03);
  CHECK(c.pad.next(c.now)[14] == 0x48);
  CHECK(c.pad.next(c.now)[0] == 0x30);
  for (std::size_t size = 0; size < 10; ++size) c.pad.receive(0x01, data.data(), size);
  CHECK(c.pad.next(c.now)[0] == 0x30);
}

TEST_CASE("a memory read is no longer than an answer holds, and unknown memory is empty") {
  Console c;
  CHECK(c.read(0x6000, 16) == Bytes(16, 0xff));
  CHECK(c.ask(0x10, {0, 0x60, 0, 0, 0xff})[19] == 0x1d);
}

TEST_CASE("the sticks reach exactly what their calibration says") {
  Console c;
  const Bytes cal = c.read(0x603d, 18);
  const int left_above = low12(&cal[0]), left_middle = low12(&cal[3]), left_below = low12(&cal[6]);
  const int right_middle = low12(&cal[9]), right_below = low12(&cal[12]), right_above = low12(&cal[15]);
  ConsoleInput in;
  in.lx = 100, in.ly = -100, in.rx = -100, in.ry = 100;
  c.pad.input(in, c.now);
  auto r = c.pad.next(c.now);
  CHECK(low12(&r[6]) == left_middle + left_above);
  CHECK(high12(&r[6]) == left_middle - left_below);
  CHECK(low12(&r[9]) == right_middle - right_below);
  CHECK(high12(&r[9]) == right_middle + right_above);
  c.pad.input({}, c.now);
  r = c.pad.next(c.now);
  CHECK(low12(&r[6]) == left_middle);
  CHECK(high12(&r[9]) == right_middle);
}

TEST_CASE("each button is its own bit, and those the first Switch lacks do nothing") {
  Console c;
  const std::uint32_t all[] = {S2C_BTN_Y, S2C_BTN_X, S2C_BTN_B, S2C_BTN_A, S2C_BTN_R, S2C_BTN_ZR, S2C_BTN_MINUS,
      S2C_BTN_PLUS, S2C_BTN_R_STICK_PRESS, S2C_BTN_L_STICK_PRESS, S2C_BTN_HOME, S2C_BTN_CAPTURE, S2C_BTN_DPAD_DOWN,
      S2C_BTN_DPAD_UP, S2C_BTN_DPAD_RIGHT, S2C_BTN_DPAD_LEFT, S2C_BTN_L, S2C_BTN_ZL};
  std::uint32_t seen = 0;
  const auto bits = [&](std::uint32_t button) {
    c.pad.input(pressing(button), c.now);
    const auto r = c.pad.next(c.now);
    return static_cast<std::uint32_t>(r[3] | r[4] << 8 | r[5] << 16);
  };
  for (const auto button : all) {
    const auto b = bits(button);
    CHECK(b != 0);
    CHECK((b & (b - 1)) == 0);
    CHECK((seen & b) == 0);
    seen |= b;
  }
  CHECK(bits(S2C_BTN_A) == 0x000008);
  CHECK(bits(S2C_BTN_HOME) == 0x001000);
  CHECK(bits(S2C_BTN_ZL) == 0x800000);
  CHECK(bits(S2C_BTN_GL | S2C_BTN_GR | S2C_BTN_C) == 0);
}

TEST_CASE("a tap between two reports is not lost, and a button is not held when the app goes quiet") {
  Console c;
  c.pad.input(pressing(S2C_BTN_A), c.now);
  c.pad.input({}, c.now + 4);
  CHECK(c.pad.next(c.now + 8)[3] == 0x08);
  CHECK(c.pad.next(c.now + 23)[3] == 0);

  c.pad.input(pressing(S2C_BTN_A), c.now);
  CHECK(c.pad.next(c.now)[3] == 0x08);
  CHECK(c.pad.next(c.now + kLeaseMs)[3] == 0x08);
  CHECK(c.pad.next(c.now + kLeaseMs + 1)[3] == 0);
}

TEST_CASE("it is slow until the console speaks, then quick only when there is something to say") {
  Console c;
  CHECK(c.wait() == 0);
  c.pad.next(c.now);
  CHECK(c.wait() == ProController::kFirstMs);
  c.pad.next(c.now);
  c.ask(0x03, {0x30});
  CHECK_FALSE(c.pad.ready());
  c.now += 1000;
  c.pad.next(c.now);
  CHECK(c.wait() == ProController::kIdleMs);

  c.ask(0x30, {0x01});
  CHECK(c.pad.ready());
  c.pad.next(c.now);
  CHECK(c.wait() == ProController::kIdleMs);
  c.pad.next(c.now);
  c.pad.input(pressing(S2C_BTN_A), c.now);
  CHECK(c.wait() == ProController::kReportMs);
  c.pad.next(c.now);
  c.ask(0x40, {0x01});
  CHECK(c.wait() == ProController::kReportMs);

  c.pad.connected();
  CHECK_FALSE(c.pad.ready());
  c.pad.next(c.now);
  CHECK(c.wait() == ProController::kFirstMs);
  CHECK(c.ask(0x02)[19] == 0x11);
}

TEST_CASE("motion comes only when asked for, in the units of the calibration") {
  Console c;
  ConsoleInput in;
  in.motion = yaw(0);
  c.pad.input(in, c.now);
  CHECK(s16(c.pad.next(c.now), 17) == 0);
  c.ask(0x40, {0x01});
  c.pad.next(c.now);

  const Bytes cal = c.read(0x6020, 24);
  const Bytes flat = c.read(0x6080, 6);
  // 1.5 degrees in 15 ms: 100 degrees a second.
  in.motion = yaw(1.5f);
  c.pad.input(in, c.now + 15);
  const auto r = c.pad.next(c.now + 15);
  const float per_unit = 936.0f / static_cast<float>(cal[22] | cal[23] << 8);
  for (std::size_t sample = 0; sample < 3; ++sample) {
    CHECK(s16(r, 13 + sample * 12) == 0);
    CHECK(s16(r, 17 + sample * 12) == (flat[4] | flat[5] << 8));
    CHECK(s16(r, 19 + sample * 12) == 0);
    CHECK(static_cast<float>(s16(r, 23 + sample * 12)) * per_unit == doctest::Approx(100).epsilon(0.01));
  }
  // Recentring is no turn, nor is a long silence.
  in.motion = yaw(120);
  c.pad.input(in, c.now + 30);
  CHECK(s16(c.pad.next(c.now + 30), 23) == 0);
  in.motion = yaw(130);
  c.pad.input(in, c.now + 500);
  CHECK(s16(c.pad.next(c.now + 500), 23) == 0);
}

TEST_CASE("rumble is read from both tones, and rest is rest") {
  const auto strength = [](std::uint8_t a, std::uint8_t b, std::uint8_t c, std::uint8_t d) {
    const std::uint8_t data[] = {a, b, c, d};
    return rumble_strength(data);
  };
  CHECK(strength(0x00, 0x01, 0x40, 0x40) == 0);
  CHECK(strength(0, 0, 0, 0) == 0);
  CHECK(strength(0x00, 0xc9, 0x40, 0x40) == doctest::Approx(1).epsilon(0.02));
  CHECK(strength(0x00, 0x01, 0x40, 0x72) == doctest::Approx(1).epsilon(0.02));
  CHECK(strength(0xff, 0xff, 0xff, 0xff) == 1);
  float last = 0;
  for (int code = 0; code <= 0xc8; code += 2) {
    const float now = strength(0, static_cast<std::uint8_t>(code), 0x40, 0x40);
    CHECK(now >= last);
    last = now;
  }

  Console c;
  Bytes data{0, 0x00, 0xc8, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40};
  const auto felt = c.pad.receive(0x10, data.data(), data.size());
  REQUIRE(felt.has_value());
  CHECK(felt->left > 0.9f);
  CHECK(felt->right == 0);
  CHECK_FALSE(c.pad.receive(0x10, data.data(), 8).has_value());
  CHECK_FALSE(c.pad.receive(0x11, data.data(), data.size()).has_value());
}
