// MenuScreen: Bluetooth page.
#include "menu_screen.h"
#include <Arduino.h>
#include "../../bluetooth/ble_disconnect.h"
#include "../../bluetooth/ble_tx_power.h"
#include "../../config/constants.h"
#include "../../system/nvs_settings_store.h"
#include "../event_bridge_lvgl.h"
#include "menu_widgets.h"

// lv_menu is deprecated since LVGL 9.6 (removed in v10); replacing it is tracked separately
// (chg006 item 23). All deprecation warnings are suppressed in this file, not only lv_menu ones.
LV_DEPRECATIONS_IGNORE_BEGIN

using namespace menu_ui;

void MenuScreen::create_bluetooth_page(lv_obj_t* parent) {
    init_column_page(parent);

    create_toggle_row(parent, "Enabled", &ble_toggle);
    create_setting_toggle_row(parent, ToggleSetting::BLE_STARTUP);
    create_setting_toggle_row(parent, ToggleSetting::JGBW_LINK);

    // BLE Status label
    ble_status_label = lv_label_create(parent);
    lv_label_set_text(ble_status_label, "Bluetooth: Disabled");
    lv_obj_set_style_text_font(ble_status_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(ble_status_label, lv_color_hex(THEME_COLOR_TEXT_SECONDARY), 0);
    lv_obj_set_scrollable(ble_status_label, false);

    // BLE Timer label
    ble_timer_label = lv_label_create(parent);
    lv_label_set_text(ble_timer_label, "");
    lv_obj_set_style_text_font(ble_timer_label, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(ble_timer_label, lv_color_hex(THEME_COLOR_WARNING), 0);
    lv_obj_set_scrollable(ble_timer_label, false);

    // Link readout and TX power preset (always visible: the preset can be chosen while Bluetooth is off)
    create_data_label(parent, "Signal:", &ble_signal_label, true);
    create_data_label(parent, "TX power:", &ble_tx_label, true);
    create_setting_slider_row(parent, SliderSetting::BLE_TX_POWER);
    create_description_label(parent,
                             "Signal: how well the grinder hears the other device. TX power: what it sends with. "
                             "Medium is the factory setting.");

    // Removes the Profile Dose (the PROFILE page on READY); hidden while there is none
    remove_dose_button = create_button(parent, "Remove GaggiMate profile", lv_color_hex(THEME_COLOR_WARNING));
    wrap_button_text(remove_dose_button);
    lv_obj_set_hidden(remove_dose_button, true);

    // Register the event of the Enabled toggle (done here because widgets are created lazily;
    // the Startup toggle is wired by its table row)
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
    
    // Update toggle state
    if (bluetooth_manager->is_enabled()) {
        lv_obj_add_state(ble_toggle, LV_STATE_CHECKED);
    } else {
        lv_obj_remove_state(ble_toggle, LV_STATE_CHECKED);
    }
    
    // Update status text. The GaggiMate link (LINK_ONLY: no Bluetooth Enabled, no auto-disable timer) shows in words
    // here and as the status indicator on the main screens.
    if (bluetooth_manager->link_mode() == BleLinkMode::LINK_ONLY) {
        set_label_text_if_changed(ble_status_label, bluetooth_manager->is_connected()
                                                         ? (bluetooth_manager->is_link_handshaken() ? "GaggiMate: linked" : "GaggiMate: connected")
                                                         : "GaggiMate: listening");
        lv_obj_set_hidden(ble_status_label, false);
        lv_obj_set_hidden(ble_timer_label, true);
    } else if (bluetooth_manager->is_enabled()) {
        if (bluetooth_manager->is_connected()) {
            set_label_text_if_changed(ble_status_label, "Connected");
        } else {
            set_label_text_if_changed(ble_status_label, "Advertising");
        }
        lv_obj_set_hidden(ble_status_label, false);
        
        // Show remaining time
        unsigned long remaining_ms = bluetooth_manager->get_bluetooth_timeout_remaining_ms();
        unsigned long remaining_min = remaining_ms / (60 * 1000);
        char timer_text[64];
        snprintf(timer_text, sizeof(timer_text), "Auto-disable in: %lu min", remaining_min);
        set_label_text_if_changed(ble_timer_label, timer_text);
        lv_obj_set_hidden(ble_timer_label, false);
    } else {
        // When nothing to display hide the status labels
        lv_obj_set_hidden(ble_status_label, true);
        lv_obj_set_hidden(ble_timer_label, true);
    }

    // Signal: only while a client is connected and the controller gave a sample
    char text[WIFI_STATUS_TEXT_BUF];
    int dbm = 0;
    if (bluetooth_manager->is_connected() && bluetooth_manager->link_rssi_dbm(&dbm)) {
        set_label_text_if_changed(ble_signal_label, wifi_signal_text(dbm, text, sizeof(text)));
    } else {
        set_label_text_if_changed(ble_signal_label, "--");
    }

    // TX power: the radio's read-back while Bluetooth serves, else the chosen preset (not applied yet)
    if (bluetooth_manager->tx_power_dbm(&dbm)) {
        ble_format_dbm(text, sizeof(text), dbm);
    } else {
        int preset_dbm = 0;
        if (ble_tx_preset_dbm(bluetooth_manager->tx_power_preset(), &preset_dbm)) {
            char dbm_text[16];
            ble_format_dbm(dbm_text, sizeof(dbm_text), preset_dbm);
            snprintf(text, sizeof(text), "%s (setting)", dbm_text);
        } else {
            snprintf(text, sizeof(text), "--");
        }
    }
    set_label_text_if_changed(ble_tx_label, text);
}

LV_DEPRECATIONS_IGNORE_END
