# Design Notes

Design reasoning and measurements behind larger changes. The binding rules are summarised in the project `CLAUDE.md`; this file explains why they exist. One section per step.

## Single firmware for Waveshare 1.64" V1 and V2 (runtime board detection)

Before this change V1 and V2 boards needed separate firmware images, and the wrong image gave a black screen (so nothing could even tell the user what was wrong). One image now supports both and works out the board at boot.

### Findings that made one image possible

- Waveshare's V1 and V2 ("V1.1") demos use the same `esp_lcd_sh8601` driver, init table, X offset (20 px) and 40 MHz QSPI clock. The only proven display difference is the chip-select pin: GPIO9 on V1, GPIO46 on V2. Hardware spike confirmed: colour bars render correctly on CS9 (V1) and CS46 (V2) through the same driver, so the Arduino_GFX CO5300 path was dropped.
- Both boards have the same MCU, flash, PSRAM and I2C devices (FT3168 touch at 0x38, QMI8658 IMU at 0x6B), so none of those can identify the board.
- HX711 SCK and motor wiring (V1: GPIO2 / GPIO18, V2: GPIO1 / GPIO16) are a project wiring convention, not something the board dictates.

### Board detection

Implemented in `src/hardware/board_detect.cpp` (pin reads, NVS, panel probe) and `src/hardware/board_decide.cpp` (pure `decide_variant()`, unit-tested on the host in `test_native`).

Signals, in order:

1. **GPIO45 with internal pull-up** (primary). V2 holds GPIO45 low (the panel TE line, held low by the board, measured); V1 leaves it floating so it reads high. 0 means V2 candidate, 1 means V1. GPIO45 was chosen over GPIO18 because GPIO45 is not a user wire.
2. **V2 confirmation**: the panel is brought up on CS=GPIO46 and TE edges on GPIO45 are counted for 100 ms (`HW_BOARD_TE_WINDOW_MS`). A V2 panel produces about 60 Hz TE (~12 edges per window); V1 produces none. At least `BOARD_TE_MIN_EDGES` (6) edges are required.
3. **GPIO18 with internal pull-down** (hint; a conflicting level can veto to UNKNOWN/cached board). V2 holds it high (touch interrupt with 4.7k pull-up); a bare V1 reads low. It is never the primary signal because on V1 it is the user's motor wire and may legitimately be pulled high.

Contradictory or missing evidence gives the cached value (`board_last` in NVS) for display only, or UNKNOWN when there is no cache. A user override (`board_override` in NVS: 0 auto, 1 V1, 2 V2) skips probing completely. A successful PROBE result is written to `board_last`.

Why not the obvious approaches:

- A bit-banged CO5300/SH8601 ID read (command 03h, register DA/DB/DC, 16 timing variants, both CS pins) got no answer on either board. Dropped.
- Reading I2C addresses, chip ID, flash or PSRAM: identical on both boards.

Evidence base: one V1 and one V2 board. A second V2 board would raise confidence.

### Safety rules for the motor

GPIO18 is the motor output on a V1 wiring but a touch interrupt input (with pull-up) on V2. Driving it on a V2 fights the touch controller and can leak voltage into the grinder input. Hence:

- At the top of `setup()`, `board_park_pins()` drives GPIO16 low and puts GPIO18 into input with pull-down. GPIO18 is never an output before the board is known.
- The motor is enabled only when the board was established by **PROBE or USER**. UNKNOWN and CACHED boards get `motor_pin = -1`, `Grinder::init(-1)` leaves the grinder uninitialised and the UI shows a motor-disabled notice. An unknown board must never default to the V1 motor pin.
- `board_motor_pin_allowed()` is an allow-list check: it rejects UNKNOWN boards, GPIO18 on V2, and display, touch, IMU, HX711, strapping, USB, UART, flash and PSRAM pins.
- Forcing V1 on a real V2 (user override) would drive GPIO18 against the touch interrupt. This is why the BLE override of V1/V2 is only accepted while the board is not established (see picker/override below) and why the docs warn about it.

### Dual wiring (HX711 and motor)

Both known wirings are active at once so the user does not have to tell the firmware which one they built:

- HX711 clock is pulsed on GPIO1 and GPIO2 together (`loadcell_sck_pin` plus `loadcell_sck_pin_alt`, mask in `hx711_clock_mask.h`); DOUT is GPIO3 on both. The unused pin is simply an unconnected output.
- Motor: GPIO16 always (when the board is established), plus GPIO18 only when the variant is V1 and was established by PROBE or USER. Never on V2 or UNKNOWN.

### Display design

One backend: Waveshare's `esp_lcd` SH8601 driver (`src/hardware/esp_lcd_sh8601.c`) driven by `DisplayManager`. Board-specific values (CS pin, X offset, QSPI clock) come from `board()`.

Render path, as built:

- LVGL renders partially into a **40-row buffer in PSRAM** (`HW_DISPLAY_DRAW_BUF_ROWS_PSRAM`, 22.4 KB, about 12 strips per full redraw).
- Each strip is copied in chunks through **two internal DMA staging buffers** (`HW_DISPLAY_STAGING_ROWS` = 8 rows each, 4.5 KB each) and sent while the next chunk is copied. A semaphore signalled from the `on_color_trans_done` callback paces the transfers.
- Fallback when the PSRAM or staging allocation fails: a small internal DMA draw buffer (8 rows, 57 strips per redraw) sent directly. Staging rows halve down to `HW_DISPLAY_STAGING_MIN_ROWS` (4) on allocation failure.

Why PSRAM-direct failed: the first attempt handed the PSRAM LVGL buffer straight to `esp_lcd_panel_draw_bitmap()`. On hardware this logged `spi transmit (queue) color failed`, because esp_lcd queues the colour data for DMA and a queued transfer from PSRAM does not work with this SPI configuration, so the display stopped updating. Hence the extra copy through internal DMA staging buffers. (Hardware note: the SPI bus `max_transfer_sz` is sized for one chunk of the larger of staging and internal draw rows, 8 rows = 4480 B, not a full frame, to save internal RAM.)

Measurements on V1 (UIRender task, per 10 s): released rc.2 (Arduino_GFX) about 477 cycles, 20 ms average; build #44 with this design about 302-306 cycles, 32-33 ms average; build #70 about 310 cycles, 32 ms. Staging with 4 rows was slower (166-213 cycles, 46 ms), so 8 rows is used. The user judged the feel much better than rc.2 regardless. Possible follow-up: second PSRAM render buffer to overlap rendering and transfer.

Re-init safety: `release_panel()` must run before `init_panel()` again (used by the board probe and degraded mode).

### UI/BLE reporting and override

- Menu → **Hardware board** page: shows `V1/V2 (source)` and an Auto / V1 / V2 radio group. The choice is stored in NVS (`board_override`) and applies after a restart.
- BLE debug command `0x03` + `0|1|2` (`BLE_DEBUG_CMD_SET_BOARD`, wrapped by `python3 tools/grinder.py board v1|v2|auto`). `auto` is always accepted (it cannot enable the motor). `v1`/`v2` are accepted only while the board is **not** established by PROBE or USER, as a recovery path; once established the override can only be changed on the device.
- The system-info JSON reports `board` and `board_src`. Diagnostics codes `BOARD_UNRECOGNIZED` and `MOTOR_DISABLED` raise the warning icon.

### On-screen board picker (degraded display)

When the board is UNKNOWN the panel is driven on **both** chip selects (CS9 and CS46): every strip is sent twice, and only the panel that is really wired answers. This works because the staged flush path sends from one buffer. On top of that the UI shows a V1 / V2 picker. The choice is stored as a USER override and the device restarts after `HW_BOARD_PICKER_RESTART_DELAY_MS` (1.5 s); if saving fails the picker reappears after 2 s. Mirroring needs the staging buffers; without them the mirror panel is disabled.

A wrong pick on the real board is recoverable through BLE (`board auto`) or the Hardware board menu page.

A V1 user with GPIO18 pulled high by external wiring reads as a conflict (GPIO45 high, GPIO18 high), ends up UNKNOWN and gets the picker; this is intentional rather than guessing.

### Single image, build and release

- One PlatformIO env builds the production image (`waveshare-esp32s3-touch-amoled-164`); debug and mock envs derive from it. The `-v2` env and `HW_DISPLAY_VARIANT_V2` style compile-time macros are gone.
- `release.yml` builds and publishes one image under the base artifact names. `deploy-web-flasher.yml` keeps the separate V1/V2 entries for old tags and labels new releases "V1 + V2 (auto-detect)".
- `tools/grinder.py --variant` is accepted but deprecated and ignored (prints a warning). Delta OTA bases are looked up in `firmware_cache/<env>/build_NNN.bin`; for the main env the legacy flat cache and the old `-v2` cache dir are also searched, and if the candidates differ the base is ambiguous and a full update is sent.
- Merged flash images must use `--flash-mode dio` (bootloader is DIO for the octal-PSRAM build).
- Bare `grinder.py upload` uploads `.pio/build/waveshare-esp32s3-touch-amoled-164/firmware.bin`, so it needs a build of the main env; a debug or mock build is not picked up automatically (pass the path explicitly).

### LVGL allocator and heap

LVGL allocates from PSRAM (`src/ui/lvgl_psram_alloc.cpp`, falling back to internal RAM) so internal RAM is left for BLE and task stacks. Internal heap is still the scarce resource, but the old "6-7 KB free" figure (pre-PSRAM LVGL, builds #44-#70) is obsolete. Measured on a V2 board, build #141, free internal heap: **258 KB after hardware init -> 252 KB after UI init -> 173 KB after BLE enable (BLE stack costs about 79 KB) -> about 134 KB steady**. WiFi costs more on top (measured in the WiFi spike, conditions differ from the numbers above): `WiFi.mode(STA)` about 42 KB, and with WiFi, the HTTP server, mDNS and BLE advertising all running the lowest free internal heap in gate G1 was 52.8 KB. On COM15 the free heap at the start of a pull job was 47.7-56.5 KB, with TLS dipping about 9 KB below that (see the HTTPS pull engine section). The 134 KB steady figure was taken without WiFi. Boot logs `[HEAP]` lines before UI init, after UI init and after BLE enable, plus `[STARTUP] Free internal heap after hardware init`. Re-measure before adding features that need internal RAM, including the UNKNOWN (mirror) path, which holds an extra panel handle.

### BLE soft disable

- **Why:** repeated `BLEDevice::deinit()`/`init()` leaked ~11 KB of internal heap per cycle and crashed the V2 board after 8-12 cycles (stack canary panic in the 1 KB `ipc0` task, which the BT controller uses for interrupt allocation; heap exhaustion at the same cadence). Moving the caller to another core does not help because the work always runs on ipc0.
- **What:** `BluetoothManager::disable()` no longer deinitialises BLE. It aborts OTA/data export, stops advertising, disconnects the client and marks BLE disabled; the stack stays resident (~79 KB internal RAM) and `handle()` keeps advertising stopped. The first `enable()` after boot does the full init; later calls only restart advertising on the existing server and services (characteristic pointers stay valid). Connections and writes arriving while disabled are refused.
- **Flags and envs:** `DEBUG_BLE_HARD_DEINIT=1` restores the old teardown for comparison. `DEBUG_BLE_ENABLE_STRESS=1` runs 150 disable/enable cycles from a Core 1 task and 150 from a Core 0 task (`[BLESTRESS]` log lines, panic-surviving state in RTC memory). Envs: `waveshare-esp32s3-touch-amoled-164-ble-stress` (soft) and `...-ble-stress-harddeinit` (baseline).
- **Measured (V2):** 300 cycles, 0 crashes, free internal heap flat at 126.5-128.9 KB.
- **WiFi spike:** its "BLE off" phases only free RAM when built with `-DDEBUG_BLE_HARD_DEINIT=1`.
- **Residual:** the first init at boot still goes through ipc0 (has worked in practice); the soft re-enable path is not yet tested with a real client.

### WiFi manager (chg008 pass 1)

- `src/network/wifi_manager.*` connects as a station from NVS namespace `wifi` (`ssid`, `pass`, `token`, `push_enabled`, `name`). `begin()` runs last in `setup()` and only reads NVS; all radio work (WiFi, mDNS) runs in `tick()` on the Bluetooth task (stack raised to 8 KB), with backoff 5 s doubling to 60 s (at least 30 s after an authentication failure). No credentials means the radio is never started.
- SSID, password and API token are stored in **plaintext** NVS (no flash/NVS encryption). Logs never contain them; the `[WIFI]` serial lines show state, IP, RSSI and disconnect reason only.
- BLE provisioning (debug RX): `[0x04][ssid_len][ssid][pass_len][pass][token16]` and `[0x05]`. The PC generates the 16-char lowercase hex token. Accepted only while no credentials are stored or `WiFiManager::provisioning_window_open()` (the WiFi menu page, see below); so changing credentials later is only possible through that menu window. Pure parsing/validation lives in `wifi_credentials.*` (host tests).
- Dev builds: env `...-wifi-dev` (`DEBUG_WIFI_DEV_CREDS=1`) seeds credentials from the gitignored `include/spike_secrets.h` when NVS is empty and arms `push_enabled`; the API token comes from optional `SPIKE_API_TOKEN`, else the fixed public dev token in `wifi_manager.cpp` (a loud `[WIFI] WARNING` boot line appears while that fallback is stored). **Erase NVS after using the wifi-dev env** (`pio run -t erase`, or the BLE clear command `0x05` from a normal build): it seeds a public dev token and `push_enabled=true` that survive reflashing with a normal image.

### WiFi push update (chg008 pass 2-3)

- **Pieces:** `system/image_header` (header check), `system/update_sink_image` (ImageSink: `esp_ota_*` with sequential writes, SHA-256), `system/update_guard` (copy of the BLE OTA safety rules: busy check, lock_out, re-check, watchdog, task suspend, touch; release resumes tasks first), `network/update_http_logic` (pure: bearer parse, lockout, begin-JSON parser, session id) and `network/update_server` (esp_http_server on port 80). The BLE `OTAHandler` is untouched except for two checks: it refuses while `UpdateGuard::is_held()`, and the guard asks `is_updating_synchronized()` (takes the OTA op mutex) after claiming its slot, which closes the start race.
- **Serialisation:** one mutex in `UpdateServer` around every sink/guard call; handlers lock per chunk, never across a socket read; the tick only try-locks (inactivity abort after `UPDATE_INACTIVITY_TIMEOUT_MS`).
- **Gate:** the server runs only while WiFi is connected and `push_enabled` is set (since chg014: or the Web interface is on; checked every 2 s from the Bluetooth task); mDNS `_http._tcp` follows it. The Accept prompt hook is `UpdateAcceptPolicy` (see the R2a/R2b sections: a tap on the grinder is required unless Confirm is switched off).
- **Endpoints:** `GET /api/info`; `POST /api/update/begin` (Bearer; `{"size","sha256"[,"build","version"]}` -> `{"session"}`); `PUT /api/update/data` (Bearer + `X-Session`, Content-Length == size) -> `{"status":"installed"}`, restart 800 ms later. Three bad tokens lock authentication for 60 s (doubling to 15 min, reset on success). Errors are `{"error","reason"}`; 409 busy, 413 size, 422 invalid image/SHA, 429 locked.
- **Tool:** `tools/wifi/grinder-wifi.py` (stdlib only), also `grinder.py wifi-info` / `wifi-upload`. Host and token from arguments, `GRINDER_WIFI_HOST`/`GRINDER_WIFI_TOKEN` or `~/.grinder-wifi.json`.
- **Former gap, fixed in R2a:** a push now stores `new_build_nr` / `new_fw_ver` like the BLE path (see the Accept prompt section).

- **No NVS while updating:** `tick()` skips all NVS reads (the push_enabled gate) while a session, the installed state or the guard is active. The data PUT authenticates against a RAM copy of the token taken at `begin` (zeroized when the session ends); only `begin` reads NVS, before the update takes the flash.
- **Early error replies:** every error reply except 401/429 is followed by a lingering close (discard up to 64 KB / 3 s of the request body, 1 s socket timeout) so the client receives the status instead of a TCP reset. The tool prints a hint when it still sees a reset.
- **Lockout:** a lock counts as expired when the unsigned distance to its end is 0 or larger than the longest lock (no re-arming after a millis() wrap).
- **Single httpd task limitations (accepted for now):** (1) one client trickling a header or body holds the only HTTP task until the 10 s receive timeout, so a LAN client can starve other requests; (2) the authentication lockout is global, so anyone on the LAN can lock the real user out with bad tokens (60 s, doubling to 15 min); (3) `/api/info` is not answered while a PUT is being received, so the tool must not poll it during an upload.
- **Measured throughput:** at -94 dBm (weak bench signal, `WIFI_PS_MIN_MODEM`) a push runs at 10-14 KB/s, about 4 minutes for the 2.2 MB image. Acceptable for a bootstrap; the 10 s receive timeout is the margin to watch on worse links.
- **Lingering close is a DoS lever:** any LAN client can keep the single HTTP task busy for about 3-4 s per lingering error reply (64 KB cap; the clock is checked between 1 s receives); 401 and 429 replies do not linger, but the pre-auth 403 (PUT without session) and 409 (busy) replies do, since they must reach the client. A PUT without a session is answered 403 before any token check (no lockout count), and a second `begin` while an update runs is answered 409 before authenticating (no NVS read).
- **Token staleness:** the RAM token copy is taken at `begin` and wiped when the session ends (success, error or timeout). If the token is re-provisioned mid-session, the running session keeps using the old one until it ends; the next `begin` reads NVS again.
- **Open items:** the Accept prompt, progress screen and the Receive/Confirm toggles exist (R2a/R2b, later sections); credentials/token provisioning tools exist since R3 (`grinder.py wifi-set` / `wifi-clear`, web flasher "WiFi Setup" tab, see the R3 section) but are host-tested only.

### WiFi menu page (chg008 R1)

- **Where:** Menu -> Settings -> "WiFi" (between Bluetooth and Display). Code is split out of the big files: `ui/screens/menu_screen_wifi.cpp` (page, window, refresh) and `ui/controllers/menu_controller_wifi.cpp` (Forget handler, 1 Hz refresh). Event `WIFI_FORGET`. No arm/Receive toggle yet (that comes with the Accept prompt, so token-only push is never reachable from the UI).
- **Content:** Status (Connected / Connecting... / Retry in Ns / Not set up, coloured), Network (shortened SSID), IP, Signal (`-62 dBm Good`), Name (`<host>.local`). "Not set up" block (shown without credentials) explains how to provision and warns when Bluetooth is off; "manage" block (with credentials) holds **Forget WiFi**, which opens a confirm dialog and then calls `WiFiManager::clear_credentials()` (SSID, password, token and push flag).
- **Pure text helpers:** `network/wifi_status_text.*` (host-tested): state text, RSSI quality (Excellent >= -55, Good >= -67, Fair >= -75, else Weak), SSID shortening (printable ASCII only, a run of other bytes becomes one `?`, max 20 chars with `...`). `WiFiState` moved there from `wifi_manager.h` so the helpers have no Arduino dependency.
- **Provisioning window:** `MenuScreen::sync_wifi_provisioning_window()` makes the window equal "menu visible AND WiFi page is the current page". It is called from the menu's page-change callback, from `show()` and from `hide()`, so every way of leaving the page or the MENU state closes it, and a menu shown again on the WiFi page reopens it. Serial log: `[UI] WiFi page entered/left (provisioning window open/closed)`.
- **Window security note:** the window stays open for as long as the WiFi page is on screen, including while the screen is dimmed (the page does not time out). During that time any BLE client in range can replace or clear the credentials through the unauthenticated debug write path (BLE link unencrypted). Accepted for now; leave the page when done.
- **Stale cache:** `WiFiManager::credentials_revision()` is incremented by `set_credentials()` and `clear_credentials()`; the 1 Hz refresh reloads the SSID/flag when it differs from the revision loaded last, so BLE provisioning or clearing while the page is open updates it. `clear_credentials()` returns false (nothing changed) if NVS cannot be opened; Forget then does not claim success.
- **NVS access:** the stored SSID and credentials flag are read on page entry (and after Forget, because the dialog hides the menu and `show()` re-syncs). The 1 Hz refresh only reads `WiFiManager` getters (state, IP, RSSI, retry time); labels are only touched when their text changed.
- **Not covered by tests:** the LVGL layout (280 px; Network, Signal and Name are stacked rows) needs a visual check on the device; "BLE write accepted only with the page open" needs a BLE client.

### WiFi Accept prompt, core part (chg008 R2a)

R2a is everything except LVGL. Without a UI controller (before R2b) **production builds fail closed**: the prompt cannot be answered, so every `begin` is refused with 409 `busy` ("Go to the home screen of the grinder"). Push stays disarmed by default.

- **Rendezvous:** `network/update_approval.*` is a pure state machine (IDLE / PENDING / ACCEPTED / DECLINED / EXPIRED / CANCELLED / UI_BUSY, injected time, wrap-safe, host-tested). `UpdateApprovalGate` (`update_approval_gate.*`, global `update_approval`) wraps it in a spinlock; the HTTP task files the request and polls every `UPDATE_PROMPT_POLL_MS` (50 ms) until it is no longer PENDING (the 30 s timeout expires it, so the wait always ends); the UI task will poll `pending_prompt()` and answer with `resolve()` / `resolve_busy()`. No LVGL call ever happens on the HTTP task. A late answer cannot overwrite an expiry or a cancel. Only a decline starts the 30 s back-off (`UPDATE_DECLINE_BACKOFF_MS`); expiry and busy do not.
- **Fail closed:** `UpdateApprovalGate::attach_ui(true)` is what the R2b controller will call. While no UI is attached the production policy answers `UI_BUSY` immediately (no wait, never accept).
- **Policy:** `UpdateAcceptPolicy::decide(request, peer_ip)` returns an `AcceptDecision`; the production implementation is `network/update_accept_policy.cpp`. Order in `handle_begin`: busy-before-auth check (guard held or an approval in use) -> bearer auth -> body parse -> grinder busy 409 (before bothering the user; the guard re-checks later) -> policy. Policy order: BLE client connected or data export running -> 409 "Disconnect Bluetooth first" (also with Confirm off) -> Confirm off (NVS `accept`=false) -> accept without prompt -> no UI -> UI_BUSY -> request (BACKOFF -> 429) -> wait. Replies come from the pure `accept_decision_reply()` (403 declined, 408 no_response, 409 busy, 429 declined_recently with `Retry-After` and `retry_after_s`).
- **Confirm setting:** `WiFiManager::accept_required()` / `set_accept_required()` (NVS `wifi/accept`, default true). It is served from a RAM copy loaded in `begin()` so `/api/info` ("confirm") and the policy never touch NVS while an update owns the flash. Turning it off only takes effect if the write succeeded; turning it on applies at once. `clear_credentials()` removes the key (back to the safe default). The start-up warning is logged only when Confirm is off.
- **Server tick:** a pending or just-answered approval counts as "in use": when the gate (WiFi up and push armed) disappears the tick withdraws the prompt (`cancel()`) and stops the server on a later round, never under a waiting handler (`httpd_stop` would wait for it). A second `begin` while an approval is in use is answered 409 before authentication. The single HTTP task is blocked for the whole wait, so `/api/info` and a second `begin` are only served after the first one was answered (documented limitation).
- **Prompt text:** `network/update_prompt_text.*` (host-tested): `prompt_sanitize` (printable ASCII only, every other byte `?`, max 32 characters), `prompt_format_size` (decimal units, `812 KB`, `2 MB`, `2.2 MB`) and `prompt_build_message` (4 lines, parts the client did not send are omitted, always fits `UPDATE_PROMPT_MESSAGE_BUF`). The peer address comes from `getpeername` on the request socket (IPv4 only, empty otherwise).
- **Progress:** `network/update_status.*` (`UpdateStatus` namespace, atomics plus a short reason string): AWAITING_APPROVAL / RECEIVING / VERIFYING / INSTALLED / FAILED, written by `UpdateServer` on every path (chunks, verify, install, sink/guard failures, the inactivity abort); `active()` is for the R2b `OtaDataExportController` guard. A FAILED status stays until the UI calls `acknowledge()` or the next update starts.
- **Expected-version marker:** `system/ota_marker.*` writes `new_build_nr` / `new_fw_ver` (namespace `grinder`, the BLE keys) with its own short-lived `Preferences` handle only after `guard_.acquire()` succeeded (so a concurrent BLE OTA's marker is never overwritten; the BLE path also writes after suspending the tasks) and before `sink_.begin()`; it is removed after `guard_.release()` on every later failure path (sink refusal, stream errors, verify failure, inactivity abort). Guard refusals never touch it. The BLE-connected check is repeated after the user accepted (a client may have connected meanwhile). After success the keys stay, so `check_ota_failure_after_boot()` reports a rolled-back or wrong-build update.
- **BLE exclusion:** `BluetoothManager::onConnect` disconnects a new client and `start_data_export()` refuses while `UpdateGuard::is_held()`; a connected BLE client makes `begin` answer 409 (the push does not disable BLE).
- **Dev knob:** `DEBUG_UPDATE_PROMPT_AUTOREPLY` (1 accept, 2 decline, 3 no reply; default 0) lets the HTTP side play the user; it is set to 1 only in the `...-wifi-dev` env and `#error`s without `DEBUG_WIFI_DEV_CREDS`. Other values are chosen with `-DDEBUG_UPDATE_PROMPT_AUTOREPLY=n` on top of that env.
- **Info disclosure:** `/api/info` is unauthenticated and now also reports `"confirm"` (whether Confirm is on), which tells a LAN client whether a tap is needed. Accepted; name, version, build and board were already public.
- **Tool:** `grinder-wifi.py upload` waits up to `PROMPT_WAIT_S` (45 s) for `begin`, prints "Confirm the update on the grinder screen (30 s)..." when `/api/info` says `confirm`, and explains 403/408/409/429 in plain words. The default firmware search now only considers the main env, `-debug` and `-wifi-dev` (not mock, selftest, spike, stress or deadman builds).
- **Not covered by tests:** the cross-thread wait on real hardware beyond the AUTOREPLY runs, the BLE-connected refusals (no BLE client from the dev PC), grind-in-progress refusal (no sensor), and everything LVGL (R2b).

### WiFi Accept prompt, UI part (chg008 R2b)

R2b is the LVGL side of R2a; with it the production build is no longer fail-closed (the controller calls `update_approval.attach_ui(true)` on its first frame) and push can be armed from the menu.

- **Controller:** `ui/controllers/wifi_update_controller.*` (`WifiUpdateUIController`, polled from `UIManager::update()` before `OtaDataExportController`; it returns true, which skips the rest of the frame, while the progress screen is up). No LVGL call happens on the HTTP task: the controller polls `update_approval.pending_prompt(&prompt, &generation)` (the generation is read under the same lock, so a replaced request is told apart from the one the dialog shows).
- **Accept dialog:** the existing confirm screen ("WIFI UPDATE", INSTALL in the accent colour, DECLINE), text from `prompt_build_message`. Allowed only while the UI state is READY or MENU, no blocking overlay is up and no update is active; otherwise `resolve_busy()` (HTTP 409 "Go to the home screen"). When the request expires or is cancelled while the dialog is up, `ConfirmUIController::dismiss()` closes it without running either callback; if some other screen took over the dialog (state no longer CONFIRM) the request is withdrawn. The decision table is the pure `update_prompt_action()` in `network/update_ui_logic.*` (host-tested).
- **Wake:** `ScreenTimeoutController::hold_awake(bool)` makes `update()` restore normal brightness and skip dimming. The controller holds while a request is pending, while the dialog is up and while the progress screen is shown, and releases it as soon as none of the three applies (so every resolution releases it). After the release, dimming resumes from the last touch time, so a prompt that expires on an unattended grinder dims again at once.
- **Progress screen:** the existing `ota_screen` (`show_ota_mode()`, title "WiFi update", arc = received/total), statuses "Receiving update...", "Verifying...", "Installed. Restarting...", "Failed: <reason>" (reason cut to `UPDATE_UI_REASON_MAX` = 16 characters, printable ASCII; plain "Update failed" without a reason). A failure stays `UPDATE_UI_FAILED_HOLD_MS` (3 s), then `UpdateStatus::acknowledge()` (so FAILED does not persist) and the UI returns to MENU if it was there, otherwise READY. `OtaDataExportController::update()` no longer treats the OTA screen as an aborted Bluetooth update while `UpdateStatus::active()` or FAILED is set (belt and braces: the WiFi controller consumes the frame first). While the progress screen is shown a new begin is answered 409 (state is not READY/MENU).
- **WiFi page "Updates" section:** Receive toggle (`WIFI_PUSH_TOGGLE`: `set_push_enabled`, and `approval_cancel` when switched off), Confirm toggle (`WIFI_CONFIRM_TOGGLE`: ON is immediate through `set_accept_required(true)`; OFF first shows the "TURN OFF CONFIRM" warning dialog and only the OFF button (short label: two half-width buttons on 280 px) stores it; the page re-syncs from the stored state when the menu returns, so CANCEL leaves it on), and a status line "Listening:" / "<name>.local" shown while `update_server.running()`. The Confirm text and toggle are hidden (LV_OBJ_FLAG_HIDDEN, in `wifi_confirm_block`) while Receive is off, with no gap; the stored Confirm value is not touched by Receive. Not yet built or tested on hardware. Without credentials Receive is greyed out and off, and Confirm is hidden; Forget resets Confirm to on. Toggle states are read on page entry (NVS for Receive, the RAM copy for Confirm), not per refresh. Forget additionally calls `update_approval.cancel()`.
- **Taps are bound to the request:** the dialog callbacks carry the request generation and `UpdateApprovalGate::resolve(accept, generation)` refuses a mismatch; `ConfirmUIController::guard_taps()` ignores taps (dialog stays, no callback) for `UPDATE_UI_TAP_GUARD_MS` (400 ms) after the dialog opens. Failure line: `Failed: <reason>` with the reason cut to 16 characters (longest text `Failed: ` + 16 = 24 characters). Listening line is two rows (`Listening:` / `<name>.local`). With Confirm off an update can preempt any UI state (EDIT, CALIBRATION, ...), by design; the progress screen then returns to MENU or READY.
- **Audit nit fixed:** in `UpdateServer::handle_begin` the expected-version marker is now cleared unconditionally in the `sink_.begin()` failure branch, after `guard_.release()`.
- **Known limits:** the single confirm slot means a Confirm-off warning dialog or any other dialog makes an incoming request fail with 409; the Confirm-off dialog is not protected against a request arriving while it is open (it gets 409, as designed).
- **Not covered by tests:** all LVGL behaviour (layout, dialog, dim wake, toggles) needs a look at the device; the pure decisions and texts are in `test_update_ui_logic.cpp`.

### WiFi provisioning tools (chg008 R3)

**Status: host-tested only. Nothing in this section has run against a real BLE link** (the dev PC has no working BLE adapter). Every BLE step below is "NOT RUN on hardware".

- **Firmware unchanged.** Only `test_native/test_wifi_credentials.cpp` gained `test_parse_python_builder_frames`: five literal frames produced by the Python builder (basic, open network, UTF-8 SSID and password, 32 B SSID + 63 B password = 114 B, spaces/punctuation) that `wifi_parse_provisioning` must accept with the expected fields.
- **One protocol, three implementations:** `tools/wifi_provision.py` (Python: frame builder, validation, reply classifier, hardware-info parser, config writer) and `tools/web-flasher/wifi-setup.js` (JS twin) must stay byte-identical. The shared list is `tools/tests/wifi_provision_vectors.json` (checked by `tools/tests/test_wifi_provision.py` and `node --test tools/tests/wifi-setup.test.js`, also each side's reply-text table); the C++ literals above are copied from it, so changing the protocol means regenerating the JSON and the C++ literals together. Lengths are UTF-8 byte counts, password empty or 8-63, NUL rejected, token `[0-9a-f]{16}`.
- **`grinder.py wifi-set <ssid>` / `wifi-clear`** run `tools/ble/grinder-ble.py` (bleak). `wifi-set` validates SSID and password BEFORE scanning, prompts for the password with `getpass` (or `--password-env NAME`, or `--open`), generates the token with `secrets.token_hex(8)`, enables the debug stream (0x01), writes the frame with response, waits up to 5 s for the reply line, disables the stream (0x02). Only on a "stored" reply it writes the token (and the host `grindbyweight.local` only if the file has none, so a custom host is kept) through `grinder-wifi.py`'s 0600 writer into `~/.grinder-wifi.json` (other keys kept), so `wifi-upload` works with no manual config. Then it polls the BLE hardware-info characteristic (`wifi`, `ip`) for up to 40 s and reports the IP or a "not connected yet" warning. On "locked" (credentials exist, WiFi page closed) it says "open Menu -> WiFi"; on no reply it does NOT touch the config file. The token is printed masked, the password never.
- **Web flasher "WiFi Setup" tab** (`index.html` + `wifi-setup.js`): same flow with Web Bluetooth (`requestDevice` filter name `GrindByWeight`, optional services OTA/debug/sysinfo), token from `crypto.getRandomValues`, Copy and "Download config" (JSON identical to what the Python writer produces), "New token" button, "Remove WiFi from grinder". The module has no console output, no browser storage and no network access (asserted by the node test). It verifies through BLE (hardware info) because the HTTPS page cannot call the plain-HTTP device.
- **Hardware-info read, not notify:** the hardware characteristic is only refreshed every 10 s while a client is connected and its notification is cut at the ATT MTU, so both tools poll `read` (long read) every 3 s and ignore values that do not parse (stale or empty before the first refresh).
- **Known weak spots for the first hardware run:**
  1. The reply text arrives as debug-stream notifications. At the default ATT MTU of 23 a notification carries 20 bytes, so a message like `BLE_DEBUG: WiFi command rejected, credentials already stored...` would be cut and neither tool could classify it ("No reply" is shown, nothing is saved). Bleak on Windows/Linux and Chrome on Android normally negotiate a bigger MTU (firmware requests 517); if a client does not, the replies need to be shortened or sent in chunks (firmware change, not done here).
  2. The 114-byte set frame is a GATT long write when the MTU is 23 (new path; the older commands are 2 bytes).
  3. `grinder.py` pipes the child's output, so the password prompt relies on `getpass` talking to the terminal directly (POSIX `/dev/tty`, Windows console); stdout of the tool is buffered until exit like the other BLE commands.
  4. Chrome Android only exposes Web Bluetooth over HTTPS or localhost.
- **Security:** the BLE link is unencrypted, so a sniffer in radio range sees SSID, password and token while no credentials exist or the WiFi page is open (documented in the tab text and README). The token is generated on the PC/browser and never read back from the device.
- **Manual checklist (phone or second adapter):** first-time set; set while credentials exist and the page is closed (must be refused with the "open Menu -> WiFi" message and the config file unchanged); set with Menu -> WiFi open; clear; wrong password (status stays Connecting/Retry on the grinder, tool says "not connected yet"); open network; 32-byte SSID with a non-ASCII character; `wifi-upload` with the stored token afterwards; Chrome Android and desktop Chrome for the web tab.

### Boot-health rollback (chg008 R4)

- **Rule:** an image installed by an update (WiFi or BLE, both end in `esp_ota_set_boot_partition`) is PENDING_VERIFY on its first boot. `system/boot_health.*` overrides the Arduino core's weak `verifyRollbackLater()` (C linkage, returns true) so `initArduino()` no longer confirms it at once. `boot_health_tick()` (called from `loop()`) calls `esp_ota_mark_app_valid_cancel_rollback()` when `setup()` has finished and `millis() >= BOOT_HEALTH_CONFIRM_MS` (30 s). A reset or crash before that makes the bootloader mark the image ABORTED and boot the previous one (factory slot if there is no other valid app). Criterion deliberately tiny: no WiFi/BLE/sensor health, so a healthy image cannot fail to confirm. Pure decisions in `boot_health_logic.*` (host tests `test_boot_health.cpp`).
- **Images without a pending state** (USB-flashed, erased otadata, factory slot, already confirmed, state unreadable) are a silent no-op: `[BOOT] image state: UNDEFINED/VALID/...` is logged and nothing else happens. Logs: `[BOOT] image state: PENDING_VERIFY (partition ota_1)`, later `[BOOT] image confirmed after N ms`.
- **Updates are refused while pending.** `esp_ota_begin()` fails with `ESP_ERR_OTA_ROLLBACK_INVALID_STATE` on an unconfirmed image, so WiFi `begin` answers 409 "Firmware is still being verified, try again in a minute" and the BLE `start_ota` refuses with the same reason. Consequence: a second update needs the device to have run 30 s.
- **Marker lifetime:** `check_ota_failure_after_boot()` used to delete `new_build_nr` / `new_fw_ver` on a passed check at the first boot; the new image would thus consume the marker before crashing and the rolled-back image would never report the failure. Now a passed check keeps the marker while `boot_health_pending()`; `boot_health_tick()` clears it (`ota_marker_clear()`) right after the confirmation. After a rollback the previous image finds expected != current and shows the existing OTA_UPDATE_FAILED screen. A failed check still removes it at once. Caveat (pre-existing): if a version string is stored it is compared INSTEAD of the build, and many builds share a version, so the WiFi tool sends the build number only.
- **Fatal start-up failure:** if `task_manager.init()` fails, `boot_health_rollback_now()` calls `esp_ota_mark_app_invalid_rollback_and_reboot()` (no-op unless pending; returns if there is nothing to roll back to, then the old halt loop runs).
- **Expected behaviour:** a power cycle within 30 s of an update rolls back (the user sees "update failed"). The FIRST update from a firmware without R4 is not protected (the old firmware confirms the new image at once); protection starts with the next update. A hang in `setup()` (no reset) stays unconfirmed until the next reset/power cycle, which then rolls back.
- **WiFi tool fix:** `grinder-wifi.py upload` sent no build number when the image was not found in `firmware_cache/<main env>`, so no marker was stored for wifi-dev or test images. `find_cache_build` now searches every env directory of `firmware_cache` (main env first), and a timeout hint says "previous build is back, probably rolled back". Build only is sent, never a version. The server side (`http_parse_begin_request`, `ota_marker_store`) already accepted build-only (new host test with the tool's exact body).
- **Test env:** `...-boot-fail-test` (`DEBUG_BOOT_FAIL_TEST=1`, `-DDEBUG_BOOT_FAIL_TEST=2` for `esp_restart()`) crashes `DEBUG_BOOT_FAIL_DELAY_MS` (8 s) after boot, ONLY while the image is pending, so a USB-flashed copy never crash-loops. Not built by release.yml.
- **Confirmation failure:** if `esp_ota_mark_app_valid_cancel_rollback()` fails, `boot_health_tick()` logs it, keeps the image pending and the marker in place (a reset still rolls back and reports) and retries every 5 s.
- **Tool note:** after "Device is back" the WiFi tool reminds that the image is only confirmed after ~30 s of stable running (a crash before that rolls back); without a known build number it says a rollback cannot be detected.
- **Not covered:** the BLE path end to end (no BLE from the dev PC; reasoned from the shared bootloader mechanism), the bootloader's rollback itself (needs COM15).

### Release index and SemVer (chg008 R5)

**Status:** generator and parser only. The firmware does not fetch anything yet (pull engine is a later pass); real Pages output exists only after the next deploy.

- **Files:** the deploy-web-flasher workflow runs `tools/update_index.py` after the `firmware/index.json` step and writes `update-stable.json` and `update-beta.json` next to `index.html` (Pages root). No existing Pages file is touched. Trigger is unchanged (release published/unpublished/deleted, push to `tools/web-flasher/**`, manual).
- **Which releases:** only non-draft releases whose `smart-grind-by-weight-<tag>.manifest.json` name contains `auto-detect` (the unified V1+V2 image). Older single-board releases are never offered to the pull flow. Tags must be `v<semver>` without `+build`; others, missing images and images under 128 KB are skipped with a note on stderr. `size` and `sha256` are those of `smart-grind-by-weight-<tag>.bin` (the raw app image, the same file the WiFi push uploads). `published` comes from the releases API (`published_at`, date part), falling back to the file's mtime (in CI that is the deploy date, since the files were just downloaded); a failing API call is ignored so it can never block the deploy.
- **Channels:** `stable` = highest non-prerelease, `beta` = highest overall (so beta also reports a stable release when it is the newest). Prerelease means a SemVer prerelease part (`-rc.1`), not the tag text.
- **Schema 1 (flat on purpose, same parser style as `http_parse_begin_request`):** `{"schema":1,"channel":"stable","version":"1.5.0","tag":"v1.5.0","prerelease":false,"published":"2026-11-01","size":2240000,"sha256":"<64 hex>","url":"https://devnullgamer.github.io/smart-grind-by-weight/firmware/v1.5.0/smart-grind-by-weight-v1.5.0.bin"}`. No qualifying release: `{"schema":1,"channel":"stable","none":true}` (the UI will say "No release published").
- **SemVer 2.0 rule** (`semver_parse` / `semver_compare` in `src/network/release_index.*`, `semver_parse` / `semver_compare` in the generator): `MAJOR.MINOR.PATCH` plain decimals without leading zeros (max 9 digits), optional `-prerelease` (dotted identifiers `[0-9A-Za-z-]+`, numeric ones without leading zeros), optional `+build` (validated, ignored). A leading `v`, a partial core or trailing junk is rejected; version strings are limited to `UPDATE_VERSION_MAX_LEN` (32). Precedence: core numerically; a release outranks its prereleases; prerelease identifiers compared one by one (numeric by value, numeric below alphanumeric, ASCII order, shorter list lower). `release_is_newer(installed, offered)` is true only when both parse and offered is strictly higher, so an installed rc of the next version never gets an older stable offered and equal versions are "up to date". The same vector lists live in `test_native/test_release_index.cpp` and `tools/tests/test_update_index.py`; change both together.
- **Parser limits** (`release_parse_index`): body <= `UPDATE_PULL_INDEX_MAX_BYTES` (2048), strings <= 128 chars printable ASCII without escapes, no nesting, duplicate keys rejected, unknown flat keys tolerated, `schema` must be 1, `channel` stable/beta, `tag` must equal `v` + `version`, the `prerelease` flag must agree with the version, `published` `YYYY-MM-DD`, `size` within [`UPDATE_IMAGE_MIN_SIZE`, slot size] (slot size is a parameter), `sha256` 64 hex, `url` must start with `UPDATE_PULL_BASE_URL`, end in `.bin` and contain no `..`. The `none` document must carry nothing but schema, channel and `none:true`. The host (base URL) is a firmware constant; the JSON can only add a path below it.
- **Test fixture:** `test_release_index.cpp` embeds the generator's real output (run against a fake `firmware/` tree with single-board, unified, rc and bad-tag releases, and an empty tree for the `none` file). Regenerate the literals if the schema changes. `test_update_index.py` also asserts that the generator's base URL, file names, minimum size and schema equal the constants in `src/config/update.h`.
- **Merging upstream:** `UPDATE_PULL_BASE_URL` (`src/config/update.h`) and `BASE_URL` in `tools/update_index.py` must be changed together (a test compares them).
- **Generator limits:** a release is skipped when its image URL exceeds 128 characters, its version exceeds 32, or its index file would reach 2048 bytes, so a release the device parser would refuse can never become the channel head. The parser also takes the channel it fetched (`expected_channel`): a mismatch, or a prerelease in a stable file, is refused; the URL tail after the base may only contain `[A-Za-z0-9._/-]`.
- **No signing.** The index and image are exactly as trustworthy as the Pages deployment and the TLS chain (the SHA-256 in the index protects against transport corruption, not against a compromised Pages site). Out of scope; to be listed in the security notes.

### HTTPS pull engine (chg008 R6)

**Status:** firmware engine, PC test server and host tests only. Nothing calls the engine from the UI yet (R7), so the main env's linker drops it (`--gc-sections`); the wifi-dev pull envs link it and drive it with `DEBUG_PULL_AUTORUN`. Not yet run on hardware.

- **Files:** `network/pull_logic.*` (pure, host-tested: states, transitions, failure texts, precondition order, index verdict, HTTP response checks, read classification), `network/release_client.*` (`esp_http_client` wrapper), `network/update_pull.*` (job object + worker task), `system/mbedtls_psram_override.*` (TLS allocator), `network/update_pull_autorun.*` (dev only), `tools/wifi/pull_test_server.py`.
- **Flow:** `UpdatePull::request_check(include_prereleases)` / `request_install()` never block and may be called from any task; each moves the state machine (IDLE / CHECKING / UP_TO_DATE / AVAILABLE / CHECK_FAILED / DOWNLOADING / VERIFYING / INSTALLED / FAILED, transition table in `pull_logic.cpp`) with a compare-and-swap and starts the worker task `UpdatePull` (10 KB internal stack, priority 1 below the UI task at 2, core 0; stack high-water is logged when it ends). A refused request leaves the state alone; `refusal()` says why (order: state, WiFi, update/prompt in progress, grinder busy, [install only: unconfirmed image, Bluetooth client], internal heap >= 42 KB). Check: fetch `<base>update-<channel>.json` (<= 2 KB), `release_parse_index` (R5), `pull_evaluate_index` (strictly newer than `BUILD_FIRMWARE_VERSION`, else UP_TO_DATE; an empty channel is UP_TO_DATE with `no_release()`). Install: open the HTTPS connection and validate the reply, then `UpdateGuard::acquire()`, expected-version marker (`ota_marker_store(-1, version)`; the version is compared after the reboot), `ImageSink::begin(size, sha256)`, read 4 KB chunks into a PSRAM buffer and `sink.write`, `client.close()`, `sink.finish()` (SHA-256, `esp_ota_end`, set boot partition), restart after `UPDATE_RESTART_DELAY_MS`. The guard stays held until the restart, like a push update.
- **Deviation from the written order:** the plan listed guard, marker and sink before the TLS open. The worker opens the connection and checks the reply first, so a 404, a redirect, a missing Content-Length or a size that differs from the index ends the job before the grinder is locked, the tasks are suspended or a flash byte is written (the "rejected before any flash write" edge case). The connection idles about a second while the guard and the slot are prepared.
- **Failure paths:** every failure after the guard was granted runs `abort_install()` in the order of `UpdateServer::abort_session_locked()`: sink abort, guard release (tasks run again), marker removal (only if this job obtained the guard, so a refusal never wipes the marker of a running BLE update), `UpdateStatus::set_failed(reason)` (also only when this job owned the guard, so a refused pull never overwrites the status of a push that holds it). The connection is closed by the client object on return, before the guard goes. The boot partition changes only inside `sink.finish()`. Reasons are short display texts from `pull_failure_text()` (No connection, Not found, Server error, Bad server reply, Reply too large, Invalid release info, Download stalled / interrupted, Connection lost, Checksum mismatch, Not a firmware image, Image rejected, Flash write failed, Low memory, ...).
- **Exclusion:** the pull job has its own `UpdateGuard` instance; exclusion with push and BLE is the system-wide `UpdateGuard::is_held()`: a push `begin` answers 409 while the pull holds the guard, and a pull whose `acquire()` fails (push or BLE running) ends as FAILED "Another update running". A Check takes no guard (a push may start during it; push wins). A Bluetooth client or data export that appeared since the request is refused right before the guard; later connections are refused by `onConnect()` while the guard is held.
- **Release client rules:** `https://` only (`http://` only with `DEBUG_PULL_ALLOW_HTTP`), certificates verified against the ESP-IDF bundle (`esp_crt_bundle_attach`), `disable_auto_redirect` (a 3xx is a failed status), status must be 200, `Content-Length` must be present and, for the image, equal to the size in the index (chunked replies are refused), keep-alive off, 15 s socket timeout (`UPDATE_PULL_READ_TIMEOUT_MS`; no data for that long ends the job with "Download stalled"). The host is never taken from the server: URLs are built from `UPDATE_PULL_BASE_URL`, and the parser only accepts index URLs below it.
- **No certificate expiry check:** the device has no system time (no SNTP) and the libs are built without `CONFIG_MBEDTLS_HAVE_TIME_DATE`, so validity dates are not checked; the chain, hostname and signature still are. A revoked or expired certificate is therefore not detected. Accepted for now; the integrity of the image rests on the SHA-256 from the index (same trust as the Pages deployment, no signing).
- **TlsPsramScope (why PSRAM TLS):** the precompiled mbedTLS allocates from internal RAM, and a handshake needs about 40 KB there, which does not fit next to the BLE stack (spike: TLS failed with BLE on and in repeated cycles; with the allocator in PSRAM it worked with BLE on, lowest internal free 36.8 KB, 55 KB/s). `mbedtls_psram_override.cpp` defines `esp_mbedtls_mem_calloc` / `esp_mbedtls_mem_free`, the only two symbols of the archive member `esp_mem.c.obj` in `libmbedcrypto.a`, so the linker never pulls that member (no duplicate symbols; verified in the map file: `esp_mem.c.obj` is absent, one definition each). While a `TlsPsramScope` (RAII, process-wide atomic depth counter, nests) is alive the calloc is `heap_caps_calloc(SPIRAM | 8BIT)` with an internal fallback; outside any scope it is `heap_caps_calloc(INTERNAL | 8BIT)` and free is `heap_caps_free`. **Stock semantics checked:** the ESP-IDF C source is not part of the PlatformIO install (prebuilt libs only), so the stock functions were read from the disassembly of `esp_mem.c.obj` (xtensa objdump): `esp_mbedtls_mem_calloc(n, size)` is one call `heap_caps_calloc(n, size, 0x804)` (`MALLOC_CAP_INTERNAL` 0x800 | `MALLOC_CAP_8BIT` 0x4) and `esp_mbedtls_mem_free(p)` is `heap_caps_free(p)`; sdkconfig has `CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC=y`. The scope wraps the whole job (index fetch or download), memory allocated inside may be freed outside and the other way round. Because the counter is global, any other mbedTLS user active at that time (e.g. the WiFi supplicant) also allocates from PSRAM, which is functionally harmless. Counters of PSRAM allocations and internal fallbacks inside scopes are exposed (`tls_psram_scope_*_allocs()`) and printed by the smoke test.
- **Fallback to the unscoped override:** build with `-DUPDATE_PULL_TLS_PSRAM_UNSCOPED=1` and every allocation becomes PSRAM-first all the time, exactly what the F4 spike measured (the spike env `...-wifi-spike-tlspsram`, `DEBUG_SPIKE_TLS_PSRAM=1`, still implies it and keeps its big-allocation statistics). Use it if the scoped variant misbehaves on hardware.
- **Download deadline:** the whole image download must finish within `UPDATE_PULL_DOWNLOAD_MAX_MS` (10 min, `pull_download_deadline_exceeded`, wrap-safe); past it the job aborts like any failure with "Download stalled", so a server that trickles bytes cannot keep the grinder locked. The marker store result is checked and a failure only logs a warning (the update proceeds, a bad boot would then not be reported).
- **Heap gates (acceptance numbers to verify on COM15, logged as `[HEAP]` lines):** start refused below 42 KB free internal heap (`UPDATE_PULL_MIN_FREE_INTERNAL_BYTES`; measured on COM15: free at job start 47.7-56.5 KB, TLS dips about 9 KB below the start value, lowest seen during TLS 44 KB, so 50 KB refused installs spuriously); internal free never below 30 KB during TLS (spike 36.8 KB); back within 4 KB of the starting value 10 s after the job, 3 repeated runs. Log points: `pull job start`, `connection established` (after the TLS handshake and reply headers), every 256 KB of the download, `pull job end` (all with free, largest block, lowest ever, PSRAM free).
- **Dev knobs (wifi-dev envs only; `update.h` `#error`s without `DEBUG_WIFI_DEV_CREDS`):** `DEBUG_PULL_ALLOW_HTTP` (set in the wifi-dev env), `DEBUG_PULL_BASE_URL` or `SPIKE_PULL_BASE_URL` in the gitignored `include/spike_secrets.h` (replaces `UPDATE_PULL_BASE_URL`, e.g. `"http://192.168.1.20:8080/"`; the secrets override is skipped when `DEBUG_PULL_AUTORUN == 2`, so the smoke env always uses the real Pages URL), `DEBUG_PULL_AUTORUN` (env `...-wifi-dev-pull`: 1 = Check + Install about 25 s after boot, once WiFi is up and the image is confirmed, `[PULL][AUTORUN]` lines, beta channel unless `-DDEBUG_PULL_AUTORUN_BETA=0`; env `...-wifi-dev-pull-smoke`: 2 = three HTTPS runs against the real Pages site, index plus a discarded `.bin` download with the production scope and BLE advertising, `[PULL][SMOKE]` lines and heap gates). None of this exists in the main env.
- **Test server:** `python3 tools/wifi/pull_test_server.py --image .pio/build/<env>/firmware.bin [--port 8080] [--base-url http://<pc>:8080/] [--version X] [--fault F]` serves `update-stable.json` / `update-beta.json` built by `tools/update_index.py` (same documents as the real generator, `url` below the base URL, so it must equal the firmware's base) and the image. The version offered is the one inside the image unless `--version` is given; a prerelease version appears only on the beta channel (stable reports none), so release-candidate test images need the beta channel, which AUTORUN uses by default. If the offered version differs from the one the installed image reports, the device shows the update-failed screen after the reboot (the marker compares versions), expected in tests that fake the version. The server listens on this PC's LAN address by default (never 0.0.0.0 unless `--host 0.0.0.0` is given, with a warning). Faults and the reason the device shows (measured on COM15): `wrong-sha` (Checksum mismatch), `truncate` (Connection lost), `kill` (reset, then the server exits; Download stalled), `stall` (Download stalled), `404` (Not found), `oversize` (Content-Length 4 KB larger than the index; Reply too large), `older` (offers 0.0.1), `not-image`, `no-release`. pytest: `tools/tests/test_pull_test_server.py`.
- **Not covered by tests yet:** everything that needs the device (TLS, heap gates, the push/pull exclusion in both directions, the BLE-connected refusal, restart into the new build); the real `update-stable.json` on Pages does not exist before the first release after the next deploy.

### Pull UI in the WiFi page (chg008 R7)

Menu -> WiFi -> "Firmware" section (below Updates). Nothing here touches LVGL from the worker: the UI task reads `update_pull` (state, offer, failure, `result_at_ms()`) at 1 Hz and on every tap; all texts and decisions are pure (`network/pull_ui_text.*`, `network/update_ui_logic.*`, host tests).

- **Layout (280 px):** `Installed:` (stacked row, `v1.4.1-rc.3 (#217)`), `Latest:` (stacked: `--`, `Checking...`, `v1.5.0` in the success colour, `Up to date`, `No release published`, `Check failed`, `Install failed`, `Check again` when stale), description + `Beta` toggle (NVS `beta`, `WiFiManager::beta_channel()`), `Check for update` button (accent; label `Checking...` and disabled while the worker runs; disabled without WiFi), `Install v1.5.0` button (success colour, hidden unless a fresh AVAILABLE result exists; the label wraps to two lines inside the 220 px button for long prerelease versions), and one warning-coloured notice line (check errors, refusals, "Connect to WiFi to check for updates.").
- **State rules:** Install is shown only in AVAILABLE with a known version, WiFi connected and a result younger than 10 min (`UPDATE_PULL_RESULT_STALE_MS`, measured from `UpdatePull::result_at_ms()` set when the job ends, so leaving the page does not extend it). Changing Beta clears the previous result (`update_pull.reset()`) and is ignored (toggle reverted) while a job runs. The result lives in `update_pull`, so re-entering the page shows it again. A refusal message ("Disconnect Bluetooth first.") is held by the page for `UPDATE_PULL_NOTICE_MS` (6 s), also across the Install dialog.
- **Install flow (UI task):** tap Install -> re-check freshness and `UpdatePull::install_refusal()` (new, side-effect free; the pure `pull_refusal` order incl. BLE client connected) -> confirm dialog (version, installed version, size, "Bluetooth is turned off meanwhile") -> INSTALL callback: re-check that the offer is the one shown, `install_refusal()` again, only then `bluetooth_manager->disable()` (UI-task call, same as the Bluetooth toggle) and `request_install()`. So a refused install never switches Bluetooth off; once it is off it stays off after a failure and the notice says so ("turn it on in the Bluetooth page"). Double tap: the first tap switches the UI to CONFIRM (the page is hidden), the Install handler also requires UI state MENU, and the dialog callback is single-shot.
- **Progress:** `WifiUpdateUIController` gets the pull job as a second source. Title `Downloading` (push keeps `WiFi update`), status `Connecting...` from the request until the first flash byte (TLS and validation happen before `UpdateStatus` has anything; `update_pull_progress_view`), then `Downloading update...` with the arc, `Verifying...`, `Installed. Restarting...`. A failure that never reached `UpdateStatus` (404, no connection, refused guard) is shown from `update_pull.failure()`; after the 3 s hold the UI returns to MENU and acknowledges the pull FAILED state once (`pull_failure_acked_`), the state itself stays so the page explains it. The reason on the screen is cut to `UPDATE_UI_REASON_MAX` (16) characters like every WiFi failure ("Failed: Checksum mism..."); the page notice carries the full text. `OtaDataExportController` treats the screen as owned while `WifiUpdateUIController::progress_shown()` (otherwise its 3 s idle rule would throw the connecting phase out). `hold_awake` already covers the whole time the screen is shown. A pull-only view never takes over a screen other than READY / MENU.
- **Not covered by automated tests:** the LVGL widgets and the dialog; user-in-the-loop checklist (Check with the PC test server up, Install with live progress, failure by stopping the server, Beta switching the channel file, BLE-connected refusal with a phone).

### WiFi / update security notes (chg008)

Hardware status of the whole WiFi feature set: push update and Accept handshake ran on a V2 board (COM15) with the wifi-dev env; the pull engine ran against a PC test server there. **Update 2026-11-04:** the real Pages `update-beta.json` and the on-screen check and install ran on a grinder with a load cell (rc4 to rc6, screen flow as intended). **Still not hardware-verified:** BLE provisioning (`wifi-set`, web flasher tab) and the BLE-connected refusals. Host tests cover the pure logic only.

- **Threat model:** a LAN client (push) and the Pages/GitHub trust chain (pull). There is no firmware signing and no secure boot; the SHA-256 protects against corruption, not against a compromised server or token.
- **Push needs three things:** the Receive toggle armed (default off, persistent), the 16-hex bearer token, and a tap on INSTALL (Confirm default on). Plain HTTP on the LAN: the token travels in clear. Three bad tokens lock authentication for 60 s (doubling to 15 min, global, so a LAN client can lock the user out).
- **Confirm off** removes the physical control: anyone with the token can install firmware unattended. The switch is greyed out without credentials and Confirm is hidden while Receive is off, turning it off needs a warning dialog, and Forget resets it to on.
- **Token handling:** generated on the PC/browser, never returned by the device, never shown on it, never logged. Stored in plaintext NVS together with SSID and password (no NVS encryption); a flash dump reveals them. Regenerate by provisioning again (`wifi-set` / web tab while Menu -> WiFi is open).
- **BLE provisioning link is unencrypted:** a sniffer in radio range can read SSID, password and token while no credentials exist or while the WiFi page is on screen. The debug write path is unauthenticated; the page-open requirement (window) is the only gate.
- **Pull:** HTTPS to the fixed base URL only, certificates checked against the ESP-IDF bundle, no redirects, no certificate expiry check (no system time), integrity by the index SHA-256, trust equals the Pages deployment. Beta channel images are whatever the newest release is.
- **Rollback is the safety net, not a security control:** it protects against an image that crashes in the first 30 s, nothing else. The first update from a pre-R4 firmware is not protected.
- **Dev builds:** the wifi-dev envs seed a public dev token and arm push; erase NVS afterwards (see WiFi manager section). `DEBUG_*` pull and autoreply knobs `#error` without `DEBUG_WIFI_DEV_CREDS` and never reach the main env.
- **Client text on the grinder screen** (version, address) is sanitised to printable ASCII; HTTP replies never contain secrets.

### Known loose ends

- Hardware validation matrix on both boards (cold-boot visuals, forced UNKNOWN, OTA migration from old V1/V2 images) is tracked outside the repo.
- `LICENSE` still lists Arduino_GFX although the library is no longer used.

## Safety batch 1 (chg003 items 1-5, chg004 items 7 and 11)

Goal: a faulty sensor, a stuck phase, a lost motor command or an interrupted update must never leave the motor running or the grinder stuck. Decisions D1-D13 were approved on 2026-10-21 and are implemented as listed below.

### Layout
- Pure, host-testable modules (no Arduino/ESP includes, in `platformio-native.ini`, tested in `test_native`): `src/hardware/sensor_health.*` (sample age, stale check, settled check), `src/controllers/grind_safety.*` (phase timeouts, no-flow decisions, pulse wait limit), `src/hardware/rmt_pulse_math.*` (deadman time, exact RMT pulse symbols).
- `GrindController` supplies measurements and acts on the answers. `check_safety()` runs once per control cycle after the pause early-return and before the phase switch; its aborts go through `raise_safety()`, which applies the kill switch and calls `abort_grind()` (`Err: motor` calls `abort_grind()` directly and ignores the kill switch). `abort_grind()` stops the motor, sets `last_session_result_ = ERROR`, queues a `[SAFETY]` log line, sets the UI text and switches to `TIMEOUT` (the session log still says TIMEOUT). A future command queue slots in before the `check_safety()` call.
- Constants live in `src/config/grind_control.h` and `src/config/hardware.h`; include them through `constants.h`.

### Thresholds
| What | Value | Constant |
|---|---|---|
| Newest sample older than this = sensor stale, abort `Err: sensor` | 500 ms (5 missed samples at 10 SPS) | `HW_LOADCELL_STALE_SAMPLE_MS` |
| Stale this long (after the first sample ever) raises `HX711_NO_DATA` | 2000 ms | `HW_LOADCELL_NO_DATA_DIAG_MS` |
| Settled check needs this many samples in its window | max(2, 60% of the samples expected at 10 SPS) | `HW_LOADCELL_SETTLE_MIN_SAMPLES_PERCENT`, `..._FLOOR` |
| TARE_CONFIRM: tare still running -> abort `Err: tare` | 5 s | `GRIND_TARE_CONFIRM_TARE_TIMEOUT_MS` |
| TARE_CONFIRM: not settled after the tare finished -> continue anyway | 10 s | `GRIND_TARE_CONFIRM_SETTLE_TIMEOUT_MS` |
| FINAL_SETTLING / PULSE_SETTLING / PULSE_DECISION fallback | 4 s | `GRIND_SETTLE_FALLBACK_MS` |
| PRIME: cup holds < 50% of the purge amount at 5 s -> abort `Err: no flow` | 50%, 5 s (the prime run limit) | `GRIND_PRIME_NO_FLOW_MIN_PERCENT`, `GRIND_PRIME_NO_FLOW_CHECK_MS` |
| PREDICTIVE: peak gain over the lowest reading < 0.3 g at 4 s -> abort `Err: no flow` | 0.3 g, 4 s | `GRIND_PREDICTIVE_NO_FLOW_MIN_GAIN_G`, `..._CHECK_MS` |
| PREDICTIVE: motor on, no rise of 0.3 g over the highest weight counted so far, for 5 s -> abort `Err: stalled` (not field-tuned) | 0.3 g, 5 s | `GRIND_STALL_MIN_GAIN_G`, `GRIND_STALL_WINDOW_MS` |
| PULSE_EXECUTE / TIME_ADDITIONAL_PULSE wait for `is_pulse_complete()` | pulse length + 1 s, then the motor is stopped and the phase moves on | `GRIND_PULSE_WAIT_MARGIN_MS` |
| Longest finite pulse `start_pulse_rmt()` accepts | 4000 ms | `HW_GRINDER_MAX_PULSE_MS` |
| Continuous-run motor deadman | `GRIND_TIMEOUT_SEC` + 2 s = 62 s | `HW_GRINDER_DEADMAN_MARGIN_MS` |

### Decisions as implemented
- **D1 weight mode only.** `check_safety()` returns immediately in time mode. It runs only in TARE_CONFIRM, PRIME, PRIME_SETTLING, PREDICTIVE, PULSE_DECISION, PULSE_EXECUTE, PULSE_SETTLING and FINAL_SETTLING, never while paused (PURGE_CONFIRM).
- **D2 stale 500 ms.** The stale check is first in `check_safety()`. A buffer with no sample at all is stale. The largest sample age seen is tracked per grind (`max_sample_age_ms_`) and printed as `[SAFETY] Max load cell sample age`. All `[SAFETY]` lines go through `queue_log_message` -> `LOG_BLE`, which is `Serial.printf`: they are best-effort serial-monitor lines, not part of the session CSV/log, and are dropped if the queue is full.
- **D3 TARE_CONFIRM.** Tare not finished after 5 s aborts with `Err: tare`. Once the tare is done, a scale that does not settle for 10 s continues anyway (found by code review as the cause of the "noisy cell -> timeout screen" symptom).
- **D4 PULSE_DECISION timeout -> finish.** No settled reading after 4 s moves to FINAL_SETTLING with the current reading.
- **D5 fallback 4 s.** PULSE_SETTLING falls through to PULSE_DECISION after 4 s; FINAL_SETTLING uses the current reading.
- **D6 mid-grind stall.** Only PRIME and PREDICTIVE have no-flow aborts. A flow that stops after it started is caught in PREDICTIVE only (`Err: stalled`, D14). PRIME, the pulse phases and time mode have no stall check.
- **D7 no-flow numbers** as in the table. The predictive baseline is the lowest weight seen since phase entry, so a tap on the cup cannot inflate it. Elapsed time is clamped at 0 so an ordering race cannot underflow into a false abort.
- **D8 OTA refused during a grind**, autotune or any motor activity (see OTA fail-safe).
- **D9 MOTOR_FAULT latched until reboot** (typically a run over 62 s; also raised if `halt_output()` fails to stop the RMT output, and only then is the motor really dead; otherwise the latch is a warning) (`deadman_tripped_since_boot()`, set on the UI task in `check_board()`). It outranks MOTOR_DISABLED in warning priority. Text: "Motor output was cut off. Check the grinder and restart the device."
- **D10 saved latency kept.** The user must re-run autotune once after this firmware (see exact RMT pulses).
- **D11 kill switch.** `GRIND_SAFETY_ABORTS_ENABLED` (default 1). With 0, `raise_safety()` only queues a `[SAFETY] ... (aborts disabled, log only)` line (once per reason per grind) and the grind continues. It covers `Err: sensor`, `Err: tare`, `Err: no flow` and `Err: stalled` (one switch for all of them). It does not cover the motor deadman or the pulse wait stop.
- **D12 self-test run with the grinder disconnected from mains.** An oscilloscope is optional (pin-low timing agreed with the callback within ~1 ms).
- **D13 boot NO_DATA mapped to `HX711_NO_DATA`.** The boot fault `HardwareFault::NO_DATA` used to map to no warning at all. `HX711_NO_DATA` is also raised at runtime when a sensor that has delivered samples has been silent for 2 s (never before the first sample, so bring-up does not warn). It is derived on the UI task in `check_load_cell_boot_fault()` (diagnostics are not thread safe) and clears when samples return.
- **D14 stall check (chg019).** `grind_stall_update()` (pure, `grind_safety.*`, host-tested) runs in `check_safety()` PREDICTIVE after the 4 s no-flow check, once per control cycle, while the motor runs. The reference is the highest weight counted as a gain. A reading at least `GRIND_STALL_MIN_GAIN_G` above it raises it and restarts the window; no gain for `GRIND_STALL_WINDOW_MS` aborts through `raise_safety()`. The reference is only ever raised, so a dip followed by recovery to the old level cannot hide a stall, and motor-off time never counts. `switch_phase()` re-sets the tracker on every PREDICTIVE entry (also after PURGE_CONFIRM and when `continue_from_purge()` enters it), so the reference is the live reading at entry. The in-memory session result is ERROR; the flash record and history show TIMEOUT, and the web status shows TIMEOUT. No new result code or history format.

### Abort texts (UI text, session result ERROR)
- `Err: sensor`: log `LOAD CELL STALE` with the newest sample age or "no sample".
- `Err: tare`: log `TARE NOT COMPLETING`. The tare needs 18 samples (`DATA_SET` in `WeightSensor.h`), independent of cup or settling, so this means samples arrived too slowly (under ~3.6 SPS over 5 s; a fully stale sensor gives `Err: sensor` first). Cause inferred from code only.
- `Err: no flow`: log `NO FLOW IN PRIME` or `NO FLOW IN PREDICTIVE` with the measured weight/gain.
- `Err: stalled`: log `FLOW STOPPED IN PREDICTIVE`, detail `no rise 0.30g for 5000ms`. The cause is not identified: empty hopper, bean bridge or clog, grinder off or unpowered, or the cup lifted (a lifted cup may show `Err: neg wt` first).
- `Err: motor`: log `MOTOR DEADMAN TRIPPED`, raised from `GrindController::update()` when `grinder->consume_deadman_trip()` fires. The flag is consumed before the idle check so a trip outside a grind (Motor Test) is not carried into the next one.

### Motor deadman and lock-out (`src/hardware/grinder.cpp`)
- `Grinder` has a mutex and atomics. A continuous run arms an `esp_timer` deadman (62 s) before the motor can start; if the timer cannot be created or armed, the start is refused. The normal 60 s timeout always wins; the deadman is the last resort.
- The deadman is cancelled only after `halt_output()` has verified the RMT output is stopped; if stopping fails the pins are forced low (`force_motor_pins_low()`). A pulse requested over a running continuous run first halts that run, so it cannot defeat the deadman.
- The deadman callback runs in the esp_timer task, logs with `esp_rom_printf` only, and proceeds without the mutex after 20 ms: stopping the motor outranks consistency.
- `lock_out()` stops the motor and makes start and pulse requests fail until `unlock()`. It is used by the OTA path.
- `DEBUG_GRINDER_DEADMAN_TEST` makes the deadman fire 3 s after motor start (env `...-deadman-test`). Expected result for any longer continuous run: `Err: motor` and the MOTOR_FAULT warning. `DEBUG_GRINDER_DEADMAN_AUTORUN` (only with the `...-deadman-test` env, `#error` without `DEBUG_GRINDER_DEADMAN_TEST`; `src/hardware/grinder_deadman_test.*`) starts one continuous run about 6 s after boot, so the motor really runs 3 s on every boot with a grinder connected (disconnect mains). Serial lines: `[DEADMAN-TEST] WARNING ...` at boot, `starting continuous run`, `mid-run: pin 16 HIGH`, `[Grinder] DEADMAN: continuous run exceeded 3000 ms`, `result: deadman tripped, fault latched, pin LOW`. Other results: `skipped: ...` (not initialized, or busy / locked out / already tripped), `result: FAILED: ...` (start refused, or a check failed) and `result: INCONCLUSIVE: pin read did not see HIGH while running`; failed or inconclusive runs issue `stop()` and log `cleanup`. Hardware: the full expected sequence was seen on a bench V2 with nothing attached (build 304).

### OTA fail-safe (`ota_handler.cpp`)
- `start_ota()` refuses with "Update refused: grinder busy" while a grind, autotune or the motor is active, before any side effect; then it calls `lock_out()` and re-checks (a grind may start in between).
- WiFi push/pull updates go through `UpdateGuard` (`src/system/update_guard.h`), which repeats the same refuse-if-busy, `lock_out()` and `unlock()` sequence and also excludes parallel updates.
- Failed or aborted updates go through one cleanup routine, `cleanup_failed_ota()`: resume hardware tasks first, then restore the normal watchdog timeout (the extended 1800 s value used to stay), re-enable touch, remove the `new_build_nr` / `new_fw_ver` NVS keys and unlock the grinder. The NVS keys are now written only after `start_update()` succeeded.
- `HX711_NO_DATA` can appear during an update because hardware tasks, and with them sampling, are suspended; it clears after the tasks resume.

### Exact RMT pulses (`rmt_pulse_math.*`)
- Finding (self-test on a V1 bench board): the old code used `loop_count` over a short payload. Looping repeats the payload remainder and the 1 us LOW tail on every pass, so pulses over 65.5 ms came out wrong. Measured: 70 -> 37.3, 100 -> 69.0, 550 -> 877.5, 1000 -> 1443.0 ms; 65 ms and below were exact. This is why `loop_count` was dropped.
- Now a pulse is ONE plain payload with no `loop_count`: the HIGH time is split into halves of at most `RMT_MAX_HALF_US` = 32767 us (the 15-bit RMT duration field), packed two per symbol (`RmtSymbol`), followed by a `RMT_PULSE_TAIL_US` = 1 us LOW tail. The unused second half of the final tail symbol has duration 0 (end marker). Capacity is `RMT_PULSE_SYMBOL_CAPACITY` = 64 symbols; 4000 ms needs 62. The payload is transmitted from a member buffer (`pulse_symbols_`); a 64-symbol staging array on the stack is copied into it.
- Measured on a V2 bench board (env `...-rmt-selftest-v2`, build 295): 20..4000 ms all within 0.4 percent (+40-50 us fixed overhead), callback fires once per pulse, no gaps.
- Consequences: the time-mode 100 ms pulse is now a true 100 ms (was ~69 ms); the autotune and Motor Test 1000 ms pulse is 1000 ms (was ~1443 ms). Saved latency was measured with the old, mis-timed pulses (weight-mode correction pulses over ~65 ms were affected too), so autotune must be re-run once.
- `start_pulse_rmt()` refuses 0 ms and more than 4000 ms; `rmt_transmit` errors stop the motor, and a start that is locked out halts a live pulse.

### Debug-only flags
- `DEBUG_RMT_PULSE_SELFTEST` (env `...-rmt-selftest`): at boot, sends pulses over a range of durations and prints requested vs measured (callback and pin-low). DISCONNECT THE GRINDER FROM MAINS.
- `DEBUG_RMT_SELFTEST_FORCE_BOARD_V2` (env `...-rmt-selftest-v2`): establishes the board as V2 (source USER, nothing stored) so a V2 that boots from the cached board can run the self-test. GPIO16 only, never GPIO18. `#error` without `DEBUG_RMT_PULSE_SELFTEST`.
- `DEBUG_GRINDER_DEADMAN_TEST` (env `...-deadman-test`): see above.
- `DEBUG_EEZ_SCREEN_DEMO` (env `...-eez-demo`, chg029; replaces the chg028 pilot flag and env): display-only scenario viewer, see "Screen demo (chg029)" below.
- None of these belong in the main env or releases. After a self-test env, reflash the normal build; the self-test image must not grind.

### Start refusal (`grind_start_check.*`)
- `GrindController::start_block()` decides, in this order: motor unavailable (`MOTOR_DISABLED`), grinder locked out (`UPDATE_IN_PROGRESS`), load cell boot fault (`LOAD_CELL_NOT_CONNECTED` / `LOAD_CELL_NO_DATA` / `LOAD_CELL_RATE_INVALID`). The pure function and texts live in `grind_start_check.*` (host-tested); the controller only gathers the inputs, which are atomics or set at init, so polling it from the UI task is safe.
- `start_grind()` returns the block and logs `[GRIND_START] Refused - <reason>`; it is not behind `GRIND_SAFETY_ABORTS_ENABLED`. `handle_grind_button` shows `UIManager::show_start_blocked_notice` (the motor dialog for MOTOR_DISABLED, otherwise "CAN'T START", both with a single OK button; `ConfirmScreen::show` hides the cancel button when `cancel_text` is null). `update_auto_actions` uses `start_block() == NONE` instead of `motor_available()`, so auto-start never triggers a refusal dialog.
- Weight and time mode are treated alike. Not refused: not calibrated, or a sensor that goes quiet only after boot (caught as `Err: sensor` once the grind runs). The notice screen is NOT hardware-verified.

Auto-Tune and Motor Test are both refused while the deadman fault is latched (chg022 A6). The UI checks `UIManager::motor_pulse_block()`; `AutoTuneController::start()` also checks `autotune_start_block()` itself. Only the pure helper is host-tested; the call inside `start()` is not (needs hardware/Arduino).

### Known limitations
- A latched deadman fault (D9) refuses every grind start (touch, web, BLE) through `start_block()` (`GrindStartBlock::MOTOR_FAULT`, first in the order); the web panel reports `motor_fault`, BLE `NOT_READY` (see "GaggiMate link (chg020)" open item 3). Not run on hardware.
- **Flatline and saturation are not detected.** The planned checks (10 identical readings, ADC within 4096 counts of the rails) were deferred. A disconnected HX711 (pulled down) that keeps delivering a constant 0x800000 is therefore NOT caught by the stale check: the samples are fresh, they just never change. In weight mode it should surface as `Err: no flow` in PRIME or PREDICTIVE, not as a sensor error (not verified on hardware).
- The stale check assumes ~10 SPS sampling; another rate needs `HW_LOADCELL_STALE_SAMPLE_MS` revisited.
- After `Err: tare` the `doTare` request is not cancelled; the tare may still complete later.
- Time mode has no TARE_CONFIRM / FINAL_SETTLING fallback and no sensor checks (D1).
- `grind_phase_timed_out` with a limit of 0 counts as timed out immediately.
- No-flow thresholds (50% at 5 s, 0.3 g at 4 s) are not field-tuned; the kill switch is the mitigation.
- Stall thresholds (`GRIND_STALL_WINDOW_MS` 5 s, `GRIND_STALL_MIN_GAIN_G` 0.3 g) are not field-tuned either. A false abort is mitigated by the kill switch or by a longer window. The code's sanity clamp assumes 1 to 3 g/s (`GRIND_FLOW_RATE_MIN_SANE_GPS` / `MAX_SANE_GPS`), not measured; 0.3 g per 5 s is far below that, but this has not been measured on hardware.
- Correction pulses are not covered by the stall check (PULSE_EXECUTE and the settling phases). An empty hopper there ends as a normal COMPLETE with result MAX PULSES after the 10 correction pulses, short of target, with no stall message. Motor-on time there is at most 10 x (latency + 250 ms): about 3.0 s at the 50 ms default latency (`GRIND_MOTOR_RESPONSE_LATENCY_DEFAULT_MS`) and 5.5 s at the 300 ms auto-tune maximum (`GRIND_AUTOTUNE_LATENCY_MAX_MS`), with `GRIND_MOTOR_MAX_PULSE_DURATION_MS` 250 and `GRIND_MAX_PULSE_ATTEMPTS` 10.
- Upward spikes mask a stall: a vibration spike of 0.3 g or more above the reference restarts the window. Repeated spikes can delay the abort up to the 60 s timeout, which stays the backstop.
- Cause ambiguity: `Err: stalled` does not say which cause it was (see the abort texts above). A lifted cup or strong downward drift can also trigger it, and a lifted cup may instead show `Err: neg wt` first.
- After an abort the cup must show a settled rise of 50 g (`USER_AUTO_GRIND_TRIGGER_DELTA_G`) before Start on Cup starts again, and auto-return to the ready screen happens only after a SUCCESS result. The timeout screen therefore cannot restart-loop on an empty hopper.
- Weight-mode correction pulses over ~65 ms were also mis-timed by the old looped code and are now exact. Saved latency and correction accuracy were affected, hence the autotune re-run.
- Hardware verification: Build B items (deadman trip, `lock_out`, OTA refuse / abort / stall cleanup, MOTOR_FAULT warning) are NOT RUN - Build B was never flashed and tested. Weight-mode checks, the deadman, lock-out/OTA fail-safe and MOTOR_FAULT have not been run on hardware. Exact pulses were measured on a V2 bench board only (the V1 run measured the old looped code). Build C items (stale abort with the cable pulled, tare abort, settle fallbacks, prime/predictive no-flow, the chg019 stall abort `Err: stalled`, `HX711_NO_DATA` at runtime) are NOT RUN - need a sensor. Only the RMT self-test ran on bench boards without a load cell (V1: old code, V2: exact code). Host tests cover the pure logic only; `check_safety()` and the `is_settled` wiring need Arduino and are not host-testable.

### Motor Test result and refusals (chg013, `motor_test_check.*`)
- Motor Test used to drop back to the menu silently, book 1 s of runtime even when nothing ran, and Auto-Tune bounced to the menu without a word when the motor was disabled or locked out. Now `UIManager::motor_pulse_block()` decides (pure `motor_test_block`, in this order: MOTOR_FAULT latched, motor disabled, lock-out, busy = grind running/autotune/output active; the latched fault comes first because a failed output halt also clears "available", and it REFUSES until reboot because pulses are not covered by the deadman and `start_pulse_locked` ignores `deadman_tripped_since_boot_`). Texts and the result classification (`motor_test_finish`: OK, ENDED_EARLY below 90 %, NOT_STOPPED, STOPPED_BY_USER) are host-tested.
- `Grinder::start_pulse_rmt()` returns bool (true = accepted); Motor Test and Auto-Tune use it (a refused Auto-Tune pulse now fails the run instead of counting as "no grounds"); the other callers ignore it.
- Honest-result rule: the firmware sees only the output pin, so the texts say "Output ran 1.0 s" and tell the user to check the wiring, never "motor works". A completed pulse is reported as exactly the requested time (the extra is poll latency); runtime stats book that, or the elapsed time capped at duration + `HW_MOTOR_TEST_STOP_GRACE_MS` for a stopped run. Nothing is booked when the start was refused.
- Run: overlay "MOTOR RUNNING" (countdown, "Please Wait..." sub-label kept) with a STOP button (`BlockingOperationOverlay::show_with_stop`, hidden for every other use of the overlay), polled by a 100 ms `lv_timer` (`HW_MOTOR_TEST_POLL_MS`), safety stop at duration + 500 ms. Every exit goes through `finish_motor_test()`: delete the timer, hide the overlay, `set_background_active(false)`, book stats, show the result notice.
- Never open a dialog inside a confirm callback: `ConfirmUIController::handle_confirm` switches back to the previous state after the callback and would clobber it. Refusals found in a callback (`run_motor_test`, Auto-Tune `confirm_and_begin`) go through `UIManager::show_notice_after_dialog` (one-shot 50 ms timer, dropped unless the menu is current). Result notices are shown from the poll timer / STOP button, only while the menu is current.
- Not hardware-verified: overlay layout with the STOP button, countdown, result and refusal notices, repeated runs (timer leaks), refusal while a deadman-test fault is latched.
- Cancelling Auto-Tune finalises immediately (`handle_cancel` calls `update()` right after `cancel()`, since the backend only runs while the autotune screen is up) and the cancel branch stops the output; otherwise the run stayed active and Motor Test refused as busy.

### CI and repository hygiene

- `ci.yml` is reusable (`workflow_call`, string input `build-firmware`, default `'true'`). `release.yml` calls it with `'false'` and its `release` job `needs` it. The input is a string because a boolean input is null on push and would be coerced equal to `false`; in a called workflow `github.event_name` is the caller's event, so the input is the only reliable switch. Only pull-request runs cancel superseded runs; running runs on `main` and release runs are not cancelled (GitHub may still drop an older pending run in the same concurrency group).
- Lint is errors-only (`E9,F63,F7,F82`) on purpose, so existing code passes without a style rewrite; `tools/build-scripts/*.py` ignore F821 because SCons injects `Import`/`env`. Tests run with `PYTEST_DISABLE_PLUGIN_AUTOLOAD=1` to keep globally installed pytest plugins out of the result. A flaky test must be fixed, not skipped, since it also gates releases.
- The node and native steps are guarded so the workflow also works on branches without those tests (`hashFiles('tools/tests/*.test.js')`).
- `post_build.py` prunes `firmware_cache/<env>/` to the newest 20 builds and never deletes the file it just wrote; legacy flat files and the cache README are not touched. Git history still contains the removed binaries (`tools/web-flasher/firmware/`, now ignored); no history rewrite or LFS.
- `grind_report.py` passes the session id as a bound SQL parameter.

## LVGL pin and config (chg005)

- **Pin**: `platformio.ini` `lib_deps` has `lvgl/lvgl@9.6.0` and `vortigont/esp32-flashz@1.1.5`, exact versions (before, the version was commented out and PlatformIO took the newest release). Derived envs inherit `lib_deps`. `tools/tests/test_lvgl_pin.py` guards the pin, the `lv_conf.h` header version and the settings below.
- **Bumping LVGL**: change the pin, regenerate `include/lv_conf.h` from `.pio/libdeps/<env>/lvgl/lv_conf_template.h` of that version (content guard `#if 1`, header names the version), re-apply every deviation marked `sgbw:`, then diff the effective config of old and new (`gcc -E -dM` of a file that includes `lvgl.h`, compare the `#define LV_` lists; every difference must be intended), run `pytest`, build, and look at the screen (red/blue, fonts, icons).
- **Colour byte swap**: the panel needs byte-swapped RGB565. This works only through the legacy `LV_COLOR_16_SWAP 1` shim in `lv_refr.c` (supported in 9.6.0, removed in v10); `display_flush_cb` sends the buffer unchanged. `LV_COLOR_16_SWAP_DISABLE_WARNING` silences the shim's `#warning`. Dropping the define swaps red and blue, so `display_manager.cpp` has an `#error` guard. Moving to `LV_COLOR_FORMAT_RGB565_SWAPPED` changes the render path and needs a UIRender measurement plus a visual check; not done.
- **Assert handler**: `LV_ASSERT_HANDLER` is `abort();` (`include/lv_assert_handler.h`) instead of `while(1);`. A hang on the UI task (Core 1) freezes UI, BLE and WiFi with no watchdog reset; a reboot is recoverable and rolls back an unconfirmed update. NULL and MALLOC asserts stay on.
- **Fonts**: built-in 14 (default), 24, 28, 32, 36 are enabled; 56 and 60 are custom, declared in `include/lv_font_custom.h` (`LV_FONT_USE_CUSTOM_INCLUDE`). Unused widgets, themes, demos and examples are off; the compiler's dependency `#error`s decide what must stay.
- **API names**: the v8 names and the 9.6-deprecated `lv_obj_add_flag`/`remove_flag` were migrated (`lv_screen_active`, `lv_button_create`, `lv_obj_set_hidden(o, true)`, `lv_obj_set_clickable(o, false)` and so on; the per-flag setters do what the flag functions did internally). `-DLV_DISABLE_API_MAPPING` is in the shared `build_flags`, so a v8 name is now a compile error.
- **lv_menu**: deprecated since 9.6 (removed in v10). Replaced in chg029-M1 by `MenuNav` (see "Menu navigator (chg029-M1)"); no `LV_DEPRECATIONS_IGNORE` remains in the menu files.

## UI robustness (chg005)

Items 20, 21 and 24 of chg005 (item 19 is "LVGL pin and config" above). Branch `feat/ui-robustness`. No motor logic changed.

### Measurements (baseline = LVGL pin only, build #313; now = final main env build)

| | Baseline | Now |
|---|---|---|
| Compiler warnings (`warning:` lines) | 1384 | 3, none from the UI code or LVGL (`autotune_controller.cpp` -Wswitch `RESULT_LOGGED`, `update_server.cpp` unused `marker_stored`, Arduino `WebServer` deprecation) |
| Firmware size (`firmware.bin`) | 2,454,992 B | 2,417,851 B |
| Free heap after WiFi begin (V2 bench board, no WiFi credentials) | 201,396 B | 209,196 B (+7.8 KB, from deleting the dead queues) |
| UIRender heartbeat, READY screen | about 436 cycles / 10 s, 22-23 ms | about 451 cycles / 10 s (unchanged) |

- The BLE-icon redraw gain of step 20.1 was NOT measured: Bluetooth was off in both captures (the baseline note saying "BLE on" is wrong). The expected effect is only on the READY screen with Bluetooth enabled, or on the System Info page; to measure, enable Bluetooth (Menu > Bluetooth) and read `[TASK_HEARTBEAT_UIRender]`.
- The grinding-screen and menu-page savings (steps 20.1/20.2) were verified by code review only, not by a measurement.

### Per-frame text rule (20.1)

`lv_label_set_text` and `lv_obj_set_style_*` always invalidate the object (and a dirty area is widened to full width before flushing). `set_label_text_if_changed()` (`ui_helpers`) compares with `lv_label_get_text` first and is the only way per-frame code sets label text. `StatusIndicatorController` keeps the last icon state and touches LVGL only on change. `MenuUIController::update()` refreshes the Info, Diagnostics and Bluetooth pages only while that page is current (`is_*_page_current()`), and reads `ESP.getFreeHeap()` only for Info. Explicit callers (toggles, `show()`, diagnostics reset) still refresh immediately.

### Grinding screen text state (20.2)

- `GrindingScreen::set_mode` and the two layouts' `set_time_mode` return early when the mode is unchanged (`PROGRESS_UPDATED` arrives up to 50 Hz).
- Chart: the weight spangroup is rendered by `render_weight_spans()` from stored state (current weight, tare flag, target weight/time, optional override text from `update_target_weight_text`). It compares both strings with the span texts and calls `lv_span_set_text`/`lv_spangroup_refresh` only on change, and does nothing while the layout is hidden. The override is cleared by the next `update_target_weight/time`, `update_tare_display` or `reset_chart_data`. This removed a per-frame flip-flop of the separator span in GRIND_TIMEOUT (current-weight text and error text wrote the same span).
- Arc: stores its texts and progress, compares before setting, and applies the stored state in `show()`.
- A hidden layout therefore stores state and does no LVGL work; toggling the layout mid-grind shows the current weight, target and profile at once. `add_chart_data_point` keeps appending in both visibility states but calls `lv_chart_refresh` only when the chart is visible.

### Dead code removed (21.1)

- Queues: `ui_to_grind_queue` (never used) and `file_io_queue` (20 x about 368 B, never sent to), the `TaskQueues` struct, creation/cleanup, `SYS_QUEUE_*`. chg003 item 6 must create its own command queue.
- `FileIORequest`, `FileIOOperationType`, `process_file_io_operations` and everything behind them, the `io_queue` argument of `FileIOTask::init`, unused `start_task/stop_task/task_wrapper`. `FileIOTask::task_impl` still drains `process_queued_flash_operations()` and `process_queued_log_messages()` every cycle (this is what logs grind sessions) and runs the 30 s filesystem health check, which is read-only since chg017 (it opens the root directory and writes nothing).
- `src/system/task_scheduler.{h,cpp}` (referenced nowhere).
- `TaskManager::record_task_timing` bound fixed (it allowed index 5 on a 5-entry array).

### Item 24 findings

Real and fixed:
- `UIManager::init` had no display guard: `DisplayManager::init()` returns before `lv_init()` on panel failure, yet `create_ui()` ran. Now `init` returns first if the display is not initialised. Consequence on the device: the UI stays uninitialised, `update()` is a no-op, no `OtaDataExportController` exists, a WiFi push is refused while Confirm is on (the Accept prompt can never attach), and the grinder cannot be started (no screen to start it from). BLE and the tasks keep running. With Confirm off a push is still accepted (existing policy). Fault-injected on COM15, not committed.
- Auto-Tune result layout: `show_failure_screen` moved three labels and the later success screen kept that geometry. `apply_result_layout()` now restores the `create()` alignments and colours for the console and success screens.
- `set_label_text_float` printed `12.34g g`; pure `ui_format.{h,cpp}` (host-tested, `test_native/test_ui_format.cpp`, 10 cases) now gives `12.34g`; the int form keeps `134 kB`.
- Typos in the Grind Settings description ("do do", "grinded"). Docs said "Keep purge grinds from now on"; the popup checkbox reads "Always keep" and the settings radios read Keep/Remove (= Prime/Purge). Docs were corrected, the UI was not relabelled.
- Debug background indicator (`-mock` env only) existed three times; the `PULSE_STARTED` copy re-initialised a live style. All sites now call `UIManager::set_background_active` (one static style).
- Uninitialised members got default initialisers; dead members removed (`UIManager::calibration_weight`, `MenuScreen::info_label`, unused chart timing members).
- 24.4: `THEME_CONTENT_WIDTH_PX` and `THEME_CONTENT_INNER_WIDTH_PX` (width minus 2 side margins) in `theme.h` replace the literals 280/260 in the UI files; the unused font sources `lv_font_montserrat_50/52/54/58.c` were deleted (not referenced, firmware size unchanged).

### Known leftovers

- Task timing slot 4 is printed as `TASK_HEARTBEAT_FileIO` but is the Bluetooth task (FileIO has its own `FILE_IO_HEARTBEAT`). Pre-existing.
- `system.h` still has a comment "Legacy task scheduler intervals" although the scheduler is gone.
- `menu_screen.cpp` slider width literal `220` was not moved to the theme.
- `GrindingScreenChart::reset_chart_data` does not re-render; it relies on the call order in `enter_grinding_state`. Changing that order would show stale text.
- Menu page values fill one frame after a page opens (cosmetic, from the page-current gating).
- `ota_update_failed_screen.cpp` has a duplicated `set_long_mode` line (pre-existing).

### Not run on hardware

Builds, native tests (313) and pytest ran; the following were reviewed in code only and need a look on the device:
- Grinding screens (arc and chart; `-mock` env): weight and time-mode grind, layout toggle mid-grind, completion screen, timeout text, boot with saved TIME mode.
- Time-mode pulse background colour (yellow, `-mock`).
- System Info "Instant" label without the double g; corrected Grind Settings text.
- Tune Pulses failure followed by success (result layout restored).
- Mock grind increments the session count in Logs & Data (proves FileIO still drains the log queues).
- Colours (red primary, blue accent), fonts and icons after the `lv_conf.h` regeneration; Motor Test overlay with STOP, grind/pulse/cancel button visibility, READY tab swipe, menu scrolling.
- Menu pages, Calibration and Auto-Tune after the 24.4 width constants (no visual change expected).

## Menu refactor (chg006 item 23)

Goal: split the 1292-line `menu_screen.cpp` and 669-line `menu_controller.cpp`, and put every menu NVS key behind one facade, with no change in behaviour or stored data. Branch `feat/menu-refactor`, roughly one commit per step (23.1 to 23.14).

### Settings facade contract

- `system/settings_store.h`: abstract `SettingsStore` (`get_/put_` bool, int32, float by `(namespace, key)`; `put_*` returns false when not stored).
- `system/ui_settings.h/.cpp`: `UiSettings` holds a `SettingsStore&`, no state, no cache. It is the ONLY place that defines the namespaces and keys (`ui_settings_keys` in the header; accessors in the `.cpp`). Getters return the raw stored value with the legacy default; clamping and conversion live in `menu_setting_models.*`.
- `system/nvs_settings_store.*`: `NvsSettingsStore` over Arduino `Preferences`, plus the global `ui_settings`. Namespace `grinder` uses the shared handle (`set_grinder_handle`, attached in `main.cpp` after `hardware_manager.init()`; until then gets return the default and puts are dropped, like the old `if (prefs)` guards). Every other namespace opens a short-lived handle per call. `static_assert`s compare the grinder keys with `GrindController::PREF_KEY_*`.
- UI code never opens `Preferences` for these keys. `tools/tests/test_nvs_single_source.py` is a text guard: the key literals appear only in the allowed files, nothing under `src/ui/` uses `Preferences` except `grinding_screen.*` and the debug harness, and `bluetooth/manager.cpp` and `grind_logging.cpp` contain none of the literals. Allowed extras (A4): `grind_controller.h` `PREF_KEY_*` and the `"grind_mode"` literal in `profile_controller.cpp`.
- Stored types and values are unchanged, so an upgrade keeps NVS. The one exception is the purge-amount key, renamed in b8b5e11 (`grinder_amount_g` to `grinder_amt_g`); the old 16-character key could never persist (NVS 15-character limit), so nothing is lost.

| Setting | Namespace | Key | Type | Default |
|---|---|---|---|---|
| ble_startup | `bluetooth` | `startup` | bool | true |
| logging_enabled | `logging` | `enabled` | bool | false |
| swipe_enabled | `swipe` | `enabled` | bool | false |
| auto_start | `autogrind` | `auto_start` | bool | false |
| auto_return | `autogrind` | `auto_return` | bool | false |
| brightness_normal | `brightness` | `normal` | float (percent / 100) | 1.0 |
| brightness_screensaver | `brightness` | `screensaver` | float | 0.35 |
| grind_mode (read only) | `grinder` | `grind_mode` | int | 0 (WEIGHT) |
| purge_mode | `grinder` | `grinder_mode` (0 Prime, 1 Purge) | int | 1 |
| purge_amount_g | `grinder` | `grinder_amt_g` | float 0.1..2.5 | 1.0 |
| freshness_hours | `grinder` | `freshness_hrs` | float | 8.0 |
| screen_dim_minutes | `screen` | `dim_min` | int (minutes, 0 = Never) | 5 |
| screen_off_minutes | `screen` | `off_min` | int (minutes, 0 = Never) | 60 |

The purge amount key is `grinder_amt_g` (shortened earlier to fit the 15-character NVS key limit; `tools/tests/test_nvs_key_length.py` checks it).

### Decisions

- **A3, no cache, no threading change.** The facade does not cache and does not move NVS I/O to another task. Reads still happen on user actions and dim/undim transitions on the calling task. `bluetooth/manager.cpp` and `grind_logging.cpp` read two of the keys from other tasks, so a cache would need a coherence design with no user-visible gain. The facade is the single choke point, so a later cache or write-behind is a one-file change.
- **A5, brightness namespace creation dropped.** The old `update_brightness_sliders()` opened the `brightness` namespace writable to create it on first use. The facade reads read-only, so opening the menu on a device that never saved a brightness no longer creates an empty `brightness` namespace. Keys, types and values are unchanged.
- **A6, quirks preserved and pinned by host tests.** (1) BLE startup default is true. (2) A stored brightness fraction becomes a slider percent with `(int)(f * 100)` then the minimum-percent clamp, while `get_*_brightness()` clamps the fraction at 0.15. (3) A stored freshness that is not one of the 9 steps shows the slider at index 5 (8 h) with the stored value in the label; the store changes only when the slider is released. (4) The purge-mode radio stores the selected index as is (including -1). (5) Purge amount and freshness sliders write NVS on RELEASED only; VALUE_CHANGED updates the label.

### File map as built

| File | Content |
|---|---|
| `src/ui/screens/menu_screen.h/.cpp` | class, `create`, `create_menu_ui` (main-item table), `show/hide`, one `is_page_current` helper |
| `src/ui/screens/menu_widgets.h/.cpp` | `namespace menu_ui` helpers: separators, menu items, toggle/slider rows, labels, `init_column_page`, `bind_event` |
| `src/ui/screens/menu_screen_{info,bluetooth,display,grind,board,scale,data,diagnostics,wifi}.cpp` | one page each: create and update code |
| `src/ui/screens/menu_screen_settings.cpp` | table-driven creation and refresh of setting toggles, sliders and radio groups |
| `src/ui/controllers/menu_controller.cpp` | `register_events`, `update`, calibrate/reset/purge/scale/autotune/back/stats/diagnostics handlers, factory reset |
| `src/ui/controllers/menu_controller_settings.cpp` | generic toggle/slider/radio handlers, grind-mode and board handlers, `get_normal/screensaver_brightness` |
| `src/ui/controllers/menu_controller_{wifi,motor_test}.cpp` | unchanged |
| `src/system/{settings_store.h,ui_settings.*,nvs_settings_store.*}` | the facade above |
| `src/system/menu_setting_models.*` | pure conversions and label texts (brightness, purge slider scale 10, the single freshness step table) |
| `src/system/menu_setting_table.*` | toggle, slider and radio tables (pointer-to-member of `UiSettings`, host-testable against a fake store) |
| `src/ui/menu_walk_debug.*` | bench walk harness (`DEBUG_MENU_WALK`) |
| `test_native/test_{ui_settings,menu_setting_models,menu_setting_table,menu_setting_sliders,menu_setting_radios}.cpp` | host tests, including a golden key/type/default table |

### Walk harness

- `DEBUG_MENU_WALK` exists only in the `waveshare-esp32s3-touch-amoled-164-menu-walk` env. About 8 s after boot an `lv_timer` opens every menu page, drives each setting widget through its real LVGL event (callback, handler, facade), checks NVS with a raw `Preferences` read and logs `[MENUWALK]` lines ending in `DONE fail=<n>`. It writes NVS and restores the original values: bench board only, never a grinder in use.
- Run: `pio run -e waveshare-esp32s3-touch-amoled-164-menu-walk -t upload`, capture the serial output for about 30 s, then `python3 menu_walk_normalize.py capture.log > normalized.txt` and `diff` it with the golden capture.
- The golden captures (`menu-walk-baseline.log` from the pre-refactor code, one `item23-walk-23.N.txt` per step) and `menu_walk_normalize.py` live OUTSIDE the repo in the chg006 change-request folder (`~/.claude/workspace/chgreq/smart-grind-by-weight/chg006/`). They are not versioned here.
- Not covered by the walk: the board picker.

### lv_menu stays; replacement deferred

Superseded: `lv_menu` was replaced by `MenuNav` in chg029-M1 ("Menu navigator (chg029-M1)"). Historic text: the split kept it and wrapped the page files in `LV_DEPRECATIONS_IGNORE_BEGIN/END`.

### Leftovers

- Slider width literal `220` is in `menu_widgets.cpp` (not in the theme).
- `grind_layout` (`GrindingScreen`) and the `grind_mode` write (`ProfileController`) are not in the facade; folding them in is a possible follow-up.
- A4 exceptions: `profile_controller.cpp` keeps its own `"grind_mode"` literal and `grind_controller.h` its `PREF_KEY_*` constants (the only edit under `src/controllers/` is the one-line key shortening in `grind_controller.h`, `PREF_KEY_GRINDER_AMOUNT_G` `grinder_amount_g` to `grinder_amt_g`, commit b8b5e11; `src/hardware/` was not edited). Key identity is guarded by `static_assert`, the golden host test and the pytest guard.
- The board picker page is not covered by the walk. Board override keys (`board_override`, `board_last`) stay in `board_detect.cpp`.

### Measured before / after

Before = baseline `f6c1347` (built and booted on the bench board for the comparison). Plan targets in brackets. Captures are kept outside the repo.

| Metric | Before | After |
|---|---|---|
| `wc -l` `menu_screen.cpp` | 1292 | 259 [<= 300] |
| `wc -l` `menu_screen.h` | 225 | 202 [<= 200, missed by 2] |
| `wc -l` `menu_screen_wifi.cpp` | 315 | 246 [<= 300] |
| `wc -l` `menu_controller.cpp` | 669 | 331 [<= 350] |
| `wc -l` `menu_controller.h` | 73 | 66 [<= 65, missed by 1] |
| `wc -l` largest new menu file (`menu_widgets.cpp`) | n/a | 203 [<= 200, missed by 3] |
| `wc -l` facade files (`ui_settings`, `menu_setting_models`, `menu_setting_table`, `nvs_settings_store`) | 0 | 562 [about 430; the row tables and slider hooks came to more] |
| Firmware size (main env, flash bytes) | 2417799 (76.9%) | 2416207 (76.8%) |
| Build warnings (main env) | 3 | 3 |
| Free internal heap after hardware init | 251632 B | 251368 B (-264 B) |
| Free internal heap after UI init | 245864 B | 245608 B (-256 B) |
| `[TASK_HEARTBEAT_UIRender]` on READY, cycles per 10 s | 453 | 453 |
| Menu `show()` duration | not logged | not logged (the walk has no timing line; boot captures show the "Showing menu" and "shown" lines 5 ms apart, with no baseline to pair) |
| Native host tests | 313 | 352 |

## Reference moved from CLAUDE.md

Reference material moved out of the always-loaded `CLAUDE.md` (B1). The binding rules stay there; this section is the detail behind the one-line pointers.

### WiFi command details

- `wifi-info` prints name, version, build, board, busy and confirm. It needs only the host (`--host`, `GRINDER_WIFI_HOST` or `~/.grinder-wifi.json`); `/api/info` is unauthenticated.
- `wifi-upload [firmware.bin]` needs host and token (`--token`, `GRINDER_WIFI_TOKEN` or the config file); Receive must be on and the update confirmed on the grinder screen.
- `wifi-set "<ssid>"` / `wifi-clear` provision or remove WiFi credentials over BLE; changing them later needs Menu -> WiFi open on the device.
- Usage for all four: `docs/DOC.md`, "WiFi Setup" and "Update from the computer".

### Key components

- **HardwareManager**: central hardware coordinator.
- **GrindController**: 17-phase state machine (`GrindPhase`) with predictive flow control, 10 pulse corrections, mechanical instability detection and time-mode additional pulses.
- **WeightSensor (HX711)**: multi-mode weight measurement (instant, smoothed, filtered), calibration flag, noise diagnostics.
- **DiagnosticsController**: system health (calibration status, sustained noise, mechanical instability), state persistence, hysteresis, priority-based warnings.
- **UIManager**: 7 screens with LVGL. Menu page: Tools (Scale view, Calibrate, Tune Pulses, Motor Test), then Settings (Bluetooth, WiFi, Display, Grind Settings), then Info (Diagnostics, System Info, Logs & Data, Lifetime Stats). Warning icon indicator; split-button layout for time-mode pulses. The WiFi page has the Receive/Confirm toggles.
- **WifiUpdateUIController**: the WiFi-update Accept dialog (confirm screen, READY/MENU only) and the progress screen. Never call LVGL from the HTTP task.
- **StateMachine**: central state coordination (READY -> GRINDING -> GRIND_COMPLETE).

### Grind phases

- Standard phases: IDLE, INITIALIZING, SETUP, TARING, TARE_CONFIRM, PRIME, PRIME_SETTLING, PREDICTIVE, PULSE_DECISION, PULSE_EXECUTE, PULSE_SETTLING, FINAL_SETTLING, TIME_GRINDING, COMPLETED, TIMEOUT.
- `TIME_ADDITIONAL_PULSE`: dedicated phase for post-completion additional grinding pulses in time mode.
- `PURGE_CONFIRM`: purge-mode pause so the user can discard grinds before the main grind. No logging during this phase.
- Timeout: `GRIND_TIMEOUT_SEC` (60 s) is the maximum from grind start (includes taring). The grind auto-stops and requires user acknowledgment.

### Grinder purge / prime

- Always runs before weight-mode grinding, to saturate the grinder for accurate latency detection.
- Prime mode keeps the coffee and continues immediately to PREDICTIVE.
- Purge mode (default) shows a confirmation popup and waits for the user to discard stale grinds, then continues.
- Amount: 0.1 g to `GRIND_PURGE_AMOUNT_MAX_G` (2.5 g; default 1.0 g).
- The popup's "Always keep" checkbox switches Purge to Prime in preferences. Settings radio labels: Keep = Prime, Remove = Purge.
- Preferences: `grinder_mode` (int: 0 Prime, 1 Purge, default 1), `grinder_amt_g` (float: 0.1-2.5, default 1.0).

### Time mode pulses

- Split-button completion screen (OK + PULSE), `TIME_ADDITIONAL_PULSE` phase, 100 ms duration.

### Grind settings (Menu -> Grind Settings)

- Mode selection: Weight/Time radio buttons.
- Swipe gestures toggle: vertical swipe mode switching, default disabled. Swipe works only when enabled.
- Automation: Start on Cup and Return on Removal toggles.
- Purging: Keep/Remove radio buttons and an Amount slider (0.1-2.5 g).
- Preferences: `swipe.enabled` (bool), `grind_mode` (0 Weight, 1 Time), plus the purge keys above.

### Colours

Values from `src/config/theme.h`: PRIMARY 0xFF3D00 (red, primary theme colour), ACCENT 0x00AAFF (blue, highlights), SUCCESS 0x00AA00 (green), WARNING 0xCC8800 (orange), ERROR 0xFF0000 (red), BACKGROUND 0x000000 (black), TEXT_PRIMARY 0xFFFFFF (white).

### Touch polling

- Touch polling uses the IDF I2C master driver with ACK checking disabled, so idle NACKs do not spam the log. Toggle `DEBUG_SUPPRESS_TOUCH_I2C_ERRORS` to 0 to see the raw driver output when troubleshooting.

## Tuning batch (chg004)

Steps 1-5 of chg004 (step 6 deferred). Goal: load cell reads that are safe across the Core 0 sampler and the Core 1 control and UI tasks, no per-frame cost from the screen timeout, tare and calibrate that fail visibly, and pulse completion that does not rest on the GPIO level alone.

### CircularBufferMath (steps 1-3)

- **Clock and membership:** the constructor takes a `ClockFn` (`millis()` on firmware, injected by host tests). Window membership is wrap-safe (`in_window()` uses the sample-age rule). Before, it was wrong while `now < window_ms` (first minutes after boot, and after a `millis()` rollover).
- **Bounded windows:** readers copy at most `CBM_MAX_WINDOW_SAMPLES` (64, `src/config/hardware.h`) of the newest samples into fixed stack arrays; `alloca` is gone. A window holding more uses the newest 64 and logs one `[CBM]` truncation line.
- **Window length:** the ring holds 1024 samples, about 100 s at 10 SPS. A window longer than that cannot be read from it; the screen timers therefore keep their own memory of the last weight change (see "Screen off (chg018)").
- **Single pass:** `get_min_max_raw()` takes min and max in one walk of the ring.
- **Locking:** one `portMUX` spinlock guards the ring, its indices and the display filter. Core 0 is the only sample writer (`add_sample()`); `clear_all_samples()` and `reset_display_filter()` also change state from the UI task. Readers copy at most 64 samples under the lock (or do a bounded walk in place, such as min/max) and sort or compute outside it. Critical sections never log, allocate or call other locked methods.
- **O(1) clear:** `clear_all_samples()` resets the indices and count and bumps `reset_epoch`. An `add_sample()` that raced with a reset does not re-seed the display filter from a value computed before it.
- **Display filter:** writer-owned. `add_sample()` advances it once per new sample (fast rise, slow fall, deadband), so a falling display value moves one step per sample: up to about 100 ms per step at 10 SPS. Readers only load it.
- **Empty buffer:** `WeightSensor::get_display_weight()` returns 0 while the buffer is empty (after a tare or calibrate, until the next sample), so the reset value is never shown as a weight.
- **Screen timeout:** `ScreenTimeoutController` re-evaluates weight activity at most once per `WEIGHT_ACTIVITY_CHECK_INTERVAL_MS` (1 s) and caches the result. Before, every frame ran two collect-and-scan passes (min and max, each copying into a stack array of up to 1024 entries, about 4 KB each, one after the other, about 4000 iterations). The cost was largest once the ring held 1024 samples (about 100 s after boot).
- **Stack cost** (estimated at step 2, not measured): about +270 B on the GrindControl task and about +450 B on the 4 KB WeightSampling task during tare. Step 3 added a 64-sample stack window to `add_sample()` on the WeightSampling task (about 512 B together with the sort array of `apply_outlier_rejection()`, on every sample). The stack high-water mark has not been measured.

### Tare and calibration (step 4)

- **Factor validation:** `calibration_compute_factor()` (`src/hardware/calibration_math.*`, host-tested) rejects a known weight that is not (finite and > 0), a raw delta from the tare offset below `HW_LOADCELL_CAL_MIN_ADC_VALUE` (1000, `SIGNAL_TOO_SMALL`), and a factor that is not finite or zero (`INVALID_FACTOR`). Either sign is accepted, so a reversed cell gives a negative factor. On any failure the old factor and the saved calibration stay unchanged.
- **Result and thread:** `WeightSensor::calibrate()` returns a `CalibrationResult`. It no longer calls `update_async()` from the UI task, which had made the UI task a second HX711 reader beside Core 0; it reads only the filter. A settle timeout is a failure (`SETTLE_TIMEOUT`), not a factor from an unsettled reading.
- **Notice:** a failed calibration leaves the calibration screen and hands its notice to `show_notice_after_dialog()`, a 50 ms one-shot LVGL timer. It shows the notice only if the UI state is MENU at that moment; otherwise the notice is silently dropped. Dialogs are never opened inside a confirm callback.
- **Tare timeout:** `tare()` cancels a request that times out with `doTare.exchange(false)`, so it cannot complete silently later. `doTare`, `tareTimes` and `tareStatus` are atomics; the counter is reset before the flag is set.
- **Known gap (fixed by chg022 A4, host-tested logic only, not run on hardware):** calibration now uses `UIOperations::execute_tare_checked()`; a failed or timed-out tare shows a "TARE FAILED" notice and stays on the empty step instead of advancing (`calibration_tare_result()`). `execute_tare()` itself still ignores the result for the menu and web panel.
- **Open question (chg004 plan):** the tare offset is `get_smoothed_raw(250)`, taken once 18 samples (`DATA_SET`) are counted. At 10 SPS a 250 ms window holds only about 2-3 samples, so most of the 18 are not used. Deliberately not changed; revisit after the user's hardware pass.

### Pulse completion (step 5)

- `Grinder::is_pulse_complete()` uses the RMT `on_trans_done` flag as the primary signal. The pin readback is only a fallback for a callback that never arrives: `rmt_pulse_complete(flag, pin_high)` is `flag || !pin_high`.
- The fallback has no seen-HIGH guard, so a LOW pin before the first HIGH would count as complete. This exposure is the same as the old pin-only check, which had no seen-HIGH guard either. The flag is set only when the transmission ends, so an early completion can only come from the pin fallback. The 13/13 bench run below saw no early completion. The only other residual window is a late callback from an earlier pulse, judged negligible in review.
- **Bench result** (V2, `...-rmt-selftest-v2`, build #491): 13/13 pulses, one callback each. Callback and pin readback agree within about 0.9-1 ms (1 ms poll), and the callback span is within 0.4 % of the requested time.

### Not hardware-verified

Steps 3 and 4 (lock contention and timing, tare and calibrate behaviour) need a load cell. Host tests cover `calibration_math` and the single-threaded paths of `CircularBufferMath`; the spinlock is a no-op on host. Also not hardware-verified:

- step 2 behaviour with real samples and its stack use (only a boot check on the bench board was done);
- the screen-dim throttle with a live cell;
- `is_pulse_complete()` inside a real grind. Pulse completion is bench-verified only through the `...-rmt-selftest-v2` env on a V2 board, not in a grind.

## Web panel (chg014)

A small panel on the local network (settings, profile targets, status, stop, tare, start, motor test) served by the grinder itself. No PC, no app, no cloud. The contract (routes, fields, error codes) is `docs/PORTAL-API.md`; the binding rules are in `CLAUDE.md` ("Web panel (chg014)"). This section is the reasoning, the architecture and what was and was not run.

> With the Web interface on, remote actions are possible from the local network, including starting the grinder. There is no login. The switch on the grinder's screen is the only gate.

### Decisions (user, 2026-11-01)

- **No token for the panel.** The update token is generated at WiFi setup, shown only there and never read back from the grinder, so a phone user cannot get it. The panel is gated by the Web interface switch alone. The token keeps protecting firmware push (`/api/update/*`). The browser guards (Host, Origin, `Content-Type`, `X-Grinder: 1`) stay: a legitimate client never notices them, and they stop cross-site requests and DNS rebinding.
- **Web interface switch**: the "Web" row under "Web interface" on Menu -> WiFi. Default off, greyed out until WiFi is set up, changed only on the touchscreen (`menu_controller_wifi.cpp`). NVS key `web_enabled` (`src/config/wifi.h`), kept in a RAM copy (`WiFiManager::web_enabled()`) so the HTTP task never reads NVS. Forget WiFi clears it, like Receive.
- **Own gate, independent of Receive.** `portal_route_enabled()` maps each route to its own switch. The server runs when WiFi is up and (web or push) (`portal_server_should_run()`), re-checked every 2 s (`UPDATE_GATE_CHECK_INTERVAL_MS`). The update routes keep checking `push_enabled()`. Server existence no longer implies Receive, so a missing check would open unattended firmware pushes. This was the highest regression risk and has native tests.
- **Remote start with a 3 s touch-to-cancel lead-in** (`PORTAL_LEAD_IN_MS`). The 202 is sent at once and the overlay names the profile. It makes a remote start visible on the grinder for three seconds before it moves; it is not a confirmation step, and nobody has to tap to start. Motor test has no lead-in: it is a 1 s pulse and the request is the confirmation.
- **Accepted risks, no further guards:** nobody at the grinder, time mode without sensor checks, a hand at the burrs. No cooldowns, no source-address check, no markers beyond the normal `[PORTAL]` log lines. The switch is the only cover.
- **64 KB page budget** (`PORTAL_PAGE_BUDGET_BYTES`). `tools/build-scripts/embed_portal.py` fails the build above it.
- **Device name** (`device_name`, default `grindbyweight`) so several grinders can share a LAN. Duplicate names remain the user's job.

### Architecture

Pure logic is host-tested (`test_native/test_portal_*.cpp`) and has no Arduino dependency:

- `network/portal_api.*`: flat JSON parser and encoder, the field table, clamping, error table.
- `network/portal_guard.*`: route gate, Host / Origin / `Content-Type` / custom-header checks, the command decision order, the motor test block mapping, the lead-in state.
- `network/portal_mailbox.*`: the hand-over state machine (one request in flight).
- `network/portal_command_gate.*`: thread wrapper (spinlock, clock, wait loop) around the mailbox. Holds the published snapshot and the stop counter.
- `network/portal_snapshot.*`, `network/portal_apply.*` (patch apply order), `network/portal_page_logic.*` (ETag).
- `network/portal_routes.*`: `esp_http_server` handlers, HTTP task only.
- `network/portal_stop.*`: the stop path.
- `ui/controllers/portal_ui_controller.*`: UI task side. Takes a patch or command, makes the decision, runs the same handlers as the touchscreen, runs the lead-in, publishes the snapshot.

**Flow.** The HTTP task files one request with `PortalCommandGate::submit_*`, waits up to `PORTAL_PICKUP_TIMEOUT_MS` (500 ms) for pickup and `PORTAL_RUN_TIMEOUT_MS` (2000 ms) for the answer, then replies. The UI task takes it in its tick, decides, acts and completes it. A second request while one is in flight gets `command_in_flight`. Reads copy a snapshot the UI task publishes every `PORTAL_STATUS_PUBLISH_MS` (250 ms). A snapshot older than `PORTAL_SNAPSHOT_STALE_MS` (5 s) answers 503 `ui_busy`. Stored settings are re-read every `PORTAL_VALUES_REFRESH_MS` (10 s) and after writes, because the touchscreen changes them without telling the page.

**Why a mailbox.** LVGL, the controllers, `UiSettings` and NVS are owned by the UI task and are not safe to call from another task. The HTTP task has a 6 KB stack, so the reply buffers live on the heap (`PORTAL_*_JSON_MAX`).

**Apply order and partial failure** (`portal_apply.cpp`). The body is validated completely first (all or nothing). Fields are then written in ascending table index, and the device name last. Writing stops at the first store failure: earlier fields stay applied, the failing field and later ones are not touched, and the reply is `store_failed`. A profile target or grind mode that failed to store is rolled back in RAM too, so the screen and the next start agree with what is saved. The device name goes last because it is the disruptive change (the page must reopen at the new address), so it only happens once everything else is stored.

**Device rename.** `WiFiManager::set_device_name()` runs on the UI task: it writes NVS `wifi/name` and sets `mdns_restart_requested`. `tick()` then calls `stop_mdns()` and `start_mdns()` only, so WiFi stays up and the IP does not change. Both reset `http_service_registered`, so `_http._tcp` is advertised again under the new name. The API limits the name to 24 characters, although the WiFi code accepts 63.

**Stop path, not through the mailbox.** The UI task can be blocked for seconds (a tare, a blocking screen), so `stop` must not wait for it. `portal_stop_now()` runs on the HTTP task and does three things, in this order:

1. `GrindController::request_stop()` sets an atomic flag. The grind control task (Core 0) consumes it at the top of its 20 ms cycle and runs the same `stop_grind()` as the STOP button, so the control loop cannot restart the motor. A request made while no grind runs is discarded in that cycle.
2. `Grinder::stop()` cuts the motor output at once. It is mutex-serialised and carries on without the lock if it is busy, like the deadman. This also ends a Motor Test pulse and an autotune pulse.
3. `portal_command_gate.request_stop()` bumps a counter. The UI task sees it on its next tick and cancels an autotune it drives, like the CANCEL button.

The flag goes first so that a control cycle running between the lines cannot find the motor stopped and restart it. A stop is never refused: not by `command_in_flight`, `busy`, a lock-out or a fault.

**Tare, start and motor test** go through the mailbox and the same decision function as the touchscreen (`portal_command_decide()`, decided on the UI task):

- *Tare* calls the Scale page's `UIOperations::execute_tare()`. The 200 means the tare was started; the UI task is then blocked for it, so the next request gets `ui_busy` after about 500 ms.
- *Start* is decided, then the lead-in begins (`PortalUIController::begin_remote_start()`): an overlay "Remote start: <NAME> in N s, touch to cancel", and `hold_awake_remote_start()` keeps the screen awake. `run_lead_in()` runs on every UI tick. A touch since the start, a STOP or a web stop cancels it. If something else took the grinder over (auto start, an update, a load cell fault, another screen), the start is dropped and logged. When the time runs out it decides again on the current state and starts through `GrindingController::start_profile_grind()`, the START button's path, with the requested profile's stored target and the current grind mode. The lead-in is a UI-task state, not an HTTP-task timer, so it uses the same clock and screen as a touch. It counts as in flight.
- *Motor test* calls `MenuUIController::begin_motor_test()`, the same function as the RUN tap. It re-checks `motor_pulse_block()` right before the pulse, runs the 1 s pulse with the overlay and STOP, and polls every 100 ms. `finish_motor_test()` records the statistics and shows the result only if the menu is the current screen. Every run deletes its poll timer, so repeated runs do not leak.

### Page, sources and dev server (`tools/portal/`, `web/portal/`)

- The page has five sources in `web/portal/` (`page.src.html`, `portal.css`, `portal-client.js`, `portal-view.js`, `portal-app.js`; the chg014 page was only the first and the third). `tools/portal/build_page.py` inlines the four parts at their markers into `web/portal/index.html`, which is generated and committed; a pytest fails when it is stale (`build_page.py --check` reports it). `.gitattributes` sets `web/portal/* text eol=lf` so the generated file is byte-identical on every OS. The redesign is described in "Web panel UI (chg016)" below.
- The page is schema-driven. It has a request queue (STOP cancels queued commands), refusals in plain words, "Copy as curl", and no token and no storage. Values are written with `textContent` only.
- `tools/portal/portal_model.py` is the contract as pure Python, tested against the same vectors as the firmware (`tools/tests/portal_api_vectors.json`).
- `tools/portal/dev_server.py` is a standard-library server that simulates the grinder behind the same guards and decision order. It listens on 127.0.0.1 by default. The `localhost` name is refused, as the grinder refuses DNS names. Timing is approximate (3 g/s, 3 s complete screen, 1.5 s motor test against the firmware's 1.0 s). `/dev/state` changes simulated state; it is not part of the contract.
- Not simulated: gzip (the page is sent plain), real timing, faults, the mDNS rename (only the reply), the touch cancel of the lead-in.

**chg016 step 5 (dev server).** The simulator now has switches for the states the page must show: `drop_start` / `--drop-start` (a remote start is decided again on every look during its lead-in, as the firmware does every frame, and is dropped at once if the screen, an update or a start block says no; `drop_start` drops it when the lead-in ends), `update_held` reported as `update_in_progress` in the status blocks (after a disabled motor or a latched fault, the firmware's order), `ui_busy` (settings 503), `store_failed` (500, nothing stored), `in_flight`, `latency_ms` (slow replies, `/dev/state` never delayed) and a `weight` hold. `tools/portal/README.md` documents every flag and key in one table and reproduces each page state; a pytest fails when one is missing from it.

**chg016 steps 8 and 9 (lifetime statistics, Insights tab).** `GET /api/stats` (read-only, `PortalRoute::API_READ`, contract in `docs/PORTAL-API.md` section 7) returns the 13 counters of `StatisticsManager`. The UI task copies them into their own gate slot (`publish_stats` / `read_stats`, own spinlock) every `PORTAL_STATS_REFRESH_MS` (5 s) and on a screen state change, only while the Web interface is on; the slot has its own age limit `PORTAL_STATS_STALE_MS` (15 s) because it is republished far less often than the status. The statistics getters take the statistics mutex, so they run on the UI task only; the HTTP-task files do not mention `statistics_manager` (a pytest checks). The encoder is `portal_encode_stats` in `portal_api.*` (it shares the number writer with the other encoders; not a separate module): the three fractional members are bounded (not finite or negative gives 0.0, above 1e9 gives 1e9). The reply buffer is 512 bytes (longest reply 334). Page: the Insights tab stays hidden until the first reply with data and goes away again on a 404, so an older firmware shows no empty tab; statistics are fetched as a poll task between status requests (one request at a time, never while a command is on the wire), when the tab is shown, after a grind ended (now and once more 6 s later) and every 30 s while the tab is shown. Dev server: `/api/stats` evolves with simulated grinds, `--no-insights` / `insights` gives the 404, `stats` and `stats_reset` set unusual numbers or zero. Not verified on hardware: the route on the grinder, the heap and stack cost of the handler (the stack log line prints once after the first request).

### Verified and not verified

Status from the chg014 log. Bench runs were on COM15 with the `...-wifi-dev` env, a scratch serial hook and a mock load cell. Neither the hook nor the mock is in the repository.

**Verified**

- Host: native tests (contract, guard, mailbox, apply, snapshot, page logic), pytest (contract, dev server, embed), node client tests, ruff.
- Bench, page and HTTP: the page with gzip, ETag and 304; CSP and security headers; Host and Origin refusals; `web_interface_off` 403 with the Web switch off; `/api/info` open. Heap 76 KB at server start with BLE on.
- Bench, settings: about 55 PATCH checks (clamping, refusals, `device_name` rules, all-or-nothing bodies). The rename was applied and the `.local` A record resolved from a PC. HTTP stack free at least 2616 B after PATCH.
- Bench, stop: accepted when idle, under PATCH load and while the UI was blocked (replies in 74-277 ms). A stop during a real time-mode grind reached IDLE in about 140 ms. A stop during the lead-in cancelled it with no motor output. A stop at about 0.3 s ended a motor test at 576 ms, reported as ended early in the log (the statistics file was not inspected).
- Bench, tare: 200, 409 `busy` and 409 `not_ready`. HTTP stack free 3124 B after stop.
- Bench, start: 202 with `lead_in_ms` 3000; the requested profile's target was used; 409 `command_in_flight` during the lead-in; a start block during the lead-in dropped the start. HTTP stack free 3008 B.
- Bench, motor test: a real RMT pulse on GPIO16 lasting exactly 1000 ms. Twelve back-to-back runs with flat heap and LVGL timer count. Refusals `busy`, `not_ready`, `update_in_progress` and `motor_fault` produced no pulse.
- Bench, bad bodies: the refusal cases were checked with their documented codes (25+ on the stop/tare step, 17+ on the start step).

**NOT verified**

- The real touch cancel of the lead-in, the overlay STOP button, the overlay look and text, and the screen wake during the lead-in.
- `MOTOR_FAULT` from a real deadman trip, a real `UpdateGuard` lock-out, and `motor_disabled` on hardware.
- A real HX711 and motor under a remote start (only the mock load cell was used). Autotune cancel through a web stop.
- The page in a real browser against the device (only the dev server and the served bytes were checked).
- An mDNS fetch by name from a PC (`http://grindbyweight.local` in a browser), and the `_http._tcp` record after a rename.
- `receive_off` 403 before auth on the update routes; both switches off.
- The on-screen effect of web writes: `not_ready`, `busy`, `update_in_progress` and `ui_busy` as shown on screen, `store_failed` on screen, the Web toggle's text and greying on the WiFi page.
- Motor test statistics file contents. Update-in-progress at the end of the lead-in, and the refusal notice at the end of the lead-in.
- Parallel requests above two connections are dropped (`UPDATE_HTTP_MAX_OPEN_SOCKETS` 2). This is expected, not a bug.

### Known gaps (not fixed in chg014)

1. **Missing touch driver (note, fixed):** `run_lead_in()` cancels the remote start when there is no touch driver pointer (a disabled driver already reports a fresh touch and cancels), logging `remote start cancelled: no touch driver`. Defensive only: the pointer is null only if the display itself is null, so this case cannot occur on current hardware; host-reviewed only.
2. **Start on Cup under the MOTOR RUNNING overlay (fixed):** `UIManager::update_auto_actions()` now skips auto-start while `MenuUIController::is_motor_test_active()` (the motor test poll timer is non-null) via the pure `auto_start_allowed()`. Host-tested as the pure rule and pinned in `tools/tests/test_auto_start_motor_gate.py` as source text; the behaviour on a grinder is not hardware-verified. A cup placed during the 1 s test may start a grind right after it ends.
3. **`finish_motor_test()` on a poll-timer creation failure books statistics** and shows the result notice.
4. **`START_FAILED` maps to 409 `busy`.** A motor pulse that could not start is answered as busy.
5. **`nvs_open` NOT_FOUND log noise.** With the Web switch on and a board that never saved a setting, the settings read logs NOT_FOUND about every 10 s. A quiet read would remove it.

## Web panel UI (chg016)

The chg014 reference page was replaced by a designed, mobile-first page, and three read-only API features were added (warnings in the status, lifetime statistics, a persistent recent-grinds history). Contract: `docs/PORTAL-API.md`; rules: `CLAUDE.md` "Web panel". The plan and its per-step log live outside the repo (`chgreq/smart-grind-by-weight/chg016`). Not done by design: a styled "web interface is off" page (stays JSON), live grind progress, any write besides what chg014 had.

### What was built, per step

- **Steps 1 to 5 (page).** Sources split into five files; `build_page.py` fails on a missing or duplicated marker and on `</script` / `</style` inside a part. Layout by `min-width` queries: phone (bottom tab bar, a fixed STOP dock above it, a status strip under the header), tablet from 600 px (tabs on top, STOP in the header), desktop from 900 px (two panes: live controls on the left, Settings and Insights on the right). STOP is first after the skip link, never disabled, never behind a confirmation, solid while busy. Colour tokens per scheme in `portal.css`; `tools/tests/test_portal_css.py` computes WCAG contrast (text 4.5:1, components 3:1, every surface, both schemes) and the focus rings on filled controls. Every disabled control carries visible reason text derived in one function (`deriveControls`). The settings form is generated from `GET /api/schema` (groups from key tables, unknown keys fall into "Other"). The dev server gained switches for each page state (`tools/portal/README.md` has one table row per flag and key, and one reproduction per page state; a pytest fails when one is missing).
- **Step 6 and 7 (warnings).** `warnings` in `GET /api/status` (nine fixed codes in priority order, from `DiagnosticsController::active_mask()`); the page shows a "Grinder warnings" card with what to do and an error banner for `motor_fault` / `motor_disabled`. The status buffer moved to a heap `ReplyBuffer` (`PORTAL_STATUS_JSON_MAX` 640).
- **Steps 8 and 9 (statistics).** `GET /api/stats` and the Insights tiles; see the chg016 steps 8 and 9 paragraph above.
- **Steps 10 and 11 (history store).** See "Persistent history (chg016)".
- **Step 12 (history route and list).** `GET /api/history` (`portal_handle_history`, `PortalRoute::API_READ`, 12 of 16 handler slots): copies the history slot (own spinlock, `PORTAL_HISTORY_STALE_MS` 15 s), answers 503 `ui_busy` when the slot is stale, was never published, the boot load has not finished (`loaded` false) or the reply buffer (`PORTAL_HISTORY_JSON_MAX` 2560) cannot be allocated, and encodes with `portal_encode_history` in `portal_api.cpp` (shared number writer; worst case with ten maximal entries is 2006 bytes; `age_s` from the uptime second (`esp_timer_get_time() / 1000000`, 64-bit source, no wrap for 136 years) minus `ended_s`, never negative, `null` after a restart; weights bounded; no free text from the device). The page shows the list in the Insights tab: newest first, relative age ("just now", "2 min ago", "1 h 05 min ago", "before the last restart", the age keeps growing between requests), result badge with icon and word (complete, max pulses, overshoot, timeout), final weight against the target, the error as `final - target` with sign and words ("+0.1 g over", "on target" under 0.05 g), and a bar chart of the errors built from `div` heights (no script-made SVG: the page may not contain a namespace URL). The card says "History is not being saved" when `persistent` is false, has an empty state, and disappears alone (the tiles stay) on an older firmware (404). The list is fetched only while the Insights tab is shown, in turn with the status requests, with the statistics' rules (one request at a time, never during a command, after a grind, every 30 s).
- **Gzip size of the page:** 10.4 KB (step 1), 17.7, 28.0, 29.3 (step 4), 31.7 (step 7), 36.9 (steps 8, 9), 39.3 KB (step 12). The test limit went 32 KB, 40 KB (step 7); it stays at 40 KB (`test_page_fits_the_embed_budget`) with 0.7 KB of headroom, so the next UI addition has to trim the sources or raise it with a reason. The hard budget is 64 KB (`PORTAL_PAGE_BUDGET_BYTES`).

### Polling and the 2-socket reasoning

The HTTP server serves two connections (`UPDATE_HTTP_MAX_OPEN_SOCKETS 2`) and every reply carries `Connection: close`. The page therefore makes one request at a time (status every 1 s idle, 500 ms while busy or in a lead-in, 5 s while the web interface is off, backoff 1.5, 3, 6, 10 s after errors, nothing while the tab is hidden); settings, schema, info, statistics and history are fetched in turns between status requests. STOP is exempt from the request queue so it is never delayed: a third connection can be open for one round trip while a command is in flight, and the firmware may drop it. The lead-in is not visible in `/api/status` (contract section 6), so the page counts it itself and watches for a grind afterwards.

### Verified and not verified

**Verified on the host**: native tests for every encoder (shared vectors, truncation at every byte, worst-case size), pytest contract and dev-server tests (including a document-versus-code guard for every route and member), node tests for the view modules (ages, rounding, badges, empty, malformed, large, negative and NaN values), the contrast test, a gzip size test, and headless Chrome sweeps against the dev server (no horizontal scroll at 320 to 1280 px in both schemes, controls at least 44 px, names and roles) at the steps that changed layout; the Insights list was checked at 375 and 1280 px, light and dark, with an empty, a 3-entry, a 10-entry, a not-saved and a restarted list.

**NOT verified on hardware or in other browsers** (carried to chg016 step 14, bench on COM15):

- The page served by the grinder in a real phone browser (touch, iOS safe areas, screen readers, Safari and Firefox): only desktop Chrome against the simulator was used. The embedded page's gzip, ETag and the 64 KB budget were last measured in chg014.
- The routes on the grinder: `GET /api/status` with an active warning, `/api/stats`, `/api/history` (handler stack and heap cost, reply buffer allocation, the 503 before the boot load).
- **HTTP task stack, to re-measure at the bench.** chg014 measured 2616 to 3124 bytes free after the first PATCH, stop and start. The new handlers each log "HTTP task stack N bytes free after the first GET ..." once. The Auditor's stack analysis expects the PATCH handler to sit lowest (about 740 bytes of locals: body[512], PortalPatch, PortalMailboxResult), because `/api/history` keeps only a `PortalHistory` of about 330 bytes on the stack and the encoder runs on the heap buffer. If any handler prints less than about 2 KB free, move its copy into the `ReplyBuffer`.
- The history file on the board: LittleFS `"a"` / `"w"` behaviour, a power cut during a write, 17 or more grinds (rotation), the factory reset deleting the files, "Purge logs" keeping them, one flash write per grind (see "Persistent history (chg016)", "Not verified on hardware").
- The grinder's behaviour when the Web interface is switched on while a grind runs (publication of the new slots), and the statistics mutex held by the file-IO task while the UI task reads it.

### Known gaps

1. **Torn tail of the history.** After a power cut at the wrong moment the list can lose grinds that were only in the older of the two files; the newest records in the active file are always kept. Fixing it needs a commit marker in the file header. Documented under "Write rules and the crash-safety argument".
2. A filesystem that is unavailable at boot is not retried until the next boot (`persistent` stays false).
3. Time-mode grinds have no error: the list shows the final weight against the time target and the chart leaves their column empty.
4. **STOP under connection load (bench 2026-11-04, accepted).** With two or more half-open connections (a partial request) web STOP is not served for 24 s or more, and under 8 parallel request loops it got through 24 of 36 times (resets; a retry passes). The server has two sockets (`UPDATE_HTTP_MAX_OPEN_SOCKETS`), so STOP is not guaranteed while they are held. Judged unlikely in real use; the touchscreen STOP is unaffected.
5. **Board UNKNOWN once after a flash (bench 2026-11-04, accepted).** The first boot after an esptool flash with NVS erased read `UNKNOWN` (GPIO45 high, GPIO18 high, TE=-1); four later boots probed V2. It fails safe (motor off, on-screen picker) and a reboot clears it.
4. The list is not paged (the newest 10 only) and has no dates, because the grinder has no wall clock.
5. The page is English only and keeps no preference (no `localStorage`): the theme follows the system.
6. (Fixed by chg017, see "Filesystem health check (chg017)".) The flash wear of `FileIOTask::validate_filesystem_access()` (a write and delete every 30 s) is gone; the history adds about 40 erases a day.

## Web panel redesign (chg021)

A visual and structural redesign of the page (steps V0 to V9, branch `feat/chg021-web-redesign`). Page only: no firmware, API or contract change, no new behaviour. Polling, the request queue, the lead-in, STOP semantics and the form logic are untouched and stay in `portal-view.js` / `portal-client.js`; `portal-app.js` only gained class, ring and write-on-change wiring.

**Look and licence.** The visual language (sidebar plus cards on a tinted page, rounded geometry, a round primary action, a pill segmented control, soft alerts, light/dark pairs) is inspired by GaggiMate's panel. Nothing is copied from it: no code, class lists, theme file, SVG paths, wording or images. GaggiMate is CC BY-NC-SA 4.0, which cannot be combined with this project's GPL for copied material; the CSS, the 24 px stroke icons (one inline `<symbol>` sprite, no icon font, no `xmlns`) and the palette are our own, with every colour pair checked by `test_portal_css.py`. This is a practical reading, not legal advice; reproducing their logo or assets would need the maintainers' permission first.

**Build-time strip (V0).** `build_page.py` strips the inlined parts: JS loses only lines that start with `//`, leading blanks and empty lines (a multi-line template literal is refused); CSS loses `/* */` blocks outside quoted strings (never `/*@@` markers). Trailing comments, regexes and strings are never touched. The page went from 40.6 KB to 30.4 KB gzip; `test_page_fits_the_embed_budget` is now 48 KB (room for the redesign; the hard 64 KB budget is unchanged). Tests compile each inlined script with `node --check` and re-run the node tests on the stripped parts in a scratch tree; the source-text test "page source wires the stale-reply guard" is skipped there because its regex needs the sources' indentation. `portal-client.test.js` compares the stripped client text with `index.html`.

**Tokens (V1).** The old token names are kept (the contrast test depends on them) and a few were added: four `--tint-*` surfaces for soft alerts and badges (the contrast test treats them as surfaces), shape tokens (`--r-card` 16 px, `--r-row` 12 px, pill), a light-only shadow (dark uses a hairline edge). Light and dark follow the system setting only; there is no manual toggle because the page must not use `localStorage` (a test enforces it). `backdrop-filter` and `color-mix` always have a solid fallback and are never used for text colours.

**Shell and navigation (V3).** Four sections at every width (Grind, Settings, Insights, Device); the status bar is the sticky header. Deviation from plan 3.1, accepted: the Device section is always shown (About card with name, address and firmware the page already has) instead of staying hidden until its data exists. At 1024 px and up STOP sits in the sidebar at fixed offsets under the one-line brand; it is a child of the sticky header (a stacking context, z-index 10), so the sidebar must keep a lower z-index (9) or it covers STOP (guarded in `test_portal_css.py`). Status bar: two one-line rows below 900 px (name and chip, then state and weight; from 600 px STOP is a third column over both rows), one row from 900 px. Only the state word gives way (ellipsis, full text in its `title` and in the Grind section), so the bar height is constant (87 px, 68 px in one row) and `scroll-padding-top` follows it; STOP never shrinks (guarded in `test_portal_css.py`). The dot and texts are grey (`is-stale`, decided in `readoutView`) whenever the values are not live: no status yet, connection lost, or Web interface off. In the sidebar only the nav scrolls, in its own box below STOP, so a short window cannot slide a row under STOP.

**Grind section (V4).** Top to bottom: connection note, banner and warnings as soft alert blocks, hero (state pill with dot, weight, phase, lead-in block with a countdown ring driven by `--ring` from `leadInView().fraction`), profiles with a round Start button, Tools. Phones show the profiles as compact rows, 600 to 1023 px as three cards, 1024 px and up in a right column beside the hero and Tools. The status bar shows short state words (`STATE_SHORT`, at most 18 characters, so they fit at 320 px); the full words are in the hero. The dot tone is decided in `readoutView` (`tone`): ready (green), busy (blue), neutral (grey: any other screen, or the main screen while a start would be refused), stale (hollow ring). Deviation from the plan's acceptance line, accepted: the Start reason is shown once under the Profiles heading for the three buttons (it is the same `controls.start` reason by construction); each button keeps its own screen-reader copy via `aria-describedby` (`reason-start-N`).

**Settings (V5).** One card per group with a round icon, round steppers (inline beside the label from 600 px), a pill segmented control, switches, and a sticky save bar. `portal-app.js` writes the DOM only on change (`setText`, `setClass`, `setHidden`, `setDisabled`), so an idle poll causes no mutation (checked in a browser: only the Insights "Updated" text changes).

**Insights (V6).** Seven tiles, the split by final weight as a bar, and recent grinds as rows with a result badge (icon plus word, never colour alone) and an error chart built from divs. The chart caption sits outside the `aria-hidden` bars so screen readers hear it; the rows are the detailed alternative. Few bars spread over the panel (`space-evenly`, bar width capped at 40 px, 56 px from 600 px). Tile labels reserve two lines below 1024 px so the values of a row line up when one label wraps; values use `text-wrap: balance` so "15 d 21 h" does not leave a lone "h" (browsers without it just wrap normally). Only the history list has a loading skeleton: the Insights tab is hidden until the first statistics reply, so a tiles skeleton could never be seen and was removed in V9.

**Motion (V7).** Every animation, transition and `@keyframes` sits in the one `@media (prefers-reduced-motion: no-preference)` block (enforced by `test_portal_css.py`). With reduced motion nothing moves; the STOP "sending" cue is then a static inset ring outside that block. Nothing animates text that changes with a poll (weight, state words, "Updated N s ago"). The page counts STOP requests on the wire, so the ring stays until the last one is answered.

**States (V8).** Offline, Web interface off, empty and error states keep their wording (pinned by `test_portal_wording.py`, quoted by the README states table). The lead-in is announced once in a screen-reader-only status line (`#leadin-live`, written when the start is accepted, emptied when the lead-in ends or is dropped); the countdown block itself is not a live region and never reaches the status line. A "did not answer" (`ui_busy`) refusal leaves the alert line when the user edits or saves again.

**Sweep (V9).** 320, 360, 768, 1024, 1280 and 1440 px, light and dark, for Grind (ready, grinding), Settings (idle, with a change), Insights (10 and 3 entries), Device, offline and Web interface off: 108 shots, each looked at, plus an automatic check per shot (no horizontal scroll, STOP reachable and enabled). Defects fixed: unequal tile values in a row, a lone unit on its own line, the Device card heading without the icon and size of the other cards, bars that did not use the panel width. Tools: headless Chrome with device-metrics emulation over the DevTools protocol (Edge headless cannot go below about 500 px, which is why `snap.py` alone is not enough). A side finding: the `_rule_declarations` helper in `test_portal_css.py` matched only every other rule (its regex consumed the closing brace the next match needed), so removing one rule moved `.stop.is-sending` out of reach; it now uses a lookbehind.

**Device About card and Last grind card (G1, G2; page only, existing API).** *About:* `aboutView(info, status, {address, online})` in `portal-view.js` turns the whole `/api/info` reply (kept in `portal-app.js`) plus `status.uptime_s` into rows Name, Address, Firmware, Build, Board, Uptime and "Confirm on the grinder: On/Off" with a one-sentence note. Every member is checked: missing, null or the wrong type hides its row (never "undefined"); the header name and sidebar line use the same checks (`deviceName`, `buildLine`). The uptime is hidden while the connection is not online (a frozen number would mislead) and the card is drawn only while the Device section is shown (the uptime changes every second). The dev server already returned `board` and `confirm`. *Last grind:* a "track" in the view module records the `weight_g` of every status while `ui_state` is `grinding` (not during `prime`, `prime_settling`, `purge_confirm`; at most 120 samples, the oldest drop out; reset when the next grind starts) and draws it as an HTML-embedded `<svg><polyline>` (`sparklinePoints`, x follows time so a gap is one straight stretch, y from 0 g or the lowest negative reading to the higher of reading and target, at least a 1 g scale). The curve is `aria-hidden`; the caption under it ("Weight from A to B in T. Target ...") is its text alternative. The target line shows only when this page started the grind (its own lead-in names the profile) and the mode was weight, or from the recorded entry. After the grind ends one `/api/history` look is wanted: `historyDue` now also returns true outside the Insights tab, but only while `lastGrindWaiting` and only for the look `statsOnStatus` asked for (immediately, plus the existing 6 s follow-up) or a retry after a failure; no probe, no periodic refresh, still one request at a time through `nextPollTask`. The result is decided once and then sticky (`grindTrackResolve`): the newest entry counts as this grind only if its `age_s` is no larger than the time since the last status that showed the grind (plus 2 s) and, when the page knew the newest entry before, its `id` differs. A look less than 2 s after the end that shows an older entry settles nothing (the grinder publishes within about 250 ms, but a look can still beat it); a later look shows "Not recorded" (neutral badge, "probably stopped") because stopped grinds are not in the history. A 404 route shows the curve alone; 30 s without a usable look says so. `parseHistory` gained `id`. **NOT verified:** on a real grinder, the race between the end of a grind and the history publish (only the simulator, which records instantly); a grind started on the touchscreen has no target line and, if the page never read the history, the age rule alone decides "recorded" (a stopped grind within 2 s of the previous grind's end could be mistaken for it); a long gap in the samples (tab hidden) is drawn as a straight line; the curve starts at the first status the page saw (about 0.5 s into the grind), not at 0 s.

**Diagnostics route wiring (G3b; firmware, read-only).** `GET /api/diagnostics` (`portal_handle_diagnostics`, `PortalRoute::API_READ`, handler slot 13 of 16, heap `ReplyBuffer` of `PORTAL_DIAGNOSTICS_JSON_MAX`, stack note logged once) copies a fourth snapshot slot of `PortalCommandGate` (`publish_diagnostics` / `read_diagnostics`, own spinlock and age limit `PORTAL_DIAGNOSTICS_STALE_MS` 15 s, cleared by `attach_ui(false)`; a plain struct copy under the lock, the board words are string literals). `PortalUIController::gather_diagnostics()` fills it on the UI task every `PORTAL_DIAGNOSTICS_REFRESH_MS` (2 s) and at once when the Web interface goes on, only while it is on. Sources, all the getters the touchscreen pages read: `is_calibrated()`, `get_calibration_factor()`, `get_standard_deviation_g(GRIND_SCALE_PRECISION_SETTLING_TIME_MS)` (the page's 500 ms window), `noise_level_diagnostic()` (the page's verdict; stateful, shared with the Diagnostics controller), `get_detected_sample_rate_sps()`, `GrindController::get_motor_response_latency()`, `wifi_manager.rssi()` only while connected (a 0 reading is also "unknown"), the Bluetooth page's own mode tests for the six `ble` words, `board().name()` / `source_name()` and `push_enabled()`. Since chg027 also `ble_rssi_dbm` and `ble_tx_dbm` from the Bluetooth manager's atomics (`link_rssi_dbm()`, `tx_power_dbm()`, copied on the UI task; 13 members in all). No write path, `stop` or other gate changed. **NOT verified on hardware** (host tests and a compile only). Bench check: the `[PORTAL] HTTP task stack N bytes free after the first GET /api/diagnostics` line (compare with the sibling routes); `200` with values that equal the Diagnostics, WiFi and Bluetooth pages (and `wifi_rssi_dbm: null` with WiFi off); `503 ui_busy` while the UI task is stalled (for example during a blocking screen operation, after 15 s) and after the Web interface is turned off and on again until the first publish; the noise verdict flipping like the Diagnostics page; no change in grind behaviour or timing with the Web interface on and the page open.

**Health card (G3c; page only, uses the G3b route).** `diagnosticsView(d, conn, nowMs)` and `diagnosticsRows` in `portal-view.js` turn `GET /api/diagnostics` into rows (Load cell, Noise, Sample rate, Motor latency, WiFi signal, Bluetooth, and since chg027 Bluetooth signal and Bluetooth TX power, then Receive updates, Board detection) on a card under About on the Device section; `portal-app.js` rebuilds the rows only when their content changes (`healthKey`) and draws the card only while the section is shown. The state is the statistics' shape (`newStats`, `statsShown`, `fetched`, `statsFailed` are reused). Polling (`diagnosticsDue`, `nextPollTask` after statistics and history): only while the Device section is shown, never with the tab hidden, offline, without a status or during a command, one request per turn; first look when the section opens, then every 5 s (`DIAG_PERIOD_MS`; the grinder republishes every 2 s), retry 5 s after a failure (`DIAG_RETRY_MS`). `pollDelay` is untouched, but the Health card takes one turn of the single poll loop about every 5 s, so while Device is shown the status gap is about 2 s instead of 1 s once per diagnostics turn (about 48 instead of 60 status requests per minute); other sections are unaffected. This is the same cost as the statistics card on Insights; a failing health request keeps the connection and asks for status next (`pollFailed`). A 404 (`not_supported`) hides the card for good; 503 `ui_busy` before data says "The grinder screen is busy" (a sentence of its own: the shared `ui_busy` text talks about reloading the settings), after data it keeps the rows with an age note. Every member is checked: missing, null, wrong type or out of range hides its row (the signal's `null` is "not connected"; 0 dBm and anything outside -127 to -1 also hide it; numbers beyond 1e12, negative noise, rate or latency are not readings), so "undefined", "NaN" and "null" never show. **WiFi signal words** are the touchscreen's own (`wifi_rssi_quality`, pinned by a test against `wifi_status_text.cpp`): Excellent from -55 dBm, Good from -67, Fair from -75, Weak below; Excellent and Good and Weak get a badge (icon plus word), Fair is plain text. Other choices: a level row (Calibrated, Not calibrated, OK, Too high, the signal) is a badge like the Insights result badges, never colour alone; 0 ms motor latency is shown as "0 ms" (the contract gives 0 no special meaning); the calibration factor is a muted line under "Calibrated" and only when it is not 0 (0.0 is "unknown"); an unknown `ble` or `board_source` word is shown as received, cut to 40 characters; the board name is not repeated (About has it); the "Receive updates" row says On or Off like the touchscreen toggle. **NOT verified:** values from a real grinder (the G3b bench check above covers the firmware side), the card against a real phone browser, and whether the "motor stays off until the board is detected or chosen" note is right for `default` (taken from the rule that only PROBE and USER enable the motor).

**Size.** Gzip of the page: 40.6 KB before the redesign, 30.4 KB after V0 (strip), 30.9 (V1, V2), 31.5 (V3), 32.8 (V4), 33.9 (V8), 34.8 KB after V9, 39.2 KB after G1 and G2, 41.6 KB after G3c. The test cap (`test_page_fits_the_embed_budget`) is 48 KB, the plan's target for the V steps was 46 KB, the hard budget is 64 KB (`PORTAL_PAGE_BUDGET_BYTES`).

**NOT verified.** Everything above was checked in desktop Chrome against the dev-server simulator (emulated widths, light and dark, stills). Not seen: the page served by a real grinder in a real phone browser (touch targets under a thumb, iOS safe areas and the home bar, screen readers, Safari and Firefox, `color-mix` and `text-wrap` fallbacks), motion in real time (only still frames and `getAnimations()` were checked), and a sustained reconnecting pulse. Known, accepted: on Settings the bottom padding for the save bar is reserved even when the bar is hidden (no layout jump when it appears); at 320 px the Web-off chip can cut a long device name with an ellipsis.

## Persistent history (chg016)

Recent grinds survive a reboot or power cut. Steps 10 and 11 of chg016: the pure core and the firmware wiring; step 12 added the route `GET /api/history` and the page list (see "Web panel UI (chg016)"). No dates: the grinder has no wall clock, so an entry carries the grind id and the uptime second of its boot (`ended_s`).

### Files and format

- Code: `src/logging/grind_history.*` (entry, ring, result mapping), `grind_history_store.*` (codec, loader, append/rotation against the `HistoryFiles` interface), `grind_history_fs.*` (spinlocked ring plus the LittleFS adapter, the only part that touches the filesystem), `src/network/portal_insights.*` (the copy the web panel sees). Core and `portal_insights` are pure and host-tested; the contract test `tools/tests/test_grind_history_contract.py` pins the wiring rules.
- Two files on LittleFS, `/hist0.bin` and `/hist1.bin`, each a 32-byte header and up to 16 records of 32 bytes (at most 544 bytes). All integers little-endian, explicit offsets (no packed structs). Header: `"GHST"`, u16 version 1, u16 record size 32, u32 generation, u32 epoch, 12 zero bytes, u32 CRC-32 of the first 28 bytes. Record: u32 CRC-32 of the next 28 bytes, u32 id, u32 ended_s, u32 time_ms, u32 motor_ms, f32 target (g, or s in time mode), f32 final_g, u8 profile (0-2), u8 mode (0 weight, 1 time), u8 pulses, u8 result (0 complete, 1 max pulses, 2 overshoot, 3 timeout, 255 unknown). Error is not stored: it is final minus target.
- A record is valid only with a matching CRC, finite weights and enums in range. A length read from flash is never used: only the byte count the adapter returns, checked against the buffer (545 bytes).
- Epoch: random u32 in NVS key `hist_epoch` (namespace `grinder`, created by the file-IO task via `GrindLogger::history_epoch()`). A factory reset erases NVS, so the id is new and the old files carry a foreign id: the loader deletes them. Menu "Purge logs" only clears `/sessions`; the history is kept. `LittleFS.begin(true)` format-on-fail would wipe it (accepted).
- RAM: ring of the newest 10 (`PORTAL_HISTORY_MAX`), read once at boot and then only updated; the UI task copies it under a spinlock (about 400 bytes, no call out) into `PortalHistory`, which it publishes through its own `PortalCommandGate` slot (`publish_history`/`read_history`, 15 s freshness) when the ring or its flags changed (checked every 250 ms) and every 5 s otherwise. A new grind also refreshes the statistics slot. The HTTP task never sees the ring type or the files.

### Write rules and the crash-safety argument

- Load (file-IO task, once at task start, before the flash-operation queue is drained): read both files, drop a file with a bad header or foreign epoch, take records until the first invalid one, order the files by generation (wrap-aware; a tie counts slot 1 as newer), push oldest first. Corrupt or missing files give an empty history, never a crash or a blocked boot; one log line.
- Append (one per finished grind, file-IO task): active file clean and under 16 records: append 32 bytes. Otherwise nothing in the active file is touched, with one exception below: the other (older) file is replaced by header (generation + 1) and the new record. Replace is truncate-then-write, so a cut can leave that file empty or torn; the active file, with its 16 (or its valid prefix) records, is intact at every instant. Rotation therefore never removes the newest records.
- Exception: an active file with no valid record (a torn first write after a cut) holds nothing to lose, so it is replaced in place with the same generation. Without this rule the next write after a torn rotation would truncate the one full file. This was found by the two-cut fault test and is pinned by `test_a_torn_rotation_does_not_cost_the_old_file`.
- A failed append is re-read once: a clean file is appended to again on the next grind; a torn tail makes the file untidy, so the next write goes to the other file. A failed replace marks that slot tainted: the next write replaces it with a generation above everything known. At most one write per grind and no retry loop. The grind always goes into the RAM ring first; `persistent` is false after a failure until a write succeeds, with one log line per change.
- Guarantee, exactly: for a power cut at any byte of a single write, the reload shows every grind completed before that write (the newest 10 of them when the write is a rotation into a full active file; the cut grind itself is present or absent). Tested for cuts at every byte over 70 grinds and for two cuts in a row starting from 0, 1, 15, 16, 31 and 32 completed grinds, and for a cut while rotating away from a torn tail (17 to 24 completed). Not guaranteed: the older file's records. Whenever the active file is full or has a torn tail after some valid records, the next write replaces the OLDER file (recency first), so the history can drop from up to 32 records on flash to the active file's records plus the new one (for example 1 + 1 after a torn tail on a file that holds one record, even if the older file was full). Keeping both would need either rewriting the active file in place (a cut then loses the newest records) or a commit marker in the header (a partly written merged file must be recognisable); neither is built.
- Failed append: the file is re-read once. If that read fails too (transient), the slot is tainted but may still hold valid records, so the next write rotates into the other file when that is valid, instead of truncating the tainted one (`taint_from_append`). A failed replace still taints the target, which the next write replaces in place.
- Retention: 16 to 32 grinds on flash, 10 returned.
- Adapter (`grind_history_fs.cpp`): the Arduino `File::write` is buffered and `flush()`/`close()` return void, so a full filesystem is not reported by the write. Every write is therefore followed by `flush()`, `close()` and a size check by reopening (append: old size + len, replace: len); a mismatch returns false and the store's re-read/taint path runs. `append` fails when the file does not exist (e.g. after `FileIOTask::attempt_filesystem_recovery` reformatted the filesystem with `begin(true)`): `"a"` would create a header-less file; the store re-reads, taints and replaces it with a header. Not hardware-verified.

### Wear (estimate, the plan's numbers pinned in tests)

One write per grind: 15 appends and 1 replace per 16 grinds, 34 bytes per grind on average. Taking at most 1.5 block erases per append and 2 per replace this is 1.53 erases per grind (the test allows up to 2.0): about 40 erases a day at 20 grinds, 15 000 a year. Even if only 16 blocks took all wear that is about 900 erases per block per year at 20 grinds a day (over 100 years at a 100 000 cycle rating) and over 20 years at 100 grinds a day. Estimates from datasheet-typical endurance, not measured.

### Not verified on hardware (carried to chg016 step 14)

- LittleFS behaviour of `"a"` and `"w"` opens on the real partition (the host fake assumes truncate-on-open and byte-wise partial writes; real LittleFS is copy-on-write and may be better, never worse than the fake).
- A real power cut during an append or a rotation, and the file sizes after 17+ grinds on the board.
- The factory reset deleting the files at the next boot, "Purge logs" keeping them, the log lines (`[HISTORY] ...`), one flash write per grind.
- Behaviour with the filesystem unavailable (history then stays in RAM, `persistent` false), and the UI/gate publication and spinlock timing under a real grind.
- Stack use of the file-IO task during the load (a ring of about 400 bytes plus the 545-byte scratch buffer inside the service object).
- Known gap kept: if the filesystem is unavailable at boot, the load is not retried until the next boot.

## Filesystem health check (chg017)

Goal: stop the 30 s write/delete probe that wrote to LittleFS on every health check for no useful signal. Branch `fix/chg017-fs-probe`; the plan and its log live outside the repo (`chgreq/smart-grind-by-weight/chg017`).

### What the probe was

- `FileIOTask::validate_filesystem_access()` ran every 30 s from `check_filesystem_health()` (called in `task_impl()`). It created `/test_access`, wrote one line, closed it and removed it. It returned true when the open succeeded; the results of the write, the close and the delete were not checked.
- Its result fed three things: the `Filesystem availability changed to ...` log line, the `FS:` field of the `FILE_IO_HEARTBEAT` line (a generic health indicator, not a signal for the grind history), and the remount recovery. A change to "unavailable" ran `handle_filesystem_error()`, then `attempt_filesystem_recovery()` (`LittleFS.end()`, one second wait, `LittleFS.begin(true)`).
- Cost: at the 30 s cadence that is about 2,880 create-write-delete cycles a day. This is an upper bound on the flash writes the probe caused, estimated from the cadence. It was not measured, and this change claims no measured reduction.

### Why the write signal was unreliable

- A successful open does not prove that the data reached flash. The Arduino `File::write` is buffered and `flush()`/`close()` return void, so a full or failing filesystem can look fine at the open.
- The delete result was ignored, so a failed delete left `/test_access` behind. This is why the boot cleanup below exists.
- The probe could therefore say "available" while writes failed, and it was the only trigger for a remount.

### What changed

- `validate_filesystem_access()` opens the root directory `/` read-only and returns true when it is a directory. It has no write mode, no delete and no print. The 30 s cadence is unchanged.
- The check now means "mounted and the root can be read". It does not prove that writes succeed. A failed write shows where it matters, at the write itself (the history store re-reads the file and marks the slot tainted, see "Persistent history (chg016)"), not in the 30 s health line.
- `FileIOTask::init()` removes a leftover `/test_access` once, after `LittleFS.begin(true)` succeeded. The file is checked with `exists()` first, so on a clean filesystem the init is read-only.
- The recovery path is unchanged (decision Q1). When the root cannot be opened, `attempt_filesystem_recovery()` still calls `LittleFS.begin(true)`, which formats the partition if mounting fails. That can still erase the history files (`/hist0.bin`, `/hist1.bin`) and the session logs. Changing it is out of scope for this step.

### Not hardware-verified

NOT hardware-verified. The host test `tools/tests/test_file_io_probe_contract.py` checks the source text only: no write mode or delete in the probe, the root open is present, the 30000 ms cadence, and the init cleanup is guarded. The bench checklist (chg017 step 3, COM15, V2 board) is:

- `FS: OK` on the `FILE_IO_HEARTBEAT` lines for at least 2 minutes.
- A grind still logs its history entry (`[HISTORY]` line, and the entry appears in the Insights list).
- No `Filesystem availability changed` line during that time.
- A `/test_access` left by an older image is gone after one boot.
- The flash-write reduction is not measured; the check above only confirms the behaviour.

## Screen off (chg018)

Goal: the screen dims and then turns off after a configurable idle time, with an option to never turn off. Before this, the screen dimmed after an idle time that in practice was about 100 s and never turned off. Plan, steps and the review log live outside the repo (`chgreq/smart-grind-by-weight/chg018`). Branch `feat/chg018-screen-off`.

### Pieces

- `src/system/screen_power.*`: pure decision (`screen_power_decide`), the input swallow rule, the input-state rule for off-screen states, timeout steps and labels, and the normalisers for stored and web values. No Arduino or LVGL. Host tests `test_native/test_screen_power.cpp`.
- `src/ui/controllers/screen_timeout_controller.*`: gathers the inputs once per frame, applies the level (brightness only), sets `DisplayManager::set_input_blocked()`. Caches both timeouts in `reload_settings()`, never reads NVS per frame.
- Settings: `UiSettings::screen_dim_minutes()` / `screen_off_minutes()`, namespace `screen`, keys `dim_min` / `off_min`, int, defaults `USER_SCREEN_DIM_DEFAULT_MIN` 5 and `USER_SCREEN_OFF_DEFAULT_MIN` 60 (`src/config/user.h`). Stored values that are not a step read back as the default.
- Menu: two slider rows in `menu_setting_table` with `SliderAfter::RELOAD_SCREEN_TIMEOUTS`, so a release calls `UIManager::refresh_screen_timeout_settings()` and nothing else (no wake).
- Web panel: fields `screen_dim_min` / `screen_off_min` (`PF_SCREEN_DIM_MIN`, `PF_SCREEN_OFF_MIN`). `PortalUIController::apply_to_screen()` reloads only; see the web rules below.

### Decision rules

- **Idle time** = the smaller of the time since the last touch and the time since the last weight change of at least 1 g. OFF is checked before DIMMED, so an off time shorter than the dim time goes straight to OFF.
- **Two never-off inputs, one per block.** `keep_awake` blocks dim and off: grinding, motor test, the WiFi update prompt and progress screen (`hold_awake`), the remote-start lead-in (`hold_awake_remote_start`). `keep_on` blocks off only: any state other than READY, EDIT and MENU (`screen_state_allows_off`), the WiFi page, and an active diagnostic outside the advisory set. The advisory set is `LOAD_CELL_NOT_CALIBRATED` and `LOAD_CELL_NOISY_SUSTAINED` (`screen_error_blocks_off`: `(active & ~advisory) != 0`). Reason: an uncalibrated or noisy bench unit would otherwise never turn off, and those two states are long-lived.
- **Why OFF is checked on the WiFi page.** The BLE provisioning window is open while that page is on screen, and it must never be open while the screen is dark. `is_wifi_page_current()` is a read-only LVGL getter called once per frame; it sets no label or style, so the per-frame rule of "UI robustness (chg005)" holds.
- **Level changes while OFF.** A `keep_on` input that appears while the screen is OFF gives AWAKE when the idle time is still below Dim after (Dim after Never, or Screen off shorter than Dim after, can make that the case), and DIMMED otherwise. `screen_power_decide()` has no special case for it: the normal dim check applies. A `keep_awake` hold moves it to AWAKE at once. The plan said "wakes" for both; the code keeps the timers' own answer (the screen was idle), so with a normal Dim after the screen comes back dimmed, not at normal brightness.
- **OFF needs a strong weight change.** While OFF only the 2 g measure counts (`ms_since_strong_weight_activity`), so drift of 1 g does not wake it. The controller takes the range of the last 30 s (`USER_WEIGHT_ACTIVITY_WINDOW_MS`) and tests it against 1 g (`USER_WEIGHT_ACTIVITY_THRESHOLD_G`) and 2 g (`USER_SCREEN_WAKE_FROM_OFF_THRESHOLD_G`), both "at least". It looks at a change in weight, not at the absolute weight.
- **Remembered timestamps.** The sample ring holds about 100 s (1024 samples at 10 SPS), shorter than the timeouts. The range is therefore checked at most once a second (`WEIGHT_ACTIVITY_CHECK_INTERVAL_MS`) and the time of the last hit is kept. Dim now comes about 330 s after the last weight change at the 5 min default (300 s plus the 30 s window), not about 100 s as before.
- **Holds do not refresh the weight timestamps,** except GRINDING, which stamps both. A hold therefore ends with the old idle times: after a hold with no recent touch (a cancelled remote start, a failed update, a prompt that expired) the screen drops straight to DIMMED or OFF. Intended, because nothing happened in the meantime.
- **Brightness 0 is OFF.** OFF is `set_brightness(0)` through the existing register write (`display_manager.cpp`). The display's own minimum (15 %) applies only to the sliders, not to this path. The frame keeps rendering and the touch keeps polling. A panel sleep command was not used (out of scope). Black on both boards is not yet verified on hardware.
- **Touch while OFF is swallowed.** `screen_input_block_next()`: while OFF the block is on. On OFF to not-OFF it stays on until the touch that woke the screen is released. The controller runs before `DisplayManager::update()`, so `touchpad_read_cb` already reports RELEASED in the frame that wakes the screen. The swallowed tap is never seen by LVGL, so it does not press the button under the finger.
- **Touch driver missing or disabled.** `TouchDriver::get_ms_since_last_touch()` returns 0 when the driver is not initialised or disabled (the update paths disable it). The idle time is then 0 and the screen never dims or turns off. The `get_touch_driver()` null check in `update()` is therefore dead code: the touch driver is a member of `DisplayManager`, never a pointer. Kept as defence, not relied on.
- **Web writes never wake or darken.** For the two timeout fields `apply_to_screen()` calls `refresh_screen_timeout_settings()` (`reload_settings()` only). For the brightness fields it calls `reapply_brightness()`, which returns early while the level is OFF; the new brightness is used when the screen next wakes. Other fields in the same write (auto actions, grind mode, profile) do their own refreshes and do not touch the screen level.
- **Menu slider release** stores and reloads, nothing else, so moving the timer sliders does not wake the screen.

### Normalisation of values

- Stored (NVS or menu): a listed step is kept; anything else (negative, unlisted, huge) becomes the default (5 / 60).
- Web (`screen_minutes_normalise_api`): rounded to a whole minute (half up); NaN, 0 and anything that rounds to 0 (for example 0.4) is Never; 0.5 rounds to 1. The nearest listed non-Never step wins, a tie goes to the lower step (45 gives 30 for dim, 20 gives 10 for off). Above the largest step it is the largest step, not Never.
- Slider position and minutes convert with `screen_minutes_from_index` / `screen_minutes_to_index`; labels come from `screen_dim_label` / `screen_off_label` (`Dim after: 5 min`, `Dim after: 1 h`, `Dim after: Never`, `Screen off: 8 h`, ...).

### Upgrade

Units that update from an earlier firmware have no key in NVS and take the new defaults. Screen off is 60 min, so the screen turns off after the first idle hour following the first boot of the new firmware (idle time counts from boot, not from the update). Documented in DOC.md ("Screen saver and screen off") and TROUBLESHOOTING.md ("Screen Is Black (Screen Off)").

### Measurements

- Firmware build #606 (main env): RAM 22.5 %, flash 79.7 %, 3 warnings (the baseline three).
- Native tests 613 before chg018, 663 after step 4 (the last code step).
- Web panel page: gzip 40 488 B (CLI) and 40 552 B (the pytest method), against the 40 960 B test cap (`test_page_fits_the_embed_budget`). Headroom 408 B. The hard build budget stays 64 KB. The next page change has to trim the sources or raise the cap with a reason.
- Node tests for the page: 29 + 116 + 15, all green.

### Not verified on hardware

Checklist for the bench (V1 and V2, load cell fitted, COM15 for the logs):

1. Brightness 0 is fully black on V1 and V2 and returns to the stored brightness with no flash.
2. Touch still reports while OFF and wakes the screen; the waking tap does not press what is under the finger (try it over START).
3. Weight: a 2 g change wakes an OFF screen, a 1 g change does not; auto-start on cup with the screen off.
4. The screen stays on through a real grind, autotune, motor test, calibration, push, pull and BLE update, the pending update prompt, the remote-start lead-in, the WiFi page, GRIND_TIMEOUT and an injected error (HX711 unplugged). No OFF in GRIND_COMPLETE.
5. Dim and off timing at several settings (for example 1 min dim, 10 min off), each "Never", and off earlier than dim.
6. Persistence across reboot and factory reset (back to 5 / 60).
7. A brightness or timeout change from the web panel while the screen is OFF does not light it.
8. The web page in a phone or PC browser against the real firmware (host tests and the dev server cover the logic only).
9. UI frame time and heap after the controller rewrite (UIRender heartbeat, `[HEAP]` lines).

Also not verified: a second failed I2C touch poll during a long waking press (see the residual below).

### Known residuals and leftovers

- **One failed touch poll clears the swallow.** A single failed I2C read during a long press that started while OFF reports "not pressed" for one poll; the block clears and LVGL sees a press in the middle of the hold. An optional one-poll release debounce was not built (judged rare; add it if the bench shows it). A tap that starts and ends between two polls is lost, which is harmless.
- **Stale code comments and a constant (not changed in the docs step, which touches docs only):** `USER_SCREEN_AUTO_DIM_TIMEOUT_MS` (300000, `src/config/user.h`) is no longer read by the firmware logic but is still printed by the BLE system info (`src/bluetooth/manager.cpp`); the comment at `src/hardware/circular_buffer_math/circular_buffer_math.h` (line 163) still names the 300 s dim window. Both should go in a code step.

## Reference moved from CLAUDE.md (chg014 housekeeping)

CLAUDE.md is loaded into every agent spawn, so reference material that agents do not need on every task moved here (chg014 housekeeping; CLAUDE.md was 17.7 KB). Each block below is copied verbatim from CLAUDE.md. Binding rules (never/always/only) stayed in CLAUDE.md; where a moved block also contains one, it is repeated here as part of the verbatim text.

### Board detection prose

- Board is detected at runtime (`src/hardware/board_detect.cpp`, `board_decide.cpp`; GPIO45 pull-up read, V2 confirmed by TE edges, GPIO18 hint; a conflicting level can veto to UNKNOWN/cached board). Read pins/display params via `board()` (`src/config/board_config.h`), never compile-time board macros.

### Update intervals

**Update Intervals** (`src/config/system.h`, `SYS_TASK_*_INTERVAL_MS`): 20ms weight sampling / grind control / Bluetooth, 16ms UI, 100ms file I/O. HX711 runs at 10 SPS.

### Grind phases

**Grind Phases:**
- Standard phases: IDLE, INITIALIZING, SETUP, TARING, TARE_CONFIRM, PRIME, PRIME_SETTLING, PREDICTIVE, PULSE_DECISION, PULSE_EXECUTE, PULSE_SETTLING, FINAL_SETTLING, TIME_GRINDING, COMPLETED, TIMEOUT
- `TIME_ADDITIONAL_PULSE` - Dedicated phase for post-completion additional grinding pulses in time mode
- `PURGE_CONFIRM` - Purge mode pause so the user can discard grinds before the main grind
- **Timeout**: `GRIND_TIMEOUT_SEC` (60 s) maximum from grind start (includes taring), auto-stops and requires user acknowledgment

### Grinder Purge/Prime

**Grinder Purge/Prime:**
- **Always runs** before weight-mode grinding to saturate the grinder for accurate latency detection
- **Prime mode**: Keeps coffee, continues immediately to PREDICTIVE phase
- **Purge mode** (default): Shows confirmation popup, waits for user to discard stale grinds, then continues
- **Configurable amount**: 0.1g-`GRIND_PURGE_AMOUNT_MAX_G` (2.5g, default 1.0g)
- **Purge popup**: "Always keep" checkbox switches mode from Purge → Prime in preferences. Settings radio labels: Keep = Prime, Remove = Purge
- **No logging** during PURGE_CONFIRM
- **Preferences**: `grinder_mode` (int: 0=Prime, 1=Purge, default=1), `grinder_amt_g` (float: 0.1-2.5, default=1.0)

### Time mode pulses

**Time Mode Pulses:** Split-button completion screen (OK + PULSE), `TIME_ADDITIONAL_PULSE` phase, 100ms duration

### Grind settings

**Grind Settings:** Configurable through Menu → Grind Settings page
- **Mode Selection**: Weight/Time radio buttons
- **Swipe Gestures Toggle**: vertical swipe mode switching (default: disabled)
- **Automation**: Start on Cup and Return on Removal toggles
- **Purging**: Keep/Remove radio buttons and Amount slider (0.1g-2.5g)
- **Preferences**: `swipe.enabled` (boolean), `grind_mode` (0=Weight, 1=Time); purge prefs above. Swipe works only when enabled

### Color scheme

**Color Scheme (24-bit RGB hex, `src/config/theme.h`):**
- `THEME_COLOR_PRIMARY`: 0xFF3D00 (Red) - Primary theme color
- `THEME_COLOR_ACCENT`: 0x00AAFF (Blue) - Highlights and accents
- `THEME_COLOR_SUCCESS`: 0x00AA00 (Green) - Success states
- `THEME_COLOR_WARNING`: 0xCC8800 (Orange) - Warning states
- `THEME_COLOR_ERROR`: 0xFF0000 (Red) - Error states
- `THEME_COLOR_BACKGROUND`: 0x000000 (Black) - Background
- `THEME_COLOR_TEXT_PRIMARY`: 0xFFFFFF (White) - Primary text

### Font usage hierarchy

**Font Usage Hierarchy:**
- `lv_font_montserrat_24`: Standard text and button labels
- `lv_font_montserrat_32`: Button symbols (OK, CLOSE, PLUS, MINUS)
- `lv_font_montserrat_36`: Screen titles
- `lv_font_montserrat_56`: Large weight displays

## GaggiMate link (chg020)

### Step 4 spike: a PROFILE page that exists only once GaggiMate has set a dose

Decision (plan section 10 Q3): the READY tabview has the extra "PROFILE" page (profile index 3, the Profile Dose) only
when a dose is stored. Without it the grinder is exactly Single, Double, Custom, MENU as before.

**What the READY tabview does (LVGL 9.6.0, `lv_tabview.c`, read in the pinned copy):**
- The page index is purely positional. `lv_tabview_set_active(idx)` scrolls to `idx * (width + gap)`; the active index
  after a swipe is `scroll_end / width`; `tab_cur` is a plain stored number that is not corrected when pages come and go.
- `lv_tabview_add_tab` can only append. MENU must stay last, so adding the PROFILE page at runtime would mean moving
  both the content child and the (hidden) tab-bar button with `lv_obj_move_to_index`, and the stored `tab_cur` would
  point at the wrong page until fixed by hand. Nothing in LVGL tells the tabview about it.
- Hiding the PROFILE page (`LV_OBJ_FLAG_HIDDEN`) would keep the structure, but the index then follows the visible pages
  only if flex layout, scroll snap and `lv_tabview_get_tab_count` (it counts tab-bar buttons, hidden or not) agree.
  That is behaviour I could not verify without flashing, and it makes tab index and profile index drift apart.
- `lv_obj_delete` resets input-device references to the deleted object (`obj_delete_core`: `act_obj`, `scroll_obj`,
  `last_pressed`, group focus), so deleting a READY screen outside its own event callback is safe.

**Options considered:**
1. Build-time presence only (decide at boot, a new dose needs a reboot): no runtime LVGL change at all, but the user
   would see the page appear only after a restart, which is a poor experience for the first GaggiMate use.
2. Hide/show the page in place: see above, unverifiable index behaviour.
3. Insert/remove the tab at runtime: fragile (indices, `tab_cur`, button order).
4. **Chosen: rebuild the READY screen** (delete the screen object and create it again with or without the PROFILE page)
   when the presence changes, from `UIManager::update()` and only on a safe screen. The creation path is the same code
   that already runs at boot, so no new LVGL behaviour is relied on.

**Mechanism:**
- `ProfileController::has_dose_profile()` is the single truth (RAM mirror of "the NVS key `weight3` holds a valid
  dose"; read at boot, set by `store_profile_weight(3, ...)`, cleared by `remove_dose_profile()`).
- `ReadyUIController::sync_pages()` runs once per `update()`: a bool compare against `ReadyScreen::has_dose_page()`, no
  LVGL call unless they differ. It acts only in `UIState::MENU` (screen hidden) or in `UIState::READY` when the display
  has been idle for `READY_REBUILD_IDLE_MS` (no finger on the screen). In every other state (grinding, edit, dialogs,
  update screens) the change is simply applied later, when the state allows it.
- The rebuild keeps the object's z-order (`lv_obj_get_index` / `lv_obj_move_to_index`, so the START button and status
  indicator created later stay on top), keeps visibility, re-attaches the per-object events
  (`ReadyUIController::register_screen_events`), refreshes values and restores the active page.
- `current_tab` is remapped: MENU stays MENU (its index changes between 3 and 4), a profile page keeps its index.
- Menu tab index: `READY_MENU_TAB_INDEX` (= `USER_PROFILE_COUNT`, with the PROFILE page) and
  `READY_MENU_TAB_INDEX_NO_DOSE` (= `USER_BASE_PROFILE_COUNT`) in `ui/ready_tabs.h`; `ready_menu_tab_index(bool)`
  picks one. No other literal is used as a tab index; `UIManager::menu_tab_index()` is what the code asks. A native
  test greps the sources for stray literals.
- Selecting or starting profile 3 without a dose is refused (`set_current_profile` returns false,
  `get_profile_weight(3)` is 0 so `start_glink_grind(3)` returns its existing refusal).

**Cost:** one LVGL object tree (about 10 objects per page) deleted and created, once per presence change, from
PSRAM-backed LVGL memory. Time is a few ms, inside one frame. **Risks:** (a) a rebuild in READY while the user touches
the screen: avoided by the idle check, and LVGL resets the indev on delete anyway; (b) object pointers cached outside
`ReadyScreen`: checked, only `ReadyUIController` uses them and re-reads them after the rebuild; (c) fragmentation of the
PSRAM pool by repeated rebuilds: the event happens at most a few times in a device's life (first GaggiMate write,
removal); (d) not yet run on hardware (COM15): swipe both ways, long press on PROFILE, first-write appearance and
removal still have to be checked there.

### Step 4 behaviour (profile model)
- `USER_PROFILE_COUNT` is 4 (Single, Double, Custom, PROFILE); `USER_BASE_PROFILE_COUNT` is 3 (the profiles the web
  panel and the history know). The web panel stays at three profiles (`PORTAL_PROFILE_COUNT`), the current profile it
  publishes is clamped to Custom while PROFILE is selected, and a Profile Dose grind is recorded as CUSTOM in the
  history (`grind_history_profile_of()` at the point the entry is made).
- NVS (namespace `grinder`, keys in `ui_settings.h`): `weight3`, `time3` (written together when the dose is first set),
  `gsz0..gsz3` (12-byte blob: float + 7 unit chars + NUL). Writes are compare-first: a store of the same value does not
  touch flash (`put_float_if_changed`, `GrindSizeStore::store`). A wrong-length blob, a non-finite or out-of-range
  float, or a unit outside the charset loads as "no grind size".
- Removing the GaggiMate profile (Menu, Bluetooth page, confirm dialog) deletes `weight3`, `time3`, `gsz3` and moves the
  selected profile to DOUBLE if PROFILE was selected. The other three grind-size slots are not part of it. A factory
  reset erases the whole NVS partition (`nvs_flash_erase`), which includes all of these keys.
- Grind size is display-only: shown under the weight on each READY page and on the EDIT screen, hidden until a size
  exists; the grinder never edits it.

### Step 5 spike: the BLE host (read in the pinned Arduino BLE library, not flashed)
- **Host:** `framework-arduinoespressif32/libraries/BLE` runs on **NimBLE** here (`CONFIG_BT_NIMBLE_ENABLED=y`,
  `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=3`). Callbacks run on the NimBLE host task; `BluetoothManager::handle()` runs on the
  Bluetooth task (20 ms tick, shared with `wifi_manager.tick()` and `update_server.tick()`, which stay untouched).
- **MTU:** `BLEServerCallbacks::onMtuChanged(server, desc, mtu)` (host task) fires on a client's MTU exchange and
  `BLEServer::getPeerMTU(conn)` is `ble_att_mtu(conn)`. The device asks for 517 (`BLEDevice::setMTU`); no event means
  23. The manager stores the value of the accepted client in an atomic and the Bluetooth task sizes packets from it.
  If the event value is missing (hardware: the display's GLinkPlugin connected with 247 but the grinder still used 20-byte
  packets), `glink_effective_mtu()` takes the larger of the callback value and `getPeerMTU()`. Bug found on hardware:
  the plugin's 8 packet notification ring overflowed on the hello reply (17 packets of 20 bytes, one per 10 ms) and dropped
  the link about 1 s after connect (`notification queue overflow`). The plugin ring is now a byte ring that holds about
  370 packets of 20 bytes (`RxRing.h`, host tests in `test_rx_ring.cpp`).
- **CCCD:** NimBLE adds the 0x2902 descriptor of a notify characteristic itself. `BLECharacteristicCallbacks::onSubscribe(
  chr, desc, subValue)` reports it (bit 0 = notifications); `notify()` with no subscriber does nothing and reports
  `ERROR_NO_SUBSCRIBER` through `onStatus`. GLink TX is only written while the accepted client is subscribed.
- **Notify failures:** `notify()` is `void` and never blocks; failures arrive through `onStatus` (`ERROR_GATT`, from
  `ble_gatts_notify_custom` or an async `BLE_GAP_EVENT_NOTIFY_TX`). Any status except `SUCCESS_NOTIFY` on GLink TX sets
  a flag; the Bluetooth task then drops the rest of that message (docs/JAAPP-GBW-PROTOCOL.md section 8).
- **Second connection:** before the server callbacks run, the library stores the NEW connection's handle in `m_connId`,
  so `getConnId()` in `onConnect` names the newcomer and the old one is only known as `connection_id`. The device stops
  advertising when a client connects (NimBLE ends a connectable advertisement, `advertiseOnDisconnect` is off and the
  manager restarts it on disconnect), so a second client normally cannot even find the device; if one connects anyway it
  is refused with `server->disconnect(new_id)`. `onDisconnect(server)` carries no handle, so the manager uses the
  two-argument overload (`ble_gap_conn_desc`) to tell the refused client from the accepted one (the accepted client's
  state is not touched, and the 500 ms advertising restart delay is not run for the refused one).
- **Write callback:** the two-argument `onWrite(chr, desc)` names the connection (its default calls the one-argument
  form). GLink RX writes from any connection but the accepted one are ignored.
- **Advertisement:** unchanged. `create_stack()` sets the name-only advertisement and scan response; the four service UUIDs
  are 128-bit and never fit next to the name, so the packet carries the name only (docs/JAAPP-GBW-PROTOCOL.md section 2:
  "the service UUID is not in the advertisement"). The GLink service is created last, after the sysinfo characteristics
  and before the services start, so the attribute handles of the existing services keep their numbers.

### The rest of chg020 (link modes, GLink service, handshake, plugin, decisions)

Condensed: the GLink protocol, its service, its GaggiMate plugin and their design notes are history. The text of this section as it stood is in
tag `keep/glink-chg026` (`git show keep/glink-chg026:docs/DESIGN-NOTES.md`). What lives on is described in "GLink era, condensed" below and
in the jaapp-gbw sections.

## Reference moved from CLAUDE.md (chg022 review)

CLAUDE.md was cut from 16.5 KB to about 12.8 KB (chg022 A3). The binding rules stayed there in shorter wording; this section keeps the longer text that was removed, verbatim.

### Overview and commands

- Project overview: "ESP32-S3 intelligent coffee scale with grind-by-weight functionality. Features predictive grinding system, LVGL touch UI, and BLE OTA updates. Automatically grinds coffee beans to precise target weights using flow prediction and pulse correction algorithms."
- Commands removed as separate lines: `build-upload` (build and upload), `analyze` (export data and launch the Streamlit report), `export` (export grind data to database), `report` (launch Streamlit report from existing data), `scan` (scan for BLE devices), `info` (device system information), `clean` (clean build artifacts).

### Key components and layers (as listed in CLAUDE.md before)

- Layers: Hardware Layer (`src/hardware/`, ESP32-S3 peripheral abstraction), Control Layer (`src/controllers/`, business logic and algorithms), System Layer (`src/system/`, state management), UI Layer (`src/ui/`, LVGL touchscreen interface). The longer component list is under "Key components" above.
- Prefs for Grind Settings: `swipe.enabled`, `grind_mode`, `grinder_mode`, `grinder_amt_g`. Weight-mode grinding always runs purge/prime first (see "Grinder purge / prime" above).

### Screen off (chg018), removed wording

- Timeouts are cached (`reload_settings()`), never read per frame: the menu reloads via `SliderAfter::RELOAD_SCREEN_TIMEOUTS`, the web panel via `apply_to_screen`. Neither wakes nor darkens the screen.
- Dim/off decisions are pure in `system/screen_power.*`; `ScreenTimeoutController` gathers the inputs and is the only code that applies them.

### WiFi / updates, removed wording

- BLE provisioning is host-tested only; the on-screen update check and install from the real Pages index ran on hardware (rc4 to rc6, 2026-11-04).
- `DEBUG_PULL_*` and `DEBUG_UPDATE_PROMPT_AUTOREPLY` `#error` outside the `...-wifi-dev*` envs.

### Web panel, removed wording

- The page is embedded from `web/portal/index.html`, generated by `tools/portal/build_page.py` from five sources in `web/portal/` (`page.src.html`, `portal.css`, `portal-client.js`, `portal-view.js`, `portal-app.js`; regenerate with `python3 tools/portal/build_page.py`). The page is about 35 KB; the build strips comments and indentation. Light/dark follows the system, nothing is stored.
- The read routes are `/api/status`, `/api/stats`, `/api/history`, `/api/diagnostics`.

### Motor / grind safety, removed wording

- Self-test flags: `DEBUG_RMT_PULSE_SELFTEST`, `DEBUG_RMT_PULSE_SELFTEST_FORCE_BOARD_V2` (`#error`s without the first), `DEBUG_GRINDER_DEADMAN_TEST`, `DEBUG_GRINDER_DEADMAN_AUTORUN` (motor runs 3 s on every boot) live only in the `...-rmt-selftest*` / `...-deadman-test` envs. `DEBUG_MENU_WALK` (bench UI/NVS walk) only in `...-menu-walk`. `DEBUG_BLE_ENABLE_STRESS` (150 Bluetooth mode cycles per core after boot) only in `...-ble-stress*`.
- OTA start refuses while a grind/autotune/motor is active, then `lock_out()`; failure paths use `cleanup_failed_ota()` (unlocks); WiFi updates use `UpdateGuard` (same busy check and lock-out).

### Profiles, GLink and load cell, removed wording

- The READY tabview has its PROFILE page only once index 3 is stored (`ReadyUIController::sync_pages()` rebuilds READY). Grind size is display-only (`controllers/grind_size.*`).
- Bluetooth link (then GLink, now jaapp-gbw): the Bluetooth task reads the snapshot the UI task publishes; the mailbox is one slot. LINK_ONLY: no timers, only the link characteristics work.
- Load cell: other `CircularBufferMath` passes are bounded in-place walks of the 1024-entry ring.

## GLink era, condensed (chg020 to chg026)

The GLink protocol (spec 1.1, extended by 1.2 with an optional `rpm` and `baseInfo.protoMinor`), its GATT service, its GaggiMate plugin and
the GaggiMate-side work of chg023 to chg026 (auto-reconnect, re-pin and dose save, grinder driver, rpm and dose-only push) were removed from this
tree by chg006 step 12 and replaced by jaapp-gbw. Everything is kept in git: tag `keep/glink-chg026` (the last commit with GLink, the plugin,
the Python tools, `docs/GLINK-PROTOCOL.md` and the full text of these sections) and branch `keep/own-glink-plugin-chg024` (the own plugin).
The GaggiMate driver now lives in the BluetoothDevices framework of the GaggiMate repository.

What still holds from that period:

- **Link diagnostics (chg023):** the grinder logs `BLE: disconnect reason 0x08 (supervision timeout), conn handle N` (names from
  `ble_disconnect.*`), the TX power once per connection and the RSSI every 5 s (`BluetoothManager::radio_diag_tick`).
- **Single client slot:** a connected GaggiMate keeps the one BLE client slot, so `grinder.py` upload and WiFi tools, the web flasher and WiFi
  updates are blocked until it is forgotten, goes to standby or the "GaggiMate link" is switched off (user decision of chg023).
- **Profile Dose:** profile index 3, the PROFILE page, "Remove GaggiMate profile", `grind_size.*`, `grind_rpm.*` and `USER_PROFILE_COUNT` 4 are
  independent of the protocol and stay (chg020 step 4 spike above, chg026 rpm).
- **No authentication** was a decision of chg020 and is unchanged in jaapp-gbw. There is no "Allow remote start" switch either: the always-on
  3 s touch-to-cancel lead-in is the only mitigation of a remote start, and Profile Dose writes need no switch.
- **Link modes (still in the code):** `disable()` of Bluetooth Enabled moves FULL to LINK_ONLY when the link toggle is on; `set_jgbw_link(false)` shuts
  the stack down (unless FULL is on); LINK_ONLY also starts at boot when the toggle is on and Startup is off; `enable()` with the stack up only flips
  the mode. The handshake clock runs from the connect in LINK_ONLY and starts at the first jaapp-gbw activity in FULL, so `grinder.py` and the web
  flasher, which never send `appHello`, are not dropped. `onRead` blanks a read the mode refuses (the per-characteristic filter of `jgbw_session`).
  The Bluetooth page and the status icon show LISTENING and LINKED (grey while listening, green while linked, only with Enabled off). The
  `-ble-stress` env walks every OFF, LINK_ONLY and FULL transition, 150 cycles per phase (a Core 1 task, then a Core 0 task).
- **Open finding (chg023 bench):** the link broke with reason 0x08 (supervision timeout) about 25 s after connect when the screen was moved from
  10-15 cm to 50-60 cm. The cause was not found and no fix is claimed.

## jaapp-gbw message layer (chg006 step 5)

Historical (as written in step 5; GLink was removed in step 12, see the last section): the jaapp-gbw protocol
(`docs/JAAPP-GBW-PROTOCOL.md`, vectors `tools/tests/jgbw_vectors.json`) was served beside GLink, which was untouched. Layout: pure modules `jgbw_messages` (strict parser, encoders), `jgbw_decide` (state table, BLE-task routing, set plan,
start order), `jgbw_session` (RX/TX/pacer/cadence/handshake clock, copies of the GLink classes), `jgbw_mailbox`, `jgbw_snapshot`, and the
Arduino-side `jgbw_gate`. They use only the `Ble*` aliases of `ble_vocab.h` and `JGBW_*` / `BLE_JGBW_*`; the shared vocabulary function bodies
live in `ble_vocab.cpp`. Host tests: `test_native/test_jgbw_{messages,decide,session,gate}.cpp` through the separate loader
`test_native/jgbw_vectors.h`, which replay every vector list (reader, number, unit, rpm, select cases, the frame cases and every
request/response pair through parser, router, decisions and encoders).

- **Feature gate.** `BLE_JGBW_UI_WIRED` (`config/bluetooth.h`) is 0 until the UI task has a controller that answers the jaapp-gbw mailbox
  (step 7). While 0: `jgbw_device_caps()` is all false, so `baseInfo.caps` advertises no capability and the parser answers `UNKNOWN_OP` to
  `grindProfile get/set` and `grindRun start`; the mailbox is never attached (`submit()` fails, nothing is ever filed) and the snapshot is never
  published (reads answer `UI_BUSY`, `periodInfo` is `UNKNOWN`). Only `appHello` and `stop` work with the gate closed; `grindResult get` answers `UI_BUSY` and no `grindResult` is broadcast until the snapshot is published. Three independent
  layers (caps, parser, gate not attached), plus `tools/tests/test_jgbw_ble_guard.py`, which keeps the flag at 0 while no `jgbw_controller.*` exists.
  Step 7 flips it together with the controller; no partial build can advertise weight grinding.
- **Routing** is the pure `jgbw_route()`: handshake gate and pending rule first (a `stop` passes both), then `appHello`, `stop`
  (`portal_stop_now()` on the Bluetooth task, never queued, also during an update), an update in progress (`UPDATING`), then reads from the
  snapshot and writes through the mailbox.
- **Profile rules carried over from `glink_decide`** (state table, rounding, compare-first, one stored change per second) with the two protocol changes:
  `set` replaces the whole Profile Dose (absent size, unit, rpm are cleared; a unit is stored only with a size) and a menu page accepts `set`
  (and so `select:true`). `select_page` = `select:true` and a stored change; the UI task (step 7) shows the PROFILE page only then. The GLink
  table (`glink_decide`) is deliberately unchanged: it was pinned by a GLink contract test (tag `keep/glink-chg026`).
- **Wire choices not spelled out by the spec.** `periodInfo.target` is written only for a weight grind (a time grind has no weight target);
  the `target` of a time-mode result broadcast and `get` is `0.0`. The messages are the texts of the vectors (`jgbw_msg`, pinned by the host tests).
- **One client, two services.** A connected client may use either service; `link_epoch` resets both sessions. The 10 s handshake clock of one
  service is ignored when the client has handshaken on the other, so a GLink client is never dropped by the jaapp-gbw clock and the other way
  round. In LINK_ONLY both sets of characteristics are served; the access matrix (`jgbw_char_access_allowed`) adds the jaapp-gbw RX write and TX
  read/notify to the GLink ones and keeps every old service closed. FULL serves everything as before.
- **Memory (measured from the builds, not on a board).** Default env: RAM 77040 -> 79720 bytes (+2680, static: RX 2 x 512 B, TX 1024 B, snapshot,
  session state), flash 2550751 -> 2562555 bytes (+11.8 KB). Mock env: RAM 79760, flash 2669751. No new heap allocation in the jaapp-gbw code; the
  stack peak of the Bluetooth task (8 KB) is the same call chain as GLink's (`jgbw_service_tick` -> `jgbw_process_request` -> `jgbw_parse_request`
  with one `BleJsonDoc`, about 1.2 KB), and the two services never run nested. The NimBLE heap cost of one more service and two characteristics and
  the BLE-task stack high-water mark are not measurable without a board (no flashing in this step): bench item for step 11.

## Advertised name jaapp-gbw (chg006 step 6)

- `BLE_DEVICE_NAME` is `jaapp-gbw` and covers normal and OTA mode, GATT name, advertising and scan response. `manager.cpp` and the pinned legacy handler hashes are untouched. The mDNS host `GrindByWeight.local` is unchanged.
- One list for the tools: `tools/device_names.py` (`DEVICE_NAMES`, new name first). Only the default name expands to both names (new preferred); an explicit `--device GrindByWeight` or any custom name matches exactly. `scan_devices()` uses `is_grinder_name`, so the scan lists both names. The web flasher filters (`flasher.js`, `wifi-setup.js`) list both names.
- Guard: `tools/tests/test_device_names.py` fails if the older name appears as a literal outside `device_names.py`, the two flasher `.js` files (on `LEGACY_DEVICE_NAME` lines), the GLink client files (removed in 12c) and the test itself. `.local` host names are exempt, `.md` files are not scanned, and a scan of zero files fails the test. Drop the legacy entry in a later release.

## jaapp-gbw UI controller (chg006 step 7)

Historical (as written in step 7; `glink_controller.*` and every comparison with GLink were removed in step 12). `ui/controllers/jgbw_controller.*`
(`JgbwUIController`) is the UI-task side of jaapp-gbw. It was a second controller **beside** the untouched `glink_controller.*`: `UIManager` owns and polls both (`jgbw_controller_` after `glink_controller_`), each has its own gate, mailbox,
snapshot, write limiter and stop counter, and the profile and start logic was carried over by copy (GLink is deleted in step 12, then
this one carries the name). `BLE_JGBW_UI_WIRED` is 1 in the same change, so `baseInfo.caps` advertises weight grinding, profile, grind size
and rpm. The controller uses only `Ble*` / `ble_*` / `jgbw_*` names (`test_jgbw_controller_guard.py`).

- **Snapshot** (`jgbw_command_gate.publish`): screen class, `periodInfo` (devState, weight, phase, target, leadInMs, blocked, resultSeq,
  profileRev), the Profile Dose and the last result, every `BLE_JGBW_SNAPSHOT_PUBLISH_MS` while a client is linked, on a screen change and
  after every request (the answer is released only after a fresh copy). `profileRev` is the pure `JgbwProfileRevision`, fed every frame
  with the stored Profile Dose whether or not a client is linked: it counts dose, size, unit, rpm and existence from any origin and
  ignores the other profiles (GLink's counter counts all four).
- **`set`** (`apply_set`): `jgbw_decide_set` on the real screen (state table, replace-and-clear, compare-first, rate limit), then
  `jgbw_plan_store` says which parts differ (create, dose, size, rpm), then one function writes them in GLink's order with the same rollback
  (create: dose first, size and rpm after; a failure removes the new profile; existing: size, rpm, dose, the earlier ones restored on a
  failure). An unchanged set writes nothing and answers `changed:false, stored:false, selected:false`. `limiter_.note_store()` counts a failed
  attempt too. The READY page is refreshed with `refresh_profiles()`; `sync_pages()` adds or removes the PROFILE page later in the frame, as
  before. A set from the READY screen shows the PROFILE page without moving the selection (spec 5.4).
- **`select:true`** (Q18): `select_page` = select and a stored change. Before anything is stored `jgbw_select_must_wait` may answer `UI_BUSY`
  (nothing stored, the client retries shortly): on READY when the PROFILE page does not exist yet and the screen had input within
  `READY_REBUILD_IDLE_MS`; on a menu page while a menu slider is held. After the store `ReadyUIController::select_dose_page()` rebuilds the
  pages if due and makes tab 3 the active page through `handle_tab_change` (the same path as a swipe: the selection is stored compare-first);
  from a menu page it then calls `switch_to_state(UIState::READY)`, the same switch as the menu's BACK button. **Why a menu setting is neither
  lost nor half-applied:** toggles, radios and actions store when they change (`handle_setting_toggle`, the radio handlers), and a slider stores
  only on release while dragging only previews (label, live brightness); so the one hazard is a held slider, which is why the push waits for the
  release. Wi-Fi, board, motor-test and confirm actions run behind a blocking overlay or a dialog screen, which classifies as OTHER (refused,
  `NOT_READY`). Leaving the menu otherwise discards nothing: the menu has no pending edit buffer. Needs a bench check (step 11 case 6): hold a
  slider, push with select, release.
- **`start`** (`apply_start`, `start_after_lead_in`): `jgbw_decide_start(screen, start block)` (no profile is read, written or selected), then
  the 3 s overlay with the grams (`ble_lead_in_text_grams`) that a touch, its STOP button or a `stop` cancels (`ble_lead_in_step`). At GO the
  decision is made again and `GrindingUIController::start_remote_grind(grams)` runs `begin_grind` in WEIGHT mode (the profile id of the session
  is 3, the history clamps it to CUSTOM) and arms the forced-mode guard, so `enter_ready_state()` puts the user's mode back exactly as for a
  GLink start. A refusal at GO opens the start-block dialog only for a start block (`jgbw_refusal_shows_dialog`). Touch and web starts are
  untouched.
- **Lead-in exclusivity:** `JgbwUIController::classify_screen` counts the web panel's and GLink's lead-in, `PortalUIController::gather_decision`
  counts GLink's and jaapp-gbw's. GLink's own classification does not count jaapp-gbw's lead-in (that file is untouched); the overlay it
  raises makes the screen OTHER for GLink, so a GLink start during a jaapp-gbw lead-in is refused `NOT_READY` instead of
  `COMMAND_IN_FLIGHT`. A GLink lead-in seen through jaapp-gbw is `STARTING` without `leadInMs` and `target` (its timing is private to that
  controller). Both limitations exist only while both services are served; a client uses one service at a time.
- **Result:** `watch_result()` maps every finished grind, whoever started it (origin BLE for a jaapp-gbw start, WEB, TOUCH), through
  `ble_result_from_record` into the snapshot; the Bluetooth task broadcasts it once per grind to the handshaken client (`BleResultFeed`).
- **Threads:** everything above runs on the UI task. The Bluetooth task only copies the snapshot and files one mailbox request; `stop` is
  `portal_stop_now()` on the Bluetooth task and the controller only reads the counter `portal_command_gate` raises. No LVGL call is made from
  another task.
- **Decision tables compared with GLink (`glink_decide`):** `test_jgbw_controller.cpp` replays every screen against both. GET, `set` (GLink
  `UPDATE`) and START rows are identical (same accept or error code) on LEAD_IN, UPDATING, READY, MENU, EDIT, GRINDING, DONE and OTHER.
  GLink's separate `SELECT` column differed in two cells that follow from `select` now being part of `set`: MENU accepts (GLink: `NOT_READY`) and
  EDIT answers `EDIT_IN_PROGRESS` (GLink: `NOT_READY`). The start chain is the GLink one minus its profile checks (profile exists, dose range,
  `expectDose`): 7.2 items 1 to 3, then the start block in the same order.
- **Tests:** `test_native/test_jgbw_controller.cpp` (store plan, profileRev, select wait, tables, lead-in, mapping, mailbox), the text
  guards `tools/tests/test_jgbw_controller_guard.py`, `test_jgbw_ble_guard.py` (flag tied to the controller both ways) and
  `test_grind_start_shared_body.py` (`start_remote_grind`).
- **Memory (measured from the builds, not on a board).** Default env: RAM 79720 bytes (unchanged: the controller adds no static buffer beyond
  its snapshot copy and a few words), flash 2562555 -> 2569959 bytes (+7.4 KB). Mock: RAM 79760 -> 79768, flash 2669751 -> 2677531. Also built:
  `-ble-stress` (RAM 79720, flash 2573459), `-menu-walk` (79896, 2576715), `-wifi-spike` (79760, 2583615). The snapshot copy is a
  `JgbwSnapshot` member (no stack use on the UI task; the Bluetooth task copies it under the gate's spinlock as before). Native cases 1029 -> 1065,
  pytest 1934 -> 1945, node 296.
- **Not done here (bench, step 11):** the held-slider case, the idle rule of a READY rebuild, the lead-in overlay timing, the first push that
  creates the PROFILE page with `select:true`, and a push while the Bluetooth link of GLink is also in use.

## jaapp-gbw: design, GLink removal and settings migration (chg006 step 12)

**Design.** jaapp-gbw (`docs/JAAPP-GBW-PROTOCOL.md`, vectors `tools/tests/jgbw_vectors.json`, BLE name `jaapp-gbw`, the old name `GrindByWeight` only as a
fallback in the tools) replaces GLink as the one link service of the grinder. A GaggiMate sets or reads the Profile Dose (`grindProfile`, one
profile, `set` replaces the whole dose), starts a weight grind with its own grams (`grindRun start`, behind the 3 s touch-to-cancel lead-in) and
stops it. The grinder never reads or writes a profile for a start. Layers: pure `ble_*` modules (frame, JSON reader, vocabulary, screen
classification, lead-in, result mapping and feed, session map, disconnect names, forced mode) and pure `jgbw_*` modules (messages, decisions and
routing, session, mailbox, snapshot), the Arduino-side `jgbw_gate`, the service in `manager.cpp` and `JgbwUIController` on the UI task. The
Bluetooth task never touches LVGL, the controllers, the profile or NVS (text guards `test_ble_task_guard.py`, `test_jgbw_ble_guard.py`).

**Removal (step 12, GBW repo).** 12b was empty (the plugin was deleted in step 4). 12c removed the Python GLink client, simulator, codec, the
`glink-*` commands and their tests. 12d removed the GLink GATT service and its handlers in `manager.cpp`, the wire layer (`glink_messages`,
`glink_decide`, `glink_mailbox`, `glink_snapshot`, `glink_gate`, `glink_start`, `glink_session`), `GlinkUIController`, the `GLINK_*` constants,
`glink_vectors.json` and their native tests. The generic parts were kept and renamed: `Glink*` types became `Ble*`, the session map became
`ble_session_map`, the link mode, characteristic filter and names moved into `jgbw_session`, and the guard tests of surviving behaviour were
retargeted (`test_ble_task_guard`, `test_ble_rpm_guard`, `test_jgbw_start_guard`). The result mapping, result feed, lead-in and forced-mode tests
were ported to `test_native/test_ble_result.cpp`, the screen, phase and period tests to `test_native/test_ble_screen.cpp`. 12e removed
`docs/GLINK-PROTOCOL.md` and rewrote the docs. Not removed: Profile Dose, `USER_PROFILE_COUNT` 4, the PROFILE page, "Remove GaggiMate profile",
`grind_size.*`, `grind_rpm.*`. The jaapp-gbw service is created last in `create_stack()`, so with GLink gone its attribute handles move (the
service is found by UUID and name; a client with a cached GATT table needs a refresh). The `ble_vocab` error enum still holds `CONFLICT`,
`PROFILE_READ_ONLY` and `PROFILE_NOT_SET`, which jaapp-gbw never sends; removing them would change the numbering.

**Migration.** The "GaggiMate link" toggle was stored as `bluetooth/glink`; it is now `bluetooth/jgbw_link`. `UiSettings::migrate_link_setting()`
(`system/ui_settings.*`, host-tested in `test_ui_settings.cpp`) runs once in `main.cpp` setup, right after the settings store is attached and
before anything reads the toggle, never from a periodic task. If the marker `bluetooth/link_mig` is 1 it does nothing. Otherwise, when `glink`
exists, it copies the value to `jgbw_link` (unless that key exists already), erases `glink`, then writes the marker; the order copy, erase,
marker makes an interrupted run safe, and a failed write returns false and repeats at the next boot. Presence is detected with two reads
with opposite defaults, because `get_bool` cannot tell an absent key from a stored false. No other key is touched: `weight3`, `time3`,
`gsz0..3`, `rpm0..3`, `profile` and the selected profile stay as stored. The retired plugin's NVS keys on a GaggiMate (`gl_a`, `gl_ad`, `gl_n`,
`gl_sd`) are orphans that nothing reads; an NVS erase removes them.

**Downgrade.** Flashing an older firmware after the migration makes the toggle fall back to off, because the old firmware reads `glink`, which was
erased. Off is the safe direction. When the new firmware is flashed again, the marker is still set, so a `glink` key the old firmware wrote in
between is ignored and the toggle stays as it was.

## Bluetooth link readout and TX power (chg027)

The Bluetooth page shows the grinder's live **Signal** (how strongly it hears the connected device) and **TX power** (what it sends with), and a four-position **TX power** slider: Low 0 dBm, Medium +9 dBm (factory, default), High +15 dBm, Max +20 dBm. The setting is NVS `bluetooth/tx_power` (0..3, absent = Medium) and is also the web field `ble_tx_power` (Settings, group Device, "Bluetooth power"). `/api/diagnostics` gained `ble_rssi_dbm` and `ble_tx_dbm`, and the Health card shows them. The user-facing description is in `docs/DOC.md` ("Signal and TX power").

### Design

- **Presets.** `src/bluetooth/ble_tx_power.*` is pure (no Arduino, NimBLE, UI or heap) and host-tested: stored 0..3 maps to ESP-IDF levels 8, 11, 13, 15 (N0, P9, P15, P20) and to 0, +9, +15, +20 dBm through the level table in `ble_disconnect.*`. Anything outside 0..3 reads as Medium.
- **Untouched devices make no radio call.** Medium is the stack default (`ESP_PWR_LVL_P9`), so a device that never changed the slider never calls `esp_ble_tx_power_set*`. An explicit Medium after another choice does call it. `create_stack()` logs `BLE: stack default is N dBm, Medium assumes +9 dBm` once, at the first Bluetooth start after boot, when the stack's default differs.
- **Single apply path.** The UI and the web panel only store the wanted preset in an atomic (`BluetoothManager::set_tx_power_preset`). Every caller goes through `UIManager::refresh_ble_tx_power_setting()` on the UI task: `UIManager::init` (boot, before `enable_during_bootup`), `MenuUIController::handle_setting_slider` on release after a successful store, and `PortalUIController::apply_to_screen` when `PF_BLE_TX_POWER` was written. While the slider is dragged only its label changes.
- **The Bluetooth task is the only radio writer.** `BluetoothManager::tx_power_tick()`, called from `handle()` after the `!ble_enabled` return, is the only code that calls `esp_ble_tx_power_set` or `esp_ble_tx_power_set_enhanced` (guarded by `tools/tests/test_ble_tx_power_guard.py`). It sets the DEFAULT and ADV powers, and while connected the connection power (`ESP_BLE_ENHANCED_PWR_TYPE_CONN`, falling back to `CONN_HDL0 + id` for connection ids up to 8). A new connection gets the connection power re-applied (link epoch). A change is applied once: a failed call is logged once per change and not retried in the 20 ms loop.
- **Read-back.** `radio_diag_tick()` samples once per second (`RADIO_SAMPLE_INTERVAL_MS` 1000): the RSSI of the connected client through `ble_gap_conn_rssi`, and the TX power as the radio reports it (connection type while connected, ADV when touched and not connected, DEFAULT when untouched, because a power type that was never set may report P3). Results go to two atomics (`INT16_MIN` = unknown) that the UI and web tasks read. Nothing is measured while the stack is not serving, so TX power is unknown while Bluetooth is off.
- **Serial log.** The existing lines are unchanged in wording and cadence (`BLE: TX power +9 dBm` once per connection, `BLE: RSSI -NN dBm, conn handle N` every 5th sample, the failure line once per connection). New: `BLE: TX power preset <name> (<dBm>), rc a/b/c` once per change (`rc a/b/-` when not connected) and the stack default line.
- **Setting survives disable and enable.** `shut_down_active()` clears the two readings but keeps the applied preset; the next enable re-applies a pending change.

### Decisions (non-obvious)

- **A2, what Signal means.** RSSI is how strongly the grinder hears the other device. The grinder's TX power does not move it; the grinder's TX power affects how the other device hears the grinder. The on-screen text and the docs say so, and the effect is checked on the peer (for example with nRF Connect). Use the peer side to judge the effect.
- **A3, which powers are set.** DEFAULT and ADV on every change, and the connection power while connected. Scan and initiator power are not touched (NimBLE, legacy advertising, Arduino-ESP32 3.3.2 on IDF 5.5). `BLEDevice::getPower` is not used: it maps N3 wrongly.
- **A4, live-connection change not proven offline.** The code reads the power back and displays what the controller reports. Whether the peer actually sees a change on an open connection is the bench check (below). If the read-back changes but the peer's RSSI does not, the first suspect is the connection-power call in `tx_power_tick()`, not the UI.
- **A5, Max.** +20 dBm may exceed the EU 2.4 GHz EIRP limit with the PCB antenna and draws the most current. The user accepted it. It is documented once (DOC.md) and there is no firmware gate, so no compile flag or kill switch.
- **Signal uses the WiFi words.** The Bluetooth signal row on the touchscreen and the web Health card reuses `wifi_signal_text()` / `wifi_rssi_quality()` (Excellent from -55 dBm, Good from -67, Fair from -75, Weak below). This is the WiFi scale, not a link-quality guarantee: a working BLE link at about -76 dBm or lower reads Weak.
- **Sampling at 1 Hz.** Each read is a controller (HCI) command while a client is connected. If that shows up as link instability on the bench, lower `RADIO_SAMPLE_INTERVAL_MS` to 2000; the displayed value then lags by up to 2 s.
- **Display failure.** `UIManager::init` returns before the refresh call when there is no display, so the stored preset is not applied that boot and the radio stays at the stack default (Medium). This is accepted: without a display the slider and the web panel cannot change it either.
- **Diagnostics encoding.** `ble_rssi_dbm` is a whole dBm from -127 to 0 or `null` (no client, no fresh sample, failed read, or the controller's 127). A 0 reading is hidden on the Health card, as the WiFi RSSI is (0 means "unknown" there too). `ble_tx_dbm` is -24 to +20 or `null` while Bluetooth is not serving; 0 dBm (Low) is a real value and is shown.
- **The web field has no login.** Like the other web settings, anyone who can reach the panel while the Web interface is on can set Low (which weakens the Bluetooth link) or Max. The touchscreen can change it back. There is no extra confirmation. This is not a security control, and no document calls it one.

### Sizes

| Reply | Measured in the native build (worst-case fixtures) | Buffer |
|---|---|---|
| `GET /api/schema` | 2358 bytes, all 21 fields (the Python mirror writes min/max/step as `15` where the firmware writes `15.0`, so it gives 2334) | 4096 (`PORTAL_SCHEMA_JSON_MAX`) |
| `GET /api/settings` | 506 bytes with every value at its longest (about 510 at most by the per-field bound); the defaults are 482 bytes | 1024 (`PORTAL_VALUES_JSON_MAX`) |
| PATCH reply | 902 bytes with all 21 keys adjusted and a 24-character name with `address` (about 905 at most by the per-field bound) | 1024 (`PORTAL_VALUES_JSON_MAX`) |
| `GET /api/diagnostics` | 290 bytes worst case, 13 members | 384 (`PORTAL_DIAGNOSTICS_JSON_MAX`, was 320) |

The diagnostics buffer went from 320 to 384 bytes because the two Bluetooth members lengthen the worst case from 253 to about 290 bytes. The route is additive (no new route, handler slot count unchanged at 13 of 16, contract version unchanged).

### Not verified on hardware

Not yet run on hardware (plan step 7, bench on COM15 grinder and COM16 GaggiMate screen, never COM17). Planned checks: untouched device reads "+9 dBm" with no preset log; each position reads back while disconnected (`+N dBm (setting)` while Bluetooth is off) and nRF Connect's RSSI steps from Low to Max; a change while connected reads back within about 1 s, the link stays up and the peer's RSSI changes (A4; if not, the `CONN_HDL0` fallback path is the one to check); reconnect, Bluetooth off and on, and reboot re-apply the stored preset; Max current and the Health card with a real grinder. Result: **not yet run on hardware**.

### Not in this change

Other BLE parameters (connection interval, supervision timeout, latency, PHY, MTU), scan and initiator power, LE Power Control, per-client power, WiFi TX power, antenna selection, RSSI history or graphs, RSSI in the BLE sysinfo characteristics, and web control of the Bluetooth Enabled and GaggiMate link switches.

## Screen demo (chg029)

Bench aid for converting screens to EEZ Studio: a display-only build that shows a fixed list of 83 scenarios (63, plus the five Bluetooth page states added in chg029-M3, the ten WiFi page states of chg029-M4 and the five arc-family stress states of chg029 Batch 2) (every converted-to-be screen and menu page in its dynamic states) so the user can photograph "before" and "after" sets on the grinder. Env `waveshare-esp32s3-touch-amoled-164-eez-demo` (flag `DEBUG_EEZ_SCREEN_DEMO`, extends the main env, sets nothing else; replaces the chg028 pilot env). Code: `src/ui/eez_demo.{h,cpp}`, small hooks under `#if DEBUG_EEZ_SCREEN_DEMO` in `ui_manager.*`, `menu_screen.*`, `menu_widgets.cpp`, `menu_screen_settings.cpp`, `menu_screen_wifi.cpp`; guard `tools/tests/test_eez_demo_guard.py`.

- **Stepping (no touch needed, nothing drawn on the screen so photos stay clean):** BOOT button (GPIO0): short press next, press over 0.7 s back. Serial: `n` next, `p` back, `r` show again, `l` list, `<number>` + Enter jump, `h` help. Each step prints `[EEZ-DEMO] n/N <name>`. On menu pages "next" first scrolls the page one screen down (name gets `(scrolled k)`), then moves on; "back" scrolls up first. `-DDEBUG_EEZ_DEMO_AUTO_MS=<ms>` auto-advances. No on-screen NEXT button (the plan's idea): it would sit in every photo.
- **Safety by construction:** (1) `UIManager::init()` does not call `register_controller_events()`, so no controller binds anything: the START button, Confirm/Cancel, +/-, the READY swipes and long press are inert; (2) `UIManager::update()` returns at once: no controller runs, the web panel and GaggiMate mailboxes are never served (reads answer 503), auto-start is never evaluated, the screen never dims; (3) `menu_ui::bind_event()` binds nothing and the radio callback is a no-op, so the menu keeps only lv_menu's own page and back navigation; the BLE WiFi-provisioning window is not opened and the WiFi page does not open its NVS namespace; (4) `Grinder::lock_out()` at start is belt and braces: it refuses motor starts while set, but `unlock()` runs after a failed update (`ota_handler.cpp`, `update_guard.cpp`, `task_manager.cpp`), so the real guarantee is that the demo has no start path; (5) the demo calls only screen display APIs, `switch_to_state()` and `show_confirmation()` with no callbacks (the guard test whitelists receivers and methods and derives the forbidden names from the motor, grind, settings, network and UI-controller headers). Nothing writes NVS: `GrindingScreen::set_layout()` (stores the layout) is never called, so the grind scenarios show the layout saved on the grinder (arc by default).
- **Scenarios** (order = photo order): READY pages (single, double, custom, menu page, time mode, grind line, PROFILE page with the dose, menu with it), Edit (grind line, none, time mode), Grind (47 percent, TARE, time mode, complete weight/time, error, long error), Purge confirm (short, long, ticked), Confirm (two buttons warning/accent/own captions, single-button warning/error/calibration/success, long scrolling), OTA progress (0, 47, 100, Exporting Data), Blocking overlay (plain, two-line, STOP), Calibration (4 steps plus noise variants), Auto-Tune (console empty/lines/full, success, failures), Update failed (build, version, none), Menu (main list and every page, Bluetooth with the GaggiMate row). Add new scenarios at the end of their group in `EezDemo::table()`.
- **Menu hooks:** `MenuScreen::debug_open_page(int)` (0 root, 1..10 pages; shows the root list and opens the page like a user, scrolled to the top) and `debug_scroll_step(int)`. The page open still calls the `MenuNav` page-changed callback (`MenuScreen::on_page_changed`), so it runs as on the grinder: statistics refresh (Data and Stats, with the LOADING STATISTICS overlay), scale reset, an unhandled `MENU_SCALE_OPEN` (log only) and the WiFi window check (no BLE provisioning window in the demo). Read or display only.
- **Not for grinding:** BLE, WiFi push and the web server still run in the demo image, so a BLE or WiFi update can replace it. Bench use only; flash the normal image afterwards.
- **Limits:** the demo shows the state of the real firmware objects (profile names, saved grind layout, board, Bluetooth state) except where a scenario sets text; Info and Diagnostics show live sensor readings; WiFi shows the "not set up" state (scenarios 69-78 show made-up WiFi variants); the chart layout of the grind screen is not reachable without an NVS write.

## EEZ Studio pilot (chg028)

Feasibility pilot: the layout of `OtaUpdateFailedScreen` lives in `eez/ui.eez-project` (EEZ Studio 0.27.1, GPLv3); the generated C is committed in `src/ui/generated/` and compiled into the one firmware image. Behaviour stays in the screen class and its controller. Status: builds and passes all host/native tests; **look on the device not yet verified** (bench env `waveshare-esp32s3-touch-amoled-164-eez-demo`, see "Screen demo (chg029)").

- **Export:** `python3 tools/eez/export.py` runs Studio headless (`--build-project`, an undocumented flag) on a temp copy, normalises to LF, strips `#include "ui.h"` and writes `src/ui/generated/MANIFEST.json` (SHA-256 of every generated file and of the project). `--check` verifies this offline (no Studio, used by `tools/tests/test_eez_generated_guard.py`). `ELECTRON_RUN_AS_NODE` is removed from the child environment (otherwise Studio runs as plain node and rejects the flag). The exit code is not trusted: stdout must contain "Build successfully finished" and no error line. Override the Studio path with `EEZ_STUDIO_EXE`.
- **Adopt design:** EEZ pages are top-level screens, ours are child panels. The page has one container `ota_failed_panel`; `create()` calls `create_screen_ota_update_failed()`, reparents the panel to `lv_screen_active()`, deletes the empty temporary screen and nulls its `objects` slot. Public interface of the class is unchanged.
- **LVGL gap:** Studio offers LVGL 9.3-9.5 only; the project is pinned to 9.6.0. The project is set to 9.5.0 and the generated code compiles clean against 9.6.0.
- **Rules kept:** never call `create_screens()` (re-inits the theme) or `ui_init()` (v8 names). `ui.c/h` and `images.c/h` are removed from the project (`lv_img_dsc_t` is a v8 name under `LV_DISABLE_API_MAPPING`; a screen needing images must normalise it first). Studio emits `lv_obj_add_flag`/`remove_flag`/`clear_flag` for non-default widget flags; `export.py::normalise_flags` rewrites them (chg029 0A) to the dedicated per-flag setters (table `FLAG_SETTERS`, confirmed against the 9.6.0 dispatch body of `lv_obj_add_flag` in `lv_obj.c`): add = `true`, remove/clear = `false`, `A | B` = one call per flag in written order, comments and strings untouched, idempotent. LAYOUT_*, WIDGET_*, USER_* flags and unknown names fail the export.
- **Colours:** Studio writes `lv_color_hex(0x..)` literals (project `colorFormat` BGR emits plain RGB hex, equal to `theme.h`). A guard checks every literal against `THEME_COLOR_*`. The project's `colors` list and the theme's value list hold every `THEME_COLOR_*` of `theme.h` (incl. the new `THEME_COLOR_TRACK` 0x333333 and `THEME_COLOR_MUTED` 0x888888); `python3 tools/eez/export.py --sync-colors` rewrites them offline (run it after any `theme.h` change, then export; guards fail on drift). Pick colours from this list in Studio.
- **Multi-page (chg029 0A):** one `userPage` per screen, each with one screen widget holding one container `<prefix>_panel`; every identifier carries the page prefix (registry `PAGE_PREFIXES` in `tools/tests/test_eez_generated_guard.py`; register a page there before adding it). Every converted screen calls `adopt_eez_panel(objects.<page>, objects.<prefix>_panel)` (`src/ui/ui_helpers.*`) once in `create()`; guards enforce adopt use, no widget construction in converted `.cpp` files (allowlist `WIDGET_CREATE_ALLOWLIST`), explicit border/padding/bg opacity on every root panel, project display size = `hardware.h`. Studio's Chromium log lines (`[pid:date:ERROR:...]`, e.g. cache locked by a running Studio) are ignored by the export's error check.
- **Cost:** builds #818 vs #816: flash +248 B, RAM +16 B, no new warnings (the only warnings are the old WebServer, autotune and update_server ones).
- **Licence:** the project started from the MIT template in eez-open/eez-project-templates (LVGL-9.0); Studio is GPLv3 and its generated code is the user's. EEZ Flow (`eez-flow.*`) is not used. Nothing from GaggiMate (CC BY-NC-SA) may be copied or read.
- **Editing:** see "Editing the UI in EEZ Studio" in `docs/DEVELOPMENT.md`. Never hand-edit `src/ui/generated/`.

### Batch 1: Confirm and Purge confirm (chg029)

`ConfirmScreen` and `PurgeConfirmScreen` are built from the pages `confirm` and `purge_confirm` (prefixes `confirm_` and `purge_confirm_`); their `create()` is the generated builder plus `adopt_eez_panel` plus pointer copies. Public APIs, controllers and `UIManager` are unchanged.

- **Stays in C++:** title text and colour, confirm button colour and texts, the null `cancel_text` hide toggle (a hidden button leaves the flex row, so the confirm button takes the full width), `lv_label_set_text` (not the if-changed helper) as before, the checkbox reset on `PurgeConfirmScreen::show()`, `lv_obj_move_to_index(screen, -1)`, and `lv_obj_update_layout` plus `lv_obj_scroll_to_y(.., 0)` on the message container at creation.
- **Shared styles (project `lvglStyles`):** `dialog_row` (transparent flex row, space-between, gap 10) and `dialog_button` (radius 20, neutral bg, white 28 pt text, no border, pad_hor 20) replicate `create_dual_button_row` / `style_as_button`; the hand-written helper is unchanged (Edit, Calibration, AutoTune still use it) and must stay equal to these two styles until Batch 3. Studio emits them lazily in `styles.c` (`add_style_<name>`, one `lv_malloc`ed `lv_style_t` per style, never freed). They sit below the widget's local styles, like the theme sits below the original local styles, so the final look is identical.
- **Differences from the hand-written code that are not visible:** initial label texts are "" (were LVGL's "Text") until `show()`; labels use `lv_label_set_text_static` for the initial text (`lv_label_set_text` later copies as before); the checkbox indicator scale is set as `transform_scale_x/_y 200` (what `lv_obj_set_style_transform_scale` does); every widget gets `lv_obj_set_pos(0, 0)`; the Purge panel height is the literal 336 (456 - 120) instead of `vertical_resolution - 120`, guarded against `hardware.h` (`test_purge_confirm_panel_height_leaves_the_button_area_free`).
- **Demo coverage (`eez_demo.cpp`, unchanged):** Purge confirm scenarios 19-21 of 63 (68 since chg029-M3, 78 since M4) (short, long scrolling, ticked), Confirm 22-29 (two buttons warning/accent/own captions, single button warning/error/calibration/success, long scrolling message).

### Menu navigator (chg029-M1)

`lv_menu` is gone. The menu frame and the root list are EEZ pages; the 10 sub-pages are still hand-written (they move in M2-M6).

- **Pages in the project:** `menu_frame` (`menu_frame_panel` > header with `menu_frame_back_btn` + chevron label, `menu_frame_title`, `menu_frame_spacer`; `menu_frame_content`) and `menu_main` (`menu_main_panel` > 3 section separators + 13 rows `menu_main_row_*`). Shared project styles: `menu_row`, `menu_row_chevron`, `menu_separator`, `menu_separator_line`, `menu_separator_label`. Colours are literal hex equal to `theme.h`.
- **`MenuNav` (`screens/menu_nav.*`):** page enum (order = `debug_open_page` index), one page visible at a time (`lv_obj_set_hidden`), `open(page)`, `show_root()`, `back()` (false at the root list: the caller raises `MENU_BACK`), a page-changed callback after every change, titles in a C++ table. Sub-page containers are built by `build_column_pages()` (the look of an `lv_menu_page`: width 100%, height content with `flex_grow` 1, flex column, no padding, no gap, no background, no border, vertical scroll). A page keeps its scroll position while hidden, as before (`lv_menu_set_page` only reparents).
- **`MenuScreen`:** `create_menu_ui()` runs the generated builders and `adopt_eez_panel(.., parent)` (frame onto the active screen, root list onto `menu_frame_content`). `kMainRows[]` (the one source) maps each `menu_main_row_*` to a page or an action event and the member that keeps the row (`scale_item`, `cal_button`, `autotune_button`, `motor_test_button`). The page-changed duties are unchanged: refresh statistics on Data/Stats, open the Scale page (`MENU_SCALE_OPEN` tares), open/close the WiFi provisioning window. `get_tabview()` became `get_nav()`.
- **Fix-ups in C++:** `lv_obj_set_ext_click_area(back button, 200)`; the spacer gets the back button's width and height after one layout pass (centres the title); the row press colour is `#aaaaaa` at 20% (lv_menu used the grey palette 500 at 20%).
- **Walk and demo:** `menu_walk_debug.cpp` opens pages through the named rows and leaves through `menu_frame_back_btn`; the demo hooks are unchanged in behaviour.

### Menu pages Display, Grind Settings, Hardware board (chg029-M2)

The first table-driven pages are EEZ pages: `menu_display`, `menu_grind`, `menu_board` (prefixes `menu_display_`, `menu_grind_`, `menu_board_`). Layout, texts, fonts, spacing and the look of the selected radio button live in `eez/ui.eez-project`; `MenuScreen::create_menu_ui()` runs the generated builders, adopts each panel into `menu_frame_content` (`adopt_eez_panel(.., content)`) and registers it with `MenuNav` before `build_column_pages()` fills the pages that are still hand-built. `menu_screen_display.cpp` and `menu_screen_grind.cpp` are gone; `menu_screen_board.cpp` keeps only `update_board_page()` (the live "Detected:" text, slot `menu_board_status_value`).

- **Naming (the contract between Studio and C++):** switch `<page>_sw_<enum_lower>` with text slot `_label`; slider `<page>_sl_<enum_lower>` with `_label` (shows the position text at run time; its static Studio text is the table's `row_label`); radio group container `<page>_rg_<enum_lower>` whose children are exactly the option buttons `_opt0..N-1`, each with a label `_opt<i>_label` (static text = table option text). Examples: `menu_grind_sw_auto_start`, `menu_display_sl_screen_dim_timeout`, `menu_board_rg_board_override`. Decorative widgets (descriptions, separators, rows) have no identifier and no `objects` slot.
- **`menu_bindings.cpp`:** four plain `switch` functions, `toggle_slot`, `slider_slot`, `slider_label_slot`, `radio_slot`, one `case` per enumerator returning `objects.<id>`, no `default` (a new table row without a case stops the build via `-Wswitch`). `MenuScreen::bind_setting_widgets()` runs once after the pages are adopted: for each enumerator it fills `setting_toggles_[]` / `setting_sliders_[]` / `setting_slider_labels_[]` / `setting_radios_[]` (controllers and getters unchanged), sets the slider range from the table min/max, the 20 px touch area on switches and sliders, and the events through `bind_setting_toggle/slider/radio` (`menu_screen_settings.cpp`; `bind_event` binds nothing in the screen demo). An enumerator whose page is still hand-built (Bluetooth: BLE_STARTUP, JGBW_LINK, BLE_TX_POWER; Logs & Data: LOGGING) returns `nullptr`; its hand-built page still uses `create_setting_toggle_row/slider_row`. The guard keeps these in `PENDING_BINDINGS`; remove an entry in the batch that converts its page.
- **Radio groups:** `create_radio_button_group` is replaced by `attach_radio_group(group, count, initial, callback, user_data)` (`ui_helpers.*`): the first `count` children of the group are the options, a click moves the selection and calls the callback, `radio_button_group_get_selection/_set_selection` are unchanged. The selected button carries `LV_STATE_CHECKED`; its look (`#ff3d00`) is the CHECKED selector of the shared style `menu_radio_button`, no longer a local `bg_color` set from C++.
- **Shared project styles added:** `menu_setting_row` (toggle and slider card), `menu_slider` (black track, invisible knob; the indicator colour is a local style of each slider), `menu_radio_button`, `menu_radio_group`, `menu_description`, `menu_description_text`, `menu_data_row`, `menu_data_name`, `menu_data_value`; the separator styles come from M1. Colours are literal hex equal to `theme.h`.
- **Guard (`tools/tests/test_eez_menu_guard.py`, rules 1-3 now run on the real tree):** every enumerator has a case; the identifier exists with the right widget type and the name `<page>_<sw|sl|rg>_<enum_lower>`; `slider_label_slot` returns `<slider>_label`; Studio text of every toggle/slider label equals the table text and each radio option's text equals the table option text (edit the table, not Studio); a radio group has exactly `count` button children and nothing else; mutation tests per rule.
- **Not in Studio / still C++:** the page titles (`MenuNav`), slider range, ext click areas, events, state (switch checked, slider position and label text, radio selection) and the board text. `SliderSettingDef::color` is still read by C++ (the hand-built Bluetooth TX power row in `menu_screen_settings.cpp`) until M3; `RadioSettingDef::width/height` is no longer read (the Studio widgets carry the sizes). Both table fields go in M7, together with the table's golden test column. Until then nothing guards Studio button sizes or slider colours against the table's `width`/`height`/`color` (accepted drift until M7).
- **Walk env:** every safe table row of these pages is driven through its real event path and checked against raw NVS: Display brightness x2 and the new dim/off timeout sliders, Grind swipe/auto-start/auto-return toggles, grind mode and purge mode radios, purge amount and freshness sliders. BLE_STARTUP is driven too (on the Bluetooth page). Skipped: BOARD_OVERRIDE (changes the next boot's pins), JGBW_LINK (starts the BLE stack), BLE_TX_POWER (drives the radio, M3); `WALK_SKIPPED_SETTINGS` in `tools/tests/test_menu_walk_guard.py` pins this list. The slider label is read through `MenuScreen::get_setting_slider_label()`.
- **Known look differences (not pixel differences at rest):** a radio selection change now fades the button colour over the theme's 80 ms transition (state change) instead of switching at once; pressing the already selected radio button shows the theme's checked-and-pressed shade instead of the pressed shade. Everything else is call-for-call the old style set.

### Menu pages Bluetooth and Logs & Data (chg029-M3)

`menu_bluetooth` and `menu_data` (prefixes `menu_bluetooth_`, `menu_data_`) are EEZ pages, adopted into `menu_frame_content` like the M2 pages. `create_bluetooth_page` and `create_data_page` are gone; `MenuScreen::bind_bluetooth_widgets()` (`menu_screen_bluetooth.cpp`) and `bind_data_widgets()` (`menu_screen_data.cpp`) copy the named slots into the members and wire the events. Every table row now sits on an EEZ page: the `PENDING_BINDINGS` lists in the guard are empty (the mechanism and its fixture tests stay), `toggle_slot`/`slider_slot`/`slider_label_slot` return real slots for BLE_STARTUP, JGBW_LINK, LOGGING and BLE_TX_POWER, and `MenuScreen::create_setting_toggle_row/_slider_row` (the hand-built table rows) are deleted. `SliderSettingDef::color` is no longer read by any code (the TX power track colour `#00aaff` is the INDICATOR style of `menu_bluetooth_sl_ble_tx_power` in Studio); the field and its golden test column go at M7.

- **Named slots (C++-driven):** Bluetooth: `menu_bluetooth_sw_enabled` (the Enabled switch, event `BLE_TOGGLE`, not a table row), `menu_bluetooth_status` and `menu_bluetooth_timer` (status and auto-disable labels, shown/hidden and filled by C++), `menu_bluetooth_signal_value`, `menu_bluetooth_tx_value` (the values of the two stacked data rows), `menu_bluetooth_btn_remove_dose` (hidden at creation, `set_dose_profile_row_visible()` shows it while a Profile Dose exists, event `MENU_REMOVE_DOSE_PROFILE`). Logs & Data: `menu_data_sessions_value`, `menu_data_events_value`, `menu_data_metrics_value`, `menu_data_btn_purge`, `menu_data_btn_reset`. Table rows: `menu_bluetooth_sw_ble_startup`, `_sw_jgbw_link`, `_sl_ble_tx_power` (+ `_label`), `menu_data_sw_logging` (+ `_label`). The not-stored snap-back of the TX power slider lives in `MenuUIController::handle_setting_slider` and is unchanged (it calls `refresh_setting_sliders()`, which reads the same `setting_sliders_[]`).
- **New shared styles:** `menu_button` (`style_as_button` on a button: radius 20, neutral fill, white 28 pt, no border, pad_hor 20; the fill is a local style per button), `menu_data_row_stacked` and `menu_data_value_stacked` (`create_data_label(.., stacked)`). The later menu pages (M4 to M6) reuse them.
- **BleStatusView seam (QM4):** `src/ui/ble_status_view.{h,cpp}` is pure (no Arduino/LVGL; compiled into the native env): `ble_status_view_build(BleStatusInput, BleStatusView*)` returns the Enabled switch state, the status text and visibility (`GaggiMate: listening/connected/linked`, `Advertising`/`Connected`, hidden when off), the timer text (`Auto-disable in: N min`, FULL mode only), the signal text (`wifi_signal_text` or `--`) and the TX text (read-back, else `<preset dBm> (setting)`, else `--`). `MenuScreen::update_ble_status()` fills the input from the `BluetoothManager` and calls `apply_ble_status_view()`; a hidden label keeps its last text as before. The screen demo uses the same apply path through `MenuScreen::debug_show_ble_variant(0..4)` (advertising, connected, GaggiMate link listening, linked, off), added as scenarios 64-68 after the old Menu group; scenarios 1-63 and their behaviour are unchanged (including "Menu: Bluetooth with GaggiMate profile row").
- **Walk env:** the Bluetooth (Startup) and Logs & Data (Logging) toggles are driven through the named slots as before; Enabled, GaggiMate link, TX power, Remove GaggiMate profile, Purge Logs and Factory Reset stay untouched (`WALK_SKIPPED_SETTINGS` unchanged).
- **Fix-ups in C++:** the 20 px touch area on the Enabled switch (the table switches get it in `bind_setting_widgets`), the hidden Remove button, the slider range from the table, all events.

### Menu page WiFi (chg029-M4)

`menu_wifi` (prefix `menu_wifi_`) is an EEZ page, adopted into `menu_frame_content` like the M2/M3 pages. `create_wifi_page` is gone; `MenuScreen::bind_wifi_widgets()` (`menu_screen_wifi.cpp`) copies the named slots into the members and wires the events. The page has no table rows (Receive, Web, Confirm and Beta are not `menu_setting_table` rows: their state lives in `WiFiManager`, their events are `WIFI_*_TOGGLE`).

- **Named slots (C++-driven):** values `menu_wifi_status_value`, `_network_value`, `_ip_value`, `_signal_value`, `_name_value`, `_installed_value`, `_latest_value`; blocks (visibility) `menu_wifi_setup_block`, `_manage_block`, `_confirm_block`, `_ble_warning_block` (+ `_text`), `_listen_block` (+ `_text`), `_web_block` (+ `_text`), `_notice_block` (+ `_text`); switches `menu_wifi_sw_receive`, `_sw_web`, `_sw_confirm`, `_sw_beta` (each + `_label`); buttons `menu_wifi_btn_forget`, `_btn_check` (+ `_label`), `_btn_install` (+ `_label`, wrapped in two centred lines). The old "hide the parent of the label" hacks are gone: the container and the label each have a slot. Everything else on the page (intro, section captions, descriptions, the four switch rows' captions, the button captions and their margins, the DISABLED look of Check and Install (50% fill), the colours of the warning (`#cc8800`), listen/web (`#00aa00`) and notice (`#cc8800`) texts) is static and editable in Studio. Shared styles from M2/M3 (`menu_description*`, `menu_setting_row`, `menu_data_row*`, `menu_button`, separators) are reused; no new style.
- **WifiPageView seam (QM4):** `src/ui/wifi_page_view.{h,cpp}` is pure (no Arduino/LVGL; compiled into the native env, `test_native/test_wifi_page_view.cpp`). `wifi_page_view_build(WifiPageInput, WifiPageView*)` returns the status text and tone, network/IP/signal/name texts, the setup/manage/confirm/BLE-warning/listen/web visibilities with the listen and web texts, the Receive/Web/Confirm/Beta switch states with the greyed-out flag, and the Firmware section (the existing pure `pull_page_view()` embedded as `firmware`). Rules kept from the old code: without credentials the state is NO_CREDENTIALS whatever the radio says, Receive and Web are off and all three switches greyed (Confirm keeps its stored value), the listen and web texts need the server up AND their own switch, Confirm's block follows the Receive switch as it is shown (not the stored setting), and a hidden listen/web text keeps its last text. `MenuScreen::update_wifi_page()` fills the input from `WiFiManager`, `UpdateServer` and `UpdatePull` (all cached reads, no NVS) and applies the view (`apply_wifi_view`); `update_wifi_firmware()` (a tap refusal) still touches only the Firmware section. Switch states are applied on page entry only (`apply_wifi_update_toggles`, as before), and the Beta state is read from NVS on page entry only (`WiFiManager::beta_channel()` opens the namespace, so it is never read per frame).
- **Unchanged on purpose:** `sync_wifi_provisioning_window()` (window = menu visible and WiFi page current; the demo never opens it and never calls `reload_wifi_page()`), the page-change/show/hide hooks, all events (`WIFI_FORGET` confirm flow, `WIFI_CHECK_UPDATE`, `WIFI_INSTALL_UPDATE` and its dialog, the toggles), the controllers (`menu_controller_wifi.cpp`) and `MenuScreen`'s public getters. The HTTP task and `UpdatePull` worker still never touch LVGL: they only change `WiFiManager`/`UpdatePull` state that the UI task reads.
- **Demo:** `MenuScreen::debug_show_wifi_variant(0..9)` (display only; it never calls `WiFiManager`, the server or the update engine) adds scenarios 69-78: not set up with Bluetooth off, not set up, connecting, connected, connected with Receive and Web on (Confirm shown, listening and web texts), waiting to retry, update available (long version, Receive on with Confirm off, beta on), check failed, checking with a refused tap, install failed with Bluetooth off. Scenarios 1-68 are unchanged, including "Menu: WiFi (not set up)" (the real page); opening the WiFi page by `debug_open_page` first resets the switches to the cached RAM state so a variant never leaks into it.
- **Walk env:** unchanged. The WiFi row stays skipped (entering the page opens the BLE provisioning window, which changes the Bluetooth stack's behaviour); Forget WiFi, Receive, Web, Confirm, Beta, Check and Install are not driven (`WALK_SKIPPED_SETTINGS` has no WiFi entries: those widgets are not table rows).
- **Look differences:** none intended (strict parity). The Studio widgets carry the same sizes, paddings, margins and colours as the old helper calls.

### Menu pages Info, Lifetime Stats and Diagnostics (chg029-M5)

`menu_info`, `menu_stats` and `menu_diag` (prefixes `menu_info_`, `menu_stats_`, `menu_diag_`) are EEZ pages, adopted into `menu_frame_content` like the M2-M4 pages. `create_info_page`, `create_stats_page` and `create_diagnostics_page` are gone; `MenuScreen::bind_info_widgets()`, `bind_stats_widgets()` (`menu_screen_data.cpp`) and `bind_diagnostics_widgets()` copy the named slots into the existing members and wire the events. Only the Scale page is still hand-built (`MenuNav::build_column_pages()` now builds just that one). No new shared style: the pages reuse `menu_description*`, `menu_data_row*`, `menu_data_name/value*`, `menu_separator*` and `menu_button`; no view seam either (no display logic beyond the formatters and tones already in C++, so no new native test).

- **Named slots (C++-driven):** Info `menu_info_firmware_value`, `_build_value` (written once at creation from `BUILD_FIRMWARE_VERSION` and `BUILD_NUMBER`), `_instant_value`, `_samples_value`, `_raw_value`, `_uptime_value`, `_ram_value`. Stats `menu_stats_{total_grinds,shots,motor_runtime,device_uptime,total_weight,mode_grinds,avg_accuracy,total_pulses}_value` and `menu_stats_btn_refresh` (event `MENU_REFRESH_STATS`). Diagnostics `menu_diag_status_value`, `_cal_factor_value`, `_info` (the warning text, hidden by C++ at creation and shown by `update_diagnostics()`), `_btn_reset` (event `MENU_DIAGNOSTIC_RESET`), `_std_dev_g_value`, `_std_dev_adc_value`, `_noise_level_value`, `_motor_latency_value`. The static hint under the noise rows has the slot `menu_diag_calibration_hint` that C++ never reads (Studio gives an unnamed 260 px label an `objects.obj0` slot; naming it keeps `objectN` names out of the struct).
- **Stays in C++:** all formatters (`update_info`, `update_diagnostics`, `refresh_statistics`: unchanged, same `set_label_text_if_changed` / `lv_label_set_text` calls as before), the status (green OK / orange Warning) and noise level (grey OK / red Too High) colours (set only when the text changes), the info label's text and visibility, the events, the page-entry statistics refresh (`MenuScreen::on_page_changed`) and the once-per-second std dev update. Everything else (descriptions, separator captions, the two plain separators of the Info page, the row names, the button captions and the warning/hint colours) is static and editable in Studio.
- **Demo:** scenarios 1-78 are unchanged. Info and Diagnostics photos still vary with the live sensor values (instant weight, raw ADC, free RAM, std dev, calibration factor, motor latency); Lifetime Stats shows the stored statistics.
- **Walk env:** unchanged. The three pages are opened and left through their main rows as before. Refresh Stats and Reset Diagnostics are not driven (Reset clears the diagnostic state; Refresh Stats shows the LOADING STATISTICS overlay), and Purge Logs and Factory Reset stay unwalked.
- **Look differences:** none intended (strict parity): sizes, paddings, margins, fonts and colours equal the old helper calls.

### Arc family: OTA progress, Blocking overlay, Grind arc (chg029 Batch 2)

`OTAScreen`, `BlockingOperationOverlay` and `GrindingScreenArc` are built from the pages `ota_progress`, `blocking_overlay` and `grind_arc` (prefixes `ota_progress_`, `blocking_overlay_`, `grind_arc_`). Each `create()` / `init()` is the generated builder plus `adopt_eez_panel` plus pointer copies; public APIs, controllers and `UIManager` are unchanged. Shared project style `progress_arc` (arc: 12 px track `#333333` = `THEME_COLOR_TRACK`, 12 px indicator `#ff3d00` = `THEME_COLOR_PRIMARY`, no KNOB part) is used by both arcs; `dialog_button` (Batch 1) is reused for STOP with a local `#ff0000` fill.

- **56 pt font (decision F-B, probe P1):** the two labels inside the arcs are `ota_progress_percentage_font56` and `grind_arc_weight_font56`. Studio carries a 36 pt stand-in (the largest enabled size; the preview is smaller than the grinder), and the screen sets `lv_font_montserrat_56` on the label right after adopt. A guard (`custom_font_problems`) requires that override for every `*_font56` / `*_font60` identifier and forbids 56/60 in generated code. `src/font/*` is unchanged (no F-A, no flash cost).
- **Knob:** `lv_obj_remove_style(arc, nullptr, LV_PART_KNOB)` stays in C++ after adopt (Studio cannot express it). The shared style has no KNOB part, so nothing else touches it. The guard `POST_ADOPT_STYLE_CALLS` lists the only style calls these three files may make (`lv_obj_remove_style`, `lv_obj_set_style_text_font`; the overlay none).
- **OTAScreen:** the panel (100% x 80%, top-mid, pad 20, gap 30, flex column centred) is not clickable and has `IGNORE_LAYOUT`, both set in Studio. The duplicate `lv_obj_set_size` / `lv_obj_align` in `show_ota_mode()` / `show_data_export_mode()` are gone (the panel carries them); title, status, progress 0 and `show()` are as before, including the "Exporting Data" mode.
- **GrindingScreenArc:** the panel stays clickable (default; `GrindingUIController` attaches the layout-toggle click to `get_arc_screen_obj()`), and `grind_arc_profile`, `grind_arc_target` and `grind_arc_arc` have `clickableFlag` false in Studio (the old loop is gone; a guard pins panel true and the three children false). The cached texts (`profile_text`, `target_text`, `weight_text`), `last_progress` and `time_mode` logic are untouched; the project's initial texts equal their defaults ("DOUBLE", "Target: 18.0g", "0.0g").
- **BlockingOperationOverlay:** `init()` is still the creation point (before the screens): it adopts the overlay, does `lv_obj_move_to_index(overlay, -1)` (and on every show), registers the STOP click callback and hides the overlay. The STOP button is a child of the overlay (not the content container), `hidden` in Studio. Background `#000000` at `LV_OPA_80` (= `THEME_OPACITY_OVERLAY` 204; a guard pins both). The overlay panel itself is hidden in C++ (like every other converted screen) so the Studio preview shows it. The 240 px message width is still set at run time in `show_and_execute()` / `show_with_stop()` and not in Studio on purpose: `show()` leaves the label at its previous width, and a Studio width would change the first `show()` of a message. Both texts "" / "Please Wait..." are static labels. `blocking_overlay.cpp` keeps `lv_timer_create` (allowlisted; it is not a widget).
- **Differences from the old code that are not visible:** initial label texts are static strings (`lv_label_set_text_static`; the later `lv_label_set_text` copies as before), the overlay message starts as "" instead of LVGL's "Text", every widget gets `lv_obj_set_pos(.., 0, 0)`, the arc gets `lv_arc_set_value(0)` before its style, and the shared style objects sit below the (absent) local styles with the same selectors, so the final values are identical.
- **Demo:** scenarios 1-78 unchanged; 79-83 added: OTA progress with a long status text, overlay with a long message (with and without STOP), grind arc with a long profile name and long target text, grind arc with a three-digit weight. They use the existing helpers only (no motor, NVS or controller path).
- **Cost:** main #853 vs #850: firmware.bin +656 B (2,575,680 to 2,576,336), `objects_t` +19 pointers (+76 B RAM); demo #854 and walk #855 build; no new warnings (only the old WebServer, autotune and update_server ones). Native 1003 tests and pytest 1208 pass.

### chg029 fix batch 1 (from the demo #860 photo review)

Eight display fixes (F1-F8; scenario numbers = `EezDemo::table()` order, unchanged count of 83).

- **F1 grind line only for the dose profile:** `ReadyUIController::refresh_profiles()` and the EDIT case of `UIManager::switch_to_state()` format the grind size/rpm line only for `USER_DOSE_PROFILE_INDEX`; every other page gets "". Demo: scenario 6 is now "SINGLE page (time mode)", 7 shows the grind line on the PROFILE page, 9 is "Edit: Profile Dose with grind line" (scenario 10 stays the DOUBLE page without it).
- **F2 purge confirm buttons are captions:** in `PURGE_CONFIRM` the grind button shows the text CANCEL and the pulse button CONTINUE (14 pt labels `grind_label_` / `pulse_label_` in `GrindingUIController`, built hidden); the icons are hidden then and come back in every other state (`update_grind_button_icon()` / `update_button_layout()` set both sides on every call).
- **F3/F4 message areas (confirm, purge_confirm):** the message containers use `flex_main_place START` (the old CENTER put the first lines above the container top of a long message) and an explicit scrollbar mode AUTO. `layout_dialog_message()` (`ui_helpers`) centres a short message with top padding, resets the padding for a long one and scrolls to the top; called from `ConfirmScreen::show(...)`, `PurgeConfirmScreen::show()` and `set_message()` (when visible).
- **F5:** the "GaggiMate link" label is `flex_grow 1` at 24 pt (width = row minus switch; "GaggiMate" is 134.6 px at 24 pt, 157 px at 28 pt, so 28 pt cannot fit the 140 px that remain).
- **F6:** scenario 55 starts scrolled to the end so the Remove GaggiMate profile button is on screen (the button itself was always shown by `set_dose_profile_row_visible`); `MenuScreen::debug_scroll_step()` now updates the layout first.
- **F7:** the OTA progress panel is 100% high (was 80%) with 20 px row gap (was 30): up to four status lines fit without overflow. A short status now sits lower (the content is centred in the full screen).
- **F8:** on the grind arc page the profile label is one line (35 px, width 100%, DOT) and the target label two lines (54 px, width 100%, DOT), row gap 16: profile + target + arc = 289 + 2 x 16 = 321 px of the 325 px panel, so a long text is cut with "..." instead of pushing the arc onto the STOP button. A one-line target now sits in the top half of its 54 px box.

### Menu page Scale (chg029-M6)

`menu_scale` (prefix `menu_scale_`) is an EEZ page, adopted into `menu_frame_content` like the M2-M5 pages. It was the last hand-built sub-page: `MenuScreen::create_scale_page()`, `MenuNav::build_column_pages()` and its `make_column_page()` are gone, so every `MenuNav` page is now a project panel. `MenuScreen::bind_scale_widgets()` (`menu_screen_scale.cpp`) takes the TARE button and wires `MENU_SCALE_TARE`.

- **Layout (strict parity):** the panel is a flex column with padding 24 and row gap 28, all three places CENTER, scrollbar off. Children: the "Live weight" caption (24 pt, `THEME_COLOR_TEXT_SECONDARY`), the weight label (white, centred), a transparent spacer (100% wide, height 0, `flex_grow` 1) and the TARE button (`menu_button` style, 260 x 80, background `THEME_COLOR_PRIMARY`). No new shared style.
- **56 pt font (decision F-B):** the weight label is `menu_scale_weight_font56` with a 36 pt stand-in in Studio; `MenuScreen::create_menu_ui()` (the one source that calls `create_screen_menu_scale()`) copies it into `scale_weight_label` and sets `lv_font_montserrat_56`. The guard `custom_font_problems` enforces this, as for the arc labels.
- **Named slots:** `menu_scale_weight_font56` (live weight, `update_scale_weight()` / `reset_scale_display()`), `menu_scale_btn_tare` (event `MENU_SCALE_TARE`) and `menu_scale_subtitle` (static caption, never read by C++; naming it keeps an `obj0` slot out of `objects_t`). The spacer is unnamed.
- **Stays in C++:** the weight text and its formatter, the event, and the page-entry duties in `MenuScreen::on_page_changed` (reset the display, raise `MENU_SCALE_OPEN` which tares).
- **Demo:** scenario 7 ("Menu: Scale") is unchanged; scenarios 84 and 85 show a three-digit weight (123.4 g) and a negative four-digit one (-1234.5 g) through `update_scale_weight()` (display only).
- **Walk env:** unchanged; the Scale row stays unwalked (entering the page tares).
- **Look differences:** the spacer is no longer clickable (it was an unhandled clickable `lv_obj`; a touch on it now reaches the page).
- **Cost:** main #877 vs #868: firmware.bin +224 B (2,576,800 to 2,577,024), `objects_t` +5 pointers (+20 B RAM); demo #878 and walk #879 build; no new warnings. Native 1003 tests and pytest 1217 pass.

### Edit and Calibration (chg029 batch 3)

`EditScreen` and `CalibrationScreen` are built from the pages `edit` and `calibration` (prefixes `edit_`, `calibration_`). Each `create()` is the generated builder plus `adopt_eez_panel` plus pointer copies; public APIs (except the dead `get_weight_input()`, below), controllers and `UIManager` are unchanged. Both reuse the Batch 1 styles `dialog_row` and `dialog_button`; the button fill (`THEME_COLOR_SUCCESS` / `NEUTRAL` / `PRIMARY`), height (80 top, 100 bottom), `flex_grow` 1 and the 32 pt font (needed for the symbol glyphs) are local styles per button, and the captions are the `LV_SYMBOL_*` glyphs as raw UTF-8 in the label text (Studio keeps them as is). `create_dual_button_row` stays in `ui_helpers.*`: Auto-Tune (Batch 4) still calls it, so it goes in Batch 4; `create_profile_label` stays for `ReadyScreen`.

- **Edit:** panel as before (100% x 100%, top-mid, pad_ver 6, pad_hor 0, flex column SPACE_BETWEEN / centre / centre). Children: `edit_top_row` (save, cancel), `edit_profile_block` (flex column START / centre, gap 0: `edit_profile` 32 pt SECONDARY, `edit_weight_font60`, `edit_grind` 24 pt TEXT_SECONDARY, 100% wide, CLIP, centred, hidden), `edit_bottom_row` (minus, plus). Getters `get_save_btn/cancel/plus/minus` return the same buttons as before. Stays in C++: the texts, the grind line text and hidden toggle (`update_grind_size_text`), the weight format, and the 60 pt font.
- **60 pt font (decision F-B, as the 56 pt labels):** the weight label is `edit_weight_font60` with a 36 pt stand-in in Studio (the preview is smaller than the grinder); `EditScreen::create()` sets `lv_font_montserrat_60` right after adopt. `custom_font_problems` enforces it.
- **Calibration:** the panel has no layout (as before) and pad_ver 6 / pad_hor 0. Children in the old creation order: `calibration_top_row` (`..._ok_button`, `..._cancel_button` with named caption labels `..._ok_label`, `..._cancel_label`), `calibration_title` (36 pt SECONDARY, centre, y -90), `calibration_instruction` (24 pt TEXT_SECONDARY, centred text, y -20), `calibration_weight_font56` (y +55, 36 pt stand-in; C++ sets 56 pt), `calibration_noise_status` (24 pt TEXT_PRIMARY, y +60, hidden), `calibration_noise_metric` (24 pt TEXT_SECONDARY, y +105, hidden), `calibration_bottom_row` (bottom-mid, minus and plus, both hidden). Absolute positions are `lv_obj_set_pos(0, y)` plus the style align CENTER, which is what `lv_obj_align(CENTER, 0, y)` does; a guard pins the five offsets.
- **Stays in C++:** `set_step()` (texts, the hidden toggles of cancel/plus/minus/weight/noise labels and OK, the top row's `pad_hor` 0 / 10 via the new slot `calibration_top_row`), the runtime noise status colour, the weight and raw value texts. A hidden button leaves the flex row, as before (the OK button of steps 2 and 3, the cancel button of steps 3 and 4).
- **Named caption slots:** `set_ok_button_text()` / `set_cancel_button_text()` write `ok_label` / `cancel_label` (the project slots), replacing the `lv_obj_get_child(button, 0)` lookup in the anonymous `set_button_label_text`.
- **Dead `weight_input` removed:** the hidden 1x1 textarea of `CalibrationScreen` and its getter `get_weight_input()` are gone. Evidence: `grep -rn "weight_input\|get_weight_input" src tools test_native` finds only `calibration_screen.{h,cpp}`; `update_calibration_weight()` wrote to it but nothing read it, and the visible weight comes from `weight_label`. The calibration controller is untouched. (Fallback if the Auditor disagrees: a 1x1 hidden Studio textarea.)
- **Guards:** `PAGE_PREFIXES` already had both pages; `POST_ADOPT_STYLE_CALLS` lists the only style calls the two screens may make after adopt (text font for both; `pad_hor` and text colour for Calibration); new tests pin the button recipe (style, colour, height, font, symbol), the Edit label block, the Calibration offsets and hidden flags, and the absence of `weight_input` and of a child-index lookup. The menu guard's orphan rule (functional `_btn` widgets must be referenced from C++) now applies to the menu pages only: the other pages expose their widgets through their own getters.
- **Differences that are not visible:** initial label texts are static strings, every widget gets `lv_obj_set_pos(.., 0, 0)` (or its offset), the shared styles sit below the local ones with the same selectors.
- **Demo:** scenarios 1-85 unchanged (Edit 9-11, Calibration 4 steps plus noise variants); 86-89 added: Edit with a long profile name and the grind line, Edit with a three-digit weight, Calibration step 1 with a wide raw value, step 2 with a three-digit weight. Display-only (existing screen APIs; no motor, NVS or controller path).
- **Cost:** main #881 vs #877: firmware.bin +1,664 B (2,577,024 to 2,578,688), `objects_t` +32 pointers (+128 B RAM); demo #882 and walk #883 build; no new warnings (only the old WebServer, autotune and update_server ones). Native 1003 tests and pytest 1221 pass, ruff clean.

### AutoTune (chg029 batch 4)

`AutoTuneScreen` is built from the page `autotune` (prefix `autotune_`). `create()` is the generated builder plus `adopt_eez_panel` plus pointer copies; the public API, `AutoTuneController` and `UIManager` are unchanged. Children of `autotune_panel` (100% x 100%, top-mid, pad_ver 6, not scrollable, scrollbar off) in the old creation order: `autotune_title`, `autotune_console` (holding `autotune_console_text`), `autotune_result` (holding `autotune_message`, `autotune_final_latency_font56`, `autotune_previous_latency`), `autotune_button_row` (`autotune_cancel_button`, `autotune_ok_button`, caption labels `..._cancel_label`, `..._ok_label`). The initial hidden state is the old one (nothing hidden; `AutoTuneController` calls `show_console_screen()` before the screen is shown).

- **Console position:** the old `lv_obj_align_to(console, title, OUT_BOTTOM_MID, 0, 15)` is an absolute `lv_obj_set_pos(0, 75)`: title y 20 + line height 40 of `lv_font_montserrat_36` (one line "Pulse Tune", `.line_height = 40`) + gap 15. Both are content-box coordinates of the panel, like the old `lv_obj_align`. A guard pins `75 = title top + 40 + 15`. If the title font or the "Pulse Tune" line changes, the position must be recomputed (bench: the console box must start 15 px below the title text).
- **Console textarea:** 280 x 340, 24 pt, text TEXT_PRIMARY, bg BACKGROUND, border 1 px THEME_COLOR_TRACK, pad 8 on all sides and event bubble come from the project (Studio's `LVGLTextareaWidget`). `maxTextLength` is 0 (unlimited, as before): Studio's default 128 would cut the console. Studio also emits harmless `set_one_line(false)` and `set_password_mode(false)`. The cursor click position has no Studio property: `lv_textarea_set_cursor_click_pos(false)` stays as one line in `create()`. `append_console_message()` (add text, newline, `lv_obj_scroll_to_y(LV_COORD_MAX)`) is unchanged.
- **Result labels:** the project holds the success layout (message TOP_MID y -60 and 280 px wide, WRAP; final latency CENTER; previous TOP_MID y 80, colour THEME_COLOR_MUTED). `apply_result_layout()` stays authoritative in C++ (it restores the layout after `show_failure_screen()` moved the labels to CENTER -20 / +80 / +50 and recoloured the latency to WARNING); a guard parses its `lv_obj_align` numbers and compares them with the project. The final latency colour is still assigned at run time (SUCCESS in `apply_result_layout()`, WARNING in the failure path); the project's SUCCESS is only the preview. `autotune_final_latency_font56` has the 36 pt stand-in in Studio and C++ sets 56 pt (decision F-B).
- **Buttons:** same recipe as Calibration (`dialog_row` / `dialog_button`, height 80, 32 pt, `flex_grow` 1); cancel is THEME_COLOR_MUTED (not NEUTRAL, as before), OK is SUCCESS; the row is 280 px wide, bottom-mid at y -10, not scrollable.
- **`create_dual_button_row` removed** from `ui_helpers.*` (last caller gone; `grep -rn create_dual_button_row src` finds nothing). `create_button` and `create_profile_label` stay (menu / Ready). The guard's helper list no longer has it and a test asserts it stays gone.
- **Guards:** `POST_ADOPT_STYLE_CALLS` allows `autotune_screen.cpp` text font, text colour and `lv_obj_align` (the run-time result layout); new tests pin the console position, the textarea recipe, the result/button recipe, the panel child order and the apply_result_layout numbers.
- **Demo:** scenarios 1-89 unchanged (Auto-Tune 43-48: console empty, several lines, full, success, failure short and long); 90-92 added: console with 8 more lines than the full list (last line must stay in view), success with a three-digit latency and previous value, failure with the longest detail (the detail buffer cuts at 127 characters). Display-only (screen APIs; no motor, NVS or controller path).
- **Cost:** main #884 vs #881: firmware.bin -160 B (2,578,688 to 2,578,528: the removed hand-written builder code outweighs the new generated page), `objects_t` +14 pointers (+56 B RAM); demo #885 and walk #886 build; no new warnings (only the old WebServer, autotune, update_server and menu-walk ones). Native 1003 tests and pytest 1226 pass, ruff clean.

### Ready profile page (chg029 batch 5)

The profile pages of `ReadyScreen` (SINGLE, DOUBLE, CUSTOM, optional PROFILE) are built from the page `ready_profile` (prefix `ready_profile_`): one page, instantiated once per profile tab. Only `ReadyScreen::create_profile_page()` changed. The tabview, the tab creation and tab labels ("Single" ... "Profile"), `rebuild()`, the MENU page (`create_menu_page`), the long-press handler and `update_grind_size_text`'s hidden-toggle logic stay hand-written; the guard allowlists exactly `lv_obj_create`, `lv_tabview_create` and `lv_label_create` for `ready_screen.cpp` (screen container, tabview, MENU info label).

- **Page:** `ready_profile_panel` (100% x content, transparent, border 0, padding 0, flex column START/CENTER/CENTER, gap 0: the old `create_profile_label` container) holding `ready_profile_name` (32 pt SECONDARY, clickable), `ready_profile_weight_font60` (TEXT_PRIMARY, clickable; the project has the 36 pt stand-in, C++ sets 60 pt, F-B) and `ready_profile_grind` (24 pt TEXT_SECONDARY, centred, 100% wide, CLIP, hidden). It is the same recipe as the Edit screen's profile block (a guard compares both). The two labels carry `CLICKABLE` in the project, so the old `lv_obj_set_clickable` calls are gone.
- **Instantiation:** `create_screen_ready_profile()` then `adopt_eez_panel(objects.ready_profile, objects.ready_profile_panel, parent)` with the tab as parent (the target-parent variant); the three label pointers are copied out of `objects` into locals at once and then into `weight_labels[i]` / `grind_labels[i]`, because the next tab's call overwrites the slots. A guard pins the copies, that nothing reads `objects.ready_profile*` outside `create_profile_page`, and the allowed fix-ups (60 pt font; the tab's own `pad_gap`).
- **`create_profile_label` removed** from `ui_helpers.*` (last caller gone; `grep -rn create_profile_label src` finds nothing). A test asserts it stays gone.
- **Tab content positions:** unchanged by construction (same container recipe inside the same flex tab; only the creation route differs). Needs the bench photo comparison of scenarios 1-8 and 93-96.
- **Leak investigation:** `sync_pages()` rebuilds the READY screen whenever the Profile Dose appears or disappears; each rebuild builds every profile page from the generated builder, which creates a temporary top-level screen (`lv_obj_create(0)`) that `adopt_eez_panel` deletes at once. Reading LVGL 9.6.0: a top-level screen is appended to `disp->screens` with `lv_realloc` and removed with `lv_realloc` to the smaller size on delete (`lv_obj_tree.c`), the panel and labels are owned by the tab and die with `lv_obj_delete(screen)` in `rebuild()`, labels start with `lv_label_set_text_static` and a later `lv_label_set_text` frees on delete. No static or cached allocation is added. The run-time proof is demo scenario 97 (below); the result of the bench run belongs here once measured.
- **Demo:** scenarios 1-92 unchanged; 93-97 added: SINGLE page with a grind line, PROFILE page without one, PROFILE page with the line shown and hidden again, CUSTOM page with a three-digit weight, and "rebuild loop x50". The loop (`EezDemo::ready_rebuild_loop`) alternates `rebuild(with / without PROFILE page)` 50 times after a warm-up and logs `[HEAP] ready rebuild before | after warm-up | after loop: internal free, largest block, PSRAM free, PSRAM largest block`. Display-only (screen API, no events, motor or NVS). Acceptance: "after loop" equals "after warm-up" within a few bytes.
- **Cost:** main #887 vs #884: firmware.bin +224 B (2,578,528 to 2,578,752), `objects_t` +5 pointers (+20 B RAM); demo #888 and walk #889 build; no new warnings (only the old WebServer, autotune and update_server ones). Native 1003 tests and pytest 1231 pass, ruff clean.

## EEZ Studio screen conversion (chg029), summary

Summary of the chg029 conversion as it stands after Batch 6. The batch sections above hold the detail and the measurements; this section is the overview. Project: `eez/ui.eez-project` has 22 user pages (`ota_update_failed`, `confirm`, `purge_confirm`, `ota_progress`, `blocking_overlay`, `grind_arc`, `edit`, `calibration`, `autotune`, `ready_profile`, and the 12 menu pages). The demo has 97 scenarios (`src/ui/eez_demo.cpp`).

### Per-screen verdicts

| Screen / component | Verdict | Why | Section |
|---|---|---|---|
| OtaUpdateFailedScreen | converted | pilot | "EEZ Studio pilot (chg028)" |
| ConfirmScreen, PurgeConfirmScreen | converted fully | dialog family, no runtime layout | "Batch 1" |
| OTAScreen, GrindingScreenArc | converted (layout, named widgets) | arc recipe shared; arc value and text set at run time | "Batch 2" |
| BlockingOperationOverlay | converted fully | the 240 px message width is set at show time on purpose | "Batch 2" |
| EditScreen, CalibrationScreen | converted fully | captions and hidden toggles set per step | "Batch 3" |
| AutoTuneScreen | converted (layout) | the result layout is re-aligned at run time (`apply_result_layout`) | "Batch 4" |
| ReadyScreen profile page | converted, one page per tab | the page is instantiated per tab | "Batch 5" |
| ReadyScreen tabview, tab bar, rebuild, MENU page | kept hand-written | tabs are rebuilt when the Profile Dose appears or disappears; MENU page is a plain info label | "Batch 5" |
| Menu frame and main list (`MenuNav`, `menu_frame`, `menu_main`) | converted; navigation logic kept in C++ | `lv_menu` replaced by `MenuNav` (QM1) | "Menu navigator (chg029-M1)" |
| Menu pages Display, Grind Settings, Hardware board | converted | table-driven rows | "chg029-M2" |
| Menu pages Bluetooth, Logs & Data | converted | `BleStatusView` seam for the status text | "chg029-M3" |
| Menu page WiFi | converted | `WifiPageView` seam for the state | "chg029-M4" |
| Menu pages Info, Lifetime Stats, Diagnostics | converted | read-only data pages | "chg029-M5" |
| Menu page Scale | converted | 56 pt weight (F-B) | "chg029-M6" |
| GrindingScreenChart | kept hand-written | Studio's chart widget is a create call only (P4): no axes, series or shift mode | probes P4 |
| Round grind and pulse buttons (`grinding_controller`) | kept hand-written | captions and icons change with every state (fix batch 1, F2) | plan 3.13 |
| Status icons (`status_indicator_controller`) | kept hand-written | created and shown from the controller's state | plan 3.14 |

### Capability table (probes P1-P10, EEZ Studio 0.27.1, headless)

Full evidence in `probes.md` in the chg029 request folder (`~/.claude/workspace/chgreq/smart-grind-by-weight/chg029/`, outside the repo).

| Probe | Result for the conversion |
|---|---|
| P1 56/60 pt fonts | NO: headless export writes no `ui_font_*.c` for a custom size. 56/60 pt are set in C++ (F-B). |
| P2 shared styles (`lvglStyles`), user widgets | YES. Styles are used via `useStyle`; user widgets work but are not used for table rows. |
| P3 named colours | Studio emits theme-aware `lv_color_hex(theme_colors[...])` for names. The project uses literal `#rrggbb` equal to `theme.h` instead (guarded). |
| P3 widget caps (long mode, flex grow, margins, symbols, checkbox scale, textarea parts) | YES. Symbols are written as raw UTF-8. |
| P4 arc, tabview | YES (arc value and knob part, tabview position and bar size). |
| P4 chart, menu, spangroup | create call only; no properties. |
| P5 states and parts | YES: CHECKED and DISABLED selectors; KNOB, INDICATOR, CURSOR parts. `lv_obj_add_state` and friends need no normaliser. |
| P6 margins, scroll direction, scrollbar mode, flex grow, label long mode | YES. |
| P7 unnamed widgets, identifiers | YES. Unnamed widgets get no `objects` slot; a named one keeps its identifier. |
| P8 shared styles survive headless | YES (lazy `lv_style_t`, nested `definition.definition` required). |
| P9 switch size, slider range and value | YES. |
| P10 build time (about 120 widgets) | YES: 13 s against a 120 s limit. |
| Flags | Studio emits `lv_obj_add_flag` / `remove_flag` for non-default flags. `export.py::normalise_flags` rewrites them to the per-flag setters. |

Only the flag calls need the normaliser. State, scroll and margin calls are emitted as they are (non-deprecated in 9.6.0).

### Fix-up table (what C++ still sets after adopt, and why)

| Where | C++ sets | Why |
|---|---|---|
| 56 pt: AutoTune final latency, Calibration weight, grind arc weight, OTA progress percentage, Scale weight | `lv_obj_set_style_text_font(.., &lv_font_montserrat_56)` | P1: no 56 pt font from Studio (F-B). Project holds a 36 pt stand-in; guard `custom_font_problems` |
| 60 pt: Edit weight, READY profile weight | `lv_obj_set_style_text_font(.., &lv_font_montserrat_60)` | same (F-B) |
| OTA progress and grind arc knob | `lv_obj_remove_style(arc, nullptr, LV_PART_KNOB)` | removing a style is not expressible in the project |
| Arc value | `lv_arc_set_value` per update | run time |
| Confirm, Purge confirm | title and confirm button colour; message layout (`layout_dialog_message`) | run-time kind of dialog; long message scroll (F3/F4) |
| Calibration | top-row `pad_hor` per step, noise status colour | run-time step and level |
| AutoTune | `apply_result_layout()` `lv_obj_align` numbers, final latency colour (SUCCESS / WARNING) | run-time result and failure layout; guard parses the numbers |
| Blocking overlay | `lv_label_set_long_mode(WRAP)`, message width 240 at each show; STOP callback | a width in Studio would change the first `show()` |
| READY profile page | tab `pad_gap` and the tab hierarchy (`ReadyScreen`) | tabview is hand-written |
| Menu | back button `ext_click_area` 200; header spacer size from the back button; 20 px `ext_click_area` on the table switches and sliders, the Enabled and WiFi switches; slider range from the table; all events; switch, slider and radio state; slider label text | table is the source of ranges and labels; state is run time |
| Menu status colours | WiFi status and firmware latest tones, Diagnostics status and noise level colours | run time |
| Menu Info, Stats, Diagnostics text | formatters (unchanged) | run time |

### Known preview differences (Studio versus the grinder)

- The seven 56/60 pt labels show a 36 pt stand-in in Studio. The real size is set in C++; the preview is smaller than the grinder.
- The AutoTune result colours: Studio shows the success colour; a failure sets WARNING at run time.
- The Blocking overlay message width (240 px) and the initial texts (`""` instead of LVGL's "Text") are not in Studio.
- Studio writes LVGL 9.5 (the project's `lvglVersion`); the firmware pins 9.6.0. The export compiles against 9.6.0.
- Look differences are listed per batch: the radio selection fades over 80 ms (M2), the Scale spacer is no longer clickable (M6).

### Pointers

Per-batch sections: "EEZ Studio pilot (chg028)", "Batch 1: Confirm and Purge confirm", "Menu navigator (chg029-M1)", "Menu pages Display, Grind Settings, Hardware board (chg029-M2)", "Menu pages Bluetooth and Logs & Data (chg029-M3)", "Menu page WiFi (chg029-M4)", "Menu pages Info, Lifetime Stats and Diagnostics (chg029-M5)", "Arc family: OTA progress, Blocking overlay, Grind arc (chg029 Batch 2)", "chg029 fix batch 1", "Menu page Scale (chg029-M6)", "Edit and Calibration (chg029 batch 3)", "AutoTune (chg029 batch 4)", "Ready profile page (chg029 batch 5)". Demo: "Screen demo (chg029)". Editing and adding screens: `docs/DEVELOPMENT.md`.
