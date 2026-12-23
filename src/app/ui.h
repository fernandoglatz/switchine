#pragma once

#include "audio.h"
#include "console/console_link.h"
#include "core/settings.h"
#include "core/shortcuts.h"
#include "input.h"
#include "video.h"

#include <optional>
#include <string>

namespace switchine {

/// The menu, the messages over the picture and the windows. What the person
/// changes goes to @c settings, and @c changed says so.
enum class Page { General, System, Graphics, Audio, Controls };

std::string key_name(int code);
void apply_theme();

struct Ui {
  Settings& settings;
  ConsoleLink& link;
  Video& video;
  Audio& audio;
  Input& input;

  std::string notice{};       ///< shown until dismissed
  std::string message{};      ///< shown for a moment
  Uint64 message_until = 0;
  bool changed = false;
  bool quit = false;
  bool mouse_held = false;
  bool open_config = false;
  bool show_about = false;
  Page page = Page::General;
  bool show_test = false;
  bool ask_pair = false;
  std::optional<Action> binding{};  ///< waiting for the key of this action

  // Asked of the main loop, which clears them.
  bool open_folder = false;
  bool open_screenshots = false;
  bool take_screenshot = false;
  bool take_mouse = false;
  int picture_height = 0;  ///< the window is to fit a picture this high

  void draw(bool bars_visible);
  void perform(Shortcut shortcut);
  /// Takes the key or mouse button being waited for. True when it was one.
  bool bind(const SDL_Event& event);

 private:
  void menu(const ConsoleStatus& console);
  void status_bar(const ConsoleStatus& console, const VideoStatus& picture);
  void problems(const ConsoleStatus& console, const VideoStatus& picture, float bottom);
  void about_dialog();
  // config.cpp
  void config_dialog(const ConsoleStatus& console, const VideoStatus& picture);
  void player_page();
  void advanced_page();
  void bind_button(Action action, const char* label);
  void bind_cross(const Action (&actions)[4], const char* const (&names)[4]);
  void test_window();
  void pair_dialog(const ConsoleStatus& console);

 public:
  Settings draft{};  ///< what the Configure window shows, until OK or Apply
};

}  // namespace switchine
