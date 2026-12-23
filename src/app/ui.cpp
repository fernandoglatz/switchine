#include "ui.h"

#include <imgui.h>
#include <switch2con.h>

#include <algorithm>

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

#ifdef SDL_PLATFORM_LINUX
constexpr const char* kUdevCommand =
    "printf 'SUBSYSTEM==\"usb\", ATTR{idVendor}==\"2357\", ATTR{idProduct}==\"0604\", TAG+=\"uaccess\"\\n"
    "SUBSYSTEM==\"usb\", ATTR{idVendor}==\"0bda\", ATTR{idProduct}==\"8771\", TAG+=\"uaccess\"\\n'"
    " | sudo tee /etc/udev/rules.d/70-switchine.rules"
    " && sudo udevadm control --reload && sudo udevadm trigger --subsystem-match=usb --action=add";
#endif

}  // namespace

std::string key_name(int code) {
  if (code == 0) return "[not set]";
  if (code >= kMouseCode) {
    switch (code - kMouseCode) {
      case SDL_BUTTON_LEFT: return "Left click";
      case SDL_BUTTON_MIDDLE: return "Middle click";
      case SDL_BUTTON_RIGHT: return "Right click";
      default: return "Mouse " + std::to_string(code - kMouseCode);
    }
  }
  const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(code));
  return *name ? name : "Key " + std::to_string(code);
}

void apply_theme() {
  ImGui::StyleColorsDark();
  ImGuiStyle& style = ImGui::GetStyle();
  style.WindowRounding = style.PopupRounding = style.ChildRounding = 5;
  style.FrameRounding = style.GrabRounding = style.TabRounding = 3;
  style.WindowPadding = {10, 10};
  style.FramePadding = {8, 4};
  style.ItemSpacing = {8, 6};
  style.WindowTitleAlign = {0.5f, 0.5f};
  style.SelectableTextAlign = {0, 0.5f};
  style.WindowMenuButtonPosition = ImGuiDir_None;
  const auto gray = [](float v, float a = 1) { return ImVec4(v, v, v * 1.06f, a); };
  const auto accent = [](float a) { return ImVec4(0.26f, 0.52f, 0.96f, a); };
  ImVec4* c = style.Colors;
  c[ImGuiCol_Text] = gray(0.90f);
  c[ImGuiCol_TextDisabled] = gray(0.55f);
  c[ImGuiCol_WindowBg] = gray(0.15f);
  c[ImGuiCol_PopupBg] = gray(0.17f);
  c[ImGuiCol_ChildBg] = gray(0.12f, 0.6f);
  c[ImGuiCol_MenuBarBg] = gray(0.17f);
  c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = gray(0.11f);
  c[ImGuiCol_Border] = gray(0.28f);
  c[ImGuiCol_FrameBg] = gray(0.22f);
  c[ImGuiCol_FrameBgHovered] = gray(0.27f);
  c[ImGuiCol_FrameBgActive] = gray(0.31f);
  c[ImGuiCol_Button] = gray(0.25f);
  c[ImGuiCol_ButtonHovered] = gray(0.32f);
  c[ImGuiCol_ButtonActive] = accent(0.8f);
  c[ImGuiCol_Header] = accent(0.55f);
  c[ImGuiCol_HeaderHovered] = accent(0.40f);
  c[ImGuiCol_HeaderActive] = accent(0.70f);
  c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = accent(1);
  c[ImGuiCol_Tab] = gray(0.18f);
  c[ImGuiCol_TabHovered] = accent(0.5f);
  c[ImGuiCol_TabSelected] = gray(0.28f);
  c[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, 0.45f};
}

void Ui::draw(bool bars_visible) {
  const ConsoleStatus console = link.status();
  const VideoStatus picture = video.status();
  if (bars_visible) {
    menu(console);
    if (settings.status_bar) status_bar(console, picture);
  }
  problems(console, picture, bars_visible && settings.status_bar ? ImGui::GetFrameHeight() : 0);
  if (SDL_GetTicks() < message_until) {
    const ImGuiViewport* view = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({view->GetCenter().x, view->WorkPos.y + ImGui::GetFontSize()}, ImGuiCond_Always, {0.5f, 0});
    ImGui::Begin("##message", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs
            | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::TextUnformatted(message.c_str());
    ImGui::End();
  }
  if (show_test) test_window();
  pair_dialog(console);
  about_dialog();
  config_dialog(console, picture);
}

void Ui::perform(Shortcut shortcut) {
  switch (shortcut) {
    case Shortcut::Connect: link.connect(); break;
    case Shortcut::Disconnect: link.disconnect(); break;
    case Shortcut::Reconnect:
      link.disconnect();
      link.connect();
      break;
    case Shortcut::Fullscreen:
    case Shortcut::ExitFullscreen:
      settings.fullscreen = shortcut == Shortcut::Fullscreen && !settings.fullscreen;
      changed = true;
      break;
    case Shortcut::Screenshot: take_screenshot = true; break;
    case Shortcut::Mute:
      settings.muted = !settings.muted;
      changed = true;
      break;
    case Shortcut::VolumeDown:
    case Shortcut::VolumeUp:
      settings.volume = std::clamp(settings.volume + (shortcut == Shortcut::VolumeUp ? 0.05f : -0.05f), 0.0f, 1.0f);
      settings.muted = false;
      message = "Volume: " + std::to_string(static_cast<int>(settings.volume * 100 + 0.5f)) + "%";
      message_until = SDL_GetTicks() + 1500;
      changed = true;
      break;
    case Shortcut::Configure: open_config = true; break;
    case Shortcut::StatusBar:
      settings.status_bar = !settings.status_bar;
      changed = true;
      break;
    case Shortcut::Mouse: take_mouse = true; break;
    case Shortcut::Recenter: input.recenter(); break;
    case Shortcut::Exit: quit = true; break;
    case Shortcut::None: break;
  }
}

void Ui::menu(const ConsoleStatus& console) {
  if (!ImGui::BeginMainMenuBar()) return;
  const auto item = [&](const char* name, Shortcut shortcut, bool enabled = true, bool checked = false) {
    if (ImGui::MenuItem(name, shortcut_keys(shortcut), checked, enabled)) perform(shortcut);
  };
  if (ImGui::BeginMenu("File")) {
    if (ImGui::BeginMenu("Open Switchine Folders")) {
      if (ImGui::MenuItem("Root Data Folder")) open_folder = true;
      if (ImGui::MenuItem("Screenshots Folder")) open_screenshots = true;
      ImGui::EndMenu();
    }
    ImGui::Separator();
    item("Exit", Shortcut::Exit);
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("Emulation")) {
    const bool off = console.phase == Phase::Off || console.phase == Phase::Failed;
    item("Connect", Shortcut::Connect, off);
    item("Disconnect", Shortcut::Disconnect, console.phase != Phase::Off);
    item("Reconnect", Shortcut::Reconnect, !off);
    ImGui::Separator();
    if (ImGui::BeginMenu("Console")) {
      for (const ConsoleModel model : {ConsoleModel::Switch2, ConsoleModel::Switch}) {
        if (ImGui::MenuItem(console_name(model), nullptr, settings.console == model) && settings.console != model) {
          settings.console = model;
          changed = true;
        }
      }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    item("Configure...", Shortcut::Configure);
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("View")) {
    item("Fullscreen", Shortcut::Fullscreen, true, settings.fullscreen);
    item("Show Status Bar", Shortcut::StatusBar, true, settings.status_bar);
    ImGui::Separator();
    if (ImGui::BeginMenu("Reset Window Size", !settings.fullscreen)) {
      if (ImGui::MenuItem("Reset Window Size to 720p")) picture_height = 720;
      if (ImGui::MenuItem("Reset Window Size to 900p")) picture_height = 900;
      if (ImGui::MenuItem("Reset Window Size to 1080p")) picture_height = 1080;
      ImGui::EndMenu();
    }
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("Tools")) {
    if (ImGui::MenuItem("Wake Console", nullptr, false,
            console.phase != Phase::Connected && console.phase != Phase::Pairing)) {
      link.wake();
    }
    if (ImGui::MenuItem("Pair Console...")) ask_pair = true;
    ImGui::Separator();
    item("Mouse Panning", Shortcut::Mouse, settings.keyboard);
    item("Recenter Motion", Shortcut::Recenter);
    ImGui::MenuItem("Controller Test", nullptr, &show_test);
    ImGui::Separator();
    item("Capture Screenshot", Shortcut::Screenshot);
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("Help")) {
    if (ImGui::MenuItem("Open Switchine on GitHub")) SDL_OpenURL("https://github.com/fernandoglatz/switchine");
    if (ImGui::MenuItem("Report a Problem")) SDL_OpenURL("https://github.com/fernandoglatz/switchine/issues");
    ImGui::Separator();
    if (ImGui::MenuItem("About Switchine")) show_about = true;
    ImGui::EndMenu();
  }
  ImGui::EndMainMenuBar();
}

void Ui::status_bar(const ConsoleStatus& console, const VideoStatus& picture) {
  const ImGuiViewport* view = ImGui::GetMainViewport();
  const float height = ImGui::GetFrameHeight();
  ImGui::SetNextWindowPos({view->Pos.x, view->Pos.y + view->Size.y - height});
  ImGui::SetNextWindowSize({view->Size.x, height});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, {0, 0});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
  ImGui::PushStyleColor(ImGuiCol_Button, {0, 0, 0, 0});
  ImGui::Begin("##status", nullptr,
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
          | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav);
  ImGui::PopStyleVar(4);

  // On the left, what a click changes.
  const bool connected = console.phase == Phase::Connected;
  const bool off = console.phase == Phase::Off || console.phase == Phase::Failed;
  const bool waiting = console.phase == Phase::Pairing || console.phase == Phase::Searching || console.phase == Phase::Starting;
  const char* state = connected ? "CONNECTED" : console.phase == Phase::Pairing ? "PAIRING"
      : console.phase == Phase::Searching ? "SEARCHING" : console.phase == Phase::Starting ? "STARTING"
      : console.phase == Phase::Off ? "DISCONNECTED" : "NOT READY";
  ImGui::PushStyleColor(ImGuiCol_Text, connected ? ImVec4(0.35f, 0.80f, 0.45f, 1)
      : waiting ? ImVec4(0.95f, 0.75f, 0.30f, 1) : ImVec4(0.93f, 0.42f, 0.38f, 1));
  if (ImGui::Button((std::string(state) + "##state").c_str())) perform(off ? Shortcut::Connect : Shortcut::Disconnect);
  ImGui::PopStyleColor();
  ImGui::SetItemTooltip("%s. Click to %s.", describe(console.phase), off ? "connect" : "disconnect");
  ImGui::SameLine(0, 0);

  if (ImGui::Button(settings.console == ConsoleModel::Switch ? "SWITCH##console" : "SWITCH 2##console")) {
    page = Page::System;
    open_config = true;
  }
  ImGui::SetItemTooltip("The console being played. Click to choose another.");
  ImGui::SameLine(0, 0);

  const std::string pad = input.active_pad();
  if (ImGui::Button(((!pad.empty() ? pad : settings.keyboard ? "KEYBOARD" : "NO CONTROLLER") + "##controls").c_str())) {
    open_config = true;
    page = Page::Controls;
  }
  ImGui::SetItemTooltip("Configure the controls");
  ImGui::SameLine(0, 0);

  constexpr const char* kMouse[] = {"MOUSE: BUTTONS", "MOUSE: STICK", "MOUSE: MOTION"};
  if (settings.keyboard) {
    if (ImGui::Button((std::string(kMouse[static_cast<int>(settings.key_mouse.mouse)]) + "##mouse").c_str())) {
      auto& mode = settings.key_mouse.mouse;
      mode = mode == MouseMode::RightStick ? MouseMode::Motion : mode == MouseMode::Motion ? MouseMode::Off : MouseMode::RightStick;
      changed = true;
    }
    ImGui::SetItemTooltip("What moving the mouse does. Click to change it.");
    ImGui::SameLine(0, 0);
  }

  const std::string volume = settings.muted ? "VOLUME: MUTE"
      : "VOLUME: " + std::to_string(static_cast<int>(settings.volume * 100 + 0.5f)) + "%";
  if (ImGui::Button((volume + "##volume").c_str())) ImGui::OpenPopup("volume");
  if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) perform(Shortcut::Mute);
  ImGui::SetItemTooltip("Click to change it, right-click to mute");
  if (ImGui::BeginPopup("volume")) {
    float percent = settings.volume * 100;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
    if (ImGui::SliderFloat("##v", &percent, 0, 100, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
      settings.volume = percent / 100;
      settings.muted = false;
      changed = true;
    }
    ImGui::EndPopup();
  }

  // On the right, how it is going.
  std::string right;
  char part[64];
  if (connected && console.interval_ms > 0) {
    SDL_snprintf(part, sizeof(part), "Bluetooth: %.1f ms    ", console.interval_ms);
    right += part;
  }
  if (picture.state == VideoState::Playing && picture.fps > 0) {
    right += picture.mode.substr(0, picture.mode.find(' '));
    SDL_snprintf(part, sizeof(part), "    Game: %.0f FPS    Frame: %.2f ms", picture.fps, 1000 / picture.fps);
    right += part;
  }
  if (!right.empty()) {
    ImGui::SameLine();
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),
        ImGui::GetWindowWidth() - ImGui::CalcTextSize(right.c_str()).x - ImGui::GetFontSize()));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(right.c_str());
  }
  ImGui::End();
  ImGui::PopStyleColor(2);
}

void Ui::about_dialog() {
  if (show_about) {
    ImGui::OpenPopup("About Switchine");
    show_about = false;
  }
  ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
  if (!ImGui::BeginPopupModal("About Switchine", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) return;
  ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28);
  ImGui::TextUnformatted("Switchine " SWITCHINE_VERSION);
  ImGui::TextWrapped("Plays a docked Switch 2 or Switch in a window, with the real console doing the work.");
  ImGui::Spacing();
  ImGui::TextWrapped("Unofficial: not made, approved or supported by Nintendo. For personal, non-commercial use, as the "
                     "terms of switch2-ble-con and BTstack ask. Also made with SDL and Dear ImGui.");
  ImGui::PopTextWrapPos();
  ImGui::Spacing();
  if (ImGui::Button("OK", {ImGui::GetFontSize() * 6, 0})) ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
}

void Ui::problems(const ConsoleStatus& console, const VideoStatus& picture, float bottom) {
  const bool no_picture = picture.state != VideoState::Playing;
  const bool trouble = console.phase != Phase::Connected && console.phase != Phase::Off;
  if (!no_picture && !trouble && notice.empty()) return;

  const ImGuiViewport* view = ImGui::GetMainViewport();
  const float em = ImGui::GetFontSize();
  // In the middle when there is nothing else to see, else out of the way.
  if (no_picture) {
    ImGui::SetNextWindowPos(view->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
  } else {
    ImGui::SetNextWindowPos({view->WorkPos.x + em, view->WorkPos.y + view->WorkSize.y - bottom - em}, ImGuiCond_Always, {0, 1});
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
        else ImGui::TextWrapped("%s is not there. Plug it in, or choose another in Emulation > Configure > Graphics.", settings.camera.c_str());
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
        ImGui::TextWrapped("On the %s, open Controllers > Change Grip/Order. Once it shows the controller, press L + R.",
            console_name(settings.console));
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
  ImGui::TextWrapped("On the %s, open Controllers > Change Grip/Order, then press Pair.", console_name(settings.console));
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
