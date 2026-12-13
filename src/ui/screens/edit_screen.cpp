#include "edit_screen.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../../controllers/grind_mode_traits.h"
#include "../generated/screens.h"
#include "../ui_helpers.h"

void EditScreen::create() {
    // The layout comes from eez/ui.eez-project (page "edit", chg029): save/cancel row, profile name, weight, grind
    // line and the minus/plus row. Texts, the grind line visibility and the 60 pt weight font are set here.
    create_screen_edit();

    screen = adopt_eez_panel(objects.edit, objects.edit_panel);

    profile_label = objects.edit_profile;
    weight_label = objects.edit_weight_font60;
    grind_label = objects.edit_grind;
    save_btn = objects.edit_save_btn;
    cancel_btn = objects.edit_cancel_btn;
    plus_btn = objects.edit_plus_btn;
    minus_btn = objects.edit_minus_btn;

    // Studio has no 60 pt font (the project carries a 36 pt stand-in): set the real one here
    lv_obj_set_style_text_font(weight_label, &lv_font_montserrat_60, 0);

    visible = false;
    mode = GrindMode::WEIGHT;
    lv_obj_set_hidden(screen, true);
}

void EditScreen::show() {
    lv_obj_set_hidden(screen, false);
    visible = true;
}

void EditScreen::hide() {
    lv_obj_set_hidden(screen, true);
    visible = false;
}

void EditScreen::update_profile_name(const char* name) {
    lv_label_set_text(profile_label, name);
}

void EditScreen::update_target(float value) {
    char text[16];
    format_ready_value(text, sizeof(text), mode, value);
    lv_label_set_text(weight_label, text);
}

void EditScreen::update_grind_size_text(const char* text) {
    const bool show_line = text && text[0] != '\0';
    if (show_line) {
        set_label_text_if_changed(grind_label, text);
    }
    if (lv_obj_is_hidden(grind_label) == show_line) {
        lv_obj_set_hidden(grind_label, !show_line);
    }
}

void EditScreen::set_mode(GrindMode time_mode) {
    mode = time_mode;
}
