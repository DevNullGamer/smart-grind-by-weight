#include "menu_screen.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../../logging/grind_logging.h"
#include "../../system/statistics_manager.h"
#include "../../hardware/hardware_manager.h"
#include "../ble_status_view.h"
#include "../generated/screens.h"
#include "grinding_screen.h"
#include "../event_bridge_lvgl.h"
#include "../../config/logging.h"
#include "../components/blocking_overlay.h"
#include "menu_widgets.h"

using namespace menu_ui;

namespace {

using ET = EventBridgeLVGL::EventType;
constexpr ET kNoAction = static_cast<ET>(-1);

// Back button: leaves a sub-page; on the root list it raises MENU_BACK (the controller leaves the menu)
void back_clicked(lv_event_t* e) {
    MenuNav* nav = static_cast<MenuNav*>(lv_event_get_user_data(e));
    if (!nav->back()) {
        EventBridgeLVGL::handle_event(ET::MENU_BACK, e);
    }
}

// Tap on a main-list row that opens a page
void row_clicked(lv_event_t* e) {
    const MenuNavTarget* target = static_cast<const MenuNavTarget*>(lv_event_get_user_data(e));
    target->nav->open(target->page);
}

}  // namespace

void MenuScreen::create(BluetoothManager* bluetooth, GrindController* grind_ctrl, GrindingScreen* grind_screen, class HardwareManager* hw_mgr, DiagnosticsController* diag_ctrl) {
    bluetooth_manager = bluetooth;
    grind_controller = grind_ctrl;
    grinding_screen = grind_screen;
    hardware_manager = hw_mgr;
    diagnostics_controller = diag_ctrl;

    // Create menu UI immediately at boot for instant access
    create_menu_ui();
}

void MenuScreen::create_menu_ui() {
    if (screen) {
        return; // Already created
    }

    LOG_BLE("[%lums MENU] Creating menu UI\n", millis());

    // The frame (header with back button and title, content container), the root list and the Bluetooth, Display,
    // Grind Settings, Hardware board, Logs & Data, WiFi, Info, Lifetime Stats, Diagnostics and Scale pages come from
    // eez/ui.eez-project (chg029-M1 to M6)
    create_screen_menu_frame();
    screen = adopt_eez_panel(objects.menu_frame, objects.menu_frame_panel, lv_screen_active());
    lv_obj_set_hidden(screen, true);  // the menu starts hidden; show() reveals it
    lv_obj_t* back_button = objects.menu_frame_back_btn;
    lv_obj_t* content = objects.menu_frame_content;
    lv_obj_t* title_label = objects.menu_frame_title;
    lv_obj_t* spacer = objects.menu_frame_spacer;
    lv_obj_t* header = objects.menu_frame_header;

    create_screen_menu_main();
    lv_obj_t* root_panel = adopt_eez_panel(objects.menu_main, objects.menu_main_panel, content);

    nav_.set_frame(title_label, content);
    nav_.register_page(MenuPage::ROOT, root_panel);

    create_screen_menu_bluetooth();
    nav_.register_page(MenuPage::BLUETOOTH, adopt_eez_panel(objects.menu_bluetooth, objects.menu_bluetooth_panel, content));
    create_screen_menu_display();
    nav_.register_page(MenuPage::DISPLAY_PAGE, adopt_eez_panel(objects.menu_display, objects.menu_display_panel, content));
    create_screen_menu_grind();
    nav_.register_page(MenuPage::GRIND, adopt_eez_panel(objects.menu_grind, objects.menu_grind_panel, content));
    create_screen_menu_board();
    nav_.register_page(MenuPage::BOARD, adopt_eez_panel(objects.menu_board, objects.menu_board_panel, content));
    board_status_label = objects.menu_board_status_value;
    create_screen_menu_data();
    nav_.register_page(MenuPage::DATA, adopt_eez_panel(objects.menu_data, objects.menu_data_panel, content));
    create_screen_menu_wifi();
    nav_.register_page(MenuPage::WIFI, adopt_eez_panel(objects.menu_wifi, objects.menu_wifi_panel, content));
    create_screen_menu_info();
    nav_.register_page(MenuPage::INFO, adopt_eez_panel(objects.menu_info, objects.menu_info_panel, content));
    create_screen_menu_stats();
    nav_.register_page(MenuPage::STATS, adopt_eez_panel(objects.menu_stats, objects.menu_stats_panel, content));
    create_screen_menu_diag();
    nav_.register_page(MenuPage::DIAGNOSTICS, adopt_eez_panel(objects.menu_diag, objects.menu_diag_panel, content));
    create_screen_menu_scale();
    nav_.register_page(MenuPage::SCALE, adopt_eez_panel(objects.menu_scale, objects.menu_scale_panel, content));
    bind_setting_widgets();
    bind_bluetooth_widgets();
    bind_data_widgets();
    bind_wifi_widgets();
    bind_info_widgets();
    bind_stats_widgets();
    bind_diagnostics_widgets();
    bind_scale_widgets();

    // Fix-up Studio cannot express: the 56 pt weight font (Studio only offers the enabled sizes; the project holds a 36 pt stand-in)
    scale_weight_label = objects.menu_scale_weight_font56;
    lv_obj_set_style_text_font(scale_weight_label, &lv_font_montserrat_56, 0);

    // Fix-ups the project cannot express: a big touch area around the back chevron, and a spacer as wide and as
    // high as the back button so that the page title is centred in the header
    lv_obj_set_ext_click_area(back_button, 200);
    lv_obj_add_event_cb(back_button, back_clicked, LV_EVENT_CLICKED, &nav_);
    lv_obj_update_layout(header);
    lv_obj_set_size(spacer, lv_obj_get_width(back_button), lv_obj_get_height(back_button));

    // Main-list rows, in list order. `handle` keeps the row for entries other code needs, `page` is the sub-page a
    // tap opens (ROOT = none), `action` an event raised on tap (kNoAction = none). One entry per menu_main_row_*.
    struct MainRow {
        lv_obj_t* const* slot;
        MenuPage page;
        ET action;
        lv_obj_t* MenuScreen::* handle;
    };
    static const MainRow kMainRows[] = {
        {&objects.menu_main_row_scale,       MenuPage::SCALE,        kNoAction,           &MenuScreen::scale_item},
        {&objects.menu_main_row_calibrate,   MenuPage::ROOT,         ET::MENU_CALIBRATE,  &MenuScreen::cal_button},
        {&objects.menu_main_row_autotune,    MenuPage::ROOT,         ET::MENU_AUTOTUNE,   &MenuScreen::autotune_button},
        {&objects.menu_main_row_motor_test,  MenuPage::ROOT,         ET::MENU_MOTOR_TEST, &MenuScreen::motor_test_button},
        {&objects.menu_main_row_bluetooth,   MenuPage::BLUETOOTH,    kNoAction,           nullptr},
        {&objects.menu_main_row_wifi,        MenuPage::WIFI,         kNoAction,           nullptr},
        {&objects.menu_main_row_display,     MenuPage::DISPLAY_PAGE, kNoAction,           nullptr},
        {&objects.menu_main_row_grind,       MenuPage::GRIND,        kNoAction,           nullptr},
        {&objects.menu_main_row_board,       MenuPage::BOARD,        kNoAction,           nullptr},
        {&objects.menu_main_row_diagnostics, MenuPage::DIAGNOSTICS,  kNoAction,           nullptr},
        {&objects.menu_main_row_info,        MenuPage::INFO,         kNoAction,           nullptr},
        {&objects.menu_main_row_data,        MenuPage::DATA,         kNoAction,           nullptr},
        {&objects.menu_main_row_stats,       MenuPage::STATS,        kNoAction,           nullptr},
    };
    for (const MainRow& entry : kMainRows) {
        lv_obj_t* row = *entry.slot;
        if (entry.handle) this->*(entry.handle) = row;
        if (entry.page != MenuPage::ROOT) {
            MenuNavTarget& target = nav_targets_[static_cast<size_t>(entry.page)];
            target = {&nav_, entry.page};
            lv_obj_add_event_cb(row, row_clicked, LV_EVENT_CLICKED, &target);
        }
        if (entry.action != kNoAction) bind_event(row, LV_EVENT_CLICKED, entry.action);
    }

    // The menu is the landing page. The callback is set afterwards: showing the list at boot is not a page change
    nav_.show_root();
    nav_.set_changed_callback([](MenuPage page, void* ctx) { static_cast<MenuScreen*>(ctx)->on_page_changed(page); }, this);

    LOG_BLE("[%lums MENU] Menu UI created successfully\n", millis());
}

// Duties on every page change: refresh the statistics when the Data or Stats page is displayed, open the Scale page
// (tares through the controller), and open/close the WiFi provisioning window
void MenuScreen::on_page_changed(MenuPage page) {
    if (page == MenuPage::DATA || page == MenuPage::STATS) {
        refresh_statistics();
    }

    const bool on_scale = (page == MenuPage::SCALE);
    if (on_scale) {
        if (!scale_active) {
            scale_active = true;
            reset_scale_display();
            EventBridgeLVGL::handle_event(EventBridgeLVGL::EventType::MENU_SCALE_OPEN, nullptr);
        }
    } else if (scale_active) {
        scale_active = false;
    }

    sync_wifi_provisioning_window();
}

void MenuScreen::show() {
    LOG_BLE("[%lums MENU] Showing menu screen\n", millis());

    lv_obj_set_hidden(screen, false);
    visible = true;
    update_ble_status();
    refresh_setting_sliders();
    refresh_setting_toggles();
    refresh_setting_radios();
    update_board_page();
    // The WiFi page can still be the current page when the menu is shown again
    sync_wifi_provisioning_window();

    LOG_BLE("[%lums MENU] Menu screen shown successfully\n", millis());
}

void MenuScreen::hide() {
    if (!visible) {
        return; // Already hidden, nothing to do
    }

    LOG_BLE("[%lums MENU] Hiding menu screen\n", millis());

    // Keep the menu in memory for instant access next time
    // Just hide the screen instead of deleting the menu
    lv_obj_set_hidden(screen, true);
    visible = false;
    sync_wifi_provisioning_window();  // closes the BLE provisioning window
    LOG_BLE("[%lums MENU] Menu screen hidden successfully\n", millis());
}

bool MenuScreen::is_page_current(MenuPage page) const {
    return visible && nav_.current() == page;
}

bool MenuScreen::is_info_page_current() const { return is_page_current(MenuPage::INFO); }
bool MenuScreen::is_diagnostics_page_current() const { return is_page_current(MenuPage::DIAGNOSTICS); }
bool MenuScreen::is_ble_page_current() const { return is_page_current(MenuPage::BLUETOOTH); }
bool MenuScreen::is_wifi_page_current() const { return is_page_current(MenuPage::WIFI); }

#if DEBUG_EEZ_SCREEN_DEMO
void MenuScreen::debug_open_page(int index) {
    if (!screen || index < 0 || index >= kDebugPageCount) return;

    // Same path a user takes: root list first, the opened page on top of it
    nav_.show_root();
    if (index == static_cast<int>(MenuPage::WIFI)) {
        // A WiFi variant may have left its switch states behind: the plain page shows the (cached) RAM state again
        apply_wifi_update_toggles();
        lv_obj_remove_state(wifi_beta_toggle, LV_STATE_CHECKED);
    }
    if (index > 0) nav_.open(static_cast<MenuPage>(index));
    lv_obj_update_layout(screen);

    // A page keeps its scroll position while hidden: every scenario starts at the top
    lv_obj_t* shown = nav_.current_panel();
    if (shown) {
        lv_obj_scroll_to_y(shown, 0, LV_ANIM_OFF);
        lv_obj_scroll_to_y(lv_obj_get_parent(shown), 0, LV_ANIM_OFF);
    }
}

// Made-up Bluetooth states for the demo scenarios (display only; the page applies them as it applies the real state)
void MenuScreen::debug_show_ble_variant(int index) {
    if (!screen || index < 0 || index >= kDebugBleVariantCount) return;

    BleStatusInput in;
    in.tx_preset = BleTxPreset::TX_MEDIUM;
    switch (index) {
        case 0:  // Bluetooth on, nobody connected
            in.link_mode = BleLinkMode::FULL;
            in.enabled = true;
            in.timeout_remaining_ms = 25UL * 60UL * 1000UL;
            in.tx_known = true;
            in.tx_dbm = 9;
            break;
        case 1:  // Bluetooth on, a client connected
            in.link_mode = BleLinkMode::FULL;
            in.enabled = true;
            in.connected = true;
            in.timeout_remaining_ms = 24UL * 60UL * 1000UL;
            in.rssi_known = true;
            in.rssi_dbm = -62;
            in.tx_known = true;
            in.tx_dbm = 9;
            break;
        case 2:  // GaggiMate link on, no client yet
            in.link_mode = BleLinkMode::LINK_ONLY;
            in.tx_known = true;
            in.tx_dbm = 9;
            break;
        case 3:  // GaggiMate link, handshake done
            in.link_mode = BleLinkMode::LINK_ONLY;
            in.connected = true;
            in.link_handshaken = true;
            in.rssi_known = true;
            in.rssi_dbm = -71;
            in.tx_known = true;
            in.tx_dbm = 9;
            break;
        default:  // everything off: no read-back, the chosen preset shows
            break;
    }
    BleStatusView view;
    ble_status_view_build(in, &view);
    apply_ble_status_view(view);
}

bool MenuScreen::debug_scroll_step(int dir) {
    lv_obj_t* shown = screen ? nav_.current_panel() : nullptr;
    if (!shown || dir == 0) return false;
    lv_obj_update_layout(screen);  // a scenario may have shown or hidden a row since the last layout pass

    // The page panel scrolls (the project sets its scroll direction); its container is tried too for pages that do not
    lv_obj_t* const candidates[] = {shown, lv_obj_get_parent(shown)};
    for (lv_obj_t* obj : candidates) {
        const int32_t room = dir > 0 ? lv_obj_get_scroll_bottom(obj) : lv_obj_get_scroll_top(obj);
        if (room <= 0) continue;
        constexpr int32_t kOverlapPx = 60;  // keep the last row of the previous view on screen
        int32_t step = lv_obj_get_height(obj) - kOverlapPx;
        if (step < 100) step = 100;
        if (step > room) step = room;
        lv_obj_scroll_by(obj, 0, dir > 0 ? -step : step, LV_ANIM_OFF);
        return true;
    }
    return false;
}
#endif
