#pragma once

//==============================================================================
// DEBUG AND DEVELOPMENT CONFIGURATION
//==============================================================================
// This file contains all debug-related configuration constants including
// mock hardware settings, debug output controls, and performance monitoring.

//------------------------------------------------------------------------------
// MOST IMPORTANT DEBUG PARAMETERS
//------------------------------------------------------------------------------
// Mock hardware (most critical for testing vs production)
#ifndef DEBUG_ENABLE_LOADCELL_MOCK
    #define DEBUG_ENABLE_LOADCELL_MOCK 0                                              // Default: use physical HX711, override with build flag
#endif

// UI visual feedback
#ifndef DEBUG_ENABLE_GRINDER_BACKGROUND_INDICATOR
    #define DEBUG_ENABLE_GRINDER_BACKGROUND_INDICATOR 0                             // Default: disabled, override with build flag
#endif

// RMT pulse accuracy self-test (measurement only). When 1, setup() pulses the motor output
// at a range of durations and reports the measured vs requested time. DISCONNECT THE GRINDER
// FROM MAINS before enabling. Override with build flag.
#ifndef DEBUG_RMT_PULSE_SELFTEST
    #define DEBUG_RMT_PULSE_SELFTEST 0
#endif

// Self-test bench aid: establish the board as V2 (source USER, nothing stored) at boot, so the motor
// output is enabled on a board that only comes up from the cache. Motor GPIO16 only, never GPIO18.
// Only valid together with DEBUG_RMT_PULSE_SELFTEST; the ...-rmt-selftest-v2 env sets both.
#ifndef DEBUG_RMT_SELFTEST_FORCE_BOARD_V2
    #define DEBUG_RMT_SELFTEST_FORCE_BOARD_V2 0
#endif
#if DEBUG_RMT_SELFTEST_FORCE_BOARD_V2 && !DEBUG_RMT_PULSE_SELFTEST
    #error "DEBUG_RMT_SELFTEST_FORCE_BOARD_V2 is for the rmt-selftest-v2 env only (needs DEBUG_RMT_PULSE_SELFTEST=1)"
#endif

// WiFi heap spike (measurement only). When 1, setup() starts a one-shot task ~30 s after boot that
// measures internal heap with WiFi, httpd, mDNS and an HTTPS pull alongside BLE. Needs
// include/spike_secrets.h. Override with build flag.
#ifndef DEBUG_WIFI_HEAP_SPIKE
    #define DEBUG_WIFI_HEAP_SPIKE 0
#endif

// BLE enable/disable stress experiment (measurement only). When 1, setup() starts a task that cycles
// BluetoothManager::disable()+enable() 150 times from a Core 1 task and then from a Core 0 task, logging
// "[BLESTRESS]" lines and surviving panics via RTC memory. Override with build flag.
#ifndef DEBUG_BLE_ENABLE_STRESS
    #define DEBUG_BLE_ENABLE_STRESS 0
#endif

// Restore the old hard BLE teardown (BLEDevice::deinit in disable(), full re-init in enable()) for
// comparison measurements. Normal builds soft-disable: the stack stays initialised because deinit/init
// leaks ~11 KB of internal heap per cycle. Override with build flag.
#ifndef DEBUG_BLE_HARD_DEINIT
    #define DEBUG_BLE_HARD_DEINIT 0
#endif

// Dev-only WiFi credentials. When 1, boot stores SPIKE_WIFI_SSID / SPIKE_WIFI_PASSWORD from the gitignored
// include/spike_secrets.h into NVS if no credentials are stored, and enables the push endpoint flag.
// The built image then contains the password in plaintext: do not share it. Override with build flag.
#ifndef DEBUG_WIFI_DEV_CREDS
    #define DEBUG_WIFI_DEV_CREDS 0
#endif

// Motor deadman test. When 1, the continuous-run deadman fires 3 s after motor start instead of
// GRIND_TIMEOUT_SEC + margin, so any continuous run longer than 3 s exercises the trip path.
// Override with build flag.
#ifndef DEBUG_GRINDER_DEADMAN_TEST
    #define DEBUG_GRINDER_DEADMAN_TEST 0
#endif

// Deadman bench check: ~6 s after boot, starts ONE continuous run on an initialized Grinder and logs
// "[DEADMAN-TEST]" lines with the trip result (see hardware/grinder_deadman_test.cpp). Needs nothing
// attached. Only valid together with DEBUG_GRINDER_DEADMAN_TEST; the ...-deadman-test env sets both.
#ifndef DEBUG_GRINDER_DEADMAN_AUTORUN
    #define DEBUG_GRINDER_DEADMAN_AUTORUN 0
#endif
#if DEBUG_GRINDER_DEADMAN_AUTORUN && !DEBUG_GRINDER_DEADMAN_TEST
    #error "DEBUG_GRINDER_DEADMAN_AUTORUN is for the deadman-test env only (needs DEBUG_GRINDER_DEADMAN_TEST=1)"
#endif

// Screen demo (bench aid for the EEZ Studio conversion, chg029, ui/eez_demo.cpp). When 1, the UI is display-only:
// the controllers' events are not registered, UIManager::update() does nothing, the grinder is locked out, and the
// BOOT button (short = next, long = back) or serial (n, p, r, l, <number>) steps through a fixed list of scenarios of
// every screen, printing "[EEZ-DEMO] n/N <name>". Nothing is written to NVS. Only the ...-eez-demo env sets it.
// Override with build flag.
#ifndef DEBUG_EEZ_SCREEN_DEMO
    #define DEBUG_EEZ_SCREEN_DEMO 0
#endif
#if DEBUG_EEZ_SCREEN_DEMO && (DEBUG_RMT_PULSE_SELFTEST || DEBUG_GRINDER_DEADMAN_TEST || DEBUG_GRINDER_DEADMAN_AUTORUN || DEBUG_BLE_ENABLE_STRESS || DEBUG_WIFI_HEAP_SPIKE || DEBUG_WIFI_DEV_CREDS || DEBUG_MENU_WALK || DEBUG_PULL_AUTORUN || DEBUG_BOOT_FAIL_TEST || DEBUG_UPDATE_PROMPT_AUTOREPLY || DEBUG_ENABLE_LOADCELL_MOCK)
    #error "DEBUG_EEZ_SCREEN_DEMO is for the eez-demo env only (it cannot be combined with the other debug envs' flags)"
#endif

// Menu walk (bench test harness, ui/menu_walk_debug.cpp). ~8 s after boot an lv_timer opens every menu page, drives
// every setting widget through its real LVGL event, checks NVS with an independent raw Preferences read and logs
// "[MENUWALK]" lines. It writes NVS on the device (restores it afterwards) and switches the UI state: bench boards
// only, never a grinder in use. Only the ...-menu-walk env sets it. Override with build flag.
#ifndef DEBUG_MENU_WALK
    #define DEBUG_MENU_WALK 0
#endif
#if DEBUG_MENU_WALK && (DEBUG_RMT_PULSE_SELFTEST || DEBUG_GRINDER_DEADMAN_TEST || DEBUG_BLE_ENABLE_STRESS || DEBUG_WIFI_HEAP_SPIKE || DEBUG_WIFI_DEV_CREDS || DEBUG_EEZ_SCREEN_DEMO)
    #error "DEBUG_MENU_WALK is for the menu-walk env only (it cannot be combined with the other debug envs' flags)"
#endif

// Core debug logging settings
#define DEBUG_SERIAL_OUTPUT 1                                             // Enable serial debug output
#define DEBUG_GRIND_CONTROLLER 0                                          // Enable detailed grind debugging
#define DEBUG_LOAD_CELL 0                                                 // Enable detailed load cell debugging  
#define DEBUG_UI_SYSTEM 0                                                 // Enable detailed UI debugging
#define DEBUG_CALIBRATION 0                                               // Enable detailed calibration debugging
#define DEBUG_WEIGHT_SETTLING 0                                           // Enable weight settling debugging

// Touch I2C polling creates expected NACKs when the controller has no data.
// Suppress noisy low-level logs while keeping higher-level drivers quiet.
#define DEBUG_SUPPRESS_TOUCH_I2C_ERRORS 1

//------------------------------------------------------------------------------
// MOCK HARDWARE DETAILED CONFIGURATION
//------------------------------------------------------------------------------
#define DEBUG_MOCK_FLOW_RATE_GPS 1.9f                                             // Simulated continuous flow rate in grams per second
#define DEBUG_MOCK_CAL_FACTOR -7050.0f                                            // Fixed calibration factor used during mocking
#define DEBUG_MOCK_BASELINE_RAW 0x700000                                          // Baseline raw count around mid-scale for tare offset
#define DEBUG_MOCK_IDLE_NOISE_RAW 60.0f                                           // Peak raw noise when idle (counts)
#define DEBUG_MOCK_GRIND_NOISE_RAW 400.0f                                         // Peak raw noise when grinding (counts)
#define DEBUG_MOCK_FLOW_RAMP_MS 350                                               // Ramp duration for simulated flow transitions
#define DEBUG_MOCK_START_DELAY_MS 500                                             // Delay from motor start command to weight increase (continuous grind)
#define DEBUG_MOCK_STOP_DELAY_MS 400                                              // Delay from motor stop command to weight stop
#define DEBUG_MOCK_MOTOR_LATENCY_MS 42.0f                                         // Hidden minimum pulse duration to produce grounds (for auto-tune testing)

