#pragma once

#include "core/video_mode.h"

#include <SDL3/SDL.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace switchine {

struct SurfaceDeleter {
  void operator()(SDL_Surface* s) const { SDL_DestroySurface(s); }
};
using Surface = std::unique_ptr<SDL_Surface, SurfaceDeleter>;

enum class VideoState { NoCard, Opening, NoPermission, Playing, Failed };

struct VideoStatus {
  VideoState state = VideoState::NoCard;
  std::string error;
  std::string camera;  ///< the one in use
  std::string mode;
  std::vector<std::string> cameras;
  std::vector<std::string> modes;
  float fps = 0;
};

/// Reads the capture card on a thread of its own, keeping only the newest
/// frame, and finds the card again when it is unplugged.
class Video {
 public:
  Video(bool test_pattern, Uint32 frame_event);
  ~Video();
  Video(const Video&) = delete;
  Video& operator=(const Video&) = delete;

  /// Empty means automatic.
  void select(const std::string& camera, const std::string& mode);
  VideoStatus status() const;
  /// The newest frame, once: null when there is none since the last call.
  Surface take();

 private:
  void run();
  void run_pattern();
  bool open();
  void close();
  void publish(Surface frame);
  void set(VideoState state, std::string error = {});

  const Uint32 frame_event_;
  mutable std::mutex mutex_;
  VideoStatus status_;
  std::string wanted_camera_, wanted_mode_;
  bool reopen_ = false;
  Surface newest_;
  std::atomic<bool> stop_{false};

  // The thread's own.
  SDL_Camera* camera_ = nullptr;
  int frames_ = 0;
  Uint64 count_since_ = 0;

  std::thread thread_;
};

}  // namespace switchine
