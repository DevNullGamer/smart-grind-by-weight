#include "wifi_page_view.h"
#include <stdio.h>
#include "../network/update_ui_logic.h"

void wifi_page_view_build(const WifiPageInput& in, WifiPageView* out) {
    if (!out) return;
    *out = WifiPageView();

    // Right after Forget the radio still reports its old state until the Bluetooth task tears it down
    const WiFiState state = in.has_credentials ? in.state : WiFiState::NO_CREDENTIALS;
    const bool connected = state == WiFiState::CONNECTED;

    wifi_status_text(state, in.retry_in_ms, out->status_text, sizeof(out->status_text));
    if (connected) {
        out->status_tone = PullTone::GOOD;
    } else if (state != WiFiState::NO_CREDENTIALS) {
        out->status_tone = PullTone::WARN;
    }

    snprintf(out->network_text, sizeof(out->network_text), "%s", in.has_credentials && in.ssid_display ? in.ssid_display : "--");
    if (connected) {
        snprintf(out->ip_text, sizeof(out->ip_text), "%s", in.ip ? in.ip : "");
        wifi_signal_text(in.rssi_dbm, out->signal_text, sizeof(out->signal_text));
    } else {
        snprintf(out->ip_text, sizeof(out->ip_text), "--");
        snprintf(out->signal_text, sizeof(out->signal_text), "--");
    }
    snprintf(out->name_text, sizeof(out->name_text), "%s.local", in.hostname ? in.hostname : "");

    // The server also runs for the web interface alone: each text needs its own switch as well
    const bool server_up = in.has_credentials && in.server_running;
    out->listen_visible = server_up && in.push_enabled;
    if (out->listen_visible) update_listening_text(in.hostname ? in.hostname : "", out->listen_text, sizeof(out->listen_text));
    out->web_visible = server_up && in.web_enabled;
    if (out->web_visible) web_listening_text(in.hostname ? in.hostname : "", in.ip ? in.ip : "", out->web_text, sizeof(out->web_text));

    out->setup_block_visible = !in.has_credentials;
    out->manage_block_visible = in.has_credentials;
    // Receive off hides Confirm (not just greys it); the stored Confirm value is untouched
    out->confirm_block_visible = in.push_toggle_checked;
    out->ble_warning_visible = in.ble_off;

    // Arming needs a token, and an unattended Confirm-off must not survive into a later provisioning: without
    // credentials Receive and Web are off and all three switches are greyed out (Confirm shows its stored value)
    out->push_checked = in.has_credentials && in.push_enabled;
    out->web_checked = in.has_credentials && in.web_enabled;
    out->confirm_checked = in.accept_required;
    out->beta_checked = in.beta_channel;
    out->toggles_disabled = !in.has_credentials;

    pull_page_view(in.pull, &out->firmware);
}
