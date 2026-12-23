#include "core/key_mouse.h"
#include "core/settings.h"
#include "core/shortcuts.h"

#include <doctest.h>
#include <switch2con.h>

#include <cmath>
#include <fstream>
#include <set>

using namespace switchine;

namespace {
constexpr int kW = 26, kS = 22, kD = 7, kSpace = 44, kX = 27, kShift = 225;
}

TEST_CASE("each action has a key of its own by default") {
  const auto keys = default_bindings();
  std::set<int> used;
  for (const int key : keys) {
    if (key) CHECK(used.insert(key).second);
    CHECK_FALSE(reserved_key(key));
  }
  std::set<std::string> ids;
  for (int i = 0; i < kActionCount; ++i) ids.insert(action_id(static_cast<Action>(i)));
  CHECK(ids.size() == static_cast<std::size_t>(kActionCount));
}

TEST_CASE("a key given to another action leaves the one it had") {
  auto keys = default_bindings();
  const auto of = [&](Action a) { return keys[static_cast<int>(a)]; };
  rebind(keys, Action::A, kX);
  CHECK(of(Action::A) == kX);
  CHECK(of(Action::B) == 0);
  rebind(keys, Action::A, kX);
  CHECK(of(Action::A) == kX);
  rebind(keys, Action::X, 0);
  CHECK(of(Action::X) == 0);
  CHECK(of(Action::B) == 0);
  const auto before = keys;
  rebind(keys, Action::Y, kCodeCount);
  rebind(keys, Action::Y, -1);
  CHECK(keys == before);
}

TEST_CASE("keys and mouse buttons press the console's") {
  KeyMouse km;
  KeyMouseOptions o;
  rebind(o.bindings, Action::B, kSpace);
  rebind(o.bindings, Action::ZR, kMouseCode + 1);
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

TEST_CASE("the modifier tilts the stick part of the way") {
  KeyMouse km;
  KeyMouseOptions o;
  km.key(kW, true);
  km.key(kShift, true);
  CHECK(km.sample(o, 0).ly == 50);
  o.modifier_range = 0.25f;
  CHECK(km.sample(o, 1).ly == 25);
  km.key(kShift, false);
  CHECK(km.sample(o, 2).ly == 100);
  km.key(12, true);  // right stick up: its modifier has no key, so nothing holds it
  CHECK(km.sample(o, 3).ry == 100);
}

TEST_CASE("shortcuts are found, and yield to keys the game was given") {
  auto keys = default_bindings();
  constexpr int kP = 19, kF9 = 66, kF11 = 68, kEsc = 41, kEnter = 40, kEquals = 46;
  CHECK(find_shortcut(kF11, false, false, &keys) == Shortcut::Fullscreen);
  CHECK(find_shortcut(kEnter, false, true, &keys) == Shortcut::Fullscreen);
  CHECK(find_shortcut(kEnter, false, false, &keys) == Shortcut::None);
  CHECK(find_shortcut(kP, true, false, &keys) == Shortcut::Screenshot);
  CHECK(find_shortcut(kP, false, false, &keys) == Shortcut::None);
  CHECK(find_shortcut(kEsc, false, false, &keys) == Shortcut::ExitFullscreen);
  CHECK(find_shortcut(kEquals, false, false, &keys) == Shortcut::VolumeUp);
  rebind(keys, Action::A, kEsc);
  rebind(keys, Action::B, kEquals);
  CHECK(find_shortcut(kEsc, false, false, &keys) == Shortcut::None);
  CHECK(find_shortcut(kEquals, false, false, &keys) == Shortcut::None);
  CHECK(find_shortcut(kEquals, false, false, nullptr) == Shortcut::VolumeUp);
  rebind(keys, Action::X, 224);  // Ctrl plays: Ctrl+P must not take a picture, but the mouse can still be freed
  CHECK(find_shortcut(kP, true, false, &keys) == Shortcut::None);
  CHECK(find_shortcut(kF9, true, false, &keys) == Shortcut::Mouse);
  CHECK(reserved_key(kF11));
  CHECK_FALSE(reserved_key(kF9));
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
  // The first version's keys are not taken over.
  std::ofstream(file) << R"({"keys": {"a": 8}, "volume": 0.5})";
  CHECK(load_settings(file, warning).key_mouse.bindings == default_bindings());
  CHECK(load_settings(file, warning).volume == 0.5f);
  std::filesystem::remove_all(file.parent_path());
}
