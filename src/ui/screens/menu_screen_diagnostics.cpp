// MenuScreen: Diagnostics page (the layout is the project page menu_diag; this file keeps the live values).
#include "menu_screen.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../event_bridge_lvgl.h"
#include "../generated/screens.h"
#include "menu_widgets.h"


using namespace menu_ui;

// Slots of the page. The warning label (shown only while a diagnostic is active) starts hidden; the status and noise
// level tones and all texts are set by update_diagnostics().
void MenuScreen::bind_diagnostics_widgets() {
    diag_status_label = objects.menu_diag_status_value;
    diag_calibration_factor_label = objects.menu_diag_cal_factor_value;
    diag_info_label = objects.menu_diag_info;
    diag_reset_button = objects.menu_diag_btn_reset;
    diag_std_dev_g_label = objects.menu_diag_std_dev_g_value;
    diag_std_dev_adc_label = objects.menu_diag_std_dev_adc_value;
    diag_noise_level_label = objects.menu_diag_noise_level_value;
    diag_motor_latency_label = objects.menu_diag_motor_latency_value;

    lv_obj_set_hidden(diag_info_label, true);

    using ET = EventBridgeLVGL::EventType;
    bind_event(diag_reset_button, LV_EVENT_CLICKED, ET::MENU_DIAGNOSTIC_RESET);
}

void MenuScreen::update_diagnostics(WeightSensor* weight_sensor) {
    if (!visible || !diagnostics_controller) return;

    // Update standard deviations only every 1 second to reduce noise
    static unsigned long last_std_dev_update = 0;
    unsigned long now = millis();
    if (now - last_std_dev_update >= 1000) {  // Update every 1 second
        last_std_dev_update = now;

        // Get standard deviations using same window as grind control precision settling
        float std_dev_g = weight_sensor->get_standard_deviation_g(GRIND_SCALE_PRECISION_SETTLING_TIME_MS);  // 500ms window
        int32_t std_dev_adc = weight_sensor->get_standard_deviation_adc(GRIND_SCALE_PRECISION_SETTLING_TIME_MS);  // 500ms window

        char std_dev_g_text[32];
        snprintf(std_dev_g_text, sizeof(std_dev_g_text), "%.4f", std_dev_g);
        set_label_text_if_changed(diag_std_dev_g_label, std_dev_g_text);

        set_label_text_int(diag_std_dev_adc_label, std_dev_adc);

        // Check noise level using WeightSensor diagnostic method
        bool noise_acceptable = weight_sensor->noise_level_diagnostic();

        // Update noise level indicator
        // The colour follows the text, so it is only set when the text changes
        if (noise_acceptable) {
            if (set_label_text_if_changed(diag_noise_level_label, "OK")) {
                lv_obj_set_style_text_color(diag_noise_level_label, lv_color_hex(THEME_COLOR_TEXT_SECONDARY), 0);
            }
        } else {
            if (set_label_text_if_changed(diag_noise_level_label, "Too High")) {
                lv_obj_set_style_text_color(diag_noise_level_label, lv_color_hex(THEME_COLOR_ERROR), 0);
            }
        }
    }

    // Update calibration factor
    float cal_factor = weight_sensor->get_calibration_factor();
    char cal_factor_text[32];
    snprintf(cal_factor_text, sizeof(cal_factor_text), "%.2f", cal_factor);
    set_label_text_if_changed(diag_calibration_factor_label, cal_factor_text);

    // Update motor latency
    if (grind_controller) {
        float motor_latency = grind_controller->get_motor_response_latency();
        char latency_text[32];
        snprintf(latency_text, sizeof(latency_text), "%.0f ms", motor_latency);
        set_label_text_if_changed(diag_motor_latency_label, latency_text);
    } else {
        set_label_text_if_changed(diag_motor_latency_label, "-- ms");
    }

    // Get highest priority diagnostic
    DiagnosticCode diagnostic = diagnostics_controller->get_highest_priority_warning();

    // Update status label
    if (diagnostic == DiagnosticCode::NONE) {
        if (set_label_text_if_changed(diag_status_label, "OK")) {
            lv_obj_set_style_text_color(diag_status_label, lv_color_hex(THEME_COLOR_SUCCESS), 0);
        }
        lv_obj_set_hidden(diag_info_label, true);
    } else {
        if (set_label_text_if_changed(diag_status_label, LV_SYMBOL_WARNING " Warning")) {
            lv_obj_set_style_text_color(diag_status_label, lv_color_hex(THEME_COLOR_WARNING), 0);
        }

        // Show appropriate warning message
        if (diagnostic == DiagnosticCode::LOAD_CELL_NOT_CALIBRATED) {
            set_label_text_if_changed(diag_info_label, "Loadcell not calibrated");
            lv_obj_set_hidden(diag_info_label, false);
        } else {
            // For future noise/mechanical warnings, show in info label
            const char* message = diagnostics_controller->get_diagnostic_message(diagnostic);
            set_label_text_if_changed(diag_info_label, message);
            lv_obj_set_hidden(diag_info_label, false);
        }
    }
}
