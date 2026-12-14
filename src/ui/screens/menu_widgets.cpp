#include "menu_widgets.h"
#include "../../config/constants.h"

namespace menu_ui {

void set_enabled(lv_obj_t* obj, bool enabled) {
    if (!obj) return;
    if (enabled) {
        lv_obj_remove_state(obj, LV_STATE_DISABLED);
    } else {
        lv_obj_add_state(obj, LV_STATE_DISABLED);
    }
}

void set_visible(lv_obj_t* obj, bool show) {
    if (!obj) return;
    if (show) {
        lv_obj_set_hidden(obj, false);
    } else {
        lv_obj_set_hidden(obj, true);
    }
}

void bind_event(lv_obj_t* obj, lv_event_code_t code, EventBridgeLVGL::EventType type) {
#if DEBUG_EEZ_SCREEN_DEMO
    // Screen demo: the menu binds navigation only (MenuScreen's page and back events); no action row, setting
    // widget or button raises an event.
    (void)obj; (void)code; (void)type;
    return;
#endif
    if (!obj) return;
    lv_obj_add_event_cb(obj, EventBridgeLVGL::dispatch_event, code,
                        reinterpret_cast<void*>(static_cast<intptr_t>(type)));
}

}  // namespace menu_ui
