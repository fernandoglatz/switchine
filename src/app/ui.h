#pragma once

#include "audio.h"
#include "console/console_link.h"
#include "core/settings.h"
#include "input.h"
#include "video.h"

#include <optional>
#include <string>

namespace switchine {

/// The menu, the messages over the picture and the windows. What the person
/// changes goes to @c settings, and @c changed says so.
struct Ui {
  Settings& settings;
  ConsoleLink& link;
  Video& video;
  Audio& audio;
  Input& input;

  std::string notice{};       ///< shown until dismissed
  bool changed = false;
  bool quit = false;
  bool mouse_held = false;
  bool show_keys = false;
  bool show_test = false;
  bool ask_pair = false;
  std::optional<Action> binding{};  ///< waiting for the key of this action

  void draw(bool menu_visible);
  /// Takes the key or mouse button being waited for. True when it was one.
  bool bind(const SDL_Event& event);

 private:
  void menu(const ConsoleStatus& console, const VideoStatus& picture);
  void problems(const ConsoleStatus& console, const VideoStatus& picture);
  void keys_window();
  void test_window();
  void pair_dialog(const ConsoleStatus& console);
};

}  // namespace switchine
