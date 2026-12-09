#include "ota_screen.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../generated/screens.h"
#include "../ui_helpers.h"

void OTAScreen::create() {
    // The layout comes from eez/ui.eez-project (page "ota_progress", chg029): panel (no touch, outside the layout),
    // title, progress arc with the percentage label, status. Texts and the arc value are set by the show_* modes.
    create_screen_ota_progress();

    screen = adopt_eez_panel(objects.ota_progress, objects.ota_progress_panel);

    title_label = objects.ota_progress_title;
    progress_arc = objects.ota_progress_arc;
    percentage_label = objects.ota_progress_percentage_font56;
    status_label = objects.ota_progress_status;

    // Fix-ups Studio cannot express: no knob on the arc, and the 56 pt font (Studio only offers the enabled sizes)
    lv_obj_remove_style(progress_arc, nullptr, LV_PART_KNOB);
    lv_obj_set_style_text_font(percentage_label, &lv_font_montserrat_56, 0);

    visible = false;
    lv_obj_set_hidden(screen, true);
}

void OTAScreen::show() {
    lv_obj_set_hidden(screen, false);
    visible = true;
}

void OTAScreen::hide() {
    lv_obj_set_hidden(screen, true);
    visible = false;
}

void OTAScreen::update_progress(int percent) {
    lv_arc_set_value(progress_arc, percent);
    
    char percentage_text[8];
    snprintf(percentage_text, sizeof(percentage_text), "%d%%", percent);
    lv_label_set_text(percentage_label, percentage_text);
}

void OTAScreen::update_status(const char* status) {
    lv_label_set_text(status_label, status);
}

void OTAScreen::update_title(const char* title) {
    lv_label_set_text(title_label, title);
}

void OTAScreen::show_ota_mode() {
    update_title("Updating");
    update_status("Receiving update....");
    update_progress(0);
    show();
}

void OTAScreen::show_data_export_mode() {
    update_title("Exporting Data");
    update_status("Preparing export...");
    update_progress(0);
    show();
}