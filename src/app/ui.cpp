#include "ui.h"

#include <imgui.h>
#include <switch2con.h>

#include <algorithm>
#include <cfloat>

namespace switchine {
namespace {

const char* describe(Phase phase) {
  switch (phase) {
    case Phase::Off: return "Not connected";
    case Phase::NoAdapter: return "No Bluetooth adapter";
    case Phase::NoAccess: return "No access to the Bluetooth adapter";
    case Phase::NoFirmware: return "Adapter firmware missing";
    case Phase::Starting: return "Starting Bluetooth...";
    case Phase::Pairing: return "Waiting for a console to pair";
    case Phase::Searching: return "Looking for the console...";
    case Phase::Connected: return "Connected";
    case Phase::Failed: return "Bluetooth failed";
  }
  return "";
}

std::string key_name(int code) {
  if (code == 0) return "-";
  if (code >= kMouseCode) {
    switch (code - kMouseCode) {
      case SDL_BUTTON_LEFT: return "Left mouse button";
      case SDL_BUTTON_MIDDLE: return "Middle mouse button";
      case SDL_BUTTON_RIGHT: return "Right mouse button";
      default: return "Mouse button " + std::to_string(code - kMouseCode);
    }
  }
  const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(code));
  return *name ? name : "Key " + std::to_string(code);
}

/// A list with "Automatic" on top; true when another was chosen.
bool choose(const char* automatic, const std::vector<std::string>& names, std::string& chosen) {
  bool changed = false;
  if (ImGui::MenuItem(automatic, nullptr, chosen.empty()) && !chosen.empty()) {
    chosen.clear();
    changed = true;
  }
  ImGui::Separator();
  for (std::size_t i = 0; i < names.size(); ++i) {
    ImGui::PushID(static_cast<int>(i));
    if (ImGui::MenuItem(names[i].c_str(), nullptr, chosen == names[i]) && chosen != names[i]) {
      chosen = names[i];
      changed = true;
    }
    ImGui::PopID();
  }
  if (!chosen.empty() && std::find(names.begin(), names.end(), chosen) == names.end()) {
    ImGui::MenuItem((chosen + " (not there)").c_str(), nullptr, true, false);
  }
  return changed;
}

#ifdef SDL_PLATFORM_LINUX
constexpr const char* kUdevCommand =
    "printf 'SUBSYSTEM==\"usb\", ATTR{idVendor}==\"2357\", ATTR{idProduct}==\"0604\", TAG+=\"uaccess\"\\n"
    "SUBSYSTEM==\"usb\", ATTR{idVendor}==\"0bda\", ATTR{idProduct}==\"8771\", TAG+=\"uaccess\"\\n'"
    " | sudo tee /etc/udev/rules.d/70-switchine.rules"
    " && sudo udevadm control --reload && sudo udevadm trigger --subsystem-match=usb --action=add";
#endif

}  // namespace

void Ui::draw(bool menu_visible) {
  const ConsoleStatus console = link.status();
  const VideoStatus picture = video.status();
  if (menu_visible) menu(console, picture);
  problems(console, picture);
  if (show_keys) keys_window();
  if (show_test) test_window();
  pair_dialog(console);
}

void Ui::menu(const ConsoleStatus& console, const VideoStatus& picture) {
  if (!ImGui::BeginMainMenuBar()) return;
  if (ImGui::BeginMenu("Console")) {
    ImGui::MenuItem(describe(console.phase), nullptr, false, false);
    ImGui::Separator();
    const bool off = console.phase == Phase::Off || console.phase == Phase::Failed;
    if (ImGui::MenuItem("Connect", nullptr, false, off)) link.connect();
    if (ImGui::MenuItem("Wake the console", nullptr, false, console.phase != Phase::Connected && console.phase != Phase::Pairing)) link.wake();
    if (ImGui::MenuItem("Disconnect", nullptr, false, console.phase != Phase::Off)) link.disconnect();
    ImGui::Separator();
    if (ImGui::MenuItem("Pair a console...")) ask_pair = true;
    changed |= ImGui::MenuItem("Connect when Switchine starts", nullptr, &settings.connect_at_start);
    ImGui::Separator();
    if (ImGui::MenuItem("Quit")) quit = true;
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("Video")) {
    if (ImGui::BeginMenu("Capture card")) {
      if (choose("Automatic", picture.cameras, settings.camera)) {
        settings.video_mode.clear();
        changed = true;
      }
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Mode")) {
      changed |= choose("Automatic", picture.modes, settings.video_mode);
      ImGui::EndMenu();
    }
    changed |= ImGui::MenuItem("Vertical sync (no tearing, slower to react)", nullptr, &settings.vsync);
    changed |= ImGui::MenuItem("Fullscreen", "F11", &settings.fullscreen);
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("Audio")) {
    if (ImGui::BeginMenu("Input")) {
      changed |= choose("Automatic", audio.inputs(), settings.audio_input);
      ImGui::EndMenu();
    }
    float percent = settings.volume * 100;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
    if (ImGui::SliderFloat("Volume", &percent, 0, 100, "%.0f%%")) {
      settings.volume = percent / 100;
      changed = true;
    }
    ImGui::Separator();
    if (!audio.error().empty()) ImGui::TextUnformatted(audio.error().c_str());
    else if (audio.current().empty()) ImGui::TextDisabled("No sound from the card: choose its input above");
    else ImGui::TextDisabled("Playing %s", audio.current().c_str());
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("Controller")) {
    if (ImGui::BeginMenu("Use")) {
      changed |= choose("Automatic (the last one touched)", input.pads(), settings.controller);
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Buttons A, B, X, Y")) {
      auto& layout = settings.mapping.layout;
      if (ImGui::MenuItem("By position, as on a Nintendo controller", nullptr, layout == ButtonLayout::Position)) {
        layout = ButtonLayout::Position;
        changed = true;
      }
      if (ImGui::MenuItem("By the letter on the button", nullptr, layout == ButtonLayout::Label)) {
        layout = ButtonLayout::Label;
        changed = true;
      }
      ImGui::EndMenu();
    }
    changed |= ImGui::MenuItem("Vibration", nullptr, &settings.rumble);
    changed |= ImGui::MenuItem("Motion", nullptr, &settings.motion);
    changed |= ImGui::MenuItem("Back + Up/Down/Right = HOME/Capture/C", nullptr, &settings.mapping.combos);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    changed |= ImGui::SliderFloat("Stick dead zone", &settings.mapping.dead_zone, 0, 0.5f, "%.2f");
    ImGui::Separator();
    changed |= ImGui::MenuItem("Keyboard and mouse", nullptr, &settings.keyboard);
    if (ImGui::BeginMenu("Mouse", settings.keyboard)) {
      auto& mouse = settings.key_mouse.mouse;
      const auto mode = [&](const char* name, MouseMode value) {
        if (ImGui::MenuItem(name, nullptr, mouse == value)) {
          mouse = value;
          changed = true;
        }
      };
      mode("Moves the right stick", MouseMode::RightStick);
      mode("Aims, as motion", MouseMode::Motion);
      mode("Buttons only", MouseMode::Off);
      ImGui::Separator();
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
      changed |= ImGui::SliderFloat("Sensitivity", &settings.key_mouse.sensitivity, 0.1f, 5, "%.1f");
      changed |= ImGui::MenuItem("Up is down", nullptr, &settings.key_mouse.invert_y);
      ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Keys...", nullptr, false, settings.keyboard)) show_keys = true;
    ImGui::Separator();
    if (ImGui::MenuItem("Point straight ahead", "F9")) input.recenter();
    if (ImGui::MenuItem("Test...")) show_test = true;
    ImGui::EndMenu();
  }

  std::string right = describe(console.phase);
  if (picture.state == VideoState::Playing) {
    char fps[32];
    SDL_snprintf(fps, sizeof(fps), "%.0f fps   ", picture.fps);
    right = fps + right;
  }
  const float width = ImGui::CalcTextSize(right.c_str()).x + ImGui::GetStyle().ItemSpacing.x * 2;
  ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - width));
  ImGui::TextDisabled("%s", right.c_str());
  ImGui::EndMainMenuBar();
}

void Ui::problems(const ConsoleStatus& console, const VideoStatus& picture) {
  const bool no_picture = picture.state != VideoState::Playing;
  const bool trouble = console.phase != Phase::Connected && console.phase != Phase::Off;
  if (!no_picture && !trouble && notice.empty()) return;

  const ImGuiViewport* view = ImGui::GetMainViewport();
  const float em = ImGui::GetFontSize();
  // In the middle when there is nothing else to see, else out of the way.
  if (no_picture) {
    ImGui::SetNextWindowPos(view->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
  } else {
    ImGui::SetNextWindowPos({view->WorkPos.x + em, view->WorkPos.y + view->WorkSize.y - em}, ImGuiCond_Always, {0, 1});
  }
  ImGui::SetNextWindowBgAlpha(0.85f);
  ImGui::Begin("##problems", nullptr,
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove
          | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
  ImGui::PushTextWrapPos(std::min(em * 34, view->WorkSize.x * 0.8f));

  if (!notice.empty()) {
    ImGui::TextWrapped("%s", notice.c_str());
    if (ImGui::Button("OK")) notice.clear();
    ImGui::Separator();
  }
  if (no_picture) {
    ImGui::SeparatorText("Picture");
    switch (picture.state) {
      case VideoState::NoCard:
        if (settings.camera.empty()) ImGui::TextWrapped("Plug in the capture card, with the dock's HDMI cable in it.");
        else ImGui::TextWrapped("%s is not there. Plug it in, or choose another in Video > Capture card.", settings.camera.c_str());
        break;
      case VideoState::NoPermission:
        ImGui::TextWrapped("Switchine may not use the camera. Allow it in the system's privacy settings, then start it again.");
        break;
      case VideoState::Failed:
        ImGui::TextWrapped("%s could not be opened. Is another program using it?", picture.camera.c_str());
        ImGui::TextDisabled("%s", picture.error.c_str());
        break;
      default:
        ImGui::TextWrapped("Opening %s...", picture.camera.c_str());
        break;
    }
  }
  if (trouble) {
    if (no_picture) ImGui::SeparatorText("Console");
    switch (console.phase) {
      case Phase::NoAdapter:
        ImGui::TextWrapped("Plug in the Bluetooth adapter: a TP-Link UB500, or another with the RTL8761BU chip. "
                           "The computer's own Bluetooth does not work for this.");
        break;
      case Phase::NoAccess:
#if defined(SDL_PLATFORM_WIN32)
        ImGui::TextWrapped("The Bluetooth adapter needs the WinUSB driver. Install it with Zadig: choose the adapter, "
                           "then WinUSB, then Replace Driver. Choose the USB adapter, not the computer's own Bluetooth.");
        if (ImGui::Button("Open zadig.akeo.ie")) SDL_OpenURL("https://zadig.akeo.ie");
#elif defined(SDL_PLATFORM_LINUX)
        ImGui::TextWrapped("Linux does not let Switchine use the Bluetooth adapter yet. Run this once in a terminal:");
        ImGui::TextDisabled("%s", kUdevCommand);
        if (ImGui::Button("Copy the command")) SDL_SetClipboardText(kUdevCommand);
#else
        ImGui::TextWrapped("The system does not let Switchine use the Bluetooth adapter.");
#endif
        break;
      case Phase::NoFirmware:
        ImGui::TextWrapped("The adapter's firmware is missing: rtl8761bu_fw and rtl8761bu_config belong in the "
                           "folder \"firmware\" beside Switchine.");
        break;
      case Phase::Pairing:
        ImGui::TextWrapped("On the Switch 2, open Controllers > Change Grip/Order. Once it shows the controller, press L + R.");
        if (settings.keyboard) {
          const auto& keys = settings.key_mouse.bindings;
          ImGui::TextDisabled("On the keyboard: %s + %s", key_name(keys[static_cast<int>(Action::L)]).c_str(),
              key_name(keys[static_cast<int>(Action::R)]).c_str());
        }
        break;
      case Phase::Searching:
        ImGui::TextWrapped("Looking for the console...");
        if (ImGui::Button("Wake it")) link.wake();
        ImGui::SameLine();
        if (ImGui::Button("Pair again...")) ask_pair = true;
        break;
      case Phase::Failed:
        ImGui::TextWrapped("%s", console.error.c_str());
        if (ImGui::Button("Try again")) link.connect();
        break;
      default:
        ImGui::TextUnformatted(describe(console.phase));
        break;
    }
  }
  ImGui::PopTextWrapPos();
  ImGui::End();
}

void Ui::pair_dialog(const ConsoleStatus& console) {
  if (ask_pair) {
    ImGui::OpenPopup("Pair a console");
    ask_pair = false;
  }
  ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
  if (!ImGui::BeginPopupModal("Pair a console", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
  ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28);
  ImGui::TextWrapped("On the Switch 2, open Controllers > Change Grip/Order, then press Pair.");
  if (console.paired) ImGui::TextWrapped("This forgets the console paired before, even if the pairing does not succeed.");
  ImGui::PopTextWrapPos();
  if (ImGui::Button("Pair")) {
    link.pair();
    ImGui::CloseCurrentPopup();
  }
  ImGui::SameLine();
  if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
}

void Ui::keys_window() {
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowSize({em * 26, em * 30}, ImGuiCond_FirstUseEver);
  if (ImGui::Begin("Keys", &show_keys)) {
    ImGui::TextWrapped("Click one, then press its new key or mouse button. Esc leaves it, Delete clears it.");
    if (ImGui::Button("Back to the first ones")) {
      settings.key_mouse.bindings = default_bindings();
      changed = true;
    }
    if (ImGui::BeginTable("keys", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
      for (int i = 0; i < kActionCount; ++i) {
        const auto action = static_cast<Action>(i);
        ImGui::PushID(i);
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(action_name(action));
        ImGui::TableNextColumn();
        const std::string label = binding == action ? "Press a key..." : key_name(settings.key_mouse.bindings[i]);
        if (ImGui::Button(label.c_str(), {-FLT_MIN, 0})) binding = action;
        ImGui::PopID();
      }
      ImGui::EndTable();
    }
  }
  ImGui::End();
  if (!show_keys) binding.reset();
}

bool Ui::bind(const SDL_Event& event) {
  if (!binding) return false;
  int code = 0;
  if (event.type == SDL_EVENT_KEY_DOWN) {
    code = event.key.scancode;
    if (code == SDL_SCANCODE_ESCAPE) {
      binding.reset();
      return true;
    }
    // Switchine's own.
    if (code == SDL_SCANCODE_F9 || code == SDL_SCANCODE_F10 || code == SDL_SCANCODE_F11) return true;
    if (code == SDL_SCANCODE_DELETE) code = 0;
  } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
    code = kMouseCode + event.button.button;
  } else {
    return false;
  }
  if (code < kCodeCount) {
    auto& bindings = settings.key_mouse.bindings;
    // A key does one thing: taken from what it did before.
    if (code) std::replace(bindings.begin(), bindings.end(), code, 0);
    bindings[static_cast<int>(*binding)] = code;
    changed = true;
  }
  binding.reset();
  return true;
}

void Ui::test_window() {
  if (ImGui::Begin("Controller test", &show_test, ImGuiWindowFlags_AlwaysAutoResize)) {
    const std::string pad = input.active_pad();
    ImGui::Text("Controller: %s%s", pad.empty() ? "none" : pad.c_str(),
        pad.empty() ? "" : input.active_has_motion() ? " (with motion)" : " (no motion)");
    const ConsoleInput in = input.current();
    std::string pressed;
    constexpr std::pair<std::uint32_t, const char*> kNames[] = {{S2C_BTN_A, "A"}, {S2C_BTN_B, "B"}, {S2C_BTN_X, "X"},
        {S2C_BTN_Y, "Y"}, {S2C_BTN_L, "L"}, {S2C_BTN_R, "R"}, {S2C_BTN_ZL, "ZL"}, {S2C_BTN_ZR, "ZR"},
        {S2C_BTN_PLUS, "+"}, {S2C_BTN_MINUS, "-"}, {S2C_BTN_HOME, "HOME"}, {S2C_BTN_CAPTURE, "Capture"},
        {S2C_BTN_C, "C"}, {S2C_BTN_GL, "GL"}, {S2C_BTN_GR, "GR"}, {S2C_BTN_L_STICK_PRESS, "Left stick"},
        {S2C_BTN_R_STICK_PRESS, "Right stick"}, {S2C_BTN_DPAD_UP, "Up"}, {S2C_BTN_DPAD_DOWN, "Down"},
        {S2C_BTN_DPAD_LEFT, "Left"}, {S2C_BTN_DPAD_RIGHT, "Right"}};
    for (const auto& [bit, name] : kNames) {
      if (in.buttons & bit) pressed += std::string(pressed.empty() ? "" : " ") + name;
    }
    ImGui::Text("Buttons: %s", pressed.empty() ? "-" : pressed.c_str());
    ImGui::Text("Left stick: %4d %4d    Right stick: %4d %4d", in.lx, in.ly, in.rx, in.ry);
    if (in.motion) {
      const Motion& m = *in.motion;
      ImGui::Text("Motion: %.2f %.2f %.2f %.2f    %.2f %.2f %.2f g", m.qw, m.qx, m.qy, m.qz, m.ax, m.ay, m.az);
    } else {
      ImGui::TextUnformatted("Motion: none");
    }
    const ConsoleStatus console = link.status();
    if (console.phase == Phase::Connected) ImGui::Text("Bluetooth: every %.2f ms", console.interval_ms);
  }
  ImGui::End();
}

}  // namespace switchine
