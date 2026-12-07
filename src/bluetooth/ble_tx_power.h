#pragma once

#include <cstddef>
#include <cstdint>

// Bluetooth TX power presets (chg027). The user picks one of four positions on the Bluetooth page or in the web panel,
// and the Bluetooth task applies the matching esp_power_level_t. The stored value (NVS bluetooth/tx_power, int 0..3)
// is absent = Medium, which is the stack default (+9 dBm), so an untouched device makes no radio call.
// Pure: no Arduino, no NimBLE, no heap.

// TX_ prefix: LOW and HIGH are Arduino macros (esp32-hal-gpio.h) and would break any translation unit that includes Arduino.h
enum class BleTxPreset : uint8_t { TX_LOW = 0, TX_MEDIUM, TX_HIGH, TX_MAX, COUNT };

constexpr int BLE_TX_PRESET_COUNT = static_cast<int>(BleTxPreset::COUNT);
constexpr BleTxPreset BLE_TX_PRESET_DEFAULT = BleTxPreset::TX_MEDIUM;

// Preset of a stored value; anything outside 0..3 is the default (Medium).
BleTxPreset ble_tx_preset_from_stored(int stored);

// esp_power_level_t of a preset (Low N0, Medium P9, High P15, Max P20). False for COUNT or an invalid value and for a
// nullptr; *esp_level is left untouched then.
bool ble_tx_preset_level(BleTxPreset preset, int* esp_level);

// "low", "medium", "high" or "max"; "" for an invalid value.
const char* ble_tx_preset_name(BleTxPreset preset);

// Nominal dBm of a preset, through ble_tx_power_level_dbm(). False for an invalid value or a nullptr; *dbm is left
// untouched then.
bool ble_tx_preset_dbm(BleTxPreset preset, int* dbm);

// Slider label of a position, e.g. "TX: Medium +9 dBm". The position is clamped to 0..3. Writes nothing when out is
// nullptr or cap is 0; otherwise always NUL-terminated. Returns out.
const char* ble_tx_power_label(char* out, size_t cap, int pos);
