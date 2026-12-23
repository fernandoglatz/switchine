#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

namespace switchine {

/// Plays the capture card's sound on the computer's own output.
class Audio {
 public:
  ~Audio() { close(); }

  /// Opens, changes or closes as needed. Call when a device came or went, or a
  /// setting changed. @p wanted empty: the input that belongs to @p camera.
  void update(const std::string& wanted, const std::string& camera);
  void set_volume(float volume);

  const std::vector<std::string>& inputs() const { return inputs_; }
  const std::string& current() const { return current_; }
  const std::string& error() const { return error_; }

 private:
  static void SDLCALL on_sound(void* self, SDL_AudioStream* stream, int additional, int total);
  void close();

  std::vector<std::string> inputs_;
  std::string current_, error_;
  SDL_AudioDeviceID device_ = 0;
  SDL_AudioStream* in_ = nullptr;
  SDL_AudioStream* out_ = nullptr;
  float volume_ = 1;
  int bytes_per_ms_ = 1;
};

}  // namespace switchine
