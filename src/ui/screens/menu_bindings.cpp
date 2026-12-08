// MenuScreen: binds the table-driven setting widgets of the EEZ menu pages to system/menu_setting_table.h (chg029-M2).
//
// The widgets are authored in eez/ui.eez-project and named `<page>_sw_<enum_lower>` (switch), `<page>_sl_<enum_lower>`
// (slider, plus `_label`) and `<page>_rg_<enum_lower>` (radio group with buttons `_opt0..`). The switches below return
// the generated slot of each enumerator. There is deliberately no `default`: a new table row without a case stops the
// build (-Wswitch), and tools/tests/test_eez_menu_guard.py checks that the named widget exists with the right type.
// A setting whose page is not an EEZ page yet returns nullptr; its hand-built page creates and binds the widget.
#include "menu_screen.h"
#include "../generated/screens.h"
#include "menu_widgets.h"

namespace {

constexpr int32_t kExtClickAreaPx = 20;  // bigger touch area around switches and sliders

lv_obj_t* toggle_slot(ToggleSetting id) {
    switch (id) {
        case ToggleSetting::BLE_STARTUP: return nullptr;  // Bluetooth page, still hand-built
        case ToggleSetting::LOGGING: return nullptr;      // Logs & Data page, still hand-built
        case ToggleSetting::SWIPE: return objects.menu_grind_sw_swipe;
        case ToggleSetting::AUTO_START: return objects.menu_grind_sw_auto_start;
        case ToggleSetting::AUTO_RETURN: return objects.menu_grind_sw_auto_return;
        case ToggleSetting::JGBW_LINK: return nullptr;    // Bluetooth page, still hand-built
        case ToggleSetting::COUNT: break;
    }
    return nullptr;
}

lv_obj_t* slider_slot(SliderSetting id) {
    switch (id) {
        case SliderSetting::BRIGHTNESS_NORMAL: return objects.menu_display_sl_brightness_normal;
        case SliderSetting::BRIGHTNESS_SCREENSAVER: return objects.menu_display_sl_brightness_screensaver;
        case SliderSetting::PURGE_AMOUNT: return objects.menu_grind_sl_purge_amount;
        case SliderSetting::FRESHNESS: return objects.menu_grind_sl_freshness;
        case SliderSetting::SCREEN_DIM_TIMEOUT: return objects.menu_display_sl_screen_dim_timeout;
        case SliderSetting::SCREEN_OFF_TIMEOUT: return objects.menu_display_sl_screen_off_timeout;
        case SliderSetting::BLE_TX_POWER: return nullptr;  // Bluetooth page, still hand-built
        case SliderSetting::COUNT: break;
    }
    return nullptr;
}

// The label above each slider (shows the value text of the position)
lv_obj_t* slider_label_slot(SliderSetting id) {
    switch (id) {
        case SliderSetting::BRIGHTNESS_NORMAL: return objects.menu_display_sl_brightness_normal_label;
        case SliderSetting::BRIGHTNESS_SCREENSAVER: return objects.menu_display_sl_brightness_screensaver_label;
        case SliderSetting::PURGE_AMOUNT: return objects.menu_grind_sl_purge_amount_label;
        case SliderSetting::FRESHNESS: return objects.menu_grind_sl_freshness_label;
        case SliderSetting::SCREEN_DIM_TIMEOUT: return objects.menu_display_sl_screen_dim_timeout_label;
        case SliderSetting::SCREEN_OFF_TIMEOUT: return objects.menu_display_sl_screen_off_timeout_label;
        case SliderSetting::BLE_TX_POWER: return nullptr;  // Bluetooth page, still hand-built
        case SliderSetting::COUNT: break;
    }
    return nullptr;
}

lv_obj_t* radio_slot(RadioSetting id) {
    switch (id) {
        case RadioSetting::GRIND_MODE: return objects.menu_grind_rg_grind_mode;
        case RadioSetting::PURGE_MODE: return objects.menu_grind_rg_purge_mode;
        case RadioSetting::BOARD_OVERRIDE: return objects.menu_board_rg_board_override;
        case RadioSetting::COUNT: break;
    }
    return nullptr;
}

}  // namespace

void MenuScreen::bind_setting_widgets() {
    for (size_t i = 0; i < TOGGLE_SETTING_COUNT; i++) {
        const ToggleSetting id = static_cast<ToggleSetting>(i);
        lv_obj_t* toggle = toggle_slot(id);
        if (!toggle) continue;
        lv_obj_set_ext_click_area(toggle, kExtClickAreaPx);
        bind_setting_toggle(id, toggle);
    }

    for (size_t i = 0; i < SLIDER_SETTING_COUNT; i++) {
        const SliderSetting id = static_cast<SliderSetting>(i);
        lv_obj_t* slider = slider_slot(id);
        if (!slider) continue;
        const SliderSettingDef& def = slider_setting_def(id);
        lv_slider_set_range(slider, def.min, def.max);
        lv_obj_set_ext_click_area(slider, kExtClickAreaPx);
        bind_setting_slider(id, slider, slider_label_slot(id));
    }

    for (size_t i = 0; i < RADIO_SETTING_COUNT; i++) {
        const RadioSetting id = static_cast<RadioSetting>(i);
        lv_obj_t* group = radio_slot(id);
        if (!group) continue;
        bind_setting_radio(id, group);
    }
}
