# Switchine

Play a docked Nintendo Switch 2 in a window on your computer. The picture and
sound come from a USB capture card. Your controller, or the keyboard and mouse,
reaches the console over a USB Bluetooth adapter, as a Pro Controller would.
Like an emulator, with the real console doing the work.

Unofficial: not made, approved or supported by Nintendo.

```
Switch 2 dock --HDMI--> capture card --USB--> Switchine --> screen and speakers
Switch 2 <--Bluetooth-- USB adapter <--USB-- Switchine <-- controller, keyboard, mouse
```

![The window, with the Controller menu open](docs/images/menu.png)

| When something is missing, it says what to do | Every key can be changed |
|---|---|
| ![What to plug in and how to pair](docs/images/setup.png) | ![The list of keys](docs/images/keys.png) |

The colour bars are the built-in test picture (`--test-pattern`), in place of a game.

## What you need

- A Switch 2 in its dock.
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

1. Start Switchine. The first time, it waits for a console to pair.
2. On the Switch 2, open **Controllers > Change Grip/Order**.
3. When the controller shows up, press **L + R** (on the keyboard, Q + Left Shift).

From then on it connects by itself, and wakes the console if it sleeps.

| Key | |
|---|---|
| F9 | Motion: this is straight ahead |
| F10, or a click on the picture | Give the mouse to the game; F10 takes it back |
| F11 | Fullscreen |

The keys to start with are W A S D (left stick), arrows (D-pad), I J K L or the
mouse (right stick), Space (B), E (A), R (X), F (Y), Q (L), Left Shift (R), right
and left mouse button (ZL, ZR), Enter (+), Tab (-), H (HOME), P (Capture) and
C (GameChat). Change them in **Controller > Keys**. The mouse can also aim as motion,
for games with gyro aiming: **Controller > Mouse**.

The console's own mouse mode is not supported: the console takes mouse movement only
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

Settings, the pairing key and `bluetooth.log` stay in the user's data folder
(`~/.local/share/Switchine` or `%APPDATA%\Switchine`). The log contains Bluetooth keys:
do not post it.

## Licences

Switchine builds on [switch2-ble-con](https://github.com/dodgedoge-dev/switch2-ble-con)
and [BTstack](https://github.com/bluekitchen/btstack), both for **personal,
non-commercial use only**. They are downloaded when building, with the changes in
`patches/`. A built Switchine is bound by their terms. It also uses
[SDL](https://libsdl.org), [Dear ImGui](https://github.com/ocornut/imgui) and
[nlohmann/json](https://github.com/nlohmann/json).
