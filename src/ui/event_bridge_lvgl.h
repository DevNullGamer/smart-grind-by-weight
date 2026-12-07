#pragma once
#include <lvgl.h>
#include <array>
#include <functional>

// Forward declaration
class UIManager;

class EventBridgeLVGL {
public:
    // Event type enumeration for dispatch
    enum class EventType {
        TAB_CHANGE,
        PROFILE_LONG_PRESS,
        GRIND_BUTTON,
        PULSE_BUTTON,
        EDIT_SAVE,
        EDIT_CANCEL,
        EDIT_PLUS,
        EDIT_MINUS,
        MENU_CALIBRATE,
        MENU_RESET,
        MENU_PURGE,
        MENU_MOTOR_TEST,
        MENU_SCALE_OPEN,
        MENU_SCALE_TARE,
        MENU_AUTOTUNE,
        MENU_DIAGNOSTIC_RESET,
        MENU_REMOVE_DOSE_PROFILE,
        MENU_BACK,
        MENU_REFRESH_STATS,
        BLE_TOGGLE,
        BLE_STARTUP_TOGGLE,
        LOGGING_TOGGLE,
        GRIND_MODE_SWIPE_TOGGLE,
        GRIND_MODE_RADIO_BUTTON,
        AUTO_START_TOGGLE,
        AUTO_RETURN_TOGGLE,
        JGBW_LINK_TOGGLE,
        GRINDER_PURGE_MODE_RADIO_BUTTON,
        GRINDER_PURGE_AMOUNT_SLIDER,
        GRINDER_PURGE_AMOUNT_SLIDER_RELEASED,
        GRIND_FRESHNESS_HOURS_SLIDER,
        GRIND_FRESHNESS_HOURS_SLIDER_RELEASED,
        SCREEN_DIM_TIMEOUT_SLIDER,
        SCREEN_DIM_TIMEOUT_SLIDER_RELEASED,
        SCREEN_OFF_TIMEOUT_SLIDER,
        SCREEN_OFF_TIMEOUT_SLIDER_RELEASED,
        BOARD_OVERRIDE_RADIO_BUTTON,
        BRIGHTNESS_NORMAL_SLIDER,
        BRIGHTNESS_NORMAL_SLIDER_RELEASED,
        BRIGHTNESS_SCREENSAVER_SLIDER,
        BRIGHTNESS_SCREENSAVER_SLIDER_RELEASED,
        CAL_OK,
        CAL_CANCEL,
        CAL_PLUS,
        CAL_MINUS,
        CONFIRM,
        CONFIRM_CANCEL,
        PURGE_CONFIRM_CONTINUE,
        WIFI_FORGET,
        WIFI_PUSH_TOGGLE,
        WIFI_WEB_TOGGLE,
        WIFI_CONFIRM_TOGGLE,
        WIFI_BETA_TOGGLE,
        WIFI_CHECK_UPDATE,
        WIFI_INSTALL_UPDATE,
        BLE_TX_POWER_SLIDER,
        BLE_TX_POWER_SLIDER_RELEASED,
        COUNT
    };

    using EventHandler = std::function<void(lv_event_t*)>;

    static void set_ui_manager(UIManager* mgr);

    // Single unified event handler
    static void dispatch_event(lv_event_t* e);

    // Special handler for profile long press (needed for ready_screen compatibility)
    static void profile_long_press_handler(lv_event_t* e);

    // Public handle_event for direct access
    static void handle_event(EventType event_type, lv_event_t* e);

    // Controller registration hook
    static void register_handler(EventType event_type, EventHandler handler);

private:
    static UIManager* ui_manager;
    static std::array<EventHandler, static_cast<size_t>(EventType::COUNT)> custom_handlers;
};
