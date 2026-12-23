# Switchine design

Status: approved 2026-12-23. Rewritten 2026-12-23: a desktop app for Windows
and Linux, no longer only a companion to Sunshine. Items marked (proposal) were not decided by the owner.

## Intent

A desktop app that feels like an emulator, but with the real console behind it:
open it, see and hear a docked Nintendo Switch 2 through a capture card, and play
with any controller connected to the computer. The buttons reach the console over a
USB Bluetooth adapter, as a Switch 2 Pro Controller.

## Goals

- Runs on Windows and Linux, and on macOS as far as the system allows, started like
  any other desktop app.
- Finds the capture card, the Bluetooth adapter and the controllers by itself, and
  remembers the choices.
- Recognizes the controllers the operating system does, connected before or after
  the app starts.
- Keyboard and mouse work as a controller: every key can be changed, and the mouse
  moves the right stick or the motion sensors.
- Guides the first pairing, then reconnects and wakes the console by itself.
- Rumble from the console reaches the controller. Motion works when the controller
  has sensors.
- Can be streamed: with Sunshine, the app is one more game in Moonlight.

## Non-goals for the first version (proposal)

- More than one player, macros, recording.
- The console's own mouse mode. Only the Joy-Con 2 sends mouse data (feature bit 4,
  ndeadly/switch2_controller_research), so it needs emulating a Joy-Con 2, which
  switch2con does not. To be tried after the first version.
- Changing Sunshine or Moonlight. The moonlight-web fork already sends motion.
- Bundling or redistributing switch2-ble-con, BTstack or Realtek firmware.

## Must not happen

- A button stays pressed on the console after a disconnect or crash.
- Rumble keeps running after a disconnect.
- The PC's regular Bluetooth adapter loses its driver.

## Constraints

- Windows 10/11 x64, Linux x64 and macOS 13 or later. macOS has not been tried with
  the adapter by anyone: built and unit tested there, no more is promised.
- A computer's own Bluetooth adapter is never touched: only a supported USB adapter
  (2357:0604, 0bda:8771) is opened, by its exact USB path.
- Dedicated Bluetooth adapter: TP-Link UB500 (2357:0604), owned and confirmed. On
  Windows it needs the WinUSB driver, set once with Zadig. On Linux it needs a udev
  rule for access, and the system cannot use it while the app does.
- Generic capture card that shows up as a webcam (UVC). Its real modes are unknown.
- Motion through Moonlight needs a client that sends it and Sunshine emulating a
  DualShock 4; an Xbox 360 virtual pad has no motion sensors.
- switch2-ble-con is new, by a single author, Windows only upstream, and for
  personal, non-commercial use only. Pin an exact commit; the Linux port is ours to
  maintain unless upstream takes it.

## Checked on the owner's hardware (2026-12-23, Linux VM)

- switch2-ble-con ported to Linux (libusb); its own tests pass.
- Pairing, buttons and stick work on the real Switch 2; the link reached 5 ms.
- Not checked: Windows, wake, reconnecting with a saved key, rumble, motion, video,
  audio and input lag.

## Approaches

1. **App on top of switch2-ble-con (chosen).** Native Switch 2 controller with wake
   support; least Bluetooth work. Trade-off: young dependency.
2. Ounce-bt. Ready-made app, but it emulates the original Pro Controller and does
   not document Switch 2 support or wake. Fallback with the same dongle.
3. Own Bluetooth implementation. Full control, by far the most work.

## Design (proposal)

    Controller -> app (switch2con inside) -> USB Bluetooth adapter ~> Switch 2
    Switch 2 dock -> HDMI -> capture card -> app window and speakers
    Optional: Sunshine streams the window, and its virtual pad is one more controller

One C++20 / CMake application using SDL3, which covers camera capture, audio,
gamepads and rendering in one library and uses the same toolchain as switch2con.

- **Window:** opens on the console's picture, windowed or fullscreen, with a menu
  like an emulator's: capture card, audio, controller and button mapping, Bluetooth
  adapter and pairing, wake console. When something is missing it says what and how
  to fix it.
- **Video:** newest frame wins, no frame queue. Prefer
  uncompressed NV12/YUY2; use MJPEG only if the card offers nothing else at 60 fps.
  List the card's modes and choose automatically, with an override in the config.
- **Audio:** capture card input to the default output with a small bounded buffer;
  drop old samples instead of accumulating delay.
- **Controller:** SDL's gamepad support, the same on Windows and Linux: Xbox,
  PlayStation, Switch, 8BitDo and generic pads. Follows a pad that appears after
  launch or reconnects.
  Buttons map by position by default (bottom button = B on the Switch), with a
  setting to map by label. Guide maps to HOME; Capture and C use button combinations.
- **Rumble:** read left/right intensity from the switch2con event stream and play it
  on the controller; when streaming, Sunshine returns it to the client. Send only changes, at a
  limited rate, always with a timeout, and zero on disconnect.
- **Motion:** switch2con expects an orientation quaternion plus acceleration in g, not
  raw gyro. Read gyro and accelerometer through SDL, fuse them into an orientation,
  and convert axes and units. Send no motion when the pad has no sensors.
- **Bluetooth:** the switch2con library runs inside the app, through its C interface
  (`s2c_*`), on its own threads. Decided 2026-12-23 instead of a child process: one
  program to start, no local server, less delay. If the app dies the Bluetooth link
  dies with it, and the console sees the controller leave.
- **Stuck-button safety:** every held input has a 200 ms lease, refreshed every
  50 ms. Losing the pad sends neutral immediately; if the app dies, the lease expires.
- **Wake:** attempted at launch with the saved pairing, plus a button combination.
- **Overlay:** short on-screen messages for no video signal, dongle missing,
  firmware missing, not paired, connecting and disconnected. Video keeps running
  when Bluetooth fails, and the reverse.
- **Config:** one JSON file for capture device, audio device, mode, and
  mapping.

## Testing

- Unit tests, runnable on Linux and Windows: mapping, stick scaling, motion fusion and
  axis conversion, rumble rate limit and timeout, lease refresh,
  neutral on disconnect, reconnect logic, config errors.
- The console link behind an interface, tested against a fake, errors included.
- Manual on hardware: pairing, wake, rumble, motion in a gyro-aiming game, a 30-minute session, unplugging the dongle, and
  killing the app while a button is held.

## Order of work

1. Done: pairing and buttons on the real console.
2. Check the capture card's modes, then wake, reconnect, rumble and a test motion.
3. App window with video and audio.
4. Controller forwarding, with pairing from the menu.
5. Rumble, then motion.
6. Wake, settings, packages for Windows and Linux.
7. Play through Sunshine and Moonlight.
