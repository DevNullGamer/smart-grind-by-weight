#include "confirm_screen.h"
#include <Arduino.h>
#include "../generated/screens.h"
#include "../ui_helpers.h"

void ConfirmScreen::create() {
    // The layout comes from eez/ui.eez-project (page "confirm", chg029): title, scrollable message and the
    // confirm/cancel button row. The title colour, confirm button colour and texts are set in show().
    create_screen_confirm();

    screen = adopt_eez_panel(objects.confirm, objects.confirm_panel);

    title_label = objects.confirm_title;
    message_label = objects.confirm_message;
    confirm_button = objects.confirm_confirm_button;
    cancel_button = objects.confirm_cancel_button;
    confirm_button_label = objects.confirm_confirm_label;
    cancel_button_label = objects.confirm_cancel_label;

    lv_obj_t* message_container = objects.confirm_message_container;
    lv_obj_update_layout(message_container);
    lv_obj_scroll_to_y(message_container, 0, LV_ANIM_OFF);  // Scroll to top

    visible = false;
    lv_obj_set_hidden(screen, true);
}

void ConfirmScreen::show(const char* title, const char* message, 
                        const char* confirm_text, lv_color_t confirm_color,
                        const char* cancel_text) {
    // Set title and color
    lv_label_set_text(title_label, title);
    lv_obj_set_style_text_color(title_label, confirm_color, 0);
    
    // Set message
    lv_label_set_text(message_label, message);
    
    // Set confirm button
    lv_label_set_text(confirm_button_label, confirm_text);
    lv_obj_set_style_bg_color(confirm_button, confirm_color, 0);
    
    // Set cancel button; a null cancel_text makes this a single-button notice (the
    // hidden button leaves the flex row, so the confirm button takes the full width)
    if (cancel_text) {
        lv_label_set_text(cancel_button_label, cancel_text);
        lv_obj_set_hidden(cancel_button, false);
    } else {
        lv_obj_set_hidden(cancel_button, true);
    }
    
    lv_obj_set_hidden(screen, false);
    layout_dialog_message(objects.confirm_message_container, message_label);
    visible = true;
}

void ConfirmScreen::show() {
    lv_obj_set_hidden(screen, false);
    visible = true;
}

void ConfirmScreen::hide() {
    lv_obj_set_hidden(screen, true);
    visible = false;
}