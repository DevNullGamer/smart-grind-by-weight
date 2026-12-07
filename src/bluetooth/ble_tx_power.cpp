#include "ble_tx_power.h"

#include <cstdio>

#include "ble_disconnect.h"

namespace {

// esp_power_level_t per preset (ESP-IDF 5 order, see ble_disconnect.cpp): N0, P9, P15, P20
constexpr int PRESET_LEVEL[BLE_TX_PRESET_COUNT] = {8, 11, 13, 15};

constexpr const char* PRESET_NAME[BLE_TX_PRESET_COUNT] = {"low", "medium", "high", "max"};

// Slider labels. Zero is written "0 dBm" (not "+0 dBm"); the others carry their sign.
constexpr const char* PRESET_LABEL[BLE_TX_PRESET_COUNT] = {
    "TX: Low 0 dBm", "TX: Medium +9 dBm", "TX: High +15 dBm", "TX: Max +20 dBm"};

bool is_valid_preset(BleTxPreset preset) {
    return static_cast<int>(preset) < BLE_TX_PRESET_COUNT;
}

}  // namespace

BleTxPreset ble_tx_preset_from_stored(int stored) {
    if (stored < 0 || stored >= BLE_TX_PRESET_COUNT) return BLE_TX_PRESET_DEFAULT;
    return static_cast<BleTxPreset>(stored);
}

bool ble_tx_preset_level(BleTxPreset preset, int* esp_level) {
    if (esp_level == nullptr || !is_valid_preset(preset)) return false;
    *esp_level = PRESET_LEVEL[static_cast<int>(preset)];
    return true;
}

const char* ble_tx_preset_name(BleTxPreset preset) {
    return is_valid_preset(preset) ? PRESET_NAME[static_cast<int>(preset)] : "";
}

bool ble_tx_preset_dbm(BleTxPreset preset, int* dbm) {
    int level = 0;
    if (dbm == nullptr || !ble_tx_preset_level(preset, &level)) return false;
    return ble_tx_power_level_dbm(level, dbm);
}

const char* ble_tx_power_label(char* out, size_t cap, int pos) {
    if (out == nullptr || cap == 0) return out;
    const int last = BLE_TX_PRESET_COUNT - 1;
    const int index = pos < 0 ? 0 : (pos > last ? last : pos);
    snprintf(out, cap, "%s", PRESET_LABEL[index]);
    return out;
}
