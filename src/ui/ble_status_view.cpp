#include "ble_status_view.h"
#include <stdio.h>
#include "../bluetooth/ble_disconnect.h"
#include "../network/wifi_status_text.h"

void ble_status_view_build(const BleStatusInput& in, BleStatusView* out) {
    if (!out) return;
    *out = BleStatusView();
    out->enabled_checked = in.enabled;

    // The GaggiMate link (LINK_ONLY: no Bluetooth Enabled, no auto-disable timer) shows in words here and as the status
    // indicator on the main screens.
    if (in.link_mode == BleLinkMode::LINK_ONLY) {
        out->status_text = in.connected ? (in.link_handshaken ? "GaggiMate: linked" : "GaggiMate: connected")
                                        : "GaggiMate: listening";
        out->status_visible = true;
    } else if (in.enabled) {
        out->status_text = in.connected ? "Connected" : "Advertising";
        out->status_visible = true;
        const unsigned long remaining_min = in.timeout_remaining_ms / (60UL * 1000UL);
        snprintf(out->timer_text, sizeof(out->timer_text), "Auto-disable in: %lu min", remaining_min);
        out->timer_visible = true;
    }

    // Signal: only while a client is connected and the controller gave a sample
    if (in.connected && in.rssi_known) {
        wifi_signal_text(in.rssi_dbm, out->signal_text, sizeof(out->signal_text));
    } else {
        snprintf(out->signal_text, sizeof(out->signal_text), "--");
    }

    // TX power: the radio's read-back while Bluetooth serves, else the chosen preset (not applied yet)
    if (in.tx_known) {
        ble_format_dbm(out->tx_text, sizeof(out->tx_text), in.tx_dbm);
    } else {
        int preset_dbm = 0;
        if (ble_tx_preset_dbm(in.tx_preset, &preset_dbm)) {
            char dbm_text[16];
            ble_format_dbm(dbm_text, sizeof(dbm_text), preset_dbm);
            snprintf(out->tx_text, sizeof(out->tx_text), "%s (setting)", dbm_text);
        } else {
            snprintf(out->tx_text, sizeof(out->tx_text), "--");
        }
    }
}
