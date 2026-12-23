// The Configure window: categories on the left, and nothing takes effect before
// OK or Apply.
#include "ui.h"

#include <imgui.h>
#include <switch2con.h>

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace switchine {
namespace {

constexpr float kCell = 5.3f;  ///< a key's button, in font sizes

/// A list with "Automatic" on top. What is chosen but not there stays visible.
void choose(const char* label, const char* automatic, const std::vector<std::string>& names, std::string& chosen) {
  const bool there = chosen.empty() || std::find(names.begin(), names.end(), chosen) != names.end();
  const std::string shown = chosen.empty() ? automatic : there ? chosen : chosen + " (not there)";
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20);
  if (!ImGui::BeginCombo(label, shown.c_str())) return;
  if (ImGui::Selectable(automatic, chosen.empty())) chosen.clear();
  for (std::size_t i = 0; i < names.size(); ++i) {
    ImGui::PushID(static_cast<int>(i));
    if (ImGui::Selectable(names[i].c_str(), chosen == names[i])) chosen = names[i];
    ImGui::PopID();
  }
  ImGui::EndCombo();
}

void percent_slider(const char* label, float& value, float low, float high) {
  float percent = value * 100;
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
  if (ImGui::SliderFloat(label, &percent, low * 100, high * 100, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) value = percent / 100;
}

/// The controller as the console sees it now, what is pressed lit up.
void draw_controller(const ConsoleInput& in, float width) {
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float u = width / 100;
  ImGui::Dummy({width, 66 * u});
  ImDrawList* d = ImGui::GetWindowDrawList();
  const ImU32 body = IM_COL32(58, 58, 63, 255), line = IM_COL32(110, 110, 118, 255), idle = IM_COL32(88, 88, 95, 255),
              lit = IM_COL32(66, 133, 245, 255), text = IM_COL32(235, 235, 240, 255);
  const auto p = [&](float x, float y) { return ImVec2(at.x + x * u, at.y + y * u); };
  const auto shade = [&](std::uint32_t button) { return in.buttons & button ? lit : idle; };
  const auto bar = [&](float x, float y, float w, std::uint32_t button) {
    d->AddRectFilled(p(x, y), p(x + w, y + 5), shade(button), 2 * u);
  };
  bar(12, 0, 22, S2C_BTN_ZL);
  bar(66, 0, 22, S2C_BTN_ZR);
  bar(10, 6, 26, S2C_BTN_L);
  bar(64, 6, 26, S2C_BTN_R);
  // Grips first, the body over them.
  d->AddCircleFilled(p(15, 48), 13 * u, body);
  d->AddCircleFilled(p(85, 48), 13 * u, body);
  d->AddRectFilled(p(4, 12), p(96, 50), body, 13 * u);
  d->AddRect(p(4, 12), p(96, 50), line, 13 * u);
  const auto stick = [&](float x, float y, int sx, int sy, std::uint32_t press) {
    d->AddCircle(p(x, y), 8 * u, line);
    d->AddCircleFilled(p(x + static_cast<float>(sx) * 0.035f, y - static_cast<float>(sy) * 0.035f), 5.5f * u,
        in.buttons & press || sx || sy ? lit : idle);
  };
  stick(20, 25, in.lx, in.ly, S2C_BTN_L_STICK_PRESS);
  stick(64, 40, in.rx, in.ry, S2C_BTN_R_STICK_PRESS);
  const auto key = [&](float x, float y, std::uint32_t button) {
    d->AddRectFilled(p(x - 2.2f, y - 2.2f), p(x + 2.2f, y + 2.2f), shade(button), u);
  };
  key(36, 35.5f, S2C_BTN_DPAD_UP);
  key(36, 44.5f, S2C_BTN_DPAD_DOWN);
  key(31.5f, 40, S2C_BTN_DPAD_LEFT);
  key(40.5f, 40, S2C_BTN_DPAD_RIGHT);
  const auto face = [&](float x, float y, std::uint32_t button, const char* name) {
    d->AddCircleFilled(p(x, y), 3.6f * u, shade(button));
    const float size = 5.2f * u;
    const ImVec2 t = ImGui::GetFont()->CalcTextSizeA(size, 1000, 0, name);
    const ImVec2 c = p(x, y);
    d->AddText(ImGui::GetFont(), size, {c.x - t.x / 2, c.y - t.y / 2}, text, name);
  };
  face(80, 18, S2C_BTN_X, "X");
  face(80, 32, S2C_BTN_B, "B");
  face(73, 25, S2C_BTN_Y, "Y");
  face(87, 25, S2C_BTN_A, "A");
  face(37, 19, S2C_BTN_MINUS, "-");
  face(63, 19, S2C_BTN_PLUS, "+");
  key(43, 26, S2C_BTN_CAPTURE);
  d->AddCircleFilled(p(57, 26), 2.6f * u, shade(S2C_BTN_HOME));
  key(50, 33, S2C_BTN_C);
}

}  // namespace

void Ui::config_dialog(const ConsoleStatus& console, const VideoStatus& picture) {
  if (open_config) {
    open_config = false;
    draft = settings;
    binding.reset();
    ImGui::OpenPopup("Configure");
  }
  const ImGuiViewport* view = ImGui::GetMainViewport();
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowPos(view->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
  ImGui::SetNextWindowSize({std::min(em * 62, view->Size.x - em), std::min(em * 45, view->Size.y - em)});
  bool open = true;
  if (!ImGui::BeginPopupModal("Configure", &open, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) return;

  const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
  ImGui::BeginChild("##pages", {em * 9, -footer}, ImGuiChildFlags_Borders);
  constexpr const char* kPages[] = {"General", "System", "Graphics", "Audio", "Controls"};
  for (int i = 0; i < static_cast<int>(std::size(kPages)); ++i) {
    if (ImGui::Selectable(kPages[i], page == static_cast<Page>(i), 0, {0, em * 1.5f})) {
      page = static_cast<Page>(i);
      binding.reset();
    }
  }
  ImGui::EndChild();
  ImGui::SameLine();
  ImGui::BeginChild("##page", {0, -footer}, ImGuiChildFlags_Borders);
  const auto tab = [](const char* name) { return ImGui::BeginTabItem(name); };
  if (ImGui::BeginTabBar(kPages[static_cast<int>(page)])) {
    switch (page) {
      case Page::General:
        if (tab("General")) {
          ImGui::SeparatorText("General");
          ImGui::Checkbox("Fullscreen", &draft.fullscreen);
          ImGui::Checkbox("Show Status Bar", &draft.status_bar);
          ImGui::Spacing();
          if (ImGui::Button("Reset All Settings")) draft = Settings{};
          ImGui::EndTabItem();
        }
        if (tab("Hotkeys")) {
          if (ImGui::BeginTable("##hotkeys", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("Action");
            ImGui::TableSetupColumn("Hotkey");
            ImGui::TableHeadersRow();
            for (const ShortcutInfo& s : kShortcuts) {
              ImGui::TableNextColumn();
              ImGui::TextUnformatted(s.name);
              ImGui::TableNextColumn();
              ImGui::TextUnformatted(s.keys);
            }
            ImGui::EndTable();
          }
          ImGui::TextDisabled("Alt+Enter is Fullscreen too. A key given to the game in Controls is the game's.");
          ImGui::EndTabItem();
        }
        break;
      case Page::System:
        if (tab("System")) {
          ImGui::SeparatorText("Console");
          int model = static_cast<int>(draft.console);
          for (const ConsoleModel m : {ConsoleModel::Switch2, ConsoleModel::Switch}) {
            if (m != ConsoleModel::Switch2) ImGui::SameLine();
            ImGui::RadioButton(console_name(m), &model, static_cast<int>(m));
          }
          draft.console = static_cast<ConsoleModel>(model);
          ImGui::TextDisabled("Each remembers its own pairing.");
          ImGui::Spacing();
          ImGui::Checkbox("Connect, and wake the console, when Switchine starts", &draft.connect_at_start);
          ImGui::Spacing();
          if (console.phase != Phase::Off && draft.console == settings.console) {
            ImGui::TextUnformatted(console.paired ? "A console is paired." : "No console is paired yet.");
          }
          // It would pair the one in use, not the one just chosen here.
          ImGui::BeginDisabled(draft.console != settings.console);
          if (ImGui::Button("Pair Console...")) {
            // One window at a time: this one closes, unsaved changes with it.
            ask_pair = true;
            ImGui::CloseCurrentPopup();
          }
          ImGui::EndDisabled();
          if (draft.console != settings.console) ImGui::TextDisabled("Apply first, to pair the other console.");
          ImGui::EndTabItem();
        }
        break;
      case Page::Graphics:
        if (tab("Graphics")) {
          ImGui::SeparatorText("Capture Card");
          const std::string before = draft.camera;
          choose("Device", "Auto", picture.cameras, draft.camera);
          if (draft.camera != before) draft.video_mode.clear();
          // The modes known are those of the card in use.
          const bool in_use = draft.camera == settings.camera || draft.camera == picture.camera;
          choose("Resolution", "Auto", in_use ? picture.modes : std::vector<std::string>{}, draft.video_mode);
          if (!in_use) ImGui::TextDisabled("Apply to see the resolutions of this card.");
          else if (!picture.mode.empty()) ImGui::TextDisabled("Now: %s", picture.mode.c_str());
          ImGui::SeparatorText("Screen");
          ImGui::Checkbox("VSync", &draft.vsync);
          ImGui::TextDisabled("No tearing, but up to one frame slower to react.");
          ImGui::EndTabItem();
        }
        break;
      case Page::Audio:
        if (tab("Audio")) {
          ImGui::SeparatorText("Audio");
          choose("Input Device", "Auto", audio.inputs(), draft.audio_input);
          if (!audio.error().empty()) ImGui::TextWrapped("%s", audio.error().c_str());
          else if (audio.current().empty()) ImGui::TextDisabled("Nothing is playing: choose the card's input above.");
          else ImGui::TextDisabled("Now: %s", audio.current().c_str());
          percent_slider("Volume", draft.volume, 0, 1);
          ImGui::Checkbox("Mute", &draft.muted);
          ImGui::EndTabItem();
        }
        break;
      case Page::Controls:
        if (tab("Player 1")) {
          player_page();
          ImGui::EndTabItem();
        }
        if (tab("Advanced")) {
          binding.reset();
          advanced_page();
          ImGui::EndTabItem();
        }
        break;
    }
    ImGui::EndTabBar();
  }
  ImGui::EndChild();

  const float button = em * 6;
  ImGui::SetCursorPosX(ImGui::GetWindowWidth() - (button + ImGui::GetStyle().ItemSpacing.x) * 3);
  const bool ok = ImGui::Button("OK", {button, 0});
  ImGui::SameLine();
  if (ImGui::Button("Cancel", {button, 0})) open = false;
  ImGui::SameLine();
  const bool apply = ImGui::Button("Apply", {button, 0});
  if (ok || apply) {
    settings = draft;
    changed = true;
  }
  if (ok || !open) ImGui::CloseCurrentPopup();
  if (ok || apply || !open) binding.reset();
  ImGui::EndPopup();
}

void Ui::bind_button(Action action, const char* label) {
  const float width = ImGui::GetFontSize() * kCell;
  const bool waiting = binding == action;
  ImGui::BeginGroup();
  ImGui::PushID(static_cast<int>(action));
  // Drawn by hand: as text it would line up with the button beside it.
  const ImVec2 at = ImGui::GetCursorScreenPos();
  ImGui::GetWindowDrawList()->AddText({at.x + std::max(0.0f, (width - ImGui::CalcTextSize(label).x) / 2), at.y},
      ImGui::GetColorU32(ImGuiCol_Text), label);
  ImGui::Dummy({width, ImGui::GetTextLineHeight()});
  if (waiting) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
  const std::string key = waiting ? "[press key]" : key_name(draft.key_mouse.bindings[static_cast<int>(action)]);
  if (ImGui::Button((key + "##key").c_str(), {width, 0})) binding = action;
  if (waiting) ImGui::PopStyleColor();
  if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) rebind(draft.key_mouse.bindings, action, 0);
  ImGui::PopID();
  ImGui::EndGroup();
}

/// Up, down, left and right.
void Ui::bind_cross(const Action (&actions)[4], const char* const (&names)[4]) {
  const float middle = ImGui::GetCursorPosX() + (ImGui::GetFontSize() * kCell + ImGui::GetStyle().ItemSpacing.x) / 2;
  ImGui::SetCursorPosX(middle);
  bind_button(actions[0], names[0]);
  bind_button(actions[2], names[2]);
  ImGui::SameLine();
  bind_button(actions[3], names[3]);
  ImGui::SetCursorPosX(middle);
  bind_button(actions[1], names[1]);
}

void Ui::player_page() {
  const float em = ImGui::GetFontSize();
  const float gap = ImGui::GetStyle().ItemSpacing.x;
  const float cell = em * kCell;

  // The three boxes on top.
  if (ImGui::BeginTable("##top", 3)) {
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Connect Controller");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##type", "Pro Controller")) {
      ImGui::Selectable("Pro Controller", true);
      ImGui::EndCombo();
    }
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Input Device");
    const char* any = "Any";
    const char* keys = "Keyboard/Mouse";
    const std::string shown = !draft.pads ? keys : !draft.controller.empty() ? draft.controller : any;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##device", shown.c_str())) {
      const auto use = [&](bool pads, bool keyboard, const std::string& controller) {
        draft.pads = pads;
        draft.keyboard = keyboard;
        draft.controller = controller;
      };
      if (ImGui::Selectable(any, draft.pads && draft.controller.empty())) use(true, true, "");
      if (ImGui::Selectable(keys, !draft.pads)) use(false, true, "");
      int i = 0;
      for (const std::string& pad : input.pads()) {
        ImGui::PushID(i++);
        if (ImGui::Selectable(pad.c_str(), draft.pads && draft.controller == pad)) use(true, false, pad);
        ImGui::PopID();
      }
      ImGui::EndCombo();
    }
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Controller Buttons");
    constexpr const char* kLayouts[] = {"By position (Nintendo)", "By letter (A is A)"};
    int layout = static_cast<int>(draft.mapping.layout);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##layout", &layout, kLayouts, 2)) draft.mapping.layout = static_cast<ButtonLayout>(layout);
    ImGui::EndTable();
  }
  ImGui::Separator();

  constexpr const char* kDirections[4] = {"Up", "Down", "Left", "Right"};
  constexpr const char* kFace[4] = {"X", "B", "Y", "A"};
  const float side = cell * 2 + gap * 3;
  ImGui::BeginDisabled(!draft.keyboard);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, em * 0.15f});
  if (ImGui::BeginTable("##keys", 3)) {
    ImGui::TableSetupColumn("left", ImGuiTableColumnFlags_WidthFixed, side);
    ImGui::TableSetupColumn("middle", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("right", ImGuiTableColumnFlags_WidthFixed, side);

    ImGui::TableNextColumn();
    ImGui::SeparatorText("Left Stick");
    bind_cross({Action::LeftUp, Action::LeftDown, Action::LeftLeft, Action::LeftRight}, kDirections);
    bind_button(Action::LeftStick, "Pressed");
    ImGui::SameLine();
    bind_button(Action::LeftModifier, "Modifier");
    float range = draft.key_mouse.modifier_range * 100;
    ImGui::SetNextItemWidth(cell * 2 + gap);
    if (ImGui::SliderFloat("##range", &range, 5, 100, "Modifier Range: %.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
      draft.key_mouse.modifier_range = range / 100;
    }
    ImGui::SeparatorText("D-Pad");
    bind_cross({Action::Up, Action::Down, Action::Left, Action::Right}, kDirections);

    ImGui::TableNextColumn();
    // Rows of four, or of two, in the middle.
    const auto row = [&](std::initializer_list<std::pair<Action, const char*>> buttons) {
      const auto n = static_cast<float>(buttons.size());
      const float spare = ImGui::GetContentRegionAvail().x - cell * n - gap * (n - 1);
      ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, spare / 2));
      bool first = true;
      for (const auto& [action, name] : buttons) {
        if (!first) ImGui::SameLine();
        first = false;
        bind_button(action, name);
      }
    };
    row({{Action::ZL, "ZL"}, {Action::Minus, "Minus"}, {Action::Plus, "Plus"}, {Action::ZR, "ZR"}});
    row({{Action::L, "L"}, {Action::Capture, "Capture"}, {Action::Home, "Home"}, {Action::R, "R"}});
    ImGui::Dummy({0, em * 0.6f});
    const float preview = std::min(ImGui::GetContentRegionAvail().x, em * 19);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - preview) / 2);
    draw_controller(input.current(), preview);
    ImGui::Dummy({0, em * 0.6f});
    row({{Action::GL, "GL"}, {Action::C, "C"}, {Action::GR, "GR"}});
    ImGui::Dummy({0, em * 0.4f});
    ImGui::PushTextWrapPos();
    ImGui::TextDisabled("Click a button, then press its key or mouse button. Right-click clears it.");
    ImGui::PopTextWrapPos();

    ImGui::TableNextColumn();
    ImGui::SeparatorText("Face Buttons");
    bind_cross({Action::X, Action::B, Action::Y, Action::A}, kFace);
    ImGui::SeparatorText("Right Stick");
    bind_cross({Action::RightUp, Action::RightDown, Action::RightLeft, Action::RightRight}, kDirections);
    bind_button(Action::RightStick, "Pressed");
    ImGui::SameLine();
    bind_button(Action::RightModifier, "Modifier");
    ImGui::Dummy({0, em * 0.2f});
    if (ImGui::Button("Mouse panning...", {cell * 2 + gap, 0})) {
      binding.reset();
      ImGui::OpenPopup("mouse");
    }
    ImGui::PopStyleVar();
    if (ImGui::BeginPopup("mouse")) {
      ImGui::SeparatorText("Moving the mouse");
      auto& mouse = draft.key_mouse.mouse;
      if (ImGui::RadioButton("Moves the right stick", mouse == MouseMode::RightStick)) mouse = MouseMode::RightStick;
      if (ImGui::RadioButton("Aims, as motion", mouse == MouseMode::Motion)) mouse = MouseMode::Motion;
      if (ImGui::RadioButton("Does nothing, only its buttons", mouse == MouseMode::Off)) mouse = MouseMode::Off;
      ImGui::SetNextItemWidth(em * 10);
      ImGui::SliderFloat("Sensitivity", &draft.key_mouse.sensitivity, 0.1f, 5, "%.1f", ImGuiSliderFlags_AlwaysClamp);
      ImGui::Checkbox("Invert up and down", &draft.key_mouse.invert_y);
      ImGui::TextDisabled("Ctrl+F9, or a click on the picture, starts it. Ctrl+F9 ends it.");
      ImGui::EndPopup();
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, em * 0.15f});
    ImGui::EndTable();
  }
  ImGui::PopStyleVar();
  ImGui::EndDisabled();

  ImGui::Separator();
  ImGui::Checkbox("Vibration", &draft.rumble);
  ImGui::SameLine();
  ImGui::Checkbox("Motion", &draft.motion);
  ImGui::SameLine();
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - em * 10 - gap);
  if (ImGui::Button("Defaults", {em * 5, 0})) {
    draft.key_mouse = {};
    binding.reset();
  }
  ImGui::SameLine();
  if (ImGui::Button("Clear", {em * 5, 0})) {
    draft.key_mouse.bindings = {};
    binding.reset();
  }
}

void Ui::advanced_page() {
  ImGui::SeparatorText("Controller");
  percent_slider("Stick Deadzone", draft.mapping.dead_zone, 0, 0.5f);
  percent_slider("ZL and ZR Threshold", draft.mapping.trigger_threshold, 0.05f, 0.95f);
  ImGui::Checkbox("Back + Up / Down / Right press Home / Capture / C", &draft.mapping.combos);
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
    if (reserved_key(code)) return true;
  } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
    code = kMouseCode + event.button.button;
  } else {
    return false;
  }
  rebind(draft.key_mouse.bindings, *binding, code);
  binding.reset();
  return true;
}

}  // namespace switchine
