# Switchine

Play a docked Nintendo Switch 2, or the first Switch, in a window on your computer. The picture and
sound come from a USB capture card. Your controller, or the keyboard and mouse,
reaches the console over a USB Bluetooth adapter, as a Pro Controller would.
Like an emulator, with the real console doing the work.

Unofficial: not made, approved or supported by Nintendo.

```
Console's dock --HDMI--> capture card --USB--> Switchine --> screen and speakers
Console <--Bluetooth-- USB adapter <--USB-- Switchine <-- controller, keyboard, mouse
```

![The Controls page of the settings](docs/images/controls.png)

| The window, with its menu and status bar | When something is missing, it says what to do |
|---|---|
| ![The window with the Emulation menu open](docs/images/menu.png) | ![What to plug in and how to pair](docs/images/setup.png) |

The menus, settings and shortcuts are laid out like the Eden emulator's.

The colour bars are the built-in test picture (`--test-pattern`), in place of a game.

## What you need

- A Switch 2 or a Switch in its dock.
- A capture card that works as a webcam (UVC). 1080p at 60 fps is best.
- A **TP-Link UB500** (USB ID `2357:0604`), or an adapter with the same Realtek
  RTL8761BU chip and the ID `0bda:8771`. The computer's own Bluetooth is never used.
- Windows 10 or later, or Linux. macOS is in the code but has not been tried.
- Any controller SDL knows (Xbox, PlayStation, Switch, 8BitDo...), or none.

## Installing

**Windows:** download the `.msi` from the
[latest release](https://github.com/fernandoglatz/switchine/releases/latest) and run it,
or unpack the `.zip` anywhere. Neither is signed, so Windows may warn about an unknown
publisher: More info > Run anyway.

**Linux and macOS:** see [Building](#building).

## Setting up the adapter

**Windows:** give the adapter the WinUSB driver, once, with
[Zadig](https://zadig.akeo.ie): Options > List All Devices, choose the USB adapter
(check its ID), choose WinUSB, Replace Driver. Windows can then no longer use that
adapter itself, until you remove the driver in Device Manager. Do not choose the
computer's own Bluetooth.

**Linux:** allow your user to open it, once:

```bash
sudo cp packaging/linux/70-switchine.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger --subsystem-match=usb --action=add
```

While Switchine runs, the system cannot use that adapter.

## Playing

1. Start Switchine. For the first Switch, choose it in **Emulation > Console**. The first
   time, it waits for a console to pair.
2. On the console, open **Controllers > Change Grip/Order**.
3. When the controller shows up, press **L + R** (on the keyboard, Q + E).

From then on it connects by itself, and wakes the console if it sleeps. Each of the two
consoles remembers its own pairing, so you can go back and forth. Playing the first Switch
is new and has only been tested against a simulated console.

| Shortcut | |
|---|---|
| F11, Alt+Enter, or View > Fullscreen | Fullscreen; Esc also leaves it |
| F4, F5, F6 | Connect, disconnect, reconnect |
| Ctrl+F9, or a click on the picture | Give the mouse to the game; Ctrl+F9 takes it back |
| Ctrl+, | Settings |
| Ctrl+P | Screenshot, saved in Pictures/Switchine |
| - and =, Ctrl+M | Volume, mute |
| Ctrl+S | Status bar |
| Ctrl+R | Motion: this is straight ahead |
| Ctrl+Q | Exit |

The keys to start with:

| Console | Key | Console | Key |
|---|---|---|---|
| Left stick | W A S D, Left Shift for half way | Right stick | I J K L, or the mouse |
| Left stick press | F | Right stick press | G |
| A, B, X, Y | C, X, V, Z | D-pad | Arrows |
| L, R | Q, E | ZL, ZR | R, T |
| Plus, Minus | M, N | Home, Capture | H, P |
| GL, GR | The mouse's side buttons | C (GameChat) | B |

Change them in **Emulation > Configure > Controls**; mouse buttons work as keys too. The
mouse can also aim as motion, for games with gyro aiming: **Mouse panning** on that page.

The first Switch has no GL, GR and C buttons: those keys do nothing there.

The Switch 2's own mouse mode is not supported: the console takes mouse movement only
from a Joy-Con 2, and Switchine appears as a Pro Controller.

## Building

CMake 3.22 or later and a C++20 compiler. Everything else is downloaded, including the
adapter's firmware from linux-firmware. Linux also needs the libusb, X11, Wayland, sound
and udev development packages listed in
[build.yml](.github/workflows/build.yml).

```bash
cmake -B build
cmake --build build --parallel
ctest --test-dir build
./build/switchine                  # --test-pattern runs without a capture card
```

Keep the `firmware` folder beside the program.

### Releasing

Pushing a version tag builds and tests the Windows version, then publishes its installer
and zip as a GitHub release:

```bash
git tag v0.1.0 && git push origin v0.1.0
```

## Privacy

Settings, the pairing keys and the logs (`bluetooth.log`, `bluetooth-switch.log`) stay in the user's data folder
(`~/.local/share/Switchine` or `%APPDATA%\Switchine`). The logs can contain Bluetooth
keys: do not post them.

## Licences

Switchine builds on [switch2-ble-con](https://github.com/dodgedoge-dev/switch2-ble-con)
and [BTstack](https://github.com/bluekitchen/btstack), both for **personal,
non-commercial use only**. They are downloaded when building, with the changes in
`patches/`. A built Switchine is bound by their terms. It also uses
[SDL](https://libsdl.org), [Dear ImGui](https://github.com/ocornut/imgui) and
[nlohmann/json](https://github.com/nlohmann/json).
