# Switchine Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A desktop app that shows a docked Switch 2 through a capture card and plays it with any controller over a USB Bluetooth adapter.

**Architecture:** `src/core` holds pure logic (no SDL, no Bluetooth), all unit tested. `src/console` wraps switch2con's C interface and finds the adapter. `src/app` is SDL3 (window, camera, audio, gamepads) with a Dear ImGui menu.

**Tech Stack:** C++20, CMake 3.22, SDL 3.4.22, Dear ImGui 1.93.1, nlohmann/json 3.12.0, doctest, switch2-ble-con a663d5a, BTstack 330e195, libusb (Linux, macOS), WinUSB (Windows).

**Spec:** `docs/superpowers/specs/2026-12-22-switchine-design.md`

## Global Constraints

- Windows 10/11 x64, Linux x64, macOS 13+. Everything in the repository is in English.
- Only adapters 2357:0604 and 0bda:8771 are opened, by exact USB path.
- Every held input has a 200 ms lease, refreshed every 50 ms. Losing the pad sends neutral at once.
- Rumble always has a timeout and goes to zero on disconnect.
- switch2-ble-con, BTstack and Realtek firmware are fetched at build time, never committed. Personal, non-commercial use only.
- No commits unless the owner asks: commit steps are left out.

## Review Focus

- No adapter, or one without permission: says so within a second, never a 30 s wait (Task 3).
- The pad is unplugged while a button is held: neutral at once (Task 2).
- The settings file is damaged: starts with defaults and keeps the damaged file (Task 2).
- The capture card is unplugged and plugged back: the picture returns by itself (Task 4).
- "Pair new console" pressed while connected: asks first, since it forgets the console (Task 5).

---

### Task 1: Build with the pinned Bluetooth library

**Files:** `CMakeLists.txt`, `cmake/Dependencies.cmake`, `cmake/ApplyPatch.cmake`, `patches/switch2-ble-con.patch`, `patches/btstack.patch`, `.gitignore`

**Produces:** targets `s2c` (C interface `switch2con.h`), `switchine_core`, `switchine`, `switchine_tests`.

- [ ] Patches: POSIX platform layer, AES through BTstack's rijndael off Windows, upstream's own two BTstack fixes.
- [ ] `ctest` runs upstream's codec and report tests on the patched code and passes.

### Task 2: Core logic

**Files:** `src/core/{pad_state.h,mapping,input_pacer,rumble_gate,motion_fusion,video_mode,device_match,settings}.{h,cpp}`, `tests/test_core.cpp`

**Produces** (namespace `switchine`):
- `ConsoleInput map_pad(const PadState&, const MappingOptions&)`
- `bool InputPacer::due(const ConsoleInput&, int64_t now_ms)`, `void InputPacer::reset()`
- `std::optional<RumbleCommand> RumbleGate::event(float low, float high, int64_t now_ms)`, `::tick(int64_t now_ms)`
- `void MotionFusion::gyro(x, y, z, uint64_t t_ns)`, `::accel(x, y, z)`, `Motion MotionFusion::sample() const`
- `int choose_mode(const std::vector<VideoMode>&)`, -1 when empty
- `int match_audio(const std::string& camera, const std::vector<std::string>& inputs)`, -1 when none
- `Settings load_settings(path, std::string& warning)`, `bool save_settings(path, const Settings&)`

- [ ] Tests first. By position, bottom button = B; by label, an Xbox A = A; Nintendo pads the same both ways; dead zone and full tilt = 100; triggers become ZL/ZR.
- [ ] A held button is sent every 50 ms, neutral once; motion at most every 5 ms.
- [ ] Rumble stops 200 ms after the last event.
- [ ] A pad at rest stays level for 60 s with a gyro bias of 0.01 rad/s; a 90 degree turn reads 90 degrees within 2.
- [ ] 1080p60 uncompressed beats 1080p60 MJPEG, which beats 4K30; MJPEG above 1080p is not chosen while there is another.
- [ ] Damaged settings: defaults, a warning, and the file kept as `settings.json.bad`.

### Task 2b: Keyboard and mouse (asked for 2026-12-23)

**Files:** `src/core/key_mouse.{h,cpp}`, `tests/test_key_mouse.cpp`

**Produces:** `class KeyMouse`: `key(int code, bool down)`, `move(float dx, float dy, int64_t now_ms)`, `release_all()`, `ConsoleInput sample(const KeyMouseOptions&, int64_t now_ms)`; `ConsoleInput combine(const ConsoleInput&, const ConsoleInput&)`.

- [ ] Opposite directions cancel; losing the window releases everything; the stick returns 40 ms after the mouse stops; the mouse as motion turns and stops where it is, pitch held within 80 degrees; bindings survive the settings file.

### Task 3: Console link

**Files:** `src/console/{adapter.h,adapter_posix.cpp,adapter_windows.cpp,firmware,console_link}.{h,cpp}`, `tests/test_console.cpp`

**Produces:**
- `AdapterInfo find_adapter()`, state `Missing | NoAccess | Ready`; `void select_adapter(const AdapterInfo&)`
- `std::string prepare_firmware(const std::vector<path>& candidates, const path& target)`, empty when missing
- `class ConsoleLink`: `connect()`, `pair()`, `wake()`, `disconnect()`, `submit(const ConsoleInput&)`, `ConsoleStatus status()`, `set_rumble_handler(...)`

- [ ] Tests against a fake backend: missing adapter reported without starting the stack, no access reported, commands in order, start error shown, rumble zero on disconnect.

### Task 4: Picture and sound

**Files:** `src/app/{video,audio}.{h,cpp}`

- [ ] A capture thread keeps only the newest frame; a lost card is looked for every second.
- [ ] Sound: at most 60 ms waiting, the excess is dropped.
- [ ] `--test-pattern` stands in for a card.

### Task 5: Controllers, menu and main loop

**Files:** `src/app/{pads,ui,main}.{h,cpp}`, `packaging/linux/*`, `README.md`

- [ ] An input thread reads the active pad every 4 ms; keyboard keys work as a pad.
- [ ] Menu: Console, Video, Audio, Controller, View. A panel says what is missing and how to fix it.
- [ ] Checked on a virtual display with a virtual pad and a screenshot, then on the owner's console.

### Task 6: Windows and macOS

**Files:** `.github/workflows/build.yml`

- [ ] Cross-compile for Windows here; build and test the three systems in CI once pushed.
