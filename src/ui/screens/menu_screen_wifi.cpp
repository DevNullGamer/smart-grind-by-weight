// MenuScreen: WiFi page (the layout is the project page menu_wifi; this file keeps the live status, Forget, the BLE
// provisioning window and the Firmware section). What the page shows comes from the pure ui/wifi_page_view.*.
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
#include "../generated/screens.h"
#include "../wifi_page_view.h"
#include "menu_widgets.h"


using namespace menu_ui;

namespace {

constexpr int32_t kExtClickAreaPx = 20;  // bigger touch area around a switch

uint32_t tone_color(PullTone tone) {
    if (tone == PullTone::GOOD) return THEME_COLOR_SUCCESS;
    if (tone == PullTone::WARN) return THEME_COLOR_WARNING;
    return THEME_COLOR_TEXT_SECONDARY;
}

// A refusal message expires by itself
void expire_notice(PullFailure* notice, uint32_t notice_ms, uint32_t now) {
    if (*notice != PullFailure::NONE && now - notice_ms > UPDATE_PULL_NOTICE_MS) *notice = PullFailure::NONE;
}

// Firmware section input: everything comes from update_pull (state, offer, failure) plus the tap refusal
void fill_pull_input(PullPageInput* in, PullOffer* offer, PullFailure notice, bool ble_enabled, uint32_t now) {
    const bool have_offer = update_pull.offer(offer);
    in->state = update_pull.state();
    in->failure = update_pull.failure();
    in->notice = notice;
    in->no_release = update_pull.no_release();
    in->wifi_connected = wifi_manager.is_connected();
    in->ble_enabled = ble_enabled;
    in->offer_version = have_offer ? offer->version : nullptr;
    in->result_ms = update_pull.result_at_ms();
    in->now_ms = now;
}

}  // namespace

// Slots of the page (every widget is named in the project; layout, texts and static colours live in Studio). Visibility,
// live texts, tones, switch states, the 20 px touch areas and all events stay here.
void MenuScreen::bind_wifi_widgets() {
    using ET = EventBridgeLVGL::EventType;

    wifi_status_label = objects.menu_wifi_status_value;
    wifi_network_label = objects.menu_wifi_network_value;
    wifi_ip_label = objects.menu_wifi_ip_value;
    wifi_signal_label = objects.menu_wifi_signal_value;
    wifi_name_label = objects.menu_wifi_name_value;
    wifi_setup_block = objects.menu_wifi_setup_block;
    wifi_ble_warning_block = objects.menu_wifi_ble_warning_block;
    wifi_manage_block = objects.menu_wifi_manage_block;
    wifi_confirm_block = objects.menu_wifi_confirm_block;
    wifi_forget_button = objects.menu_wifi_btn_forget;
    wifi_push_toggle = objects.menu_wifi_sw_receive;
    wifi_confirm_toggle = objects.menu_wifi_sw_confirm;
    wifi_web_toggle = objects.menu_wifi_sw_web;
    wifi_beta_toggle = objects.menu_wifi_sw_beta;
    wifi_listen_block = objects.menu_wifi_listen_block;
    wifi_listen_label = objects.menu_wifi_listen_block_text;
    wifi_web_block = objects.menu_wifi_web_block;
    wifi_web_label = objects.menu_wifi_web_block_text;
    wifi_fw_latest_label = objects.menu_wifi_latest_value;
    wifi_check_button = objects.menu_wifi_btn_check;
    wifi_check_label = objects.menu_wifi_btn_check_label;
    wifi_install_button = objects.menu_wifi_btn_install;
    wifi_install_label = objects.menu_wifi_btn_install_label;
    wifi_notice_block = objects.menu_wifi_notice_block;
    wifi_fw_notice_label = objects.menu_wifi_notice_block_text;

    for (lv_obj_t* toggle : {wifi_push_toggle, wifi_confirm_toggle, wifi_web_toggle, wifi_beta_toggle}) {
        lv_obj_set_ext_click_area(toggle, kExtClickAreaPx);
    }

    char installed[PULL_UI_VERSION_BUF + 16];
    lv_label_set_text(objects.menu_wifi_installed_value, pull_installed_text(BUILD_FIRMWARE_VERSION, BUILD_NUMBER, installed, sizeof(installed)));
    set_visible(wifi_install_button, false);  // only while a fresh AVAILABLE result exists

    bind_event(wifi_forget_button, LV_EVENT_CLICKED, ET::WIFI_FORGET);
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
    WifiPageInput in;
    in.has_credentials = wifi_has_credentials;
    in.push_enabled = wifi_manager.push_enabled();
    in.web_enabled = wifi_manager.web_enabled();
    in.accept_required = wifi_manager.accept_required();
    WifiPageView view;
    wifi_page_view_build(in, &view);
    apply_wifi_toggle_states(view);
}

void MenuScreen::apply_wifi_toggle_states(const WifiPageView& view) {
    auto apply = [&view](lv_obj_t* toggle, bool on) {
        if (!toggle) return;
        if (on) {
            lv_obj_add_state(toggle, LV_STATE_CHECKED);
        } else {
            lv_obj_remove_state(toggle, LV_STATE_CHECKED);
        }
        if (view.toggles_disabled) {
            lv_obj_add_state(toggle, LV_STATE_DISABLED);
        } else {
            lv_obj_remove_state(toggle, LV_STATE_DISABLED);
        }
    };
    apply(wifi_push_toggle, view.push_checked);
    apply(wifi_web_toggle, view.web_checked);
    apply(wifi_confirm_toggle, view.confirm_checked);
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

    const uint32_t now = millis();
    expire_notice(&wifi_pull_notice, wifi_pull_notice_ms, now);

    WifiPageInput in;
    in.has_credentials = wifi_has_credentials;
    in.state = wifi_has_credentials ? wifi_manager.state() : WiFiState::NO_CREDENTIALS;
    in.retry_in_ms = wifi_manager.retry_in_ms();
    in.ssid_display = wifi_ssid_display;
    char ip[WIFI_VIEW_IP_BUF];
    wifi_manager.get_ip(ip, sizeof(ip));
    in.ip = ip;
    in.rssi_dbm = wifi_manager.rssi();
    in.hostname = wifi_manager.hostname();
    in.server_running = update_server.running();
    in.push_enabled = wifi_manager.push_enabled();
    in.web_enabled = wifi_manager.web_enabled();
    in.accept_required = wifi_manager.accept_required();
    in.push_toggle_checked = wifi_push_toggle && lv_obj_has_state(wifi_push_toggle, LV_STATE_CHECKED);
    in.ble_off = bluetooth_manager && !bluetooth_manager->is_enabled();
    PullOffer offer;
    fill_pull_input(&in.pull, &offer, wifi_pull_notice, bluetooth_manager && bluetooth_manager->is_enabled(), now);

    WifiPageView view;
    wifi_page_view_build(in, &view);
    apply_wifi_view(view);
}

// Firmware section only (a tap refusal changes just this part)
void MenuScreen::update_wifi_firmware() {
    if (!wifi_fw_latest_label) return;

    const uint32_t now = millis();
    expire_notice(&wifi_pull_notice, wifi_pull_notice_ms, now);

    PullPageInput in;
    PullOffer offer;
    fill_pull_input(&in, &offer, wifi_pull_notice, bluetooth_manager && bluetooth_manager->is_enabled(), now);
    PullPageView view;
    pull_page_view(in, &view);
    apply_wifi_firmware_view(view);
}

// Everything except the switch states (those are set on page entry by apply_wifi_update_toggles)
void MenuScreen::apply_wifi_view(const WifiPageView& view) {
    set_label_text_if_changed(wifi_status_label, view.status_text);
    lv_obj_set_style_text_color(wifi_status_label, lv_color_hex(tone_color(view.status_tone)), 0);
    set_label_text_if_changed(wifi_network_label, view.network_text);
    set_label_text_if_changed(wifi_ip_label, view.ip_text);
    set_label_text_if_changed(wifi_signal_label, view.signal_text);
    set_label_text_if_changed(wifi_name_label, view.name_text);

    // A hidden text keeps its last content (the view only carries meaningful text while it is visible)
    if (view.listen_visible) set_label_text_if_changed(wifi_listen_label, view.listen_text);
    set_visible(wifi_listen_block, view.listen_visible);
    if (view.web_visible) set_label_text_if_changed(wifi_web_label, view.web_text);
    set_visible(wifi_web_block, view.web_visible);

    set_visible(wifi_setup_block, view.setup_block_visible);
    set_visible(wifi_manage_block, view.manage_block_visible);
    set_visible(wifi_confirm_block, view.confirm_block_visible);
    set_visible(wifi_ble_warning_block, view.ble_warning_visible);

    apply_wifi_firmware_view(view.firmware);
}

// Firmware section: everything shown comes from update_pull (state, offer, failure) through the pure pull_page_view()
void MenuScreen::apply_wifi_firmware_view(const PullPageView& view) {
    set_label_text_if_changed(wifi_fw_latest_label, view.latest);
    lv_obj_set_style_text_color(wifi_fw_latest_label, lv_color_hex(tone_color(view.latest_tone)), 0);

    set_label_text_if_changed(wifi_check_label, view.check_label);
    set_enabled(wifi_check_button, view.check_enabled);
    set_enabled(wifi_beta_toggle, view.beta_enabled);

    set_visible(wifi_install_button, view.show_install);
    if (view.show_install) set_label_text_if_changed(wifi_install_label, view.install_label);

    set_label_text_if_changed(wifi_fw_notice_label, view.notice);
    set_visible(wifi_notice_block, view.notice[0] != '\0');
}

#if DEBUG_EEZ_SCREEN_DEMO
// Made-up WiFi / update states for the demo scenarios. Display only: nothing here reads or drives the radio, the server
// or the update engine; the switches and the beta box are set as page entry would set them.
void MenuScreen::debug_show_wifi_variant(int index) {
    if (!screen || index < 0 || index >= kDebugWifiVariantCount) return;

    const uint32_t now = millis();
    WifiPageInput in;
    in.hostname = "grindbyweight";
    in.pull.now_ms = now;
    in.pull.result_ms = now;
    in.pull.ble_enabled = true;
    if (index >= 2) {  // everything but "not set up": credentials stored
        in.has_credentials = true;
        in.ssid_display = "HomeNetwork";
        in.state = WiFiState::CONNECTED;
        in.ip = "192.168.1.42";
        in.rssi_dbm = -58;
        in.server_running = true;
        in.pull.wifi_connected = true;
    }
    switch (index) {
        case 0:  // not set up, Bluetooth off: the setup block warns about it
            in.ble_off = true;
            in.pull.ble_enabled = false;
            break;
        case 1:  // not set up, Bluetooth on
            break;
        case 2:  // associating
            in.state = WiFiState::CONNECTING;
            in.pull.wifi_connected = false;
            break;
        case 3:  // connected, Receive and Web off (Confirm hidden)
            break;
        case 4:  // connected, Receive on (Confirm shown, "Listening") and Web on
            in.push_enabled = true;
            in.push_toggle_checked = true;
            in.web_enabled = true;
            in.accept_required = true;
            break;
        case 5:  // lost the network, retry pending
            in.state = WiFiState::WAITING_RETRY;
            in.retry_in_ms = 18000;
            in.pull.wifi_connected = false;
            break;
        case 6:  // update available (long version: the Install caption wraps), Receive on with Confirm off, beta on
            in.push_enabled = true;
            in.push_toggle_checked = true;
            in.accept_required = false;
            in.beta_channel = true;
            in.pull.state = PullState::AVAILABLE;
            in.pull.offer_version = "1.5.0-rc.3";
            break;
        case 7:  // the check could not reach the server
            in.pull.state = PullState::CHECK_FAILED;
            in.pull.failure = PullFailure::NO_CONNECTION;
            break;
        case 8:  // a check is running (Check and Beta greyed out) and the last tap was refused
            in.pull.state = PullState::CHECKING;
            in.pull.notice = PullFailure::BLE_CONNECTED;
            break;
        default:  // an install failed and Bluetooth is off
            in.pull.state = PullState::FAILED;
            in.pull.failure = PullFailure::LOW_MEMORY;
            in.pull.ble_enabled = false;
            in.ble_off = true;
            break;
    }

    WifiPageView view;
    wifi_page_view_build(in, &view);
    apply_wifi_toggle_states(view);
    if (view.beta_checked) {
        lv_obj_add_state(wifi_beta_toggle, LV_STATE_CHECKED);
    } else {
        lv_obj_remove_state(wifi_beta_toggle, LV_STATE_CHECKED);
    }
    apply_wifi_view(view);
}
#endif
