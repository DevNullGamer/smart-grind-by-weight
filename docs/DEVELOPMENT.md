# Development Guide

This guide is for developers who want to build the Smart Grind-by-Weight firmware from source, contribute to the project, or modify the code for their own use.

**End users:** If you just want to use the device, download pre-built firmware from [Releases](https://github.com/DevNullGamer/smart-grind-by-weight/releases) instead.

---

## 🛠️ Development Setup

### Prerequisites

- **Python 3.9+** with pip
- **Git** for version control
- **USB cable** for initial firmware flashing
- **Hardware** (ESP32-S3 board, HX711, load cell) for testing

### Initial Setup

1. **Clone the repository:**
   ```bash
   git clone https://github.com/DevNullGamer/smart-grind-by-weight.git
   cd smart-grind-by-weight
   ```

2. **Install development dependencies:**
   ```bash
   python3 tools/grinder.py install
   ```

This automatically creates a virtual environment (`tools/venv`) and installs all required dependencies including PlatformIO.

In the commands below, `<venv-python>` stands for the virtual environment's Python: `tools/venv/bin/python` on macOS/Linux, `tools\venv\Scripts\python.exe` on Windows. If you see `No module named platformio`, re-run `python3 tools/grinder.py install`.

---

## 🔧 Build Targets

The project has three build targets. All of them run on both the Waveshare 1.64" V1 and V2 boards: the board revision is detected at runtime (see [Board Detection](#board-detection)), so there is no per-revision target.

### Production Target: `waveshare-esp32s3-touch-amoled-164`
- **Use case:** Real hardware (V1 or V2 board) with load cell and grinder connected
- **Hardware:** Full ESP32-S3 + HX711 + load cell + grinder motor relay
- **Features:** All functionality enabled
- **Optimizations:** `-Ofast` optimization level for performance
- **Display:** SH8601 through Waveshare's native `esp_lcd` QSPI driver; board-specific pins come from the runtime board config

### Debug Target: `waveshare-esp32s3-touch-amoled-164-debug`
- **Use case:** Development and debugging with real hardware
- **Hardware:** Full ESP32-S3 + HX711 + load cell + grinder motor relay
- **Features:**
  - All functionality enabled
  - Debug symbols included
  - 2-second UI serial delay for easier debugging
  - Serial monitor filters to suppress harmless touch driver errors

### Mock/Development Target: `waveshare-esp32s3-touch-amoled-164-mock`
- **Use cases:**
  - Development without connected load cell or grinder
  - Testing with device installed in grinder without wasting beans or taxing the motor
- **Hardware:** Can run on just the ESP32-S3 Waveshare board (without HX711 or grinder) OR with full hardware installed
- **Features:**
  - Simulated load cell readings (green background indicates mock HX711 driver is active)
  - Mock grinder motor (visual indicator instead of relay activation)
  - Debug features enabled

**Mock mode benefits:**
- Develop UI changes without affecting the actual grinder
- Bring your waveshare board with you for coding and testing on the road :)
- Work on new features without hardware setup or bean waste
- Capture USB serial messages for debugging

---

## 🚀 Building & Flashing

### Development Platform

This project uses the **pioarduino ESP32 platform** (a community fork) instead of the standard Espressif ESP32 platform. This ensures proper support for the Waveshare ESP32-S3 AMOLED display.

**Platform Details:**
- **Platform**: [pioarduino/platform-espressif32](https://github.com/pioarduino/platform-espressif32) (stable release)
- **Framework**: Arduino ESP32 Core 3.x
- **Target**: ESP32-S3 with AMOLED touch display

The platform dependency is automatically handled by PlatformIO via the `platformio.ini` configuration.

### Build Commands

**Build production firmware:**
```bash
python3 tools/grinder.py build
```

**Build debug firmware:**
```bash
<venv-python> -m platformio run -e waveshare-esp32s3-touch-amoled-164-debug
```

**Build mock/development firmware:**
```bash
<venv-python> -m platformio run -e waveshare-esp32s3-touch-amoled-164-mock
```

**Clean build artifacts:**
```bash
python3 tools/grinder.py clean
```

### Initial USB Flashing

For the first-time setup or when BLE isn't working:

```bash
# Build and upload via USB (production)
python3 tools/grinder.py build
<venv-python> -m platformio run --target upload -e waveshare-esp32s3-touch-amoled-164

# Or for debug target
<venv-python> -m platformio run --target upload -e waveshare-esp32s3-touch-amoled-164-debug

# Or for mock target
<venv-python> -m platformio run --target upload -e waveshare-esp32s3-touch-amoled-164-mock
```

### BLE OTA Updates (After Initial Setup)

Once the device is running and connected to Bluetooth:

```bash
# Build and upload wirelessly (production)
python3 tools/grinder.py build-upload

# Upload the existing production build (.pio/build/waveshare-esp32s3-touch-amoled-164/firmware.bin)
python3 tools/grinder.py upload

# Upload specific firmware file
python3 tools/grinder.py upload path/to/smart-grind-by-weight-vX.X.X.bin

# Force full firmware update (skip delta patching)
python3 tools/grinder.py build-upload --force-full

# Scan for BLE devices
python3 tools/grinder.py scan

# Get device system info
python3 tools/grinder.py info
```

One image serves both board revisions. `--variant v1|v2` is deprecated: it is still accepted but ignored (a warning is printed).

A bare `upload` (no firmware path) always uploads the **production** env's build output, so run `build` (or `build-upload`) first; a debug or mock build is not picked up automatically, pass its `firmware.bin` path explicitly.

Delta updates use `firmware_cache/<env>/build_NNN.bin` as the base. For the production env, legacy caches (flat `firmware_cache/build_NNN.bin` and `firmware_cache/waveshare-esp32s3-touch-amoled-164-v2/`) are also searched; if they hold different files for the same build number, the base is ambiguous and a full update is sent instead.

---

## Board Detection

The firmware identifies the Waveshare 1.64" revision (V1 or V2) at boot; see [DESIGN-NOTES.md](DESIGN-NOTES.md) for the reasoning.

- **Detection** (`src/hardware/board_detect.cpp`, pure decision logic in `board_decide.cpp`): GPIO45 read with pull-up (low = V2, high = V1), V2 confirmed by counting panel TE edges on GPIO45 with the panel on CS=GPIO46, GPIO18 pull-down read as a hint (a conflicting level can veto to UNKNOWN/cached board). Conflicting signals give UNKNOWN (or the last known board for display only).
- **Motor safety:** the grinder output is enabled only when the board was established by probe or by the user. UNKNOWN and cached boards run with the motor disabled. GPIO18 is never driven before the board is known and never on V2.
- **Runtime config:** use `board()` from `src/config/board_config.h` instead of compile-time pin macros.
- **Override**, stored in NVS (`board_override`, applied after restart):
  - On the device: **Menu → Hardware board** (Auto / V1 / V2). When the board is UNKNOWN an on-screen picker appears at boot.
  - Over BLE: `python3 tools/grinder.py board auto|v1|v2`. `auto` is always accepted; `v1`/`v2` only while the board is not established by probe or user.
  - Restart the grinder to apply.
- **Warning:** forcing V1 on a real V2 board makes the firmware drive GPIO18 as the motor output, which is the V2 touch interrupt input (4.7k pull-up). Use the override only to correct a wrongly detected board.
- `python3 tools/grinder.py info` shows the board and how it was determined (`probe`, `user`, `cached`).
- Host unit tests for the decision logic live in `test_native`; run `pio test -c platformio-native.ini -e native-test`.

---

## Motor and Grind Safety

Design, thresholds and limitations are in the "Safety batch 1" section of [DESIGN-NOTES.md](DESIGN-NOTES.md); user-facing messages are in [TROUBLESHOOTING.md](TROUBLESHOOTING.md#grind-stopped-with-an-err-message).

- **Host tests:** the pure modules `src/hardware/sensor_health.*`, `src/controllers/grind_safety.*` and `src/hardware/rmt_pulse_math.*` have no Arduino dependencies and are covered by `pio test -c platformio-native.ini -e native-test`. `check_safety()` itself and the settled-check wiring need Arduino and can only be exercised on hardware (Build C: not yet run).
- **New aborts:** add them with `GrindController::check_safety()` / `raise_safety()` (kill switch `GRIND_SAFETY_ABORTS_ENABLED` in `src/config/grind_control.h`), not with ad-hoc `set_error_message` + `switch_phase(TIMEOUT)`. Keep the decision logic in `grind_safety.*` so it stays host-testable.
- **Debug environments** (never in the main env or releases; the `DEBUG_*` flags default to 0 in `src/config/debug.h` and are set only by these envs; `DEBUG_RMT_SELFTEST_FORCE_BOARD_V2` additionally `#error`s without the self-test flag):

| Environment (suffix of `waveshare-esp32s3-touch-amoled-164`) | Flag | Purpose |
|---|---|---|
| `-rmt-selftest` | `DEBUG_RMT_PULSE_SELFTEST=1` | Boot-time pulse timing measurement over 20 ms - 4000 ms, prints requested vs measured. Disconnect the grinder from mains. |
| `-rmt-selftest-v2` | adds `DEBUG_RMT_SELFTEST_FORCE_BOARD_V2=1` | Same, with the board established as V2 (GPIO16 only, nothing stored) for V2 boards that boot from the cached board. `#error` without the self-test flag. |
| `-eez-demo` | `DEBUG_EEZ_SCREEN_DEMO=1` | Display-only screen demo (chg029): steps through 83 scenarios of every screen and menu page so they can be photographed before and after a conversion to EEZ Studio. BOOT button short = next, long (0.7 s) = back; serial `n` next, `p` back, `r` again, `l` list, `<number>` + Enter jump; menu pages scroll one screen per "next". Prints `[EEZ-DEMO] n/N <name>`. The grinder is locked out, no controller events are bound, nothing is written to NVS; touch only scrolls. Optional `-DDEBUG_EEZ_DEMO_AUTO_MS=<ms>` advances by itself. `#error` with any other debug flag. See "Screen demo (chg029)" in DESIGN-NOTES.md. |
| `-deadman-test` | `DEBUG_GRINDER_DEADMAN_TEST=1` | Motor deadman fires 3 s after start: any longer continuous run ends with `Err: motor` and the MOTOR_FAULT warning. Also sets `DEBUG_GRINDER_DEADMAN_AUTORUN=1`: ~6 s after boot one continuous run starts by itself (motor really runs 3 s on every boot with a grinder connected), serial `[DEADMAN-TEST] ...` ends with `result: deadman tripped, fault latched, pin LOW` (or `skipped` / `INCONCLUSIVE` / `FAILED`). Seen on a bench V2 with nothing attached, build 304. |

  Example: `python3 -m platformio run -e waveshare-esp32s3-touch-amoled-164-rmt-selftest-v2 -t upload`, then watch the serial monitor. Reflash the normal build afterwards; these images must not be used for grinding.

---

## Editing the UI in EEZ Studio

Pilot (chg028): the OTA update failed page is the first screen built in EEZ Studio. Design, findings and limits are in the "EEZ Studio pilot (chg028)" section of [DESIGN-NOTES.md](DESIGN-NOTES.md).

- Open `eez/ui.eez-project` in EEZ Studio 0.27.1 (the version the export is pinned to), edit, save.
- Run `python3 tools/eez/export.py`. It runs Studio headless on a copy of the project, so the Studio window does not have to be open. Whether it runs with the window open was not tested; close Studio if the export fails. It normalises the output, writes `src/ui/generated/` and `MANIFEST.json`, and fails loudly if Studio does not report a successful build.
- Never edit `src/ui/generated/` by hand. `python3 tools/eez/export.py --check` verifies the committed files against `MANIFEST.json` offline, without Studio, and fails on an edited or stale file. Commit the project and the generated files together.
- Studio is found at its default install path (Windows `%LOCALAPPDATA%\Programs\eezstudio\EEZ Studio.exe`, macOS `/Applications/EEZ Studio.app`). For another location set `EEZ_STUDIO_EXE` to the executable.
- The export runs Studio with `ELECTRON_RUN_AS_NODE` removed from its environment. A shell that sets it (for example one started from an Electron app) makes Studio exit with "bad option".
- Studio offers LVGL 9.5 at most, while the firmware pins 9.6.0. The export compiles against 9.6.0; a bump of the pin needs the same check.
- Which screens are converted, and what C++ still sets after adopt: "EEZ Studio screen conversion (chg029), summary" in [DESIGN-NOTES.md](DESIGN-NOTES.md).

### How to add a screen or menu row

**New screen (a project page):**

1. Register the page first in `PAGE_PREFIXES` in `tools/tests/test_eez_generated_guard.py` (`"name": "prefix"`). Every identifier on the page starts with `<prefix>_`; the page's one container is `<prefix>_panel`.
2. In Studio, open `eez/ui.eez-project`, add a user page with the registered name and one screen holding only `<prefix>_panel`. Set border width, background opacity and all four paddings explicitly on the root panel (`root_panel_problems`). Give every widget the C++ touches a lowercase identifier. Use the shared styles (`lvglStyles`) and colours that equal `THEME_COLOR_*`.
3. Save, run `python3 tools/eez/export.py`, then `python3 tools/eez/export.py --check`. Commit the project and the generated files together.
4. Write the class. In `create()` call `create_screen_<name>()` once, then `screen = adopt_eez_panel(objects.<name>, objects.<prefix>_panel);` (`src/ui/ui_helpers.h`; menu pages and the READY profile page pass the parent as the third argument). Copy the named widgets into members. Do not call `create_screens()` or `ui_init()`, and write no `lv_*_create` call (`WIDGET_CREATE_ALLOWLIST`).
5. Keep any fix-up to the allowlisted calls (`POST_ADOPT_STYLE_CALLS`). A 56 or 60 pt label is named `*_font56` / `*_font60`, gets a stand-in size in Studio, and its real font is set in C++ right after adopt (`custom_font_problems`).
6. Add a demo scenario for every state of the screen to `kScenarios` in `src/ui/eez_demo.cpp`. Scenarios are display-only: no motor, NVS or controller call.
7. Test: `PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest tools/tests/test_eez_generated_guard.py tools/tests/test_eez_demo_guard.py`, then the full pytest run and the native tests. Build the main env and `waveshare-esp32s3-touch-amoled-164-eez-demo` (run `pio` from PowerShell, not Git Bash).

**New menu row (a `menu_setting_table` row on a menu page):**

1. Add the enumerator before `COUNT` in `ToggleSetting`, `SliderSetting` or `RadioSetting` (`src/system/menu_setting_table.h`) and its definition in `menu_setting_table.cpp`. The table is the single source of keys, ranges, labels and option texts.
2. In Studio, add the widget to the page the row belongs to, with the identifier `<page>_sw_<enum_lower>` (switch, plus its `_label` text slot), `<page>_sl_<enum_lower>` (slider, plus `_label`) or `<page>_rg_<enum_lower>` (radio group whose children are exactly the N option buttons `_opt0` to `_optN-1`, each with `_opt<i>_label`). Its static text must equal the table text; change the table first, then copy the text into Studio. Then run the export.
3. In `src/ui/screens/menu_bindings.cpp`, add a `case` in `toggle_slot`, `slider_slot`, `slider_label_slot` or `radio_slot` that returns `objects.<id>`. Do not add a `default`.
4. Test: `tools/tests/test_eez_menu_guard.py` checks the case, the identifier, the type and the texts. `tools/tests/test_menu_walk_guard.py` requires every enumerator to be driven by the `waveshare-esp32s3-touch-amoled-164-menu-walk` env or listed in `WALK_SKIPPED_SETTINGS` with a reason. Add a demo scenario if the row has a new visible state.
5. Do not hand-build the row in C++ and do not add a second key, range or label in C++.

## 📦 Release Process

For maintainers creating releases, see **[RELEASES.md](RELEASES.md)** for detailed release workflow documentation.

---

## 🐛 Debugging

### Serial Monitor

```bash
# Monitor serial output via PlatformIO
<venv-python> -m platformio device monitor
```

Note: the `LOG_BLE(...)` macro in `src/config/logging.h` is currently just `Serial.printf`, so those messages appear only on the USB serial monitor, not in the BLE debug stream below. Messages in the BLE stream come from the BLE manager's own log path; `LOG_BLE_DEBUG` is serial output enabled by `ENABLE_BLE_DEBUG_VERBOSE`.

### BLE Debug Monitoring

```bash
# Live debug monitoring via BLE
python3 tools/grinder.py debug
```

**⚠️ BLE Monitoring Limitations:**
- **Boot messages are missed** - BLE connection establishes after device boot
- **Kernel panics not captured** - System-level crashes bypass BLE and go directly to serial
- **Framework messages missing** - Low-level Arduino/ESP-IDF messages don't route through BLE
- **Best for application debug** - Primarily receives debug messages from the smart-grind-by-weight firmware itself

For complete debugging (including boot sequence and system messages), use USB serial monitoring.

### Memory Layout (LVGL in PSRAM)

LVGL allocates widgets, styles and draw buffers from PSRAM so internal RAM stays available for BLE and FreeRTOS task stacks.

- `LV_USE_STDLIB_MALLOC` is set to `LV_STDLIB_CUSTOM` in `include/lv_conf.h`.
- The allocator lives in `src/ui/lvgl_psram_alloc.cpp`. It tries PSRAM first and falls back to internal RAM if PSRAM is full or unavailable.
- `lv_mem_monitor` is not supported by this allocator; use the boot log instead.
- At boot, `[HEAP]` lines report free internal RAM and the largest free block before UI init, after UI init and after BLE enable. If BLE fails to start or the device becomes unstable, check these first.
- LVGL is pinned to an exact version in `platformio.ini`. To bump it: change the pin, regenerate `include/lv_conf.h` from the `lv_conf_template.h` of that version and re-apply the `sgbw:` deviations, diff the effective config (`gcc -E -dM`) old vs new, run `python3 -m pytest tools/tests/test_lvgl_pin.py`, build, and check the screen. Details: `docs/DESIGN-NOTES.md` "LVGL pin and config".

---

## 📚 Additional Documentation

- **[DOC.md](DOC.md)** - Complete build instructions and parts list
- **[TROUBLESHOOTING.md](TROUBLESHOOTING.md)** - Common issues and solutions
- **[GRINDER_COMPATIBILITY.md](GRINDER_COMPATIBILITY.md)** - Adapting to different grinder models
- **[RELEASES.md](RELEASES.md)** - Release process and versioning

---

## Tests and CI

Run the same checks as CI locally (no hardware, BLE or PlatformIO build needed for the Python part):

```bash
python3 -m pip install -r tools/requirements-dev.txt   # pytest, ruff, colorama
python3 -m ruff check .                                # errors-only lint (ruff.toml)
python3 -m compileall -q tools
PYTEST_DISABLE_PLUGIN_AUTOLOAD=1 python3 -m pytest     # tools/tests (pytest.ini)
pio test -c platformio-native.ini -e native-test       # host tests in test_native/
```

After editing anything in `web/portal/`, run `python3 tools/portal/build_page.py` to regenerate `index.html`; the build strips comments and indentation from the inlined parts (the sources keep them), and a test fails on a stale page.

jaapp-gbw (GaggiMate link, chg006): the pure `src/bluetooth/ble_*` and `src/bluetooth/jgbw_*` modules are in the native suite (the vectors are `tools/tests/jgbw_vectors.json`, loaded through `test_native/jgbw_vectors.h`), and `tools/tests/test_jgbw_contract.py` keeps the spec `docs/JAAPP-GBW-PROTOCOL.md`, the constants in `src/config/bluetooth.h` and the vectors equal; `test_ble_task_guard.py`, `test_jgbw_ble_guard.py`, `test_jgbw_start_guard.py` and `test_jgbw_controller_guard.py` are text guards (Bluetooth task never calls LVGL/NVS/controllers; the start path). The earlier GLink protocol, its GaggiMate plugin and its Python tools are preserved by the tag `keep/glink-chg026` and the branch `keep/own-glink-plugin-chg024`; the GaggiMate driver lives in GaggiMate's repository. Use `tools/ble/grinder-ble.py` directly if `tools/grinder.py` cannot create its venv (it prints a noisy `detools` pip build error before working).

`tools/tests/test_nvs_single_source.py` (part of pytest) fails if a menu NVS key literal appears outside `src/system/ui_settings.*` (plus the A4 exceptions `grind_controller.h` and `profile_controller.cpp`, and the walk harness) or UI code uses `Preferences` (except `grinding_screen.*` and the walk harness). The menu bench walk (`DEBUG_MENU_WALK`, env `waveshare-esp32s3-touch-amoled-164-menu-walk`, bench board only) and its golden diff are described in `docs/DESIGN-NOTES.md` "Menu refactor (chg006 item 23)".

The native suite (`test_native/`) builds only the pure modules listed in `build_src_filter` of `platformio-native.ini`. Among them are `src/hardware/circular_buffer_math/` (the locked load cell ring), `src/hardware/calibration_math.*` and `src/hardware/rmt_pulse_math.*` (rmt_pulse_math is described under Motor and Grind Safety). The `pio test` summary line gives the current number of test cases.

On Windows use `python` and set the variable with `$env:PYTEST_DISABLE_PLUGIN_AUTOLOAD='1'` (PowerShell). Node tests under `tools/tests/*.test.js` (if present) run with `node --test tools/tests/*.test.js`.

`.github/workflows/ci.yml` runs these on pushes to `main`, pull requests and manual dispatch, and builds the production env `waveshare-esp32s3-touch-amoled-164` after the tests pass. `release.yml` runs the same tests (without the firmware build) before building a tag, so a failing test blocks the release.

`firmware_cache/<env>/` keeps only the newest 20 `build_NNN.bin` files (`FIRMWARE_CACHE_KEEP` in `tools/build-scripts/post_build.py`); a delta upload against a pruned build falls back to a full update. `tools/web-flasher/firmware/` is generated by `deploy-web-flasher.yml` and is not tracked.
