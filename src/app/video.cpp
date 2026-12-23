#include "video.h"

#include "core/device_match.h"

#include <algorithm>
#include <utility>

namespace switchine {
namespace {

/// A copy in a format any renderer takes as it is. Done here, on the capture
/// thread, since a JPEG frame takes some milliseconds.
Surface convert(SDL_Surface* frame) {
  const bool yuv = SDL_ISPIXELFORMAT_FOURCC(frame->format);
  const bool jpeg = frame->format == SDL_PIXELFORMAT_MJPG;
  const SDL_PixelFormat format = yuv ? SDL_PIXELFORMAT_NV12 : SDL_PIXELFORMAT_XRGB8888;
  const SDL_Colorspace source = SDL_GetSurfaceColorspace(frame);
  const SDL_Colorspace target = jpeg ? SDL_COLORSPACE_JPEG : source;
  Surface out(SDL_CreateSurface(frame->w, frame->h, format));
  if (!out) return nullptr;
  SDL_SetSurfaceColorspace(out.get(), target);
  if (!SDL_ConvertPixelsAndColorspace(frame->w, frame->h, frame->format, source, 0, frame->pixels, frame->pitch, format,
          target, 0, out->pixels, out->pitch)) {
    return nullptr;  // a damaged JPEG: the next one will do
  }
  return out;
}

struct CameraList {
  std::vector<SDL_CameraID> ids;
  std::vector<std::string> names;
};

CameraList list_cameras() {
  CameraList out;
  int count = 0;
  SDL_CameraID* ids = SDL_GetCameras(&count);
  for (int i = 0; ids && i < count; ++i) {
    const char* name = SDL_GetCameraName(ids[i]);
    out.ids.push_back(ids[i]);
    out.names.emplace_back(name ? name : "Camera");
  }
  SDL_free(ids);
  return out;
}

}  // namespace

Video::Video(bool test_pattern, Uint32 frame_event) : frame_event_(frame_event) {
  thread_ = std::thread([this, test_pattern] { test_pattern ? run_pattern() : run(); });
}

Video::~Video() {
  stop_ = true;
  thread_.join();
}

void Video::select(const std::string& camera, const std::string& mode) {
  std::lock_guard lock(mutex_);
  if (camera == wanted_camera_ && mode == wanted_mode_) return;
  wanted_camera_ = camera;
  wanted_mode_ = mode;
  reopen_ = true;
}

VideoStatus Video::status() const {
  std::lock_guard lock(mutex_);
  return status_;
}

Surface Video::take() {
  std::lock_guard lock(mutex_);
  return std::move(newest_);
}

void Video::set(VideoState state, std::string error) {
  std::lock_guard lock(mutex_);
  status_.state = state;
  status_.error = std::move(error);
  if (state != VideoState::Playing) status_.fps = 0;
}

void Video::publish(Surface frame) {
  if (!frame) return;
  const Uint64 now = SDL_GetTicks();
  ++frames_;
  {
    std::lock_guard lock(mutex_);
    newest_ = std::move(frame);
    status_.state = VideoState::Playing;
    if (now - count_since_ >= 1000) {
      status_.fps = static_cast<float>(frames_) * 1000.0f / static_cast<float>(now - count_since_);
      frames_ = 0;
      count_since_ = now;
    }
  }
  SDL_Event event{};
  event.type = frame_event_;
  SDL_PushEvent(&event);
}

bool Video::open() {
  const CameraList cameras = list_cameras();
  std::string wanted_camera, wanted_mode;
  {
    std::lock_guard lock(mutex_);
    status_.cameras = cameras.names;
    wanted_camera = wanted_camera_;
    wanted_mode = wanted_mode_;
  }
  int pick = match_capture_card(cameras.names);
  if (!wanted_camera.empty()) {
    const auto it = std::find(cameras.names.begin(), cameras.names.end(), wanted_camera);
    // Never another one instead: it might be the camera pointed at the player.
    pick = it == cameras.names.end() ? -1 : static_cast<int>(it - cameras.names.begin());
  }
  if (pick < 0) {
    set(VideoState::NoCard);
    return false;
  }

  std::vector<VideoMode> modes;
  std::vector<SDL_CameraSpec> specs;
  int count = 0;
  SDL_CameraSpec** formats = SDL_GetCameraSupportedFormats(cameras.ids[pick], &count);
  for (int i = 0; formats && i < count; ++i) {
    const SDL_CameraSpec& f = *formats[i];
    const float fps = f.framerate_denominator > 0
        ? static_cast<float>(f.framerate_numerator) / static_cast<float>(f.framerate_denominator) : 0;
    const VideoMode mode{f.width, f.height, fps, f.format == SDL_PIXELFORMAT_MJPG ? PixelKind::Mjpeg : PixelKind::Raw};
    const std::string name = describe(mode);
    if (std::any_of(modes.begin(), modes.end(), [&](const VideoMode& m) { return describe(m) == name; })) continue;
    modes.push_back(mode);
    specs.push_back(f);
  }
  SDL_free(formats);

  int choice = choose_mode(modes);
  std::vector<std::string> names;
  for (std::size_t i = 0; i < modes.size(); ++i) {
    names.push_back(describe(modes[i]));
    if (names.back() == wanted_mode) choice = static_cast<int>(i);
  }
  camera_ = SDL_OpenCamera(cameras.ids[pick], choice >= 0 ? &specs[choice] : nullptr);
  {
    std::lock_guard lock(mutex_);
    status_.camera = cameras.names[pick];
    status_.modes = names;
    status_.mode = choice >= 0 ? names[choice] : "";
  }
  if (!camera_) {
    set(VideoState::Failed, SDL_GetError());
    return false;
  }
  set(VideoState::Opening);
  frames_ = 0;
  count_since_ = SDL_GetTicks();
  return true;
}

void Video::close() {
  if (camera_) SDL_CloseCamera(camera_);
  camera_ = nullptr;
}

void Video::run() {
  Uint64 next_try = 0;
  Uint64 last_frame = 0;
  while (!stop_) {
    if ([&] {
          std::lock_guard lock(mutex_);
          return std::exchange(reopen_, false);
        }()) {
      close();
      next_try = 0;
    }
    const Uint64 now = SDL_GetTicks();
    if (!camera_) {
      if (now < next_try || !open()) {
        if (now >= next_try) next_try = now + 1000;
        SDL_Delay(20);
        continue;
      }
      last_frame = SDL_GetTicks();
    }
    const auto permission = SDL_GetCameraPermissionState(camera_);
    if (permission == SDL_CAMERA_PERMISSION_STATE_DENIED) {
      set(VideoState::NoPermission);
      SDL_Delay(200);
      continue;
    }
    SDL_Surface* frame = nullptr;
    Uint64 stamp = 0;
    // Only the newest: an older one would show the game later than it is.
    while (SDL_Surface* next = SDL_AcquireCameraFrame(camera_, &stamp)) {
      if (frame) SDL_ReleaseCameraFrame(camera_, frame);
      frame = next;
    }
    if (frame) {
      last_frame = SDL_GetTicks();
      Surface copy = convert(frame);
      SDL_ReleaseCameraFrame(camera_, frame);
      publish(std::move(copy));
      continue;
    }
    if (permission == SDL_CAMERA_PERMISSION_STATE_APPROVED && now > last_frame + 3000) {
      // Unplugged (SDL then says nothing more), or stuck: start over.
      close();
      set(VideoState::Failed, "The capture card sends no picture.");
      next_try = now + 1000;
    }
    SDL_DelayNS(500'000);
  }
  close();
}

void Video::run_pattern() {
  constexpr int kWidth = 1280, kHeight = 720;
  {
    std::lock_guard lock(mutex_);
    status_.camera = "Test pattern";
    status_.mode = "1280x720 60 fps";
    status_.cameras = {status_.camera};
    status_.modes = {status_.mode};
  }
  count_since_ = SDL_GetTicks();
  constexpr Uint32 kBars[] = {0xC0C0C0, 0xC0C000, 0x00C0C0, 0x00C000, 0xC000C0, 0xC00000, 0x0000C0};
  Uint64 next = SDL_GetTicksNS();
  for (int n = 0; !stop_; ++n) {
    Surface s(SDL_CreateSurface(kWidth, kHeight, SDL_PIXELFORMAT_XRGB8888));
    if (s) {
      for (int i = 0; i < 7; ++i) {
        const SDL_Rect bar{i * kWidth / 7, 0, kWidth / 7 + 1, kHeight};
        SDL_FillSurfaceRect(s.get(), &bar, kBars[i]);
      }
      const SDL_Rect moving{(n * 8) % kWidth, kHeight - 120, 60, 60};
      SDL_FillSurfaceRect(s.get(), &moving, 0xFFFFFF);
      publish(std::move(s));
    }
    next += SDL_NS_PER_SECOND / 60;
    const Uint64 now = SDL_GetTicksNS();
    if (next > now) SDL_DelayNS(next - now);
    else next = now;
  }
}

}  // namespace switchine
