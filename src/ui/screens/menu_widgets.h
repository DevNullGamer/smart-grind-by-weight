#pragma once
// Stateless LVGL widget helpers shared by the menu pages (MenuScreen and menu_screen_wifi.cpp).
#include <lvgl.h>
#include "../../config/constants.h"
#include "../event_bridge_lvgl.h"
#include "../ui_helpers.h"

namespace menu_ui {

// Null-safe DISABLED state / hidden flag setters
void set_enabled(lv_obj_t* obj, bool enabled);
void set_visible(lv_obj_t* obj, bool show);

// Null-safe: routes the LVGL event `code` of obj to EventBridgeLVGL (user_data = event type)
void bind_event(lv_obj_t* obj, lv_event_code_t code, EventBridgeLVGL::EventType type);

}  // namespace menu_ui
