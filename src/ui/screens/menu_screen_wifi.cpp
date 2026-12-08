// MenuScreen: WiFi page (status, Forget, BLE provisioning window). Kept apart from menu_screen.cpp for size.
#include "menu_screen.h"
#include <Arduino.h>
#include <string.h>
#include "../../config/constants.h"
#include "../../config/logging.h"
#include "../../network/update_pull.h"
#include "../../network/update_server.h"
#include "../../network/update_ui_logic.h"
#include "../../network/wifi_manager.h"
#include "../event_bridge_lvgl.h"
#include "menu_widgets.h"

// lv_menu is deprecated since LVGL 9.6 (removed in v10); replacing it is tracked separately
// (chg006 item 23). All deprecation warnings are suppressed in this file, not only lv_menu ones.
LV_DEPRECATIONS_IGNORE_BEGIN

using namespace menu_ui;

void MenuScreen::create_wifi_page(lv_obj_t* parent) {
    using ET = EventBridgeLVGL::EventType;
    init_column_page(parent);

    create_description_label(parent, "Connect to your home WiFi to update the firmware without Bluetooth.");

    create_separator(parent, "Status");
    create_data_label(parent, "Status:", &wifi_status_label);
    create_data_label(parent, "Network:", &wifi_network_label, true);
    create_data_label(parent, "IP:", &wifi_ip_label);
    create_data_label(parent, "Signal:", &wifi_signal_label, true);
    create_data_label(parent, "Name:", &wifi_name_label, true);

    // Block A: nothing stored yet
    wifi_setup_block = create_block(parent);
    create_description_label(wifi_setup_block,
                             "Not set up. Send your WiFi details over Bluetooth with the web flasher "
                             "(WiFi setup tab) or python3 tools/grinder.py wifi-set.");
    wifi_ble_warning_label = create_description_label(wifi_setup_block, "Turn Bluetooth on first.");
    lv_obj_set_style_text_color(wifi_ble_warning_label, lv_color_hex(THEME_COLOR_WARNING), 0);

    // Block B: credentials stored
    wifi_manage_block = create_block(parent);
    create_description_label(wifi_manage_block,
                             "To change the network, send new details over Bluetooth while this page is open.");
    wifi_forget_button = create_button(wifi_manage_block, "Forget WiFi", lv_color_hex(THEME_COLOR_ERROR));
    lv_obj_set_style_margin_bottom(wifi_forget_button, 10, 0);

    bind_event(wifi_forget_button, LV_EVENT_CLICKED, ET::WIFI_FORGET);

    // Web interface: the page and API on the local network (the only place it can be switched)
    create_separator(parent, "Web interface");
    create_description_label(parent,
                             "Opens a control page on your network. While on, anyone on your WiFi can change "
                             "settings and start the grinder.");
    create_toggle_row(parent, "Web", &wifi_web_toggle);
    wifi_web_label = create_description_label(parent, "");
    lv_obj_set_style_text_color(wifi_web_label, lv_color_hex(THEME_COLOR_SUCCESS), 0);

    // Updates: arm the push endpoint and decide whether each update needs a tap on the grinder
    create_separator(parent, "Updates");
    create_description_label(parent,
                             "Lets your computer send firmware over your network (python3 tools/grinder.py "
                             "wifi-upload).");
    create_toggle_row(parent, "Receive", &wifi_push_toggle);
    // Confirm only matters while Receive is on: its text and toggle are hidden together (update_wifi_page)
    wifi_confirm_block = create_block(parent);
    create_description_label(wifi_confirm_block,
                             "Ask before installing. Turning this off lets anyone with the update token "
                             "install firmware without touching the grinder.");
    create_toggle_row(wifi_confirm_block, "Confirm", &wifi_confirm_toggle);
    wifi_listen_label = create_description_label(parent, "");
    lv_obj_set_style_text_color(wifi_listen_label, lv_color_hex(THEME_COLOR_SUCCESS), 0);

    // Firmware: check a release channel and install over WiFi (R7)
    create_separator(parent, "Firmware");
    lv_obj_t* installed_label = nullptr;
    create_data_label(parent, "Installed:", &installed_label, true);
    char installed[PULL_UI_VERSION_BUF + 16];
    lv_label_set_text(installed_label, pull_installed_text(BUILD_FIRMWARE_VERSION, BUILD_NUMBER, installed, sizeof(installed)));
    create_data_label(parent, "Latest:", &wifi_fw_latest_label, true);
    create_description_label(parent, "Include pre-releases (RC, beta) when checking.");
    create_toggle_row(parent, "Beta", &wifi_beta_toggle);
    wifi_check_button = create_button(parent, "Check for update", lv_color_hex(THEME_COLOR_ACCENT));
    wifi_install_button = create_button(parent, "Install", lv_color_hex(THEME_COLOR_SUCCESS));
    for (lv_obj_t* button : {wifi_check_button, wifi_install_button}) {
        lv_obj_set_style_margin_bottom(button, 10, 0);
        lv_obj_set_style_bg_opa(button, LV_OPA_50, LV_STATE_DISABLED);
    }
    wrap_button_text(wifi_install_button);  // only the version label can get long
    set_visible(wifi_install_button, false);
    wifi_fw_notice_label = create_description_label(parent, "");
    lv_obj_set_style_text_color(wifi_fw_notice_label, lv_color_hex(THEME_COLOR_WARNING), 0);

    bind_event(wifi_beta_toggle, LV_EVENT_VALUE_CHANGED, ET::WIFI_BETA_TOGGLE);
    bind_event(wifi_check_button, LV_EVENT_CLICKED, ET::WIFI_CHECK_UPDATE);
    bind_event(wifi_install_button, LV_EVENT_CLICKED, ET::WIFI_INSTALL_UPDATE);
    bind_event(wifi_push_toggle, LV_EVENT_VALUE_CHANGED, ET::WIFI_PUSH_TOGGLE);
    bind_event(wifi_web_toggle, LV_EVENT_VALUE_CHANGED, ET::WIFI_WEB_TOGGLE);
    bind_event(wifi_confirm_toggle, LV_EVENT_VALUE_CHANGED, ET::WIFI_CONFIRM_TOGGLE);
    // Content is filled in by reload_wifi_page() when the page is entered
}

// Toggle states come from the RAM copies in WiFiManager (Receive, Web interface, Confirm). Without credentials all three are greyed out and
// off/default: arming needs a token, and an unattended Confirm-off must not survive into a later provisioning.
void MenuScreen::apply_wifi_update_toggles() {
    auto apply = [this](lv_obj_t* toggle, bool on) {
        if (!toggle) return;
        if (on) {
            lv_obj_add_state(toggle, LV_STATE_CHECKED);
        } else {
            lv_obj_remove_state(toggle, LV_STATE_CHECKED);
        }
        if (wifi_has_credentials) {
            lv_obj_remove_state(toggle, LV_STATE_DISABLED);
        } else {
            lv_obj_add_state(toggle, LV_STATE_DISABLED);
        }
    };
    apply(wifi_push_toggle, wifi_has_credentials && wifi_manager.push_enabled());
    apply(wifi_web_toggle, wifi_has_credentials && wifi_manager.web_enabled());
    apply(wifi_confirm_toggle, wifi_manager.accept_required());
}

bool MenuScreen::wifi_credentials_changed() const {
    return wifi_loaded_revision != wifi_manager.credentials_revision();
}

void MenuScreen::sync_wifi_provisioning_window() {
    const bool want_open = is_wifi_page_current();
    if (want_open == wifi_page_active) return;

    wifi_page_active = want_open;
#if !DEBUG_EEZ_SCREEN_DEMO
    // Screen demo: the page opens and closes like any other, but the BLE provisioning window is never opened
    WiFiManager::set_provisioning_window(want_open);
#endif
    LOG_BLE("[UI] WiFi page %s (provisioning window %s)\n", want_open ? "entered" : "left",
            want_open ? "open" : "closed");
#if DEBUG_EEZ_SCREEN_DEMO
    // reload_wifi_page() opens the WiFi namespace read-write (get_ssid); the demo shows the RAM state only
    if (want_open) update_wifi_page();
#else
    if (want_open) reload_wifi_page();
#endif
}

void MenuScreen::reload_wifi_page() {
    wifi_loaded_revision = wifi_manager.credentials_revision();
    wifi_has_credentials = wifi_manager.has_credentials();
    char ssid[WIFI_SSID_MAX_LEN + 1];
    wifi_manager.get_ssid(ssid, sizeof(ssid));
    wifi_shorten_ssid(ssid, wifi_ssid_display, sizeof(wifi_ssid_display));
    apply_wifi_update_toggles();
    // The beta choice is stored; the check result lives in update_pull, so it is simply shown again. A refusal
    // message survives (it may come from the Install dialog that was just closed) and expires by itself.
    if (wifi_beta_toggle) {
        if (wifi_manager.beta_channel()) {
            lv_obj_add_state(wifi_beta_toggle, LV_STATE_CHECKED);
        } else {
            lv_obj_remove_state(wifi_beta_toggle, LV_STATE_CHECKED);
        }
    }
    update_wifi_page();
}

void MenuScreen::set_wifi_pull_notice(PullFailure why) {
    wifi_pull_notice = why;
    wifi_pull_notice_ms = millis();
    update_wifi_firmware();
}

void MenuScreen::update_wifi_page() {
    if (!wifi_status_label) return;

    // Right after Forget the radio still reports its old state until the Bluetooth task tears it down
    const WiFiState state = wifi_has_credentials ? wifi_manager.state() : WiFiState::NO_CREDENTIALS;
    const bool connected = state == WiFiState::CONNECTED;

    char text[WIFI_STATUS_TEXT_BUF];
    set_label_text_if_changed(wifi_status_label, wifi_status_text(state, wifi_manager.retry_in_ms(), text, sizeof(text)));
    uint32_t color = THEME_COLOR_TEXT_SECONDARY;
    if (connected) {
        color = THEME_COLOR_SUCCESS;
    } else if (state != WiFiState::NO_CREDENTIALS) {
        color = THEME_COLOR_WARNING;
    }
    lv_obj_set_style_text_color(wifi_status_label, lv_color_hex(color), 0);

    set_label_text_if_changed(wifi_network_label, wifi_has_credentials ? wifi_ssid_display : "--");

    if (connected) {
        char ip[16];
        wifi_manager.get_ip(ip, sizeof(ip));
        set_label_text_if_changed(wifi_ip_label, ip);
        set_label_text_if_changed(wifi_signal_label, wifi_signal_text(wifi_manager.rssi(), text, sizeof(text)));
    } else {
        set_label_text_if_changed(wifi_ip_label, "--");
        set_label_text_if_changed(wifi_signal_label, "--");
    }

    char name[WIFI_HOSTNAME_MAX_LEN + 8];
    snprintf(name, sizeof(name), "%s.local", wifi_manager.hostname());
    set_label_text_if_changed(wifi_name_label, name);

    // The server also runs for the web interface alone: each label needs its own switch as well
    const bool server_up = wifi_has_credentials && update_server.running();
    const bool listening = server_up && wifi_manager.push_enabled();
    if (listening) {
        char listen_text[96];
        set_label_text_if_changed(wifi_listen_label, update_listening_text(wifi_manager.hostname(), listen_text, sizeof(listen_text)));
    }
    set_visible(wifi_listen_label ? lv_obj_get_parent(wifi_listen_label) : nullptr, listening);

    const bool web_listening = server_up && wifi_manager.web_enabled();
    if (web_listening) {
        char ip[16];
        wifi_manager.get_ip(ip, sizeof(ip));
        char web_text[128];
        set_label_text_if_changed(wifi_web_label, web_listening_text(wifi_manager.hostname(), ip, web_text, sizeof(web_text)));
    }
    set_visible(wifi_web_label ? lv_obj_get_parent(wifi_web_label) : nullptr, web_listening);

    set_visible(wifi_setup_block, !wifi_has_credentials);
    set_visible(wifi_manage_block, wifi_has_credentials);
    // Receive off hides Confirm (not just greys it); the stored Confirm value is untouched
    set_visible(wifi_confirm_block, wifi_push_toggle && lv_obj_has_state(wifi_push_toggle, LV_STATE_CHECKED));
    // The label sits in its own padded container (create_description_label): hide that, not just the text
    set_visible(wifi_ble_warning_label ? lv_obj_get_parent(wifi_ble_warning_label) : nullptr,
                bluetooth_manager && !bluetooth_manager->is_enabled());

    update_wifi_firmware();
}

// Firmware section: everything shown comes from update_pull (state, offer, failure) through the pure pull_page_view()
void MenuScreen::update_wifi_firmware() {
    if (!wifi_fw_latest_label) return;

    const uint32_t now = millis();
    if (wifi_pull_notice != PullFailure::NONE && now - wifi_pull_notice_ms > UPDATE_PULL_NOTICE_MS) {
        wifi_pull_notice = PullFailure::NONE;
    }

    PullOffer offer;
    const bool have_offer = update_pull.offer(&offer);
    PullPageInput in;
    in.state = update_pull.state();
    in.failure = update_pull.failure();
    in.notice = wifi_pull_notice;
    in.no_release = update_pull.no_release();
    in.wifi_connected = wifi_manager.is_connected();
    in.ble_enabled = bluetooth_manager && bluetooth_manager->is_enabled();
    in.offer_version = have_offer ? offer.version : nullptr;
    in.result_ms = update_pull.result_at_ms();
    in.now_ms = now;
    PullPageView view;
    pull_page_view(in, &view);

    uint32_t tone = THEME_COLOR_TEXT_SECONDARY;
    if (view.latest_tone == PullTone::GOOD) tone = THEME_COLOR_SUCCESS;
    if (view.latest_tone == PullTone::WARN) tone = THEME_COLOR_WARNING;
    set_label_text_if_changed(wifi_fw_latest_label, view.latest);
    lv_obj_set_style_text_color(wifi_fw_latest_label, lv_color_hex(tone), 0);

    set_label_text_if_changed(lv_obj_get_child(wifi_check_button, 0), view.check_label);
    set_enabled(wifi_check_button, view.check_enabled);
    set_enabled(wifi_beta_toggle, view.beta_enabled);

    set_visible(wifi_install_button, view.show_install);
    if (view.show_install) set_label_text_if_changed(lv_obj_get_child(wifi_install_button, 0), view.install_label);

    set_label_text_if_changed(wifi_fw_notice_label, view.notice);
    // The label sits in its own padded container (create_description_label): hide that, not just the text
    set_visible(lv_obj_get_parent(wifi_fw_notice_label), view.notice[0] != '\0');
}

LV_DEPRECATIONS_IGNORE_END
