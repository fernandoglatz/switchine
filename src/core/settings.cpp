#include "settings.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <system_error>

namespace switchine {
namespace {

using nlohmann::json;
namespace fs = std::filesystem;

void read(const json& j, const char* key, std::string& out) {
  if (const auto it = j.find(key); it != j.end() && it->is_string()) out = it->get<std::string>();
}
void read(const json& j, const char* key, bool& out) {
  if (const auto it = j.find(key); it != j.end() && it->is_boolean()) out = it->get<bool>();
}
void read(const json& j, const char* key, float& out, float low, float high) {
  if (const auto it = j.find(key); it != j.end() && it->is_number()) {
    out = std::clamp(it->get<float>(), low, high);
  }
}

}  // namespace

Settings load_settings(const fs::path& file, std::string& warning) {
  Settings s;
  warning.clear();
  std::error_code ec;
  if (!fs::exists(file, ec)) return s;
  json j;
  {
    std::ifstream in(file, std::ios::binary);
    j = json::parse(in, nullptr, false);
  }
  if (!j.is_object()) {
    fs::path bad = file;
    bad += ".bad";
    fs::rename(file, bad, ec);
    warning = "The settings file could not be read, so the defaults are used.";
    if (!ec) warning += " The old file was kept as " + bad.filename().string() + ".";
    return s;
  }
  std::string console;
  read(j, "console", console);
  s.console = console == "switch" ? ConsoleModel::Switch : ConsoleModel::Switch2;
  read(j, "camera", s.camera);
  read(j, "videoMode", s.video_mode);
  read(j, "audioInput", s.audio_input);
  read(j, "volume", s.volume, 0, 1);
  read(j, "muted", s.muted);
  read(j, "controller", s.controller);
  std::string layout;
  read(j, "buttonLayout", layout);
  s.mapping.layout = layout == "label" ? ButtonLayout::Label : ButtonLayout::Position;
  read(j, "deadZone", s.mapping.dead_zone, 0, 0.5f);
  read(j, "triggerThreshold", s.mapping.trigger_threshold, 0.05f, 0.95f);
  read(j, "buttonCombinations", s.mapping.combos);
  read(j, "controllers", s.pads);
  read(j, "keyboard", s.keyboard);
  std::string mouse;
  read(j, "mouse", mouse);
  s.key_mouse.mouse = mouse == "off" ? MouseMode::Off : mouse == "motion" ? MouseMode::Motion : MouseMode::RightStick;
  read(j, "mouseSensitivity", s.key_mouse.sensitivity, 0.1f, 5);
  read(j, "mouseInvertY", s.key_mouse.invert_y);
  read(j, "modifierRange", s.key_mouse.modifier_range, 0.05f, 1);
  // Version 1 had other keys to start with, and wrote them all down: its keys
  // would hide the ones of today.
  float version = 1;
  read(j, "version", version, 1, 1000);
  if (const auto keys = j.find("keys"); version >= 2 && keys != j.end() && keys->is_object()) {
    for (int i = 0; i < kActionCount; ++i) {
      const auto it = keys->find(action_id(static_cast<Action>(i)));
      if (it != keys->end() && it->is_number_integer()) {
        const auto code = it->get<std::int64_t>();
        if (code >= 0 && code < kCodeCount) s.key_mouse.bindings[i] = static_cast<int>(code);
      }
    }
  }
  read(j, "rumble", s.rumble);
  read(j, "motion", s.motion);
  read(j, "fullscreen", s.fullscreen);
  read(j, "verticalSync", s.vsync);
  read(j, "statusBar", s.status_bar);
  read(j, "connectAtStart", s.connect_at_start);
  return s;
}

bool save_settings(const fs::path& file, const Settings& s) {
  json keys = json::object();
  for (int i = 0; i < kActionCount; ++i) keys[action_id(static_cast<Action>(i))] = s.key_mouse.bindings[i];
  const MouseMode mode = s.key_mouse.mouse;
  const json j{
      {"version", 2},
      {"console", s.console == ConsoleModel::Switch ? "switch" : "switch2"},
      {"camera", s.camera},
      {"videoMode", s.video_mode},
      {"audioInput", s.audio_input},
      {"volume", s.volume},
      {"muted", s.muted},
      {"controller", s.controller},
      {"buttonLayout", s.mapping.layout == ButtonLayout::Label ? "label" : "position"},
      {"deadZone", s.mapping.dead_zone},
      {"triggerThreshold", s.mapping.trigger_threshold},
      {"buttonCombinations", s.mapping.combos},
      {"controllers", s.pads},
      {"keyboard", s.keyboard},
      {"mouse", mode == MouseMode::Off ? "off" : mode == MouseMode::Motion ? "motion" : "stick"},
      {"mouseSensitivity", s.key_mouse.sensitivity},
      {"mouseInvertY", s.key_mouse.invert_y},
      {"modifierRange", s.key_mouse.modifier_range},
      {"keys", keys},
      {"rumble", s.rumble},
      {"motion", s.motion},
      {"fullscreen", s.fullscreen},
      {"verticalSync", s.vsync},
      {"statusBar", s.status_bar},
      {"connectAtStart", s.connect_at_start},
  };
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  // Beside it first: a crash half way leaves the old file whole.
  fs::path fresh = file;
  fresh += ".new";
  {
    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
    out << j.dump(2, ' ', false, json::error_handler_t::replace) << '\n';
    if (!out.flush()) return false;
  }
  fs::rename(fresh, file, ec);
  return !ec;
}

}  // namespace switchine
