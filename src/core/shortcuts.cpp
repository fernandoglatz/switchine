#include "shortcuts.h"

#include <algorithm>
#include <iterator>

namespace switchine {
namespace {

constexpr int kReturn = 40, kEscape = 41, kMinus = 45, kEquals = 46;
constexpr int kLeftCtrl = 224, kRightCtrl = 228;

bool function_key(int code) { return code >= 58 && code <= 69; }

}  // namespace

const ShortcutInfo kShortcuts[14] = {
    {Shortcut::Mute, "Audio Mute/Unmute", "Ctrl+M", 16, true},
    {Shortcut::VolumeDown, "Audio Volume Down", "-", kMinus, false},
    {Shortcut::VolumeUp, "Audio Volume Up", "=", kEquals, false},
    {Shortcut::Screenshot, "Capture Screenshot", "Ctrl+P", 19, true},
    {Shortcut::Configure, "Configure", "Ctrl+,", 54, true},
    {Shortcut::Connect, "Connect", "F4", 61, false},
    {Shortcut::Disconnect, "Disconnect", "F5", 62, false},
    {Shortcut::Reconnect, "Reconnect", "F6", 63, false},
    {Shortcut::ExitFullscreen, "Exit Fullscreen", "Esc", kEscape, false},
    {Shortcut::Exit, "Exit Switchine", "Ctrl+Q", 20, true},
    {Shortcut::Fullscreen, "Fullscreen", "F11", 68, false},
    {Shortcut::Mouse, "Toggle Mouse Panning", "Ctrl+F9", 66, true},
    {Shortcut::Recenter, "Recenter Motion", "Ctrl+R", 21, true},
    {Shortcut::StatusBar, "Toggle Status Bar", "Ctrl+S", 22, true},
};

const char* shortcut_keys(Shortcut shortcut) {
  for (const auto& s : kShortcuts) {
    if (s.shortcut == shortcut) return s.keys;
  }
  return "";
}

Shortcut find_shortcut(int code, bool ctrl, bool alt, const KeyBindings* bindings) {
  const auto plays = [&](int key) {
    return bindings && std::find(bindings->begin(), bindings->end(), key) != bindings->end();
  };
  if (alt) return code == kReturn && !ctrl ? Shortcut::Fullscreen : Shortcut::None;
  for (const auto& s : kShortcuts) {
    if (s.code != code || s.ctrl != ctrl) continue;
    if (function_key(code)) return s.shortcut;
    if (ctrl ? plays(kLeftCtrl) || plays(kRightCtrl) : plays(code)) return Shortcut::None;
    return s.shortcut;
  }
  return Shortcut::None;
}

bool reserved_key(int code) {
  return std::any_of(std::begin(kShortcuts), std::end(kShortcuts),
      [&](const ShortcutInfo& s) { return s.code == code && !s.ctrl && function_key(code); });
}

}  // namespace switchine
