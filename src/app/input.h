#pragma once

#include "console/console_link.h"
#include "core/input_pacer.h"
#include "core/key_mouse.h"
#include "core/motion_fusion.h"
#include "core/rumble_gate.h"
#include "core/settings.h"

#include <SDL3/SDL.h>

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace switchine {

/// Reads the controllers, the keyboard and the mouse, and keeps the console
/// told, every 4 ms on a thread of its own, whatever the screen is doing.
class Input {
 public:
  explicit Input(ConsoleLink& link);
  ~Input();
  Input(const Input&) = delete;
  Input& operator=(const Input&) = delete;

  void configure(const Settings& settings);
  /// The main thread's events. Keys go down only while @p playing.
  void handle(const SDL_Event& event, bool playing);
  /// While held, the mouse belongs to the game.
  void hold_mouse(bool held);
  void release_all();
  void recenter();

  std::vector<std::string> pads() const;
  std::string active_pad() const;  ///< empty when there is none
  bool active_has_motion() const;
  /// What the console is being told now, for the controller test.
  ConsoleInput current() const;

 private:
  struct Pad {
    SDL_Gamepad* handle = nullptr;
    std::string name;
    bool gyro = false;
  };

  static bool SDLCALL on_event(void* self, SDL_Event* event);
  void run();
  PadState read(const Pad& pad) const;
  void enable_motion(Pad& pad);

  ConsoleLink& link_;

  // Never held while SDL calls back: on_event() takes motion_mutex_ alone.
  mutable std::mutex mutex_;
  std::map<SDL_JoystickID, Pad> pads_;
  SDL_JoystickID active_ = 0;
  Settings settings_;
  KeyMouse key_mouse_;
  bool mouse_held_ = false;
  ConsoleInput current_;

  std::mutex motion_mutex_;
  std::map<SDL_JoystickID, MotionFusion> motion_;

  std::mutex rumble_mutex_;
  RumbleGate gate_;

  std::atomic<bool> stop_{false};
  std::thread thread_;
};

}  // namespace switchine
