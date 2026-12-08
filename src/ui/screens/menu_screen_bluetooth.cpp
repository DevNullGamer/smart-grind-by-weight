// MenuScreen: Bluetooth page (the layout is the project page menu_bluetooth; this file keeps the live status).
#include "menu_screen.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../ble_status_view.h"
#include "../event_bridge_lvgl.h"
#include "../generated/screens.h"
#include "menu_widgets.h"


using namespace menu_ui;

namespace {

constexpr int32_t kExtClickAreaPx = 20;  // bigger touch area around the switch

}  // namespace

// Slots of the non-table widgets of the page. The Startup and GaggiMate link switches and the TX power slider are table
// rows (menu_bindings.cpp binds them).
void MenuScreen::bind_bluetooth_widgets() {
    ble_toggle = objects.menu_bluetooth_sw_enabled;
    ble_status_label = objects.menu_bluetooth_status;
    ble_timer_label = objects.menu_bluetooth_timer;
    ble_signal_label = objects.menu_bluetooth_signal_value;
    ble_tx_label = objects.menu_bluetooth_tx_value;
    remove_dose_button = objects.menu_bluetooth_btn_remove_dose;

    lv_obj_set_ext_click_area(ble_toggle, kExtClickAreaPx);
    // Removes the Profile Dose (the PROFILE page on READY); hidden while there is none
    lv_obj_set_hidden(remove_dose_button, true);

    using ET = EventBridgeLVGL::EventType;
    bind_event(ble_toggle, LV_EVENT_VALUE_CHANGED, ET::BLE_TOGGLE);
    bind_event(remove_dose_button, LV_EVENT_CLICKED, ET::MENU_REMOVE_DOSE_PROFILE);
}

void MenuScreen::set_dose_profile_row_visible(bool profile_exists) {
    if (remove_dose_button && lv_obj_is_hidden(remove_dose_button) == profile_exists) {
        lv_obj_set_hidden(remove_dose_button, !profile_exists);
    }
}

void MenuScreen::update_ble_status() {
    if (!visible || !bluetooth_manager) return;

    BleStatusInput in;
    in.link_mode = bluetooth_manager->link_mode();
    in.enabled = bluetooth_manager->is_enabled();
    in.connected = bluetooth_manager->is_connected();
    in.link_handshaken = bluetooth_manager->is_link_handshaken();
    in.timeout_remaining_ms = bluetooth_manager->get_bluetooth_timeout_remaining_ms();
    in.rssi_known = in.connected && bluetooth_manager->link_rssi_dbm(&in.rssi_dbm);
    in.tx_known = bluetooth_manager->tx_power_dbm(&in.tx_dbm);
    in.tx_preset = bluetooth_manager->tx_power_preset();

    BleStatusView view;
    ble_status_view_build(in, &view);
    apply_ble_status_view(view);
}

void MenuScreen::apply_ble_status_view(const BleStatusView& view) {
    if (view.enabled_checked) {
        lv_obj_add_state(ble_toggle, LV_STATE_CHECKED);
    } else {
        lv_obj_remove_state(ble_toggle, LV_STATE_CHECKED);
    }

    // A hidden status label keeps its last text (the view only carries meaningful text while it is visible)
    if (view.status_visible) set_label_text_if_changed(ble_status_label, view.status_text);
    lv_obj_set_hidden(ble_status_label, !view.status_visible);
    if (view.timer_visible) set_label_text_if_changed(ble_timer_label, view.timer_text);
    lv_obj_set_hidden(ble_timer_label, !view.timer_visible);

    set_label_text_if_changed(ble_signal_label, view.signal_text);
    set_label_text_if_changed(ble_tx_label, view.tx_text);
}
