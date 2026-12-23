#pragma once

#include "key_mouse.h"

namespace switchine {

/// The app's own keys, the same as in the Eden emulator where both have the
/// function.
enum class Shortcut {
  None, Connect, Disconnect, Reconnect, Fullscreen, ExitFullscreen, Screenshot, Mute, VolumeDown, VolumeUp,
  Configure, StatusBar, Mouse, Recenter, Exit
};

struct ShortcutInfo {
  Shortcut shortcut;
  const char* name;
  const char* keys;
  int code;  ///< USB HID number, as in KeyBindings
  bool ctrl;
};

extern const ShortcutInfo kShortcuts[14];

/// For the menu: "Ctrl+P".
const char* shortcut_keys(Shortcut shortcut);

/// The shortcut that a key going down is. @p bindings are the game's keys, null
/// when the keyboard does not play: a plain key, or Ctrl, given to the game is
/// the game's.
Shortcut find_shortcut(int code, bool ctrl, bool alt, const KeyBindings* bindings);

/// Whether the key may not be given to the game at all.
bool reserved_key(int code);

}  // namespace switchine
