#pragma once
#include <lvgl.h>
#include "../../config/constants.h"
#include "../../bluetooth/manager.h"
#include "../../controllers/grind_controller.h"
#include "../../system/diagnostics_controller.h"
#include "../../network/pull_ui_text.h"
#include "../../network/wifi_status_text.h"
#include "../../system/menu_setting_table.h"
#include "../event_bridge_lvgl.h"
#include "../ui_helpers.h"
#include "menu_nav.h"

class GrindingScreen;  // Forward declaration
struct BleStatusView;  // ui/ble_status_view.h
struct WifiPageView;   // ui/wifi_page_view.h

class MenuScreen {
private:
    lv_obj_t* screen = nullptr;  // menu_frame_panel (EEZ project): header, title, content container
    MenuNav nav_;                // shows one page at a time; the root list is menu_main (EEZ project)
    MenuNavTarget nav_targets_[static_cast<size_t>(MenuPage::COUNT)] = {};  // user data of the main list rows

    // Info tab elements
    lv_obj_t* uptime_label = nullptr;
    lv_obj_t* memory_label = nullptr;
    lv_obj_t* instant_label = nullptr;
    lv_obj_t* samples_label = nullptr;
    lv_obj_t* raw_label = nullptr;
    lv_obj_t* sessions_label = nullptr;
    lv_obj_t* events_label = nullptr;
    lv_obj_t* measurements_label = nullptr;
    lv_obj_t* refresh_stats_button = nullptr;

    // Lifetime statistics labels
    lv_obj_t* stat_total_grinds_label = nullptr;
    lv_obj_t* stat_shots_label = nullptr;
    lv_obj_t* stat_motor_runtime_label = nullptr;
    lv_obj_t* stat_device_uptime_label = nullptr;
    lv_obj_t* stat_total_weight_label = nullptr;
    lv_obj_t* stat_mode_grinds_label = nullptr;
    lv_obj_t* stat_avg_accuracy_label = nullptr;
    lv_obj_t* stat_total_pulses_label = nullptr;
    
    // Menu toggle elements
    lv_obj_t* ble_toggle = nullptr;
    lv_obj_t* ble_status_label = nullptr;
    lv_obj_t* ble_timer_label = nullptr;
    lv_obj_t* ble_signal_label = nullptr;    // "Signal:" value (link RSSI while connected, else "--")
    lv_obj_t* ble_tx_label = nullptr;        // "TX power:" value (read-back, or the chosen preset + " (setting)")
    lv_obj_t* remove_dose_button = nullptr;  // "Remove GaggiMate profile": shown only while the Profile Dose exists
    lv_obj_t* setting_toggles_[TOGGLE_SETTING_COUNT] = {};  // table-driven toggles (menu_screen_settings.cpp)
    lv_obj_t* setting_sliders_[SLIDER_SETTING_COUNT] = {};        // table-driven sliders (menu_screen_settings.cpp)
    lv_obj_t* setting_slider_labels_[SLIDER_SETTING_COUNT] = {};  // the label row above each slider
    lv_obj_t* purge_button = nullptr;
    lv_obj_t* reset_button = nullptr;
    
    lv_obj_t* setting_radios_[RADIO_SETTING_COUNT] = {};  // table-driven radio groups (menu_screen_settings.cpp)

    // Hardware board page elements
    lv_obj_t* board_status_label = nullptr;

    // WiFi page elements (menu_screen_wifi.cpp)
    lv_obj_t* wifi_status_label = nullptr;
    lv_obj_t* wifi_network_label = nullptr;
    lv_obj_t* wifi_ip_label = nullptr;
    lv_obj_t* wifi_signal_label = nullptr;
    lv_obj_t* wifi_name_label = nullptr;
    lv_obj_t* wifi_setup_block = nullptr;      // shown while no credentials are stored
    lv_obj_t* wifi_ble_warning_block = nullptr;  // "Turn Bluetooth on first.", inside the setup block
    lv_obj_t* wifi_manage_block = nullptr;     // shown while credentials are stored
    lv_obj_t* wifi_confirm_block = nullptr;    // Confirm description + toggle, hidden while Receive is off
    lv_obj_t* wifi_forget_button = nullptr;
    lv_obj_t* wifi_push_toggle = nullptr;      // "Receive": arms the push endpoint
    lv_obj_t* wifi_confirm_toggle = nullptr;   // "Confirm": every update needs a tap on INSTALL
    lv_obj_t* wifi_listen_block = nullptr;     // container of the listening text, shown while Receive is on and the endpoint runs
    lv_obj_t* wifi_listen_label = nullptr;     // "Listening: <name>.local"
    lv_obj_t* wifi_web_toggle = nullptr;       // "Web": switches the web interface (page and API) on or off
    lv_obj_t* wifi_web_block = nullptr;        // container of the web text, shown while the web interface is on and the server runs
    lv_obj_t* wifi_web_label = nullptr;        // "Web interface: <name>.local and the IP"
    // Firmware section (pull update)
    lv_obj_t* wifi_fw_latest_label = nullptr;  // "Latest:" value
    lv_obj_t* wifi_beta_toggle = nullptr;      // include prereleases
    lv_obj_t* wifi_check_button = nullptr;
    lv_obj_t* wifi_check_label = nullptr;      // caption of the Check button ("Checking..." while it runs)
    lv_obj_t* wifi_install_button = nullptr;   // only visible while a fresh AVAILABLE result exists
    lv_obj_t* wifi_install_label = nullptr;    // caption of the Install button ("Install v<version>")
    lv_obj_t* wifi_notice_block = nullptr;     // container of the notice, hidden while there is nothing to say
    lv_obj_t* wifi_fw_notice_label = nullptr;  // refusal / error text under the buttons
    PullFailure wifi_pull_notice = PullFailure::NONE;  // refusal of the user's last tap, expires after UPDATE_PULL_NOTICE_MS
    uint32_t wifi_pull_notice_ms = 0;
    char wifi_ssid_display[WIFI_STATUS_TEXT_BUF] = {0};  // shortened SSID, cached from NVS
    bool wifi_has_credentials = false;                   // cached from NVS
    uint32_t wifi_loaded_revision = 0;                   // WiFiManager::credentials_revision() at last reload
    bool wifi_page_active = false;                     // provisioning window opened by this page

    // Tools entries / scale page elements
    lv_obj_t* scale_item = nullptr;
    lv_obj_t* cal_button = nullptr;
    lv_obj_t* motor_test_button = nullptr;
    lv_obj_t* autotune_button = nullptr;
    lv_obj_t* scale_weight_label = nullptr;
    lv_obj_t* scale_tare_button = nullptr;

    // Diagnostics tab elements
    lv_obj_t* diag_status_label = nullptr;
    lv_obj_t* diag_calibration_factor_label = nullptr;
    lv_obj_t* diag_std_dev_g_label = nullptr;
    lv_obj_t* diag_std_dev_adc_label = nullptr;
    lv_obj_t* diag_noise_level_label = nullptr;
    lv_obj_t* diag_motor_latency_label = nullptr;
    lv_obj_t* diag_info_label = nullptr;
    lv_obj_t* diag_reset_button = nullptr;

    // Common elements
    bool visible = false;
    bool scale_active = false;
    
    BluetoothManager* bluetooth_manager = nullptr;
    GrindController* grind_controller = nullptr;
    GrindingScreen* grinding_screen = nullptr;
    class HardwareManager* hardware_manager = nullptr; // Forward declaration to access preferences
    DiagnosticsController* diagnostics_controller = nullptr;

public:
    void create(BluetoothManager* bluetooth, GrindController* grind_ctrl, GrindingScreen* grind_screen, class HardwareManager* hw_mgr, DiagnosticsController* diag_ctrl);
    void show();
    void hide();
    void update_info(const WeightSensor* weight_sensor, unsigned long uptime_ms, size_t free_heap);
    void update_diagnostics(WeightSensor* weight_sensor);
    void update_ble_status();
    // Shows a Bluetooth page state (texts, visibilities, Enabled switch); update_ble_status() builds it from the
    // BluetoothManager, the screen demo from a made-up state (ui/ble_status_view.h)
    void apply_ble_status_view(const BleStatusView& view);
    // Shows the Bluetooth page row that removes the GaggiMate profile (Profile Dose) only while one exists
    void set_dose_profile_row_visible(bool profile_exists);
    void refresh_statistics(bool show_overlay = true);
    // Sets all table-driven toggles to the stored values (menu_screen_settings.cpp)
    void refresh_setting_toggles();
    // Selects the stored button of every table-driven radio group (menu_screen_settings.cpp)
    void refresh_setting_radios();
    // Sets all table-driven sliders and their labels to the stored values (menu_screen_settings.cpp)
    void refresh_setting_sliders();
    // Shows the label text of a slider position
    void set_setting_slider_label(SliderSetting id, int pos);
    void update_board_page();
    // Runtime values only (state, IP, signal, blocks); cheap, no NVS access
    void update_wifi_page();
    // Re-reads the stored SSID / credentials flag from NVS (page entry and after Forget), then update_wifi_page()
    void reload_wifi_page();
    bool is_wifi_page_current() const;
    // True while the menu is visible and that page is the one on screen (per-frame updates run only then)
    bool is_info_page_current() const;
    bool is_diagnostics_page_current() const;
    bool is_ble_page_current() const;
    // Shows why a tap on Check / Install was refused until it expires (PullFailure::NONE clears it)
    void set_wifi_pull_notice(PullFailure why);
    // True if credentials were stored/cleared since reload_wifi_page() last ran
    bool wifi_credentials_changed() const;
    void reset_scale_display();
    void update_scale_weight(float weight);

    bool is_visible() const { return visible; }
    lv_obj_t* get_screen() const { return screen; }
    const MenuNav& get_nav() const { return nav_; }
    lv_obj_t* get_diagnostics_page() const { return nav_.panel(MenuPage::DIAGNOSTICS); }
    lv_obj_t* get_cal_button() const { return cal_button; }
    lv_obj_t* get_purge_button() const { return purge_button; }
    lv_obj_t* get_reset_button() const { return reset_button; }
    lv_obj_t* get_motor_test_button() const { return motor_test_button; }
    lv_obj_t* get_autotune_button() const { return autotune_button; }
    bool is_scale_page_active() const { return scale_active; }
    lv_obj_t* get_ble_toggle() const { return ble_toggle; }
    lv_obj_t* get_setting_toggle(ToggleSetting id) const { return setting_toggles_[static_cast<size_t>(id)]; }
    static EventBridgeLVGL::EventType setting_toggle_event(ToggleSetting id);
    lv_obj_t* get_refresh_stats_button() const { return refresh_stats_button; }
    lv_obj_t* get_diag_reset_button() const { return diag_reset_button; }
    lv_obj_t* get_setting_slider(SliderSetting id) const { return setting_sliders_[static_cast<size_t>(id)]; }
    lv_obj_t* get_setting_slider_label(SliderSetting id) const { return setting_slider_labels_[static_cast<size_t>(id)]; }
    static EventBridgeLVGL::EventType setting_slider_event(SliderSetting id, bool released);
    lv_obj_t* get_setting_radio(RadioSetting id) const { return setting_radios_[static_cast<size_t>(id)]; }
    static EventBridgeLVGL::EventType setting_radio_event(RadioSetting id);
    lv_obj_t* get_wifi_push_toggle() const { return wifi_push_toggle; }
    lv_obj_t* get_wifi_web_toggle() const { return wifi_web_toggle; }
    lv_obj_t* get_wifi_confirm_toggle() const { return wifi_confirm_toggle; }
    lv_obj_t* get_wifi_beta_toggle() const { return wifi_beta_toggle; }
    lv_obj_t* get_wifi_check_button() const { return wifi_check_button; }
    lv_obj_t* get_wifi_install_button() const { return wifi_install_button; }

#if DEBUG_EEZ_SCREEN_DEMO
    // Screen demo only (ui/eez_demo.cpp). Opens a page scrolled to the top. MenuNav still calls the page-changed
    // callback, so on_page_changed runs as on the grinder: statistics refresh (Data and Stats pages, with the
    // LOADING STATISTICS overlay), scale reset, an unhandled MENU_SCALE_OPEN (log only) and the WiFi window check
    // (no BLE window in the demo). Nothing writes or drives hardware.
    // 0 = root list, then Info, Bluetooth, WiFi, Display, Grind Settings, Hardware board, Scale, Logs & Data,
    // Lifetime Stats, Diagnostics (kDebugPageCount entries). The menu must already be shown.
    static constexpr int kDebugPageCount = 11;
    static_assert(kDebugPageCount == static_cast<int>(MenuPage::COUNT), "debug page indices follow MenuPage");
    void debug_open_page(int index);
    // Scrolls the shown page by about one screen (dir > 0 down, dir < 0 up); false when it is already at that end
    bool debug_scroll_step(int dir);
    // Shows made-up Bluetooth states on the Bluetooth page (display only; nothing touches the Bluetooth stack):
    // 0 on and advertising, 1 on and connected, 2 GaggiMate link listening, 3 GaggiMate link linked, 4 off
    static constexpr int kDebugBleVariantCount = 5;
    void debug_show_ble_variant(int index);
    // Shows made-up WiFi page states (display only; the radio, the server and the update engine are not touched):
    // 0 not set up with Bluetooth off, 1 not set up, 2 connecting, 3 connected, 4 connected with Receive and Web on,
    // 5 waiting to retry, 6 update available, 7 check failed, 8 checking with a refused tap, 9 install failed
    static constexpr int kDebugWifiVariantCount = 10;
    void debug_show_wifi_variant(int index);
#endif

private:
    void create_menu_ui();
    bool is_page_current(MenuPage page) const;  // menu visible and `page` is the one on screen
    void on_page_changed(MenuPage page);        // page-entry duties (statistics, scale, WiFi window)
    // Take the named widgets of the Bluetooth, Logs & Data, Info, Lifetime Stats, Diagnostics and Scale pages from the
    // project (the table rows are bound by bind_setting_widgets()) and wire their events
    void bind_bluetooth_widgets();    // menu_screen_bluetooth.cpp
    void bind_data_widgets();         // menu_screen_data.cpp
    void bind_info_widgets();         // menu_screen_info.cpp
    void bind_stats_widgets();        // menu_screen_data.cpp
    void bind_diagnostics_widgets();  // menu_screen_diagnostics.cpp
    void bind_scale_widgets();        // menu_screen_scale.cpp
    // Binds the table-driven widgets of the EEZ pages (menu_bindings.cpp): finds each widget by its identifier, sets
    // the slider range and touch area, wires the events and fills setting_*_[] (a null slot is a table row whose page does not bind it yet)
    void bind_setting_widgets();
    void bind_setting_toggle(ToggleSetting id, lv_obj_t* toggle);                         // menu_screen_settings.cpp
    void bind_setting_slider(SliderSetting id, lv_obj_t* slider, lv_obj_t* label);        // menu_screen_settings.cpp
    void bind_setting_radio(RadioSetting id, lv_obj_t* group);                            // menu_screen_settings.cpp
    void bind_wifi_widgets();          // takes the named slots of the WiFi page and wires its events (menu_screen_wifi.cpp)
    void apply_wifi_update_toggles();  // Receive / Confirm switch states and greying from WiFiManager (menu_screen_wifi.cpp)
    void apply_wifi_toggle_states(const WifiPageView& view);
    void apply_wifi_view(const WifiPageView& view);       // texts, tones, blocks and the Firmware section of a view
    void apply_wifi_firmware_view(const PullPageView& view);
    void update_wifi_firmware();       // Firmware section: Latest row, buttons, notice (menu_screen_wifi.cpp)
    // Opens/closes the BLE provisioning window to match "WiFi page is the current page of the visible menu"
    void sync_wifi_provisioning_window();
};
