#include "calibration_screen.h"
#include <Arduino.h>
#include <cmath>
#include <limits>
#include "../../config/constants.h"
#include "../generated/screens.h"
#include "../ui_helpers.h"

void CalibrationScreen::create() {
    // The layout comes from eez/ui.eez-project (page "calibration", chg029): OK/cancel row, title, instruction,
    // weight, noise labels (hidden) and the minus/plus row (hidden). set_step() drives texts and visibility.
    create_screen_calibration();

    screen = adopt_eez_panel(objects.calibration, objects.calibration_panel);

    top_button_row = objects.calibration_top_row;
    ok_button = objects.calibration_ok_button;
    cancel_button = objects.calibration_cancel_button;
    ok_label = objects.calibration_ok_label;
    cancel_label = objects.calibration_cancel_label;
    title_label = objects.calibration_title;
    instruction_label = objects.calibration_instruction;
    weight_label = objects.calibration_weight_font56;
    noise_status_label = objects.calibration_noise_status;
    noise_metric_label = objects.calibration_noise_metric;
    minus_btn = objects.calibration_minus_btn;
    plus_btn = objects.calibration_plus_btn;

    // Studio has no 56 pt font (the project carries a 36 pt stand-in): set the real one here
    lv_obj_set_style_text_font(weight_label, &lv_font_montserrat_56, 0);

    current_step = CAL_STEP_EMPTY;
    calibration_weight = 20.0f; // Default calibration weight
    visible = false;
    lv_obj_set_hidden(screen, true);
}

void CalibrationScreen::show() {
    lv_obj_set_hidden(screen, false);
    visible = true;
}

void CalibrationScreen::hide() {
    lv_obj_set_hidden(screen, true);
    visible = false;
}

void CalibrationScreen::set_step(CalibrationStep step) {
    current_step = step;
    
    switch (step) {
        case CAL_STEP_EMPTY:
            lv_label_set_text(title_label, "CALIBRATION");
            lv_label_set_text(instruction_label, "Remove all weight\nPress OK when empty");
            lv_obj_set_style_pad_hor(top_button_row, 0, 0);
            lv_obj_set_hidden(cancel_button, false);
            lv_obj_set_hidden(plus_btn, true);
            lv_obj_set_hidden(minus_btn, true);
            lv_obj_set_hidden(weight_label, false);
            set_noise_ui_visible(false);
            set_ok_button_text(LV_SYMBOL_OK);
            set_cancel_button_text(LV_SYMBOL_CLOSE);
            set_ok_button_enabled(true);
            break;
            
        case CAL_STEP_WEIGHT:
            lv_label_set_text(title_label, "CALIBRATION");
            lv_label_set_text(instruction_label,
                              "Place known weight\nAdjust weight value\n with +/- buttons");
            lv_obj_set_hidden(cancel_button, false);
            lv_obj_set_hidden(plus_btn, false);
            lv_obj_set_hidden(minus_btn, false);
            lv_obj_set_hidden(weight_label, false);
            set_noise_ui_visible(false);
            set_ok_button_text(LV_SYMBOL_OK);
            set_cancel_button_text(LV_SYMBOL_CLOSE);
            set_ok_button_enabled(false);  // Hidden until weight is detected
            update_calibration_weight(calibration_weight);
            break;

        case CAL_STEP_NOISE_CHECK:
            lv_label_set_text(title_label, "NOISE CHECK");
            lv_label_set_text(instruction_label,
                              "Let vibrations settle.\nDon't touch the\ngrinder or scale.\nThis takes ~5-10s.");
            lv_obj_set_style_pad_hor(top_button_row, 10, 0);
            lv_obj_set_hidden(cancel_button, true);
            lv_obj_set_hidden(plus_btn, true);
            lv_obj_set_hidden(minus_btn, true);
            lv_obj_set_hidden(weight_label, true);
            set_ok_button_text(LV_SYMBOL_OK);
            set_ok_button_enabled(false);
            set_noise_ui_visible(true);
            update_noise_status("Status: Checking...", lv_color_hex(THEME_COLOR_TEXT_SECONDARY));
            update_noise_metric(std::numeric_limits<float>::quiet_NaN());
            break;
            
        case CAL_STEP_COMPLETE:
            lv_label_set_text(title_label, "CALIBRATION");
            lv_label_set_text(instruction_label, "Calibration complete!");
            lv_obj_set_style_pad_hor(top_button_row, 10, 0);
            lv_obj_set_hidden(cancel_button, true);
            lv_obj_set_hidden(plus_btn, true);
            lv_obj_set_hidden(minus_btn, true);
            lv_obj_set_hidden(weight_label, false);
            set_noise_ui_visible(false);
            set_ok_button_text(LV_SYMBOL_OK);
            set_ok_button_enabled(true);
            break;
    }
}

void CalibrationScreen::update_current_weight(float weight) {
    // Only update current weight display when not in weight input step
    if (current_step != CAL_STEP_WEIGHT && current_step != CAL_STEP_NOISE_CHECK) {
        char weight_text[16];
        if (current_step == CAL_STEP_COMPLETE) {
            // Step 3: Show calibrated weight in grams
            snprintf(weight_text, sizeof(weight_text), SYS_WEIGHT_DISPLAY_FORMAT, weight);
        } else {
            // Step 1: Show raw sensor values
            long raw_display = (long)weight;
            snprintf(weight_text, sizeof(weight_text), SYS_RAW_VALUE_FORMAT, raw_display);
        }
        lv_label_set_text(weight_label, weight_text);
    }
}

void CalibrationScreen::update_calibration_weight(float weight) {
    calibration_weight = weight;
    
    // Update the main weight label if we're in the weight step
    if (current_step == CAL_STEP_WEIGHT) {
        char weight_display[16];
        snprintf(weight_display, sizeof(weight_display), SYS_WEIGHT_DISPLAY_FORMAT, weight);
        lv_label_set_text(weight_label, weight_display);
    }
}

void CalibrationScreen::update_noise_status(const char* text, lv_color_t color) {
    if (!noise_status_label) {
        return;
    }

    lv_label_set_text(noise_status_label, text);
    lv_obj_set_style_text_color(noise_status_label, color, 0);
}

void CalibrationScreen::update_noise_metric(float std_dev_g) {
    if (!noise_metric_label) {
        return;
    }

    if (std::isnan(std_dev_g) || std_dev_g < 0.0f) {
        lv_label_set_text(noise_metric_label, "Std Dev: --");
    } else {
        char buffer[32];
        snprintf(buffer, sizeof(buffer), "Std Dev: %.4fg", std_dev_g);
        lv_label_set_text(noise_metric_label, buffer);
    }
}

void CalibrationScreen::set_noise_ui_visible(bool visible) {
    lv_obj_t* elements[] = {noise_status_label, noise_metric_label};
    for (lv_obj_t* element : elements) {
        if (!element) continue;
        if (visible) {
            lv_obj_set_hidden(element, false);
        } else {
            lv_obj_set_hidden(element, true);
        }
    }
}

void CalibrationScreen::set_ok_button_enabled(bool enabled) {
    if (!ok_button) {
        return;
    }

    if (enabled) {
        lv_obj_set_hidden(ok_button, false);
    } else {
        lv_obj_set_hidden(ok_button, true);
    }
}

void CalibrationScreen::set_ok_button_text(const char* text) {
    if (ok_label) {
        lv_label_set_text(ok_label, text);
    }
}

void CalibrationScreen::set_cancel_button_text(const char* text) {
    if (cancel_label) {
        lv_label_set_text(cancel_label, text);
    }
}
