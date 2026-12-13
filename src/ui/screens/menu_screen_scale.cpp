// MenuScreen: Scale page (the layout is the project page menu_scale; this file keeps the live weight and TARE).
#include "menu_screen.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../generated/screens.h"
#include "menu_widgets.h"


using namespace menu_ui;

// Slots of the page. The weight label (slot menu_scale_weight_font56) is taken in create_menu_ui(), which also sets
// its 56 pt font; the TARE button raises MENU_SCALE_TARE.
void MenuScreen::bind_scale_widgets() {
    scale_tare_button = objects.menu_scale_btn_tare;
    using ET = EventBridgeLVGL::EventType;
    bind_event(scale_tare_button, LV_EVENT_CLICKED, ET::MENU_SCALE_TARE);
}

void MenuScreen::reset_scale_display() {
    if (scale_weight_label) {
        lv_label_set_text(scale_weight_label, "0.0g");
    }
}

void MenuScreen::update_scale_weight(float weight) {
    if (!scale_weight_label) {
        return;
    }
    char buffer[24];
    snprintf(buffer, sizeof(buffer), SYS_WEIGHT_DISPLAY_FORMAT, weight);
    set_label_text_if_changed(scale_weight_label, buffer);
}
