#include "audio.h"

#include "core/device_match.h"

#include <algorithm>

namespace switchine {
namespace {

// What waits to be played: enough to ride out a late packet, little enough for
// the sound to stay with the picture.
constexpr int kLowMs = 15, kHighMs = 35, kMostMs = 60;

}  // namespace

void Audio::update(const std::string& wanted, const std::string& camera) {
  std::vector<SDL_AudioDeviceID> ids;
  inputs_.clear();
  int count = 0;
  SDL_AudioDeviceID* list = SDL_GetAudioRecordingDevices(&count);
  for (int i = 0; list && i < count; ++i) {
    const char* name = SDL_GetAudioDeviceName(list[i]);
    ids.push_back(list[i]);
    inputs_.emplace_back(name ? name : "Input");
  }
  SDL_free(list);

  int pick = -1;
  if (!wanted.empty()) {
    const auto it = std::find(inputs_.begin(), inputs_.end(), wanted);
    if (it != inputs_.end()) pick = static_cast<int>(it - inputs_.begin());
  } else if (!camera.empty()) {
    pick = match_audio(camera, inputs_);
  }
  const SDL_AudioDeviceID id = pick < 0 ? 0 : ids[pick];
  if (id == device_ && (id == 0 || in_)) return;
  close();
  error_.clear();
  if (id == 0) return;

  SDL_AudioSpec spec{};
  if (!SDL_GetAudioDeviceFormat(id, &spec, nullptr)) spec = {SDL_AUDIO_F32, 2, 48000};
  spec.format = SDL_AUDIO_F32;
  SDL_AudioSpec real = spec;
  // The MS2109 cards call their 48 kHz stereo sound 96 kHz mono.
  if (spec.channels == 1 && spec.freq == 96000) real = {SDL_AUDIO_F32, 2, 48000};
  bytes_per_ms_ = std::max(1, real.freq * real.channels * static_cast<int>(sizeof(float)) / 1000);

  out_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &real, nullptr, nullptr);
  in_ = out_ ? SDL_OpenAudioDeviceStream(id, &spec, on_sound, this) : nullptr;
  if (!in_) {
    error_ = SDL_GetError();
    close();
    return;
  }
  device_ = id;
  current_ = inputs_[pick];
  SDL_SetAudioStreamGain(out_, volume_);
  SDL_ResumeAudioStreamDevice(out_);
  SDL_ResumeAudioStreamDevice(in_);
}

void Audio::set_volume(float volume) {
  volume_ = volume;
  if (out_) SDL_SetAudioStreamGain(out_, volume);
}

void Audio::close() {
  // The input first: its callback writes to the output.
  if (in_) SDL_DestroyAudioStream(in_);
  if (out_) SDL_DestroyAudioStream(out_);
  in_ = out_ = nullptr;
  device_ = 0;
  current_.clear();
}

void Audio::on_sound(void* userdata, SDL_AudioStream* stream, int, int) {
  auto& self = *static_cast<Audio*>(userdata);
  char data[8192];
  int got = 0;
  while ((got = SDL_GetAudioStreamData(stream, data, sizeof(data))) > 0) {
    const int queued_ms = SDL_GetAudioStreamQueued(self.out_) / self.bytes_per_ms_;
    if (queued_ms > kMostMs) continue;  // fell behind: skip ahead
    // The two devices' clocks differ a little; half a percent is not heard.
    SDL_SetAudioStreamFrequencyRatio(self.out_, queued_ms > kHighMs ? 1.005f : queued_ms < kLowMs ? 0.995f : 1.0f);
    SDL_PutAudioStreamData(self.out_, data, got);
  }
}

}  // namespace switchine
