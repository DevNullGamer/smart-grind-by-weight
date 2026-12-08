#pragma once
#include <stddef.h>
#include "../bluetooth/ble_tx_power.h"
#include "../bluetooth/jgbw_session.h"

// What the Bluetooth menu page shows for a given Bluetooth state (chg029-M3, seam QM4). Pure: no Arduino, ESP or LVGL
// dependencies, unit tested on the host. MenuScreen::update_ble_status() fills a BleStatusInput from the BluetoothManager,
// builds the view here and applies it to the page's named widgets; the screen demo applies hand-made inputs instead, so
// every state can be photographed without a real Bluetooth link.

#define BLE_STATUS_TEXT_BUF 32   // signal and TX power texts ("-62 dBm Good", "+20 dBm (setting)")
#define BLE_STATUS_TIMER_BUF 40  // "Auto-disable in: 30 min"

// Snapshot of the Bluetooth state the page depends on
struct BleStatusInput {
    BleLinkMode link_mode = BleLinkMode::OFF;
    bool enabled = false;               // the Enabled toggle (BluetoothManager::is_enabled())
    bool connected = false;
    bool link_handshaken = false;       // GaggiMate link: handshake done
    unsigned long timeout_remaining_ms = 0;  // auto-disable timer (FULL mode only)
    bool rssi_known = false;            // a link RSSI sample exists
    int rssi_dbm = 0;
    bool tx_known = false;              // the radio's TX power read-back exists (Bluetooth serving)
    int tx_dbm = 0;
    BleTxPreset tx_preset = BLE_TX_PRESET_DEFAULT;  // the chosen preset, shown while there is no read-back
};

// Texts and visibilities of the page's widgets. A text is only meant to be applied while its widget is visible (the old
// page left a hidden label's text as it was).
struct BleStatusView {
    bool enabled_checked = false;       // Enabled switch
    const char* status_text = "";       // static string
    bool status_visible = false;
    char timer_text[BLE_STATUS_TIMER_BUF] = {0};
    bool timer_visible = false;
    char signal_text[BLE_STATUS_TEXT_BUF] = {0};  // always shown
    char tx_text[BLE_STATUS_TEXT_BUF] = {0};      // always shown
};

// Fills *out from `in` (all fields are written; null `out` does nothing)
void ble_status_view_build(const BleStatusInput& in, BleStatusView* out);
