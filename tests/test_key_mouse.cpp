#include "core/key_mouse.h"
#include "core/settings.h"

#include <doctest.h>
#include <switch2con.h>

#include <cmath>
#include <set>

using namespace switchine;

namespace {
constexpr int kW = 26, kS = 22, kD = 7, kSpace = 44;
}

TEST_CASE("each action has a key of its own by default") {
  const auto keys = default_bindings();
  CHECK(std::set<int>(keys.begin(), keys.end()).size() == keys.size());
  std::set<std::string> ids;
  for (int i = 0; i < kActionCount; ++i) ids.insert(action_id(static_cast<Action>(i)));
  CHECK(ids.size() == static_cast<std::size_t>(kActionCount));
}

TEST_CASE("keys and mouse buttons press the console's") {
  KeyMouse km;
  KeyMouseOptions o;
  km.key(kSpace, true);
  km.key(kMouseCode + 1, true);
  CHECK(km.sample(o, 0).buttons == (S2C_BTN_B | S2C_BTN_ZR));
  km.key(kSpace, false);
  CHECK(km.sample(o, 1).buttons == S2C_BTN_ZR);
  km.key(-1, true);
  km.key(99999, true);
  km.release_all();
  CHECK(km.sample(o, 2).neutral());
  o.bindings[static_cast<int>(Action::A)] = 0;  // unbound: no key presses it
  km.key(0, true);
  CHECK(km.sample(o, 3).neutral());
}

TEST_CASE("direction keys tilt the stick, opposite ones cancel") {
  KeyMouse km;
  const KeyMouseOptions o;
  km.key(kW, true);
  CHECK(km.sample(o, 0).ly == 100);
  km.key(kD, true);
  CHECK(km.sample(o, 1).lx == 71);
  CHECK(km.sample(o, 2).ly == 71);
  km.key(kS, true);
  CHECK(km.sample(o, 3).ly == 0);
  CHECK(km.sample(o, 4).lx == 100);
}

TEST_CASE("the mouse tilts the right stick while it moves") {
  KeyMouse km;
  const KeyMouseOptions o;
  ConsoleInput in;
  std::int64_t t = 1000;
  for (int i = 0; i < 20; ++i, t += 4) {
    km.move(40, 0, t);
    in = km.sample(o, t);
  }
  CHECK(in.rx == 100);
  CHECK(in.ry == 0);
  in = km.sample(o, t + 45);
  CHECK(in.rx == 0);
  for (int i = 0; i < 20; ++i, t += 4) {
    km.move(0, 1, t + 100);
    in = km.sample(o, t + 100);
  }
  CHECK(in.ry < -18);  // down, gently, but past a game's dead zone
  CHECK(in.ry > -45);
}

TEST_CASE("the mouse as motion turns, stays where it is, and does not go over the top") {
  KeyMouse km;
  KeyMouseOptions o;
  o.mouse = MouseMode::Motion;
  km.move(-100, 0, 0);  // left
  Motion m = *km.sample(o, 0).motion;
  CHECK(2 * std::atan2(m.qz, m.qw) == doctest::Approx(0.25));
  CHECK(km.sample(o, 5000).motion->qz == m.qz);
  km.recenter();
  km.move(0, -100000, 5001);  // up
  m = *km.sample(o, 5001).motion;
  CHECK(m.az == doctest::Approx(std::cos(1.396)).epsilon(0.01));
  CHECK(m.ax > 0);
  CHECK(m.qw * m.qw + m.qx * m.qx + m.qy * m.qy + m.qz * m.qz == doctest::Approx(1));
  // Gravity where the orientation says: the console may check one with the other.
  CHECK(2 * (m.qx * m.qz - m.qw * m.qy) == doctest::Approx(m.ax));
  o.mouse = MouseMode::Off;
  km.move(50, 50, 5002);
  CHECK_FALSE(km.sample(o, 5002).motion);
}

TEST_CASE("two controllers play as one") {
  ConsoleInput a, b;
  a.buttons = S2C_BTN_A;
  a.lx = 80;
  b.buttons = S2C_BTN_B;
  b.lx = 80;
  b.motion = Motion{};
  const auto both = combine(a, b);
  CHECK(both.buttons == (S2C_BTN_A | S2C_BTN_B));
  CHECK(both.lx == 100);
  CHECK(both.motion);
}

TEST_CASE("changed keys are kept, impossible ones are not taken") {
  const auto file = std::filesystem::temp_directory_path() / "switchine-keys" / "settings.json";
  Settings s;
  s.key_mouse.bindings[static_cast<int>(Action::A)] = kMouseCode + 5;
  s.key_mouse.mouse = MouseMode::Motion;
  REQUIRE(save_settings(file, s));
  std::string warning;
  CHECK(load_settings(file, warning).key_mouse.bindings == s.key_mouse.bindings);
  CHECK(load_settings(file, warning).key_mouse.mouse == MouseMode::Motion);
  s.key_mouse.bindings[static_cast<int>(Action::A)] = 99999;
  REQUIRE(save_settings(file, s));
  CHECK(load_settings(file, warning).key_mouse.bindings == default_bindings());
  std::filesystem::remove_all(file.parent_path());
}
