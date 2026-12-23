#include "core/device_match.h"
#include "core/input_pacer.h"
#include "core/mapping.h"
#include "core/motion_fusion.h"
#include "core/rumble_gate.h"
#include "core/settings.h"
#include "core/video_mode.h"

#include <doctest.h>
#include <switch2con.h>

#include <cmath>
#include <fstream>
#include <limits>

using namespace switchine;
namespace fs = std::filesystem;

namespace {

PadState pressing(std::initializer_list<PadButton> buttons) {
  PadState pad;
  for (const auto b : buttons) pad[b] = true;
  return pad;
}

struct TempDir {
  fs::path path = fs::temp_directory_path() / ("switchine-test-" + std::to_string(std::rand()));
  TempDir() { fs::create_directories(path); }
  ~TempDir() { fs::remove_all(path); }
};

}  // namespace

TEST_CASE("buttons go by position unless asked by label") {
  MappingOptions o;
  CHECK(map_pad(pressing({PadButton::South}), o).buttons == S2C_BTN_B);
  CHECK(map_pad(pressing({PadButton::East}), o).buttons == S2C_BTN_A);
  CHECK(map_pad(pressing({PadButton::West}), o).buttons == S2C_BTN_Y);
  CHECK(map_pad(pressing({PadButton::North}), o).buttons == S2C_BTN_X);
  o.layout = ButtonLayout::Label;
  CHECK(map_pad(pressing({PadButton::South}), o).buttons == S2C_BTN_A);
  CHECK(map_pad(pressing({PadButton::North}), o).buttons == S2C_BTN_Y);
  auto nintendo = pressing({PadButton::South});
  nintendo.nintendo_labels = true;
  CHECK(map_pad(nintendo, o).buttons == S2C_BTN_B);
}

TEST_CASE("sticks have a dead zone and reach the end") {
  PadState pad;
  pad.lx = 0.05f;
  pad.ly = -0.05f;
  pad.rx = 1.0f;
  auto in = map_pad(pad, {});
  CHECK(in.lx == 0);
  CHECK(in.ly == 0);
  CHECK(in.rx == 100);
  CHECK(in.ry == 0);
  pad.lx = -1.0f;
  pad.ly = 1.0f;
  in = map_pad(pad, {});
  CHECK(in.lx == -71);
  CHECK(in.ly == 71);
  pad.lx = std::numeric_limits<float>::quiet_NaN();
  CHECK(map_pad(pad, {}).lx == 0);
}

TEST_CASE("triggers are ZL and ZR past the threshold") {
  PadState pad;
  pad.lt = 0.2f;
  pad.rt = 0.8f;
  CHECK(map_pad(pad, {}).buttons == S2C_BTN_ZR);
}

TEST_CASE("Back with a direction stands in for HOME, Capture and C, when switched on") {
  const auto pad = pressing({PadButton::Back, PadButton::Up});
  CHECK(map_pad(pad, {}).buttons == (S2C_BTN_MINUS | S2C_BTN_DPAD_UP));
  MappingOptions o;
  o.combos = true;
  CHECK(map_pad(pad, o).buttons == S2C_BTN_HOME);
  CHECK(map_pad(pressing({PadButton::Back, PadButton::Down}), o).buttons == S2C_BTN_CAPTURE);
  CHECK(map_pad(pressing({PadButton::Back, PadButton::Right}), o).buttons == S2C_BTN_C);
  CHECK(map_pad(pressing({PadButton::Back}), o).buttons == S2C_BTN_MINUS);
}

TEST_CASE("a held button is repeated within its lease, neutral goes once") {
  static_assert(InputPacer::kRefreshMs * 3 < kLeaseMs);
  InputPacer pacer;
  ConsoleInput held;
  held.buttons = S2C_BTN_A;
  CHECK(pacer.due({}, 0));
  CHECK_FALSE(pacer.due({}, 5000));
  CHECK(pacer.due(held, 5001));
  CHECK_FALSE(pacer.due(held, 5050));
  CHECK(pacer.due(held, 5051));
  CHECK(pacer.due({}, 5052));  // unplugged while held: at once
  CHECK_FALSE(pacer.due({}, 6000));
  pacer.reset();
  CHECK(pacer.due({}, 6001));
}

TEST_CASE("motion goes no faster than the link") {
  InputPacer pacer;
  ConsoleInput moving;
  moving.motion = Motion{};
  CHECK(pacer.due(moving, 0));
  CHECK_FALSE(pacer.due(moving, 4));
  CHECK(pacer.due(moving, 5));
}

TEST_CASE("rumble passes changes, repeats a held one and never outlives the console") {
  RumbleGate gate;
  const auto event = [&](float low, float high, std::int64_t now) {
    gate.hear(low, high, now);
    return gate.tick(now);
  };
  CHECK_FALSE(event(0, 0, 0));
  auto c = event(0.5f, 0.2f, 10);
  REQUIRE(c);
  CHECK(c->low == 0.5f);
  CHECK(c->duration_ms == RumbleGate::kDurationMs);
  CHECK_FALSE(event(0.5f, 0.2f, 15));
  CHECK_FALSE(event(0.9f, 0.2f, 20));  // too soon after the last
  CHECK(event(0.9f, 0.2f, 25));
  CHECK_FALSE(event(0.9f, 0.2f, 100));
  CHECK(event(0.9f, 0.2f, 125));
  CHECK_FALSE(gate.tick(200));
  CHECK(gate.tick(225));
  c = gate.tick(325);  // 200 ms after the last event
  REQUIRE(c);
  CHECK(c->low == 0);
  CHECK(c->duration_ms == 0);
  CHECK_FALSE(gate.tick(1000));
  CHECK(event(std::numeric_limits<float>::infinity(), 7, 1001)->high == 1);
}

TEST_CASE("a pad at rest stays level although its gyroscope drifts") {
  MotionFusion fusion;
  fusion.accel(0, 9.80665f, 0);
  std::uint64_t t = 1;
  for (int i = 0; i < 250 * 60; ++i, t += 4'000'000) fusion.gyro(0.01f, 0.01f, -0.01f, t);
  const Motion m = fusion.sample();
  CHECK(m.az == doctest::Approx(1));
  CHECK(std::abs(m.qx) < 0.01f);
  CHECK(std::abs(m.qy) < 0.01f);
  CHECK(2 * std::asin(std::abs(m.qz)) < 0.03f);  // under 2 degrees round the upright axis
}

TEST_CASE("a quarter turn to the left reads as one, round the console's upright axis") {
  MotionFusion fusion;
  fusion.accel(0, 9.80665f, 0);
  std::uint64_t t = 1;
  const float rate = 3.14159265f;
  for (int i = 0; i <= 125; ++i, t += 4'000'000) fusion.gyro(0, rate, 0, t);
  const Motion m = fusion.sample();
  CHECK(2 * std::atan2(m.qz, m.qw) * 57.29578f == doctest::Approx(90).epsilon(0.02));
}

TEST_CASE("gravity rights a wrong tilt") {
  MotionFusion fusion;
  // Held nose up by 90 degrees: gravity's reaction points to the player.
  fusion.accel(0, 0, 9.80665f);
  std::uint64_t t = 1;
  for (int i = 0; i < 250 * 12; ++i, t += 4'000'000) fusion.gyro(0, 0, 0, t);
  const Motion m = fusion.sample();
  // Up, turned into the pad's own axes, is where it feels it.
  CHECK(2 * (m.qx * m.qz - m.qw * m.qy) == doctest::Approx(m.ax).epsilon(0.02));
}

TEST_CASE("the mode chosen is smooth, then sharp, then uncompressed") {
  const VideoMode raw1080{1920, 1080, 60, PixelKind::Raw}, jpg1080{1920, 1080, 60, PixelKind::Mjpeg},
      raw4k30{3840, 2160, 30, PixelKind::Raw}, jpg4k60{3840, 2160, 60, PixelKind::Mjpeg},
      raw720{1280, 720, 60, PixelKind::Raw}, raw1080slow{1920, 1080, 5, PixelKind::Raw};
  CHECK(choose_mode({}) == -1);
  CHECK(choose_mode({raw4k30, jpg1080, raw1080}) == 2);
  CHECK(choose_mode({raw4k30, jpg1080, raw720, raw1080slow}) == 1);
  CHECK(choose_mode({jpg4k60, raw720}) == 1);
  CHECK(choose_mode({jpg4k60}) == 0);
  CHECK(describe(jpg1080) == "1920x1080 60 fps MJPEG");
  CHECK(describe({1280, 720, 59.94f, PixelKind::Raw}) == "1280x720 60 fps");
}

TEST_CASE("the card's own sound is found, a microphone is not taken for it") {
  CHECK(match_audio("USB Video", {"Built-in Microphone", "Monitor of HDMI Output", "USB Digital Audio"}) == 2);
  CHECK(match_audio("Game Capture HD60 X", {"Microphone", "Digital Audio Interface (Game Capture HD60 X)"}) == 1);
  CHECK(match_audio("USB Video", {"Microphone (USB Audio Device)", "Headset"}) == -1);
  CHECK(match_audio("Integrated Webcam", {"Internal Digital Microphone"}) == -1);
  CHECK(match_capture_card({"Integrated Webcam", "USB3 Video"}) == 1);
  CHECK(match_capture_card({"Something else"}) == 0);
  CHECK(match_capture_card({}) == -1);
}

TEST_CASE("settings survive a round trip") {
  TempDir dir;
  const fs::path file = dir.path / "deeper" / "settings.json";
  Settings s;
  s.camera = "USB Video";
  s.console = ConsoleModel::Switch;
  s.volume = 0.25f;
  s.mapping.layout = ButtonLayout::Label;
  s.mapping.combos = true;
  s.motion = false;
  s.status_bar = false;
  s.muted = true;
  s.pads = false;
  s.key_mouse.modifier_range = 0.75f;
  REQUIRE(save_settings(file, s));
  std::string warning;
  const Settings r = load_settings(file, warning);
  CHECK(warning.empty());
  CHECK(r.camera == "USB Video");
  CHECK(r.volume == 0.25f);
  CHECK(r.console == ConsoleModel::Switch);
  CHECK(r.mapping.layout == ButtonLayout::Label);
  CHECK(r.mapping.combos);
  CHECK_FALSE(r.motion);
  CHECK_FALSE(r.status_bar);
  CHECK(r.muted);
  CHECK_FALSE(r.pads);
  CHECK(r.key_mouse.modifier_range == 0.75f);
}

TEST_CASE("damaged settings give the defaults, and the file is kept") {
  TempDir dir;
  const fs::path file = dir.path / "settings.json";
  std::string warning;
  CHECK(load_settings(file, warning).volume == 1);
  CHECK(warning.empty());
  std::ofstream(file) << "{\"volume\": 0.";
  CHECK(load_settings(file, warning).volume == 1);
  CHECK_FALSE(warning.empty());
  CHECK(fs::exists(dir.path / "settings.json.bad"));
  std::ofstream(file) << R"({"volume": 99, "camera": 5, "deadZone": "x"})";
  const Settings s = load_settings(file, warning);
  CHECK(warning.empty());
  CHECK(s.volume == 1);
  CHECK(s.console == ConsoleModel::Switch2);
  CHECK(s.camera.empty());
  CHECK(s.mapping.dead_zone == MappingOptions{}.dead_zone);
}
