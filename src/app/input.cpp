#include "input.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace switchine {
namespace {

constexpr std::pair<SDL_GamepadButton, PadButton> kButtons[] = {
    {SDL_GAMEPAD_BUTTON_SOUTH, PadButton::South},
    {SDL_GAMEPAD_BUTTON_EAST, PadButton::East},
    {SDL_GAMEPAD_BUTTON_WEST, PadButton::West},
    {SDL_GAMEPAD_BUTTON_NORTH, PadButton::North},
    {SDL_GAMEPAD_BUTTON_BACK, PadButton::Back},
    {SDL_GAMEPAD_BUTTON_GUIDE, PadButton::Guide},
    {SDL_GAMEPAD_BUTTON_START, PadButton::Start},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, PadButton::LeftStick},
    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, PadButton::RightStick},
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PadButton::LeftShoulder},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PadButton::RightShoulder},
    {SDL_GAMEPAD_BUTTON_DPAD_UP, PadButton::Up},
    {SDL_GAMEPAD_BUTTON_DPAD_DOWN, PadButton::Down},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, PadButton::Left},
    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PadButton::Right},
    {SDL_GAMEPAD_BUTTON_MISC1, PadButton::Misc},
    {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, PadButton::RightPaddle},
    {SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, PadButton::LeftPaddle},
};

bool in_use(const PadState& s) {
  return std::any_of(s.buttons.begin(), s.buttons.end(), [](bool b) { return b; }) || std::abs(s.lx) > 0.5f
      || std::abs(s.ly) > 0.5f || std::abs(s.rx) > 0.5f || std::abs(s.ry) > 0.5f || s.lt > 0.5f || s.rt > 0.5f;
}

}  // namespace

Input::Input(ConsoleLink& link) : link_(link) {
  link_.on_rumble([this](RumbleSample r) {
    std::lock_guard lock(rumble_mutex_);
    // The gate keeps it; the input thread passes it on to the controller.
    gate_.hear(r.left, r.right, static_cast<std::int64_t>(SDL_GetTicks()));
  });
  SDL_AddEventWatch(on_event, this);
  thread_ = std::thread([this] { run(); });
}

Input::~Input() {
  stop_ = true;
  thread_.join();
  SDL_RemoveEventWatch(on_event, this);
  link_.on_rumble(nullptr);
  for (auto& [id, pad] : pads_) SDL_CloseGamepad(pad.handle);
}

void Input::configure(const Settings& settings) {
  std::lock_guard lock(mutex_);
  settings_ = settings;
  if (!settings.keyboard) key_mouse_.release_all();
  for (auto& [id, pad] : pads_) enable_motion(pad);
}

void Input::enable_motion(Pad& pad) {
  if (!pad.gyro) return;
  SDL_SetGamepadSensorEnabled(pad.handle, SDL_SENSOR_GYRO, settings_.motion);
  SDL_SetGamepadSensorEnabled(pad.handle, SDL_SENSOR_ACCEL, settings_.motion);
}

// Called where the event arises, with SDL's own locks held.
bool SDLCALL Input::on_event(void* userdata, SDL_Event* event) {
  if (event->type != SDL_EVENT_GAMEPAD_SENSOR_UPDATE) return true;
  auto& self = *static_cast<Input*>(userdata);
  const SDL_GamepadSensorEvent& e = event->gsensor;
  std::lock_guard lock(self.motion_mutex_);
  MotionFusion& fusion = self.motion_[e.which];
  if (e.sensor == SDL_SENSOR_ACCEL) {
    fusion.accel(e.data[0], e.data[1], e.data[2]);
  } else if (e.sensor == SDL_SENSOR_GYRO) {
    fusion.gyro(e.data[0], e.data[1], e.data[2], e.sensor_timestamp ? e.sensor_timestamp : e.timestamp);
  }
  return true;
}

void Input::handle(const SDL_Event& event, bool playing) {
  std::lock_guard lock(mutex_);
  switch (event.type) {
    case SDL_EVENT_GAMEPAD_ADDED: {
      if (pads_.count(event.gdevice.which)) break;
      Pad pad;
      pad.handle = SDL_OpenGamepad(event.gdevice.which);
      if (!pad.handle) break;
      const char* name = SDL_GetGamepadName(pad.handle);
      pad.name = name ? name : "Controller";
      pad.gyro = SDL_GamepadHasSensor(pad.handle, SDL_SENSOR_GYRO) && SDL_GamepadHasSensor(pad.handle, SDL_SENSOR_ACCEL);
      enable_motion(pad);
      pads_[event.gdevice.which] = pad;
      break;
    }
    case SDL_EVENT_GAMEPAD_REMOVED: {
      const auto it = pads_.find(event.gdevice.which);
      if (it == pads_.end()) break;
      SDL_CloseGamepad(it->second.handle);
      pads_.erase(it);
      std::lock_guard motion(motion_mutex_);
      motion_.erase(event.gdevice.which);
      break;
    }
    case SDL_EVENT_KEY_DOWN:
      if (settings_.keyboard && playing && !event.key.repeat) key_mouse_.key(event.key.scancode, true);
      break;
    case SDL_EVENT_KEY_UP:
      key_mouse_.key(event.key.scancode, false);
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      if (settings_.keyboard && mouse_held_) key_mouse_.key(kMouseCode + event.button.button, true);
      break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
      key_mouse_.key(kMouseCode + event.button.button, false);
      break;
    case SDL_EVENT_MOUSE_MOTION:
      if (settings_.keyboard && mouse_held_) {
        key_mouse_.move(event.motion.xrel, event.motion.yrel, static_cast<std::int64_t>(SDL_GetTicks()));
      }
      break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      key_mouse_.release_all();
      break;
    default:
      break;
  }
}

void Input::hold_mouse(bool held) {
  std::lock_guard lock(mutex_);
  if (mouse_held_ && !held) key_mouse_.release_all();
  mouse_held_ = held;
}

void Input::release_all() {
  std::lock_guard lock(mutex_);
  key_mouse_.release_all();
}

void Input::recenter() {
  std::lock_guard lock(mutex_);
  key_mouse_.recenter();
  std::lock_guard motion(motion_mutex_);
  for (auto& [id, fusion] : motion_) fusion.reset();
}

std::vector<std::string> Input::pads() const {
  std::lock_guard lock(mutex_);
  std::vector<std::string> out;
  for (const auto& [id, pad] : pads_) out.push_back(pad.name);
  return out;
}

std::string Input::active_pad() const {
  std::lock_guard lock(mutex_);
  const auto it = pads_.find(active_);
  return it == pads_.end() ? std::string{} : it->second.name;
}

bool Input::active_has_motion() const {
  std::lock_guard lock(mutex_);
  const auto it = pads_.find(active_);
  return it != pads_.end() && it->second.gyro;
}

ConsoleInput Input::current() const {
  std::lock_guard lock(mutex_);
  return current_;
}

PadState Input::read(const Pad& pad) const {
  PadState s;
  for (const auto& [from, to] : kButtons) s[to] = SDL_GetGamepadButton(pad.handle, from);
  const auto axis = [&](SDL_GamepadAxis a) {
    return std::clamp(static_cast<float>(SDL_GetGamepadAxis(pad.handle, a)) / 32767.0f, -1.0f, 1.0f);
  };
  s.lx = axis(SDL_GAMEPAD_AXIS_LEFTX);
  s.ly = -axis(SDL_GAMEPAD_AXIS_LEFTY);
  s.rx = axis(SDL_GAMEPAD_AXIS_RIGHTX);
  s.ry = -axis(SDL_GAMEPAD_AXIS_RIGHTY);
  s.lt = axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
  s.rt = axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
  s.nintendo_labels = SDL_GetGamepadButtonLabel(pad.handle, SDL_GAMEPAD_BUTTON_SOUTH) == SDL_GAMEPAD_BUTTON_LABEL_B;
  return s;
}

void Input::run() {
  SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
  InputPacer pacer;
  bool was_ready = false;
  SDL_JoystickID shaking = 0;
  while (!stop_) {
    SDL_UpdateGamepads();
    const auto now = static_cast<std::int64_t>(SDL_GetTicks());
    std::optional<RumbleCommand> rumble;
    {
      std::lock_guard lock(rumble_mutex_);
      rumble = gate_.tick(now);
    }
    ConsoleInput input;
    {
      std::lock_guard lock(mutex_);
      std::optional<PadState> state;
      SDL_JoystickID next = 0;
      for (const auto& [id, pad] : pads_) {
        if (!settings_.pads) break;
        if (!settings_.controller.empty() && pad.name != settings_.controller) continue;
        const PadState s = read(pad);
        // Automatic: the one last played with.
        if (next == 0 || (id == active_ && !(state && in_use(*state))) || (in_use(s) && next != active_)
            || (in_use(s) && !in_use(*state))) {
          next = id;
          state = s;
        }
      }
      active_ = next;
      if (state) {
        if (settings_.motion && pads_[active_].gyro) {
          std::lock_guard motion(motion_mutex_);
          state->motion = motion_[active_].sample();
        }
        input = map_pad(*state, settings_.mapping);
      }
      if (settings_.keyboard) {
        KeyMouseOptions options = settings_.key_mouse;
        // A controller's own motion is not to be pushed out by a still mouse.
        if (options.mouse == MouseMode::Motion && !mouse_held_ && input.motion) options.mouse = MouseMode::Off;
        const ConsoleInput keys = key_mouse_.sample(options, now);
        input = mouse_held_ ? combine(keys, input) : combine(input, keys);
      }
      current_ = input;

      const auto shake = [&](SDL_JoystickID id, const RumbleCommand& r) {
        const auto it = pads_.find(id);
        if (it == pads_.end()) return;
        const auto level = [](float v) { return static_cast<Uint16>(std::lround(v * 65535.0f)); };
        SDL_RumbleGamepad(it->second.handle, level(r.low), level(r.high), static_cast<Uint32>(r.duration_ms));
      };
      if (shaking && shaking != active_) {
        shake(shaking, {});
        shaking = 0;
      }
      if (rumble && (settings_.rumble || shaking)) {
        const bool on = settings_.rumble && rumble->duration_ms > 0;
        shake(active_, on ? *rumble : RumbleCommand{});
        shaking = on ? active_ : 0;
      }
    }
    const bool ready = link_.ready();
    if (ready && !was_ready) pacer.reset();
    was_ready = ready;
    if (ready && pacer.due(input, now)) link_.submit(input);
    SDL_DelayNS(4 * SDL_NS_PER_MS);
  }
}

}  // namespace switchine
