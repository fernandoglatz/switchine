#pragma once

#include "console_model.h"
#include "key_mouse.h"
#include "mapping.h"

#include <filesystem>
#include <string>

namespace switchine {

/// Empty names mean automatic.
struct Settings {
  ConsoleModel console = ConsoleModel::Switch2;
  std::string camera;
  std::string video_mode;
  std::string audio_input;
  float volume = 1.0f;
  bool muted = false;
  std::string controller;
  MappingOptions mapping;
  bool pads = true;
  bool keyboard = true;
  KeyMouseOptions key_mouse;
  bool rumble = true;
  bool motion = true;
  bool fullscreen = false;
  bool vsync = false;
  bool status_bar = true;
  bool connect_at_start = true;
};

/// Never fails: what is missing or makes no sense takes its default, and a file
/// that cannot be read at all is kept beside it as .bad, said in @p warning.
Settings load_settings(const std::filesystem::path& file, std::string& warning);
bool save_settings(const std::filesystem::path& file, const Settings& settings);

}  // namespace switchine
