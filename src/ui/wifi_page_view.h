#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../config/wifi.h"
#include "../network/pull_ui_text.h"
#include "../network/wifi_status_text.h"

// What the WiFi menu page shows for a given WiFi / update state (chg029-M4, seam QM4). Pure: no Arduino, ESP or LVGL
// dependencies, unit tested on the host. MenuScreen::update_wifi_page() fills a WifiPageInput from WiFiManager,
// UpdateServer and UpdatePull, builds the view here and applies it to the page's named widgets; the screen demo applies
// hand-made inputs instead, so every state can be photographed without a network. The Firmware section is the
// existing pure pull_page_view() (network/pull_ui_text.h), embedded as `firmware`.

#define WIFI_VIEW_HOST_BUF (WIFI_HOSTNAME_MAX_LEN + 8)  // "<hostname>.local"
#define WIFI_VIEW_LISTEN_BUF 96                         // "Listening:\n<host>.local"
#define WIFI_VIEW_WEB_BUF 128                           // "Web interface:\n<host>.local\n<ip>"
#define WIFI_VIEW_IP_BUF 16

// Snapshot of the state the page depends on
struct WifiPageInput {
    bool has_credentials = false;                 // credentials stored (cached from NVS by the page)
    WiFiState state = WiFiState::NO_CREDENTIALS;  // the radio's state (ignored while there are no credentials)
    uint32_t retry_in_ms = 0;                     // WAITING_RETRY: time to the next attempt
    const char* ssid_display = "";                // shortened SSID (wifi_shorten_ssid)
    const char* ip = "";                          // dotted IP while connected
    int rssi_dbm = 0;
    const char* hostname = "";                    // mDNS name without ".local"
    bool server_running = false;                  // the HTTP server (push, pull, web interface) is up
    bool push_enabled = false;                    // Receive
    bool web_enabled = false;                     // Web interface
    bool accept_required = true;                  // Confirm
    bool beta_channel = false;                    // Beta (prereleases)
    bool push_toggle_checked = false;             // what the Receive switch shows right now (Confirm follows it)
    bool ble_off = false;                         // Bluetooth known and off (the setup block warns about it)
    PullPageInput pull;                           // Firmware section input
};

// Texts, tones, visibilities and switch states of the page's widgets. A listen/web text is only meant to be applied
// while its container is visible (the old page left a hidden text as it was).
struct WifiPageView {
    char status_text[WIFI_STATUS_TEXT_BUF] = {0};
    PullTone status_tone = PullTone::NORMAL;        // NORMAL = secondary text colour, GOOD = connected, WARN = busy / retry
    char network_text[WIFI_STATUS_TEXT_BUF] = {0};  // the SSID, or "--"
    char ip_text[WIFI_VIEW_IP_BUF] = {0};           // "--" unless connected
    char signal_text[WIFI_STATUS_TEXT_BUF] = {0};   // "--" unless connected
    char name_text[WIFI_VIEW_HOST_BUF] = {0};       // "<hostname>.local"

    bool setup_block_visible = false;               // "Not set up" block (no credentials)
    bool ble_warning_visible = false;               // "Turn Bluetooth on first." inside the setup block
    bool manage_block_visible = false;              // credentials stored: change / Forget
    bool listen_visible = false;
    char listen_text[WIFI_VIEW_LISTEN_BUF] = {0};
    bool web_visible = false;
    char web_text[WIFI_VIEW_WEB_BUF] = {0};
    bool confirm_block_visible = false;             // Confirm description + switch, only while Receive is on

    // Switch states from the stored settings; all three are greyed out without credentials
    bool push_checked = false;
    bool web_checked = false;
    bool confirm_checked = false;
    bool beta_checked = false;                      // applied on page entry only (the user's tap sets it otherwise)
    bool toggles_disabled = false;

    PullPageView firmware;
};

// Fills *out from `in` (all fields are written; null `out` does nothing)
void wifi_page_view_build(const WifiPageInput& in, WifiPageView* out);
