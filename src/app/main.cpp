#include "audio.h"
#include "console/s2c_backend.h"
#include "console/switch1_backend.h"
#include "core/settings.h"
#include "input.h"
#include "ui.h"
#include "video.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <future>
#include <string>
#include <utility>

extern const unsigned char switchine_font[];
extern const unsigned int switchine_font_size;

using namespace switchine;
namespace fs = std::filesystem;

namespace {

fs::path from_utf8(const std::string& text) {
  return fs::path(std::u8string(text.begin(), text.end()));
}

struct Arguments {
  bool test_pattern = false;
  std::string data;
};

/// The game's picture as a texture, made again when its size or format changes.
class Picture {
 public:
  explicit Picture(SDL_Renderer* renderer) : renderer_(renderer) {}
  ~Picture() { SDL_DestroyTexture(texture_); }
  Picture(const Picture&) = delete;
  Picture& operator=(const Picture&) = delete;

  void show(SDL_Surface* frame) {
    const SDL_Colorspace colors = SDL_GetSurfaceColorspace(frame);
    if (!texture_ || texture_->w != frame->w || texture_->h != frame->h || texture_->format != frame->format
        || colors != colors_) {
      SDL_DestroyTexture(texture_);
      const SDL_PropertiesID props = SDL_CreateProperties();
      SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, frame->format);
      SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STREAMING);
      SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, frame->w);
      SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, frame->h);
      SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER, colors);
      texture_ = SDL_CreateTextureWithProperties(renderer_, props);
      SDL_DestroyProperties(props);
      colors_ = colors;
      if (!texture_) return;
    }
    SDL_UpdateTexture(texture_, nullptr, frame->pixels, frame->pitch);
  }

  void draw(float top, float bottom) const {
    int width = 0, height = 0;
    if (!texture_ || !SDL_GetRenderOutputSize(renderer_, &width, &height)) return;
    const float room = static_cast<float>(height) - top - bottom;
    const float scale = std::min(static_cast<float>(width) / static_cast<float>(texture_->w),
        room / static_cast<float>(texture_->h));
    SDL_FRect to;
    to.w = static_cast<float>(texture_->w) * scale;
    to.h = static_cast<float>(texture_->h) * scale;
    to.x = (static_cast<float>(width) - to.w) / 2;
    to.y = top + (room - to.h) / 2;
    SDL_RenderTexture(renderer_, texture_, nullptr, &to);
  }

 private:
  SDL_Renderer* renderer_;
  SDL_Texture* texture_ = nullptr;
  SDL_Colorspace colors_ = SDL_COLORSPACE_UNKNOWN;
};

void open_folder(const fs::path& folder) {
  std::error_code ec;
  fs::create_directories(folder, ec);
  const auto text = folder.generic_u8string();
  std::string url = text.starts_with(u8'/') ? "file://" : "file:///";
  for (const char8_t c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if (SDL_isalnum(byte) || (byte && SDL_strchr("/:-_.~", byte))) {
      url += static_cast<char>(byte);
    } else {
      char escaped[4];
      SDL_snprintf(escaped, sizeof(escaped), "%%%02X", byte);
      url += escaped;
    }
  }
  SDL_OpenURL(url.c_str());
}

/// Returns what to tell the person.
std::string save_screenshot(Surface picture, fs::path folder) {
  std::error_code ec;
  fs::create_directories(folder, ec);
  SDL_Time time = 0;
  SDL_DateTime t{};
  SDL_GetCurrentTime(&time);
  SDL_TimeToDateTime(time, &t, true);
  char name[64];
  SDL_snprintf(name, sizeof(name), "switchine_%04d-%02d-%02d_%02d-%02d-%02d-%03d.png", t.year, t.month, t.day, t.hour,
      t.minute, t.second, t.nanosecond / 1000000);
  const Surface rgb(picture ? SDL_ConvertSurface(picture.get(), SDL_PIXELFORMAT_RGB24) : nullptr);
  const auto file = (folder / name).u8string();
  if (!rgb || !SDL_SavePNG(rgb.get(), reinterpret_cast<const char*>(file.c_str()))) {
    return std::string("The screenshot could not be saved: ") + SDL_GetError();
  }
  return std::string("Saved ") + name;
}

void run(SDL_Window* window, SDL_Renderer* renderer, const Arguments& arguments) {
  fs::path data;
  if (!arguments.data.empty()) {
    data = from_utf8(arguments.data);
  } else if (char* pref = SDL_GetPrefPath(nullptr, "Switchine")) {
    data = from_utf8(pref);
    SDL_free(pref);
  }
  std::error_code ec;
  fs::create_directories(data / "pairing", ec);
  const fs::path settings_file = data / "settings.json";
  std::string warning;
  Settings settings = load_settings(settings_file, warning);

  const char* pictures = SDL_GetUserFolder(SDL_FOLDER_PICTURES);
  const fs::path screenshots = pictures && arguments.data.empty() ? from_utf8(pictures) / "Switchine" : data / "screenshots";

  const char* base = SDL_GetBasePath();
  BackendPaths paths;
  paths.data = data;
  paths.firmware = {from_utf8(base ? base : "") / "firmware", "/lib/firmware/rtl_bt", "/usr/lib/firmware/rtl_bt"};

  const Uint32 frame_event = SDL_RegisterEvents(1);
  ConsoleLink link({make_s2c_backend(paths), make_switch1_backend(paths)});
  Video video(arguments.test_pattern, frame_event);
  Audio audio;
  Input input(link);
  Picture picture(renderer);
  Ui ui{settings, link, video, audio, input};
  ui.notice = warning;

  std::string sound_for;
  const auto apply = [&] {
    link.use(settings.console);
    SDL_SetWindowFullscreen(window, settings.fullscreen);
    SDL_SetRenderVSync(renderer, settings.vsync ? 1 : 0);
    video.select(settings.camera, settings.video_mode);
    audio.set_volume(settings.muted ? 0 : settings.volume);
    audio.update(settings.audio_input, sound_for);
    input.configure(settings);
  };
  apply();
  if (settings.connect_at_start) link.connect();

  const auto hold_mouse = [&](bool held) {
    if (held == ui.mouse_held) return;
    ui.mouse_held = held;
    SDL_SetWindowRelativeMouseMode(window, held);
    SDL_SetWindowTitle(window, held ? "Switchine - Ctrl+F9 gives the mouse back" : "Switchine");
    input.hold_mouse(held);
  };

  ImGuiIO& io = ImGui::GetIO();
  Uint64 drawn = 0, mouse_moved = 0, save_at = 0;
  bool sound_changed = false;
  Surface shown;
  std::future<std::string> screenshot;
  while (!ui.quit) {
    SDL_Event event;
    bool some = SDL_WaitEventTimeout(&event, 8);
    for (; some; some = SDL_PollEvent(&event)) {
      if (event.type == frame_event) continue;
      if (event.type == SDL_EVENT_QUIT) ui.quit = true;
      if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) ui.quit = true;
      if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) hold_mouse(false);
      if (event.type == SDL_EVENT_AUDIO_DEVICE_ADDED || event.type == SDL_EVENT_AUDIO_DEVICE_REMOVED) sound_changed = true;
      if (event.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || event.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) {
        // The system can do it as well: the menu has to tell the truth.
        settings.fullscreen = event.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
        if (settings.fullscreen) {
          ui.message = "F11 or Esc leaves fullscreen";
          ui.message_until = SDL_GetTicks() + 3000;
        }
        save_at = SDL_GetTicks() + 500;
      }
      if (event.type == SDL_EVENT_MOUSE_MOTION) mouse_moved = SDL_GetTicks();
      if (ui.bind(event)) continue;

      if (event.type == SDL_EVENT_KEY_DOWN) {
        const Shortcut shortcut = find_shortcut(event.key.scancode, (event.key.mod & SDL_KMOD_CTRL) != 0,
            (event.key.mod & SDL_KMOD_ALT) != 0, settings.keyboard ? &settings.key_mouse.bindings : nullptr);
        // The Configure window works on a copy, which must not go stale under it.
        const bool window_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        const bool volume = shortcut == Shortcut::VolumeDown || shortcut == Shortcut::VolumeUp;
        const bool wanted = shortcut != Shortcut::None && !window_open && (!event.key.repeat || volume)
            && (shortcut != Shortcut::ExitFullscreen || settings.fullscreen);
        if (wanted) {
          if (shortcut == Shortcut::Mouse) hold_mouse(!ui.mouse_held && settings.keyboard);
          else ui.perform(shortcut);
          continue;
        }
      }
      // While the game has the mouse, the menu under it must not feel it. What
      // goes up always passes: the menu saw the click that took the mouse.
      if (!ui.mouse_held || event.type == SDL_EVENT_MOUSE_BUTTON_UP || event.type == SDL_EVENT_KEY_UP) ImGui_ImplSDL3_ProcessEvent(&event);
      if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !ui.mouse_held && settings.keyboard && !io.WantCaptureMouse
          && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        hold_mouse(true);  // this click only takes the mouse
        continue;
      }
      input.handle(event, !io.WantCaptureKeyboard);
    }
    if (!settings.keyboard) hold_mouse(false);

    Surface frame = video.take();
    const bool fresh = frame != nullptr;
    if (fresh) {
      picture.show(frame.get());
      shown = std::move(frame);  // kept for a screenshot
    }
    const Uint64 now = SDL_GetTicks();
    if (!fresh && now - drawn < 25) continue;
    drawn = now;

    const VideoStatus status = video.status();
    if (status.camera != sound_for || sound_changed) {
      sound_for = status.camera;
      sound_changed = false;
      audio.update(settings.audio_input, sound_for);
    }

    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    const bool bars = !settings.fullscreen || (!ui.mouse_held && (popup || now - mouse_moved < 2500));
    ui.draw(bars);
    if (settings.fullscreen && !bars) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    const float bar = settings.fullscreen ? 0 : ImGui::GetFrameHeight() * io.DisplayFramebufferScale.y;
    ImGui::Render();
    SDL_SetRenderScale(renderer, 1, 1);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    if (status.state == VideoState::Playing) picture.draw(bar, settings.status_bar ? bar : 0);
    SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    SDL_RenderPresent(renderer);

    if (std::exchange(ui.take_mouse, false)) hold_mouse(true);
    if (std::exchange(ui.open_folder, false)) open_folder(data);
    if (std::exchange(ui.open_screenshots, false)) open_folder(screenshots);
    if (const int height = std::exchange(ui.picture_height, 0)) {
      const float bars_height = ImGui::GetFrameHeight() * (settings.status_bar ? 2 : 1);
      const float density = SDL_GetWindowPixelDensity(window);
      SDL_RestoreWindow(window);
      SDL_SetWindowSize(window, static_cast<int>(static_cast<float>(height * 16 / 9) / density),
          static_cast<int>(static_cast<float>(height) / density + bars_height));
    }
    if (std::exchange(ui.take_screenshot, false) && status.state == VideoState::Playing && shown && !screenshot.valid()) {
      // On a thread: writing it takes longer than a frame.
      screenshot = std::async(std::launch::async, save_screenshot, Surface(SDL_DuplicateSurface(shown.get())), screenshots);
    }
    if (screenshot.valid() && screenshot.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      ui.message = screenshot.get();
      ui.message_until = now + 3000;
    }
    if (std::exchange(ui.changed, false)) {
      apply();
      save_at = now + 500;  // a slider moves many times
    }
    if (save_at && now >= save_at) {
      save_at = 0;
      if (!save_settings(settings_file, settings)) ui.notice = "The settings could not be saved.";
    }
  }
  hold_mouse(false);
  if (save_at) save_settings(settings_file, settings);
}

}  // namespace

int main(int argc, char** argv) {
  Arguments arguments;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--test-pattern") {
      arguments.test_pattern = true;
    } else if (a == "--data" && i + 1 < argc) {
      arguments.data = argv[++i];
    } else if (a == "--version") {
      std::puts("switchine " SWITCHINE_VERSION);
      return 0;
    } else {
      std::puts("Usage: switchine [--test-pattern] [--data FOLDER] [--version]\n"
                "  --test-pattern  show a moving pattern in place of the capture card\n"
                "  --data FOLDER   keep the settings and the pairing there");
      return a == "--help" ? 0 : 2;
    }
  }

  SDL_SetAppMetadata("Switchine", SWITCHINE_VERSION, "io.github.fernandoglatz.switchine");
  SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "256");
  SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Switchine", SDL_GetError(), nullptr);
    return 1;
  }
  // Without either, the rest still works.
  SDL_InitSubSystem(SDL_INIT_CAMERA);
  SDL_InitSubSystem(SDL_INIT_AUDIO);
  SDL_DisableScreenSaver();

  SDL_Window* window = nullptr;
  SDL_Renderer* renderer = nullptr;
  int result = 0;
  if (!SDL_CreateWindowAndRenderer(
          "Switchine", 1280, 720 + 54, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Switchine", SDL_GetError(), nullptr);
    result = 1;
  } else {
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    apply_theme();
    ImFontConfig font;
    font.FontDataOwnedByAtlas = false;
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char*>(switchine_font), static_cast<int>(switchine_font_size), 16, &font);
    const float density = SDL_GetWindowPixelDensity(window);
    const float scale = SDL_GetWindowDisplayScale(window) / (density > 0 ? density : 1);
    if (scale > 0) {
      ImGui::GetStyle().ScaleAllSizes(scale);
      ImGui::GetStyle().FontScaleDpi = scale;
    }
    ImGui::GetStyle().FontSizeBase = 16;
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual);
    ImGui_ImplSDLRenderer3_Init(renderer);
    run(window, renderer, arguments);
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
  }
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return result;
}
