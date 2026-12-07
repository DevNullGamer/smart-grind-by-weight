# Smart Grind-by-Weight Documentation

Complete build instructions, parts list, and usage guide for the Smart Grind-by-Weight system.

---

## 📋 Table of Contents

- [Smart Grind-by-Weight Documentation](#smart-grind-by-weight-documentation)
  - [📋 Table of Contents](#-table-of-contents)
  - [🛠️ Parts List](#️-parts-list)
    - [3D Printed Parts](#3d-printed-parts)
    - [Fusion 360 Source Files](#fusion-360-source-files)
  - [📹 Assembly Video](#-assembly-video)
  - [🔌 Installation \& Wiring](#-installation--wiring)
    - [Pin Configuration](#pin-configuration)
    - [Recommended Wire Lengths](#recommended-wire-lengths)
    - [Installation Steps](#installation-steps)
  - [🚀 Firmware Installation](#-firmware-installation)
    - [🌐 Web Flasher (Recommended)](#-web-flasher-recommended)
    - [Command Line (Fallback)](#command-line-fallback)
  - [⚖️ Initial Calibration](#️-initial-calibration)
    - [Auto-Tune Motor Response](#auto-tune-motor-response)
    - [Motor Test](#motor-test)
    - [Diagnostics System](#diagnostics-system)
  - [📱 Usage Guide](#-usage-guide)
    - [Grinding Profiles](#grinding-profiles)
    - [Navigation](#navigation)
    - [Grind Settings](#grind-settings)
    - [Basic Operation](#basic-operation)
    - [Quick Scale View](#quick-scale-view)
    - [Display Modes](#display-modes)
    - [Screen saver and screen off](#screen-saver-and-screen-off)
  - [🗺️ User Interface Navigation](#️-user-interface-navigation)
  - [⚡ Automated Grind Flow](#-automated-grind-flow)
  - [🔵 Bluetooth Connectivity](#-bluetooth-connectivity)
  - [📡 WiFi Setup](#-wifi-setup)
  - [🔍 Diagnostic Report](#-diagnostic-report)
    - [Report Contents](#report-contents)
    - [Access Methods](#access-methods)
  - [📊 Analytics \& Data Export](#-analytics--data-export)
    - [Launch Interactive Dashboard](#launch-interactive-dashboard)
    - [Available Tools](#available-tools)
    - [Tools Directory Structure](#tools-directory-structure)
  - [🧠 Algorithm Details](#-algorithm-details)
    - [Grinding Algorithm](#grinding-algorithm)
  - [❓ Frequently Asked Questions](#-frequently-asked-questions)
  - [🔧 Troubleshooting](#-troubleshooting)

---
## 🛠️ Parts List

> **Note:** All links are **for reference only** — sellers and items are **not personally verified** unless explicitly stated.

- **[Waveshare ESP32-S3 1.64" AMOLED Touch Display](https://www.waveshare.com/esp32-s3-touch-amoled-1.64.htm)** — Main controller. Both the V1 and V2 revisions are supported by the same firmware (the board is detected automatically).
- **[HX711 ADC module](https://nl.aliexpress.com/item/1005006851380544.html)** — Load cell amplifier
- **MAVIN or T70 load cell** (0.3 – 1 kg range) — Weight sensor
  ⚠️ Avoid cheap unshielded small load cells — accuracy will suffer
  - **Required dimensions:** 70 × 22 × 15 mm (L × H × D)
  - **Screw pattern:** 4 holes in rectangular layout (`: :` pattern), NOT linear (`. . . .`)
  - **1 kg:** Recommended. Suits portafilter use cases.
  - **0.3 kg:** Only suitable for dosing cups.
  - **Examples:**
    - [AliExpress T70](https://nl.aliexpress.com/item/1005009409460619.html)
    - [TinyTronics MAVIN](https://www.tinytronics.nl/en/sensors/weight-pressure-force/load-cells/mavin-load-cell-0.3kg)
    - [NA6 (Mavin) 0.3 / 1 kg](https://www.alibaba.com/product-detail/subject_1601564701384.html) - [NA6 that delivers to Germany](https://de.aliexpress.com/item/1005002600322988.html)
    - [T70 1 kg](https://nl.aliexpress.com/item/1005008658337192.html)
    - [P70 1 kg](https://nl.aliexpress.com/item/1005006257978435.html) (looks compatible with T70, not personally tested)
  - **Tested:** Only the 1 kg T70 and 0.3 kg Mavin load cells have been personally verified
- **6× M3 screws** (≈10 mm) — Mounting hardware
- **1000 µF capacitor** (≥10 V) — Brownout protection. Smaller values may work; larger voltage ratings (e.g. 25V) are fine but physically bigger, so check fitment. [Example (untested)](https://nl.aliexpress.com/item/1005006037906723.html)
- **Wires & Dupont connectors** — General wiring  
  Example: [22 AWG silicone wire set](https://www.aliexpress.com/item/2255800441309579.html)
- **Dupont connector kit** — [Example (untested)](https://nl.aliexpress.com/item/1005008995345289.html)
- **Angled pin headers** — [Example (untested)](https://nl.aliexpress.com/item/1005006149080284.html)
- **[JST-PH 4-pin male connector (optional)](https://nl.aliexpress.com/item/1005009479983500.html)** — Optional solder-free connection to Eureka

[<img src="../media/waveshare_board_wired_up_1.jpg" alt="Wired Waveshare Board" width="30%">](../media/waveshare_board_wired_up_1.jpg)

### 3D Printed Parts

All parts designed to print **without supports**. Keep the orientation of the STL files. Some holes are covered with thin plastic layers that you can easily remove.

**Print Settings:**
- **Material**: PETG (preferred) - Flexible enough for snap fits to work properly
- **Layer Height**: 0.2mm
- **Alternative**: PLA might work but will offer a reduced experience due to brittleness

**Default Eureka Parts** (`3d_files/`):

- **[Screen adapter](../3d_files/Waveshare%20AMOLED%201_64%20adapter.stl)** - Mounts Waveshare screen to Eureka location
- **[Back plate](../3d_files/Back%20plate.stl)** - Mounts to Eureka and holds HX711/load cell
- **[Cover plate](../3d_files/Cover.stl)** - Clean finishing cover
- **Cup holder** - Connects to load cell for dosing cup
  - **[54mm cup holder](../3d_files/54mm%20Cup%20holder.stl)** - For 54mm dosing cups
  - **[58mm cup holder](../3d_files/58mm%20Cup%20holder.stl)** - For 58mm dosing cups
- **Screw hole covers** - Hides screws and protects against coffee grounds
  - **[54mm hole cover](../3d_files/54mm%20Cup%20holder%20hole%20cover.stl)**
  - **[58mm hole cover](../3d_files/58mm%20Cup%20holder%20hole%20cover.stl)**

**Community Designs:**

Looking for grinder-specific mounts or portafilter holders? See **[Community 3D Designs](3D_PRINTS.md)** for portafilter holders, alternative screen mounts, and adaptations for other grinder models.

### Fusion 360 Source Files
- **[All components](https://a360.co/3HYgubb)** - Customizable source files

Use these to adjust mounts for your specific grinder. Cup holders available for 54mm and 58mm dosing cups.
Compatible dosing cup: [AliExpress 54mm Cup](https://nl.aliexpress.com/item/1005006526852408.html)

---

## 📹 Assembly Video

Watch the complete Eureka Mignon Specialita assembly process: **[YouTube Assembly Guide](https://youtu.be/-kfKjiwJsGM)**

---

## 🔌 Installation & Wiring

[<img src="../media/wiring_diagram.png" alt="Wiring Diagram" width="50%">](../media/wiring_diagram.png)

### Pin Configuration

**HX711 Load Cell Amplifier Connections:**
```
ESP32-S3 GPIO 2 (V1 convention) or GPIO 1 (V2 convention) → HX711 SCK
ESP32-S3 GPIO 3    →    HX711 DOUT
ESP32-S3 3.3V      →    HX711 VCC
ESP32-S3 GND       →    HX711 GND
```

**Load Cell to HX711 Wiring:**
```
Load Cell           HX711
Red (E+)         →  E+
Black (E-)       →  E-
White (A-)       →  A-
Green (A+)       →  A+
Yellow (Shield)  →  GND
```

- Connect the load cell shield wire (usually yellow) to the HX711 GND
- The HX711 only has 1 GND pin - solder the shield wire to the backside of the pin header
- **Tip**: Keep the load cell wire as short as possible to reduce noise

### Recommended Wire Lengths

Advised lengths:
- **Load cell → HX711:** ~10 cm
- **Eureka → Waveshare board:** ~15 cm (image shows a slightly shorter lead; 15 cm gives comfortable slack)
- **Grinder harness → HX711:** ~30 cm to route from the housing feed-through to the amplifier without strain

These lengths fit the Eureka Mignon layout shown here; other grinders may require different cable lengths.

[<img src="../media/wiring%20length.jpg" alt="Wire Length Example" width="25%">](../media/wiring%20length.jpg)

**Eureka Mignon Connections:**

⚠️ **CRITICAL WARNING:** Always verify your specific Eureka's wiring independently! Wire colors vary between units and cannot be trusted. Use the numbered pin positions shown in the reference image.

Using the 4-pin Eureka plug pinout (see `../media/4-pin_Eureka_plug_pinout.png`), counting from left to right with the plug oriented with 'ribs' towards you:

[<img src="../media/4-pin_Eureka_plug_pinout.png" alt="4-Pin Eureka Plug Pinout" width="50%">](../media/4-pin_Eureka_plug_pinout.png)

```
ESP32-S3 5V        →    Pin 1 (5V power)
                        Pin 2 (Button signal - not used in this project)
ESP32-S3 GPIO 16 (any board) or GPIO 18 (V1 only) → Pin 3 (Motor control signal)
ESP32-S3 GND       →    Pin 4 (Ground)
```

**4-Pin Eureka Plug Reference (Left to Right):**
- **Pin 1**: 5V power supply
- **Pin 2**: Button signal (unused in this project)  
- **Pin 3**: Motor control signal *(active-high — the motor runs when the revision-specific GPIO drives this pin to ~3.3V)*
- **Pin 4**: Ground

> [!WARNING]
> On V2, do not connect motor control to GPIO 18. It is shared with the touchscreen interrupt (`TP_INT`) and its pull-up circuitry can leak voltage into the grinder control input. The physically verified V2 wiring uses GPIO 16 for motor control and GPIO 1 for HX711 SCK. The firmware clocks the HX711 on both GPIO 1 and GPIO 2 and drives the motor on GPIO 16 (plus GPIO 18 only on a confirmed V1), so either wiring convention works; GPIO 16 is the safe choice on both boards.

⚠️ **VERIFY 5V:** Use a multimeter to confirm the 5V pin and identify the motor lead by plug position, not colour. In the verified V2 Specialita installation, Pin 3 (motor control) was the **grey** wire and Pin 2 (unused button signal) was **white**; an earlier assumption had these reversed. Wire colours can differ between grinder revisions, so treat this only as a checked example and leave Pin 2 disconnected and insulated.

### Installation Steps

1. **Flash the firmware** on the Waveshare board (see Firmware Instructions below)
2. **Add the 1000μF capacitor** between 5V and ground (protects against brownouts)
3. **Create HX711 to Waveshare connection:**
   - Add angled pin headers to HX711 (VCC, GND, DOUT, SCK pins)
   - Connect dupont cables to Waveshare board
   - Load cell can be directly soldered to HX711 (Make the wires as short as possible. Connect shield wire as well to GND)
4. **For Eureka Mignon assembly:**
   - Disassemble top plate and front plate
   - Remove the button: unscrew from front plate, open grinder from below, unplug connector from powerboard, store plug+cable to revert mod later
   - Use JST-PH plug to connect to Waveshare board
   - **WARNING:** Wire colors vary significantly between Eureka units - always verify pin functions with a multimeter before connecting!
   - Mount Waveshare screen using 3D printed adapter where original screen was (the Waveshare screen with adapter replaces the original screen and reuses the original mounting screws)
   - Fish HX711 wire through housing, exit via button hole
   - Mount load cell and HX711 to 3D printed back plate
   - Clip 3D printed back plate onto Eureka Mignon
   - Connect plug to HX711
   - Add 3D printed cover plate and screw down
   - Add 3D printed dosing cup holder on load cell and screw down
   - Hide screws with 3D printed screw covers
5. **Calibrate load cell** (see [Initial Calibration](#️-initial-calibration)) 

---

## 🚀 Firmware Installation

### Board revisions (V1 and V2)

The 1.64-inch Waveshare board exists in two revisions (V1 and V2, Waveshare's "V1.1"). **One firmware image supports both**: the board is detected automatically at boot, so you do not choose an image per revision.

- **Automatic detection:** at boot the firmware checks GPIO45 and the panel's TE signal. The grinder motor is only enabled once the board is positively identified.
- **If the board is not recognised:** a "SELECT BOARD" dialog appears and the motor stays disabled until you pick one. Tap V1 or V2 for the board you own; the grinder restarts.
- **Manual override:** **Menu → Hardware board** (Auto / V1 / V2, applied after restart), or over BLE with `python3 tools/grinder.py board auto|v1|v2` (`v1`/`v2` are accepted over BLE only while the board is not confirmed).
- **Warning:** do not force V1 on a V2 board. V1 mode drives GPIO 18 as the motor output, and on V2 that pin is the touch interrupt input (`TP_INT`). Use Auto unless detection is wrong.

External wiring: V1 installations use GPIO 2 for HX711 SCK and GPIO 18 for motor control; V2 installations use GPIO 1 and GPIO 16. The firmware supports both. See the [troubleshooting entry](TROUBLESHOOTING.md#board-not-recognised--display-stays-black-waveshare-164) if the board is not recognised or the screen stays black.

### 🌐 Web Flasher (Recommended)
**[🔗 Open Web Flasher Tool](https://devnullgamer.github.io/smart-grind-by-weight)**

Select the firmware version from the dropdown. Releases from the unified image onward are listed as "V1 + V2 (auto-detect)" and work on both board revisions. Older releases list separate V1 and V2 images; for those, pick the one that matches your board (the wrong one gives a black screen).

**Browser Compatibility:**
- ✅ **Chrome** (Desktop & Android) - Full support
- ✅ **Microsoft Edge** (Desktop) - Full support
- ❌ **Safari/iOS** - Not supported (use command line method below)
- ❌ **Firefox** - Not supported (use command line method below)

**Two-Step Installation Process:**

1. **Initial Setup (USB - One Time Only)**
   - Connect ESP32 via USB cable
   - Use Chrome/Edge browser (desktop or Android)
   - Select firmware version from dropdown
   - Click "Flash via USB" - opens ESP Web Tools
   - After installation, device is ready for wireless updates

2. **Future Updates (BLE - After Installation)**
   - Power on the grinder and enable Bluetooth in device settings
   - Select firmware version from OTA dropdown
   - Click "Connect to Device" → "Flash Firmware"
   - Update happens wirelessly - **no USB cable needed**

**Key Benefits:**
- ✅ **No downloads needed** - firmware hosted automatically
- ✅ **No command line** - simple web interface
- ✅ **Automatic version listing** - all releases available in dropdown
- ✅ **Wireless updates** - once installed, never need USB again

*Initial USB flashing powered by [ESP Web Tools](https://esphome.github.io/esp-web-tools/)*

### Command Line (Fallback)
```bash
# First time (USB) - if web flasher unavailable: build from source and flash over USB
# (<venv-python> = tools/venv/bin/python on macOS/Linux, tools\venv\Scripts\python.exe on Windows)
python3 tools/grinder.py build
<venv-python> -m platformio run --target upload -e waveshare-esp32s3-touch-amoled-164

# Updates (BLE only) - Enable device Bluetooth first
python3 tools/grinder.py upload smart-grind-by-weight-vX.X.X.bin
```

`grinder.py upload` works over Bluetooth only; it cannot do the first USB flash.

The same firmware file works on V1 and V2 boards.

**Manual firmware download:** [Releases page](https://github.com/DevNullGamer/smart-grind-by-weight/releases)  
**Build from source:** See [DEVELOPMENT.md](DEVELOPMENT.md)

---

## ⚖️ Initial Calibration

After flashing firmware, calibrate the load cell for accurate measurements:

1. **Access calibration**: Menu → Calibrate (Tools section)
2. **Empty calibration**: Remove all weight from scale platform → Press OK
3. **Weight calibration**: 
   - Place known weight on scale (e.g., coffee mug with water)
   - Use +/- buttons to adjust displayed value to match actual weight
   - Press OK to complete

**Tip**: A coffee mug with water makes ideal calibration weight - weigh it on kitchen scale first.

### Auto-Tune Motor Response

The auto-tune feature models your grinder's motor response behavior by measuring the physical lag between relay activation and grounds production. This accounts for hardware variations like voltage differences (110V vs 220V), relay types (solid-state vs mechanical), and burr inertia across different grinder models. The default 50ms value works well for most setups, but if you experience unreliable pulse corrections or want to minimize coffee waste through hardware-specific optimization, run auto-tune via **Menu → Tune Pulses** (Tools section). The 1-2 minute calibration process finds the minimum reliable pulse duration for your specific hardware and saves it automatically. After updating from firmware that predates exact motor pulses, run auto-tune once more: the saved latency was measured with pulses that ran longer than requested (see [TROUBLESHOOTING.md](TROUBLESHOOTING.md#after-updating-re-run-auto-tune)).

### Motor Test

**Menu → Motor Test** (Tools section) pulses the grinder output for 1 second after you confirm. The screen shows **MOTOR RUNNING**, a countdown and a **STOP** button, then a result notice ("Output ran 1.0 s", "Output ended after ... instead of 1.0 s", "Output did not stop in time", or "Stopped"). The result describes the output only: the grinder cannot see the motor, so check the motor yourself. The test, like Auto-Tune, refuses to start with a notice when an update is running, a grind or Auto-Tune is active, the board is not confirmed, or the motor was cut off by the safety timer (restart the device). The run time is added to the lifetime motor runtime. Not hardware-verified yet.

### Diagnostics System

The system includes comprehensive load cell health monitoring accessible via **Menu → Diagnostics**. A warning icon (⚠) appears in the top-right corner when diagnostics are active - tap it to navigate directly to the diagnostics page.

**Diagnostic Types:**
1. **Load Cell Not Calibrated** - Appears until calibration is completed via Menu → Calibrate (Tools section)
2. **Sustained Noise** - Triggers after 60 seconds of excessive noise; clears after 120 seconds of acceptable levels
3. **Mechanical Instability** - Detects sudden weight drops during grinding (3+ events); auto-resets on next grind or via manual reset
4. **HX711 No Data** - The load cell delivers no samples (at boot, or silent for 2 seconds during use); clears when samples return
5. **Motor Fault** - The motor safety timer cut the motor output (typically a continuous run exceeded 62 seconds); stays until the device is restarted

**Displayed Values:**
- **Motor Latency** - Current motor response latency in milliseconds (default: 50ms, or calibrated value from auto-tune)
- **Calibration Factor** - Load cell calibration factor from Menu → Calibrate (Tools section)

**Noise Floor Diagnostics:**

Access via **Menu → Diagnostics → Noise Floor**.

**Three values displayed:**
1. **Standard Deviation (grams)** - Noise level in calibrated weight units
2. **Standard Deviation (ADC)** - Raw sensor noise values
3. **Noise Level Indicator** - Shows if noise will cause slow taring (>2s) or timeouts

**Important:** Noise diagnostics require prior calibration as they're based on calibrated gram values. High noise readings indicate wiring issues (check shield connection, use shorter wire leads). Read diagnostics in a stable, vibration-free environment for accurate assessment.

---

## 📱 Usage Guide

### Grinding Profiles
A fourth page, **PROFILE** (the "Profile Dose"), appears only after a GaggiMate has set a dose over Bluetooth; see [GaggiMate link](#gaggimate-link-jaapp-gbw).

All profiles are fully customizable. Default grind-by-weight targets (fallback time values shown in parenthesis):
- **Single**: 9 g (5 s)
- **Double**: 18 g (10 s)  
- **Custom**: 21.5 g (12 s)

> 💡 **Tip** – the target label always shows the active unit (`g` or `s`). Long-press to edit in whichever mode you are currently using.

### Navigation
- **Swipe left/right** to navigate between menu tabs
- **Swipe up/down** on the ready screen to toggle between grind-by-weight and grind-by-time modes (when enabled in Menu → Grind Settings)
- **Tap** to select profiles or buttons
- **Long press** on profile targets to edit/customize them

> **Color cues:** The GRIND button background turns **red** in weight mode and **blue** in time mode, so you always know which behaviour is armed.

### Grind Settings
Access **Menu → Grind Settings** to configure:
- **Swipe Gestures**: Enable/disable vertical swipe gestures for mode switching (default: disabled)
- **Time Mode**: Directly toggle between Weight and Time modes regardless of swipe setting
- **Start on Cup**: Start the active profile automatically when the scale gains ≈50 g within ~6 s (after a short post-boot warmup)
- **Return on Removal**: Leave the completion screen as soon as that cup weight drops back off the scale
- **Purging** *(Advanced)*: Control how the grinder saturates itself before weight-mode grinding. On screen the buttons are labelled Keep (= Prime mode) and Remove (= Purge mode).
  - **Prime mode**: Keeps the coffee used to saturate the grinder, continues immediately
  - **Purge mode** (default): Prompts you to discard stale grinds before continuing
  - **Amount slider**: Configure purge/prime amount (0.1g-2.5g, default 1.0g). Amount is a minimum target; actual output will be slightly higher.
  - **"Always keep" checkbox**: Appears during purge confirmation - switches to Prime mode when checked

  *Explanation:* The time between motor start and grinds hitting the cup (grind latency) is used to predict the coast time (how long grinds will keep coming after the motor is disengaged). Purging clears stale coffee and saturates the grinder with fresh grounds, ensuring accurate latency detection. If you prefer to keep all coffee without manual intervention, select Prime mode.

### Basic Operation
These steps describe the default grind-by-weight workflow:
1. Select profile by tapping on the main screen
2. Long press the profile target to edit/customize the weight if needed
3. Place the dosing cup on the scale platform
4. Press the GRIND button – the scale will tare automatically
5. The system grinds to the precise target weight using the predictive algorithm
6. GRIND COMPLETE shows the final settled weight in grams (with statistics)

> Optional automation (Menu → Grind Settings): enable the new auto-start toggle to begin grinding as soon as the scale sees ~50 g arrive (no tare needed); the system waits for the load cell to gather enough quiet samples before arming itself, then auto-return jumps back to Ready whenever that cup is lifted off again.

Need the stock timed run? Enable swipe gestures in **Menu → Grind Settings**, then swipe up or down on the ready screen before you start; the GRIND button background turns blue to confirm time mode is active (red = weight). Alternatively, use the direct **Time Mode** toggle in the menu.

> **Time mode pulse button:** In time mode completion, a "+" button appears next to OK for 100ms additional grinding pulses.

### Quick Scale View
Need a simple live readout? Open **Menu → Scale** to jump into a full-screen weight display. Entering the page automatically tares the scale (using the same blocking overlay as the main workflow), and a large `TARE` button at the bottom lets you re-zero manually whenever you need.

### Display Modes
- **Arc Layout**: Clean, minimal arc-based interface
- **Nerdy Layout**: Detailed charts showing flow rates and real-time grinding analytics
- **Switching**: Tap anywhere on grind screen to switch between layouts during grinding

### Screen saver and screen off
Two timers in **Menu → Settings → Display** dim and then switch off the screen when nothing happens:

- **Dim after** (default 5 min): the screen drops to the screensaver brightness. Choices: 1, 2, 5, 10, 15, 30, 60 min, or **Never**.
- **Screen off** (default 60 min): the screen goes dark (brightness 0; the grinder keeps running). Choices: 10, 30, 60, 120, 240, 480 min, or **Never**. If it is set shorter than Dim after, the screen goes straight to off.

"Nothing happens" means no touch and no weight change of at least 1 g. Weight is checked over a 30 s window, so the timers start up to 30 s after the last change (about 5½ min for the 5 min default).

**Waking the screen**
- **Touch** wakes a dimmed or dark screen. The touch that wakes a dark screen is not passed on, so it does not press the button under your finger; lift the finger and tap again.
- **Weight** wakes a dimmed screen with a change of at least 1 g. A dark screen wakes only on a change of at least 2 g (for example a cup placed on the scale), so small drift does not wake it.

**The screen stays fully on** (normal brightness, never dims or turns off) while you grind, run a motor test, see a firmware update prompt or progress screen, or during the remote-start countdown from the web panel.

**The screen never turns off, but may dim,** on the grind complete and grind timeout screens, the calibration and Auto-Tune screens, the firmware update screens, dialogs, the WiFi page, and while any warning is active. The exception is the two calibration warnings, "Load cell not calibrated" and the sustained noise warning: they do not block the screen from turning off.

**Upgrading:** existing grinders have no saved values, so they use the new defaults: the screen now turns off after one hour without use. To stop it from turning off, set **Screen off** to **Never**; the screen then still dims after **Dim after** (5 min by default).

**Web panel:** the same two settings are in the panel's Settings (Display group). A change there takes effect at once but never wakes or darkens the screen by itself. See [PORTAL-API.md](PORTAL-API.md).

---

## 🗺️ User Interface Navigation

```
Main Screen (swipe left/right between tabs, up/down to toggle weight/time mode if enabled)
|
+-- Single Profile 
|   |-- Weight display (long press to edit)
|   \-- GRIND button (red=weight, blue=time)
|
+-- Double Profile
|   |-- Weight display (long press to edit)
|   \-- GRIND button (red=weight, blue=time)
|
+-- Custom Profile
|   |-- Weight display (long press to edit)
|   \-- GRIND button (red=weight, blue=time)
|   \-- Time mode completion: OK + PULSE buttons
|
\-- Menu (scrollable hub)
    |
    +-- Tools (quick actions)
    |   |-- Scale (live weight view with Tare action)
    |   |-- Calibrate (launch calibration workflow)
    |   |-- Tune Pulses (auto-tune motor latency)
    |   \-- Motor Test (1s safety pulse)
    |
    +-- Settings
    |   +-- Bluetooth
    |   |   |-- Bluetooth toggle (30m timer)
    |   |   |-- Bluetooth startup toggle (configurable auto-enable)
    |   |   |-- Connection status display
    |   |   |-- Auto-disable timer display
    |   |   |-- Signal and TX power read-out (live)
    |   |   \-- TX power slider (Low, Medium, High, Max)
    |   |
    |   +-- WiFi
    |   |   |-- Status, network, IP, signal, name
    |   |   |-- Forget WiFi
    |   |   |-- Web interface: Web toggle (web panel, off by default)
    |   |   |-- Receive / Confirm toggles
    |   |   \-- Firmware: Beta toggle, Check for update, Install
    |   |
    |   +-- Display
    |   |   |-- Normal brightness slider
    |   |   |-- Screensaver brightness slider
    |   |   |-- Dim after slider (1 min to 1 h, or Never)
    |   |   \-- Screen off slider (10 min to 8 h, or Never)
    |   |
    |   +-- Grind Settings
    |   |   |-- Swipe Gestures toggle (enable/disable vertical swipes)
    |   |   |-- Time Mode toggle (direct weight/time mode selection)
    |   |   |-- Start on Cup toggle (start when ≈50 g arrives within ~6 s)
    |   |   |-- Return on Removal toggle (drop back to Ready when that weight leaves)
    |   |   |-- Purging (Prime/Purge radio buttons)
    |   |   \-- Amount slider (0.1g-2.5g for purge/prime operation)
    |   |
    |   \-- Hardware board (detected board + source; Auto / V1 / V2 override, applies after restart)
    |
    \-- Info
        +-- Diagnostics
        |   |-- Load Cell Status (calibration flag, calibration factor)
        |   |-- Noise Floor (std dev g/ADC, noise level indicator)
        |   |-- Active diagnostic warnings
        |   \-- Reset diagnostics button
        |
        +-- System Info
        |   |-- Firmware version & build number
        |   |-- Real-time weight sensor data (instant, samples, raw)
        |   |-- Uptime display
        |   \-- Memory usage
        |
        +-- Logs & Data
        |   |-- Logging toggle (enable/disable session file writing)
        |   |-- Sessions / Events / Measurements counters
        |   |-- Purge Logs button
        |   \-- Factory Reset button
        |
        \-- Lifetime Stats
            |-- Refresh Stats button
            |-- Total grinds, shots, weight
            |-- Motor runtime, uptime, accuracy
            \-- Pulse counts

During Grinding:
|-- Weight display & progress
|-- Tap anywhere: Arc ↔ Nerdy display modes
|-- STOP button
\-- Purge Confirmation (appears in Purge mode after grinder saturation)
    |-- "Grinder Purged" title
    |-- Instruction message
    |-- "Always keep" checkbox
    \-- CONTINUE button
```

---

## ⚡ Automated Grind Flow

Want the scale to run itself? Enable the automation toggles in **Menu → Grind Settings**:

- **Start on Cup**: As soon as a recognized cup or portafilter lands on the load cell (≈50 g delta inside a 2 s window), the active profile tars and begins grinding automatically. Ideal when dosing cups dock directly under the chute.
- **Return on Removal**: When the cup weight drops away after completion, the grinder exits the results screen and returns to Ready. Useful for keeping the workflow hands-free between shots.

Both automation settings rely on the same smoothed weight deltas used for flow detection, so no extra calibration is required. Leave them disabled if you prefer manual control or experience false triggers with lighter accessories.

---

## 🔵 Bluetooth Connectivity

Bluetooth can be configured in **Menu → Bluetooth** with optional auto-startup (5-minute timer) or manual control (30-minute timer when manually enabled). The blue Bluetooth symbol in the top-right corner indicates when active. Bluetooth enables wireless firmware updates via BLE OTA, grind data export and analytics, and device management. Grind session logging is configurable in **Menu → Logs & Data → Logging** (disabled by default to prevent flash wear) and must be enabled before grinding to save session data for later analysis.

### Signal and TX power

The Bluetooth page shows two live rows and a power slider:

- **Signal** is how strongly the grinder hears the other device, as a word and dBm (Excellent, Good, Fair or Weak, the same words as the WiFi signal). It shows `--` when no device is connected.
- **TX power** is the power the grinder transmits with, as the radio reports it. While Bluetooth is off, or before the first reading, it shows the chosen preset with the suffix "(setting)", for example `+9 dBm (setting)`.
- **TX power slider** has four positions: **Low 0 dBm**, **Medium +9 dBm** (the factory setting and the default), **High +15 dBm** and **Max +20 dBm**. The choice is stored and kept across reboots and Bluetooth off and on. It applies when you release the slider while Bluetooth is on, including while a device is connected; with Bluetooth off it applies when Bluetooth next starts. A change made during a live connection is not yet confirmed on hardware.

**Signal does not show the effect of TX power.** Signal is how strongly the grinder hears the other device, so changing the grinder's TX power does not move it. The grinder's TX power decides how well the other device hears the grinder. To see the effect, read the RSSI on the other side, for example with nRF Connect on a phone.

> **Note on Max:** +20 dBm may exceed the EU 2.4 GHz transmit limit with the grinder's built-in (PCB) antenna, and it draws the most current. Use it only if you need the extra reach, and keep Medium otherwise.

**Serial log lines** (a USB or serial monitor shows them):

- `BLE: TX power preset high (+15 dBm), rc 0/0/0` once for each change: the return codes of the default, advertising and connection power calls (`-` for the connection when no device is connected).
- `BLE: stack default is N dBm, Medium assumes +9 dBm` once, at the first Bluetooth start after boot, only when the stack's own default is not +9 dBm.
- `BLE: RSSI -NN dBm, conn handle N` every 5 s while a device is connected, and `BLE: TX power +9 dBm` once per connection (see the link logs below).

**Web panel.** The same setting is **Bluetooth power** under Settings, group Device, with the four choices and their dBm. The Health card on the Device tab shows **Bluetooth signal** (word and dBm) and **Bluetooth TX power** (dBm). The web panel has no login, like its other settings: anyone on the network who can reach the panel while the Web interface is on can change the Bluetooth power, and the touchscreen can change it back.

### GaggiMate link (jaapp-gbw)

**Menu → Bluetooth → GaggiMate link** (off by default, touchscreen only) lets a GaggiMate, or any program that speaks the jaapp-gbw protocol, talk to the grinder over Bluetooth Low Energy. The protocol is specified in [JAAPP-GBW-PROTOCOL.md](JAAPP-GBW-PROTOCOL.md); the GaggiMate side is a driver in GaggiMate's own repository (not kept in this one). The grinder advertises as **jaapp-gbw**; older firmware advertised **GrindByWeight**, and the tools and the web flasher accept both.

- **What a connected device can do:** read the state and the live weight, read and set the Profile Dose (dose, and a display-only grind size and rpm), start a weight grind of a number of grams it names (5.0 to 60.0 g), and stop it. It cannot select Single, Double or Custom.
- **Persistent link:** with the link on, the grinder keeps advertising for the link without the 30 and 5 minute Bluetooth timers. In this mode only the jaapp-gbw service works: the Bluetooth update, data export and device-info services stay closed. The normal **Bluetooth → Enabled** switch behaves as before and also serves the link. The Bluetooth page shows "GaggiMate: listening / connected / linked", and, only while Bluetooth Enabled is off, the Bluetooth symbol is grey while listening and green while a device is linked (with Enabled on, the normal colours apply).
- **One device at a time.** A second device is disconnected.
- **Updates:** while a device is connected, WiFi updates are refused (disconnect it, or switch the link off). While an update runs the grinder refuses Bluetooth connections.
- **Reconnect (GaggiMate side):** reconnecting belongs to GaggiMate's Bluetooth tab: it connects the saved grinder whenever it sees it and closes the link at standby. **Forget** in the tab closes the link and stops reconnecting. There is no Disconnect button.
- **Consequence:** while the link is up it holds the grinder's single Bluetooth client slot, so `grinder.py` upload and WiFi commands, the web flasher and WiFi updates of the grinder are blocked until the GaggiMate has been put in standby, you press **Forget** in its Bluetooth tab, or you turn the grinder's **GaggiMate link** off.
- **Link logs (serial):** the grinder logs `BLE: disconnect reason 0x08 (supervision timeout), conn handle N`, `BLE: TX power +9 dBm` once per connection and `BLE: RSSI -NN dBm, conn handle N` every 5 s.
- **Settings:** the link toggle is stored as `bluetooth/jgbw_link`. Firmware from before the jaapp-gbw protocol stored it as `bluetooth/glink`; the first boot of the new firmware carries the value over and erases the old key. Flashing older firmware afterwards leaves the toggle off.

> **Security: the link has no authentication and no pairing, and nothing is encrypted.** Anyone within Bluetooth range (typically 10 to 30 m) while the link or Bluetooth is on can see the state and weight, change the Profile Dose, its grind size and rpm, stop a grind, block other Bluetooth and WiFi use by holding the connection, and **start a grind of 5.0 to 60.0 g**. The grinder's own safety aborts still apply. Do not leave the link on where strangers can come within range, or while you work at an open hopper with the grinder still powered. Switch the link off in the menu (or cut the power) to stop it.

**Remote start.** Every Bluetooth start first shows a "Remote start ... touch to cancel" screen for 3 seconds; a touch, STOP or a stop command cancels it. A start works only from the READY screen with no dialog open, no start block (motor disabled, load cell problem) and no update, and always grinds the grams the start names in **weight mode**, whatever grind mode is selected; your own grind mode is put back afterwards. A start never reads or changes the Profile Dose. A cancelled start does not stop the connected device from sending another start at once. Stop is always accepted. If Grind Settings → Purging is in **Purge** mode, a remotely started grind waits for a tap on the grinder at the purge confirmation: use **Prime** mode for remote starts. A web panel start and a Bluetooth start cannot overlap.

**Profile Dose.** The first time a GaggiMate sets a dose, a fourth page "PROFILE" appears between Custom and the menu (the screen redraws once, on READY or in the menu while idle). It works like the other profiles, with the dose in grams. If the GaggiMate profile has a grind size and an rpm, they are shown under the weight: the grind size first, then the rpm (for example "600 rpm") on its own line. A profile with only a dose is accepted too. Grind size and rpm are display only: the grinder does not edit or use them. Setting a profile replaces the whole Profile Dose, so a GaggiMate profile without a grind size or rpm clears the one shown. A set that asks to select the page may take the grinder from a menu page to the PROFILE page, but never while a grind runs. **Menu → Bluetooth → Remove GaggiMate profile** deletes it, with its grind size and rpm, and the page disappears. The web panel and the history keep three profiles (a Profile Dose grind is recorded as Custom).

> **Status:** experimental. Verified end to end on the bench on 2026-11-30 with a GaggiMate display, a controller and a bench GBW board running the mock firmware. GaggiMate also shows short grind notices for refused starts and grinder faults (pop-up on the grind screen and on the web grind card). Not yet run with a real load cell or motor on a grinder.

---

## 📡 WiFi Setup

The grinder can join your 2.4 GHz home WiFi so firmware can be pushed from your computer without Bluetooth. The WiFi details are sent to the grinder over Bluetooth (turn Bluetooth on in **Menu → Bluetooth** first); there is no on-screen keyboard.

- **Web flasher (Chrome or Edge, also Chrome on Android):** open the **WiFi Setup** tab, enter the network name and password, press **Send to grinder (Bluetooth)**. The page generates a new update token; copy it or download the config file now, it is shown only there. Details in [tools/web-flasher/README.md](../tools/web-flasher/README.md).
- **Command line:** `python3 tools/grinder.py wifi-set "My Network"` (prompts for the password; `--password-env NAME` or `--open` for scripts and open networks). It generates the token and stores it in `~/.grinder-wifi.json`, so `wifi-upload` works straight away. `python3 tools/grinder.py wifi-clear` removes the stored details.
- **Changing the network later:** open **Menu → WiFi** on the grinder first. While that page is on screen the grinder accepts new details over Bluetooth; otherwise it refuses and says so.
- The Bluetooth link is not encrypted: set WiFi up at home, not in a public place.

> **Status:** On a development board the following ran: the push update (`wifi-upload`), the download engine behind Check/Install (against a PC test server and an HTTPS smoke test), the Accept handshake (with an automatic reply instead of a tap) and the rollback. The menu buttons, dialogs and screens described here were **not** run on hardware or seen on screen, and Bluetooth provisioning (web flasher tab, `wifi-set`) and the real published update index on GitHub Pages are not verified. Treat WiFi updates as experimental; Bluetooth updates remain the fallback.

### Menu → WiFi

Open **Menu → Settings → WiFi**. The page shows:

- **Status** (Connected, Connecting..., Retry in Ns, Not set up), **Network**, **IP**, **Signal** (for example `-62 dBm Good`) and the **Name** (`grindbyweight.local`).
- **Forget WiFi** (once set up): removes the network, password and update token after a confirmation. Updates over WiFi stop until you set it up again.
- **Web interface → Web** (off by default; greyed out until WiFi is set up): turns the web panel on or off. See [Web panel](#web-panel) below.
- **Updates → Receive** (off by default): lets your computer send firmware to the grinder. Only turn it on when you want to update. **Confirm** (on by default; it appears once Receive is on): every update must be accepted with a tap on the grinder. Turning Confirm off lets anyone who has the token install firmware without touching the grinder; the grinder warns you before it allows that.
- **Firmware**: the installed version, the latest version found, a **Beta** switch (include release candidates and betas), **Check for update** and **Install**.

While this page is on screen the grinder accepts new WiFi details over Bluetooth. Leave the page when you are done.

### Web panel

With **Web interface → Web** on, the grinder serves a small page on your home network: settings, profile targets, status, grinder warnings, the commands Stop, Tare, Start and Motor test, and an Insights tab with your lifetime statistics and the list of your most recent grinds (target, final weight, error, result; the list is kept across restarts and a factory reset clears it). The page follows your phone's light or dark setting and works on phone, tablet and desktop. Open `http://grindbyweight.local` (the name follows the device name shown on the WiFi page) in a browser on the same WiFi (or the IP address the WiFi page shows, if the name does not resolve). No app and no token.

> **Remote actions are possible from the local network.** With the Web interface on, any device on the same WiFi can change settings and start the grinder with nobody at the machine. There is no login. A start from the page shows "Remote start" on the grinder for 3 seconds; touching the screen or pressing its STOP button cancels it. Motor test runs the 1 s motor pulse without a confirmation. Leave the switch off unless you want this, and do not forward port 80 to the grinder.

The Web interface switch is separate from **Receive**: Receive still only controls firmware updates from your computer. Forget WiFi turns the Web interface off again.

> **Status:** the panel was tested on a development board with host tests, a PC mDNS check and command runs against the device. The redesigned page (with Insights and the recent-grinds list) was checked in a desktop browser against the simulator only; the history file on the grinder's flash and the page on a real phone are not verified yet. The on-screen touch cancel, the overlay and the real motor and load cell under a remote start have not been checked either. For working on the page without a grinder see [tools/portal/README.md](../tools/portal/README.md); the API is in [PORTAL-API.md](PORTAL-API.md).

### Update from the computer

1. Set up WiFi (above) and turn **Receive** on in **Menu → WiFi**. Go to the home screen of the grinder (not mid-grind, not in a screen with a dialog open).
2. Build or download the firmware image (`.bin`), then run:

```bash
python3 tools/grinder.py wifi-info                # check that the grinder answers (name, version, build, board, busy, Confirm)
python3 tools/grinder.py wifi-upload              # uploads the latest build
python3 tools/grinder.py wifi-upload path/to/firmware.bin
```

The host and token come from `~/.grinder-wifi.json` (written by `wifi-set` or the downloaded web flasher config), from `--host` / `--token`, or from the environment variables `GRINDER_WIFI_HOST` / `GRINDER_WIFI_TOKEN`. The grinder is reachable as `grindbyweight.local`; if your system cannot resolve that name, use the IP address shown in **Menu → WiFi**.

3. The tool prints "Confirm the update on the grinder screen (30 s)...". Tap **INSTALL**. The screen shows a progress arc; the grinder restarts by itself when the image is installed. At weak signal an upload can take several minutes.

`wifi-info` shows what the grinder reports on `GET /api/info`:

- **Name**, **Version**, **Build**: the device name, the installed firmware version and build number.
- **Board**: the detected board, `V1`, `V2` or `UNKNOWN` (see [Board revisions](#board-revisions-v1-and-v2)).
- **Busy**: `True` while an update is running, or while a grind, Auto-Tune or motor test is active. `False` means the grinder is idle.
- **Confirm**: `True` while Confirm is on, so every update needs a tap on the grinder.

> **`/api/info` needs no token.** While Receive or the Web interface is on, anyone on the same WiFi can read these fields, including Confirm, which shows whether a tap is needed. The name, version, build and board were readable before Confirm was added, and this was accepted. Only `wifi-upload` and the other update routes need the token.

### Update from the menu

1. Connect to WiFi (Menu → WiFi shows **Connected**) and switch **Beta** on or off as you like.
2. Press **Check for update**. The result is **Up to date**, **No release published**, **Check failed** or the new version number. A result older than 10 minutes must be checked again.
3. Press **Install vX.Y.Z** and confirm. Bluetooth is turned off for the download (turn it on again in **Menu → Bluetooth** afterwards, or after a failed update). The grinder downloads the image over HTTPS, verifies it, and restarts.

Only complete releases that work on both board revisions are offered (see [RELEASES.md](RELEASES.md)).

### What the prompts and screens mean

| You see | Meaning |
|---|---|
| **WIFI UPDATE: Install new firmware?** (INSTALL / DECLINE) | A computer on your network wants to send firmware (version, size and sender address are shown). INSTALL starts it, DECLINE refuses and blocks new requests for 30 s. No answer within 30 s counts as no. |
| **UPDATE** with the old and new version | You started an update from the menu. Bluetooth is turned off while it runs. |
| Progress screen (**WiFi update** / **Downloading**) | An update is running. Touch is disabled; do not power off. A failure shows `Failed: <reason>` for 3 seconds. |
| **Update Failed**: "The device is still running the previous version" | After the restart the grinder is not on the version that was installed, most often because the new firmware crashed or reset within 30 s and was rolled back. See [TROUBLESHOOTING.md](TROUBLESHOOTING.md#wifi-updates-and-the-update-failed-screen). |
| **TURN OFF CONFIRM** | Warning before updates without a tap are allowed. |

**Rollback protection:** a freshly installed firmware must run for 30 seconds without crashing or resetting. If it resets earlier (including a power cut) the grinder returns to the previous firmware by itself and shows **Update Failed**. A new update is refused with "Firmware is still being verified" until the 30 seconds have passed. The first update from a firmware that predates this feature is not protected.

---

## 🔍 Diagnostic Report

Generate a comprehensive diagnostic report from your device for troubleshooting or attaching to GitHub issues. The report includes firmware version, system health metrics, load cell diagnostics, and all compile-time parameters.

### Report Contents

- **Firmware Information**: Version, build number, git commit, branch, and build timestamp
- **System Runtime**: Uptime, CPU frequency, heap memory usage, flash size, and driver type
- **Runtime Diagnostics**:
  - Load cell calibration status and factor
  - Noise levels (standard deviation in grams and ADC units)
  - Noise acceptability assessment
  - Motor response latency (default or auto-tuned value)
- **Compile-Time Parameters**: Profile defaults, weight/time ranges, screen settings, auto-grind thresholds, and all user-configurable constants

### Access Methods

**Web Flasher (Recommended):**
1. Visit the [Web Flasher Tool](https://devnullgamer.github.io/smart-grind-by-weight)
2. Navigate to the **Diagnostics** tab
3. Click "Connect & Get Diagnostics"
4. Copy to clipboard or download the report as a text file

**Command Line:**
```bash
# Display report in terminal
python3 tools/grinder.py diagnostics

# Save report to file
python3 tools/grinder.py diagnostics --save diagnostic-report.txt
```

**When to Use:**
- Reporting bugs or issues on GitHub (attach the report to your issue)
- Verifying calibration status and noise levels
- Checking motor latency settings after auto-tune
- Confirming firmware version and compile-time parameters
- General troubleshooting and system health assessment

---

## 📊 Analytics & Data Export

⚠️ **Important**: Grind session logging is **disabled by default** to prevent unnecessary flash wear. To analyze grind data:

1. **Enable logging** in **Menu → Logs & Data → Logging** before grinding
2. Perform your grind sessions (data will be saved to flash storage)
3. **Export and analyze** the data using the tools below
4. **Disable logging** again when analysis is complete (recommended for daily use)

### Launch Interactive Dashboard
```bash
# Export data and launch Streamlit dashboard
python3 tools/grinder.py analyze

# Or view reports from existing data
python3 tools/grinder.py report
```

### Available Tools
```bash
python3 tools/grinder.py --help          # Show all available commands
python3 tools/grinder.py scan            # Scan for BLE devices
python3 tools/grinder.py connect         # Connect to grinder device  
python3 tools/grinder.py debug           # Stream live debug logs
python3 tools/grinder.py info            # Get device system information
python3 tools/grinder.py export          # Export grind data to database
```

The grinder advertises the Bluetooth name `jaapp-gbw`. A board that still runs older firmware advertises `GrindByWeight`; the tools fall back to it when `jaapp-gbw` is not found and the web flasher accepts both, so such a board can be updated over Bluetooth (`--device GrindByWeight` targets it explicitly). The WiFi host name `GrindByWeight.local` is unchanged.

### How the export updates the database
An export merges the sessions on the grinder into `tools/database/grinder_data.db`; it does not recreate the file. Sessions that are not on the grinder any more stay in the database, and a session that is already stored is replaced together with its events and measurements. Before any change the existing database is copied to `grinder_data.db.bak-<YYYYmmdd-HHMMSS>` (the newest 5 backups are kept), and the update runs in one transaction, so a failure leaves the database as it was. If a stored session id comes back with a different timestamp (the grinder reuses ids after its log is cleared), a warning is printed before the session is replaced. A database created by an older version of the tool is upgraded in place (missing columns are added), and if that is not possible the export stops with a message; move the file aside to start a fresh database. Session files that cannot be parsed are saved as `tools/database/failed_session_<id>.bin`.

### Tools Directory Structure
- **`grinder.py`**: Cross-platform Python tool for all operations (build, upload, analyze)
- **`ble/`**: BLE communication tools and OTA update system
- **`streamlit-reports/`**: Interactive data visualization and analytics
- **`database/`**: SQLite database management for grind session storage

---

## 🧠 Algorithm Details

### Grinding Algorithm

The system uses a **zero-shot learning algorithm** requiring no prior knowledge or manually tuned variables. It instantly adapts to changes in temperature, humidity, grinding coarseness, bean type, and hardware characteristics.

**Multi-Phase Approach:**

1. **Initialization & Taring Phase**
   - Automatic tare on grind button press
   - 60-second timeout from grind start to completion
   - Noise-adaptive settling detection

2. **Grinder Saturation Phase** (Weight mode only)
   - Saturates the grinder before main grind for accurate latency detection
   - Configurable amount: 0.1g-2.5g (default 1.0g)
   - **Prime mode**: Keeps coffee, continues immediately after settling
   - **Purge mode**: Shows confirmation popup, waits for user to discard stale grinds
   - Logging and chart updates disabled during purge confirmation

3. **Predictive Phase**
   - Learns flow rate and motor-to-cup latency (relay + motor inertia + burr spin-up)
   - Predicts when to stop motor based on measured flow and coast characteristics
   - Target: barely undershoot target weight (overshoot is unrecoverable)
   - Uses runtime-configurable motor response latency (30-300ms, default 50ms)

4. **Pulse Correction Phase**
   - Conservative pulse duration calculation using 95th percentile flow rate
   - Bounded pulses respect hardware-specific motor response latency
   - Pulses range from motor latency minimum to latency + 250ms maximum
   - Mechanical instability detection (3+ sudden weight drops triggers diagnostic)
   - Repeats until target ± tolerance reached

5. **Time Mode Additional Pulses**
   - Dedicated `TIME_ADDITIONAL_PULSE` phase for post-completion grinding
   - 100ms fixed pulse duration (exactly 100 ms; firmware before the exact-pulse fix produced about 69 ms)
   - Split-button UI: OK + PULSE buttons on completion screen

**Motor Response Latency Model:**

The motor response latency represents the physical system lag between relay activation and grounds production. This value is hardware-specific and accounts for:
- Relay closure time (solid-state vs mechanical relays)
- Motor inertia (110V vs 220V motors)
- Burr spin-up characteristics (different grinder models/designs)

The latency value is automatically calibrated via **Auto-Tune Motor Response** (Menu → Tune Pulses) using binary search with statistical verification, or uses a safe 50ms default. This enables universal grinder compatibility without firmware modifications.

**Key Features:**
- Noise-resistant through multi-modal load cell measurement (instant, smoothed, filtered)
- Hardware-adaptive pulse control via runtime motor latency
- Conservative approach: undershoots target, then corrects with bounded pulses
- Mechanical instability detection with hysteresis and persistence
- 60-second grind timeout protection with user acknowledgment requirement
- Safety stops that always switch the motor off first: `Err: sensor`, `Err: tare`, `Err: no flow` and `Err: stalled` (weight mode only; `Err: stalled` means no rise of 0.3 g for 5 s during the main grind, e.g. an empty hopper) and `Err: motor` (hardware motor timer, 62 s, also in time mode); not yet run on hardware; see [TROUBLESHOOTING.md](TROUBLESHOOTING.md#grind-stopped-with-an-err-message) and the Safety batch 1 section in [DESIGN-NOTES.md](DESIGN-NOTES.md)
- A grind is refused up front, with a "CAN'T START" notice, when the load cell reports not connected, no data or wrong sample rate at boot, or while a firmware update runs; a disabled motor keeps its own dialog. Start on Cup is held back in the same cases (decision logic host-tested only; notice not hardware-verified)
- Weight mode: after the tare the grind continues after 10 s, final and pulse settling after 4 s, with the current reading (purge settling keeps its 10 s limit; time mode has no such fallback; not yet run on hardware)
- Motor pulses are exact (a 100 ms pulse lasts 100 ms), up to 4000 ms

---

## ❓ Frequently Asked Questions

**Will this modification work on grinders other than the Eureka Mignon Specialita?**

See the comprehensive **[Grinder Compatibility Matrix](GRINDER_COMPATIBILITY.md)** for detailed compatibility information across different grinder models, including confirmed compatible models, adaptation requirements, and installation methods.

**Can I use this to grind directly into a portafilter instead of a dosing cup?**

Yes, but requires modifications: use 1kg load cell (vs 0.3kg) for better accuracy with heavier portafilters. Design and 3D print custom portafilter holder mounting to load cell. The dosing cup holder design serves as reference for portafilter adapter.

---

## 🔧 Troubleshooting

For common build and setup issues, see **[TROUBLESHOOTING.md](TROUBLESHOOTING.md)**.

---

For additional support, refer to the project repository issues section, but please note that support availability is limited as mentioned in the project status.
