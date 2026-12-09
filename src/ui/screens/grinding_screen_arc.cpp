#include "grinding_screen_arc.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../generated/screens.h"
#include "../ui_helpers.h"

void GrindingScreenArc::create() {
    // The layout comes from eez/ui.eez-project (page "grind_arc", chg029): profile name, target, progress arc with
    // the weight inside. The panel is clickable (GrindingUIController attaches the layout-toggle click to it) and
    // every direct child is explicitly not clickable in the project, so clicks reach the panel. The initial texts
    // there equal the defaults of the stored text below.
    create_screen_grind_arc();

    screen = adopt_eez_panel(objects.grind_arc, objects.grind_arc_panel);

    profile_label = objects.grind_arc_profile;
    target_label = objects.grind_arc_target;
    progress_arc = objects.grind_arc_arc;
    weight_label = objects.grind_arc_weight_font56;

    // Fix-ups Studio cannot express: no knob on the arc, and the 56 pt font (Studio only offers the enabled sizes)
    lv_obj_remove_style(progress_arc, nullptr, LV_PART_KNOB);
    lv_obj_set_style_text_font(weight_label, &lv_font_montserrat_56, 0);

    visible = false;
    time_mode = false;
    lv_obj_set_hidden(screen, true);
}

void GrindingScreenArc::show() {
    // Apply what arrived while hidden before the layout becomes visible
    set_label_text_if_changed(profile_label, profile_text);
    set_label_text_if_changed(target_label, target_text);
    set_label_text_if_changed(weight_label, weight_text);
    lv_obj_set_hidden(screen, false);
    visible = true;
}

void GrindingScreenArc::hide() {
    lv_obj_set_hidden(screen, true);
    visible = false;
}

// Remember the text and push it to the label only while this layout is visible
void GrindingScreenArc::store_text(char* dest, size_t capacity, lv_obj_t* label, const char* text) {
    if (!text) {
        return;
    }
    snprintf(dest, capacity, "%s", text);
    if (visible) {
        set_label_text_if_changed(label, dest);
    }
}

void GrindingScreenArc::update_profile_name(const char* name) {
    store_text(profile_text, sizeof(profile_text), profile_label, name);
}

void GrindingScreenArc::update_target_weight(float weight) {
    if (time_mode) {
        return;
    }
    char text[32];
    snprintf(text, sizeof(text), "Target: " SYS_WEIGHT_DISPLAY_FORMAT, weight);
    store_text(target_text, sizeof(target_text), target_label, text);
}

void GrindingScreenArc::update_target_weight_text(const char* text) {
    store_text(target_text, sizeof(target_text), target_label, text);
}

void GrindingScreenArc::update_target_time(float seconds) {
    char text[32];
    snprintf(text, sizeof(text), "Time: %.1fs", seconds);
    store_text(target_text, sizeof(target_text), target_label, text);
}

void GrindingScreenArc::update_current_weight(float weight) {
    char text[16];
    snprintf(text, sizeof(text), SYS_WEIGHT_DISPLAY_FORMAT, weight);
    store_text(weight_text, sizeof(weight_text), weight_label, text);
}

void GrindingScreenArc::update_tare_display() {
    store_text(weight_text, sizeof(weight_text), weight_label, "TARE");
    update_progress(0);  // Reset arc to 0 during taring
}

void GrindingScreenArc::update_progress(int percent) {
    if (percent == last_progress) {
        return;
    }
    last_progress = percent;
    lv_arc_set_value(progress_arc, percent);
}

void GrindingScreenArc::set_time_mode(bool enabled) {
    if (time_mode == enabled) {
        return;
    }
    time_mode = enabled;
}
