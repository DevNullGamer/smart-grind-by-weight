#include "purge_confirm_screen.h"
#include <Arduino.h>
#include "../generated/screens.h"
#include "../ui_helpers.h"

void PurgeConfirmScreen::create() {
    // The layout comes from eez/ui.eez-project (page "purge_confirm", chg029): title, scrollable message and the
    // 2x checkbox. The panel height is the display height minus the 120 px button area (456 - 120 = 336, guarded
    // by tools/tests/test_eez_generated_guard.py): it must not cover the grinding controller's buttons.
    create_screen_purge_confirm();

    screen = adopt_eez_panel(objects.purge_confirm, objects.purge_confirm_panel);

    title_label = objects.purge_confirm_title;
    message_label = objects.purge_confirm_message;
    checkbox = objects.purge_confirm_checkbox;

    lv_obj_t* message_container = objects.purge_confirm_message_container;
    lv_obj_update_layout(message_container);
    lv_obj_scroll_to_y(message_container, 0, LV_ANIM_OFF);

    // NOTE: No buttons created here - reuse existing grind_button_ (CANCEL) and pulse_button_ (OK)
    // positioned by GrindingUIController::update_button_layout() when in PURGE_CONFIRM phase

    visible = false;
    lv_obj_set_hidden(screen, true);
}

void PurgeConfirmScreen::show() {
    if (checkbox) {
        // Always default to unchecked to prevent accidental preference changes
        lv_obj_remove_state(checkbox, LV_STATE_CHECKED);
    }
    lv_obj_set_hidden(screen, false);
    lv_obj_move_to_index(screen, -1);  // Bring to front, above all other UI elements
    layout_dialog_message(objects.purge_confirm_message_container, message_label);
    visible = true;
}

void PurgeConfirmScreen::hide() {
    lv_obj_set_hidden(screen, true);
    visible = false;
}

bool PurgeConfirmScreen::is_checkbox_checked() const {
    if (!checkbox) return false;
    return lv_obj_has_state(checkbox, LV_STATE_CHECKED);
}

void PurgeConfirmScreen::set_message(const char* message) {
    if (message_label && message) {
        lv_label_set_text(message_label, message);
        if (visible) layout_dialog_message(objects.purge_confirm_message_container, message_label);
    }
}
