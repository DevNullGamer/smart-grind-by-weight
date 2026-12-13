#include "autotune_screen.h"
#include "../generated/screens.h"
#include "../ui_helpers.h"
#include <Arduino.h>
#include <algorithm>
#include <cstring>

void AutoTuneScreen::create() {
    // The layout comes from eez/ui.eez-project (page "autotune", chg029): title, console (container at the title's
    // bottom edge + 15 px, textarea), result labels (success positions) and the cancel/OK row.
    create_screen_autotune();

    screen = adopt_eez_panel(objects.autotune, objects.autotune_panel);

    title_label = objects.autotune_title;
    console_container = objects.autotune_console;
    console_textarea = objects.autotune_console_text;
    result_container = objects.autotune_result;
    message_label = objects.autotune_message;
    final_latency_label = objects.autotune_final_latency_font56;
    previous_latency_label = objects.autotune_previous_latency;
    button_row = objects.autotune_button_row;
    cancel_button = objects.autotune_cancel_button;
    ok_button = objects.autotune_ok_button;

    // Studio has no 56 pt font (the project carries a 36 pt stand-in) and no property for the cursor click position
    lv_obj_set_style_text_font(final_latency_label, &lv_font_montserrat_56, 0);
    lv_textarea_set_cursor_click_pos(console_textarea, false);
    apply_result_layout();

    visible = false;
    current_state = AutoTuneScreenState::CONSOLE;
    lv_obj_set_hidden(screen, true);
}

void AutoTuneScreen::show() {
    lv_obj_set_hidden(screen, false);
    visible = true;
}

void AutoTuneScreen::hide() {
    lv_obj_set_hidden(screen, true);
    visible = false;
}

// The layout and colour of the success screen. show_failure_screen() moves and recolours the result
// labels, so every other result/console entry point restores this. The offsets equal the positions of the
// labels in the project page "autotune" (a guard compares them); the colour is a runtime assignment.
void AutoTuneScreen::apply_result_layout() {
    lv_obj_align(message_label, LV_ALIGN_TOP_MID, 0, -60);
    lv_obj_align(final_latency_label, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_text_color(final_latency_label, lv_color_hex(THEME_COLOR_SUCCESS), 0);
    lv_obj_align(previous_latency_label, LV_ALIGN_TOP_MID, 0, 80);
}

void AutoTuneScreen::show_console_screen() {
    current_state = AutoTuneScreenState::CONSOLE;
    apply_result_layout();

    // Clear console
    lv_textarea_set_text(console_textarea, "");

    // Show console elements
    lv_obj_set_hidden(console_container, false);
    lv_obj_set_hidden(button_row, false);
    lv_obj_set_hidden(cancel_button, false);
    lv_obj_set_hidden(ok_button, true);

    // Hide result screen
    lv_obj_set_hidden(result_container, true);

    lv_label_set_text(title_label, "Pulse Tune");
}

void AutoTuneScreen::show_success_screen(float new_latency_ms, float previous_latency_ms) {
    current_state = AutoTuneScreenState::RESULT;

    // Hide console screen
    lv_obj_set_hidden(console_container, true);

    // Show result elements
    lv_obj_set_hidden(result_container, false);
    lv_obj_set_hidden(button_row, false);
    lv_obj_set_hidden(cancel_button, true);
    lv_obj_set_hidden(ok_button, false);

    lv_label_set_text(title_label, "Tune\nComplete!");
    lv_label_set_text(message_label, "New Motor Latency:");

    char latency_text[32];
    snprintf(latency_text, sizeof(latency_text), "%.0f ms", new_latency_ms);
    lv_label_set_text(final_latency_label, latency_text);

    char previous_text[64];
    snprintf(previous_text, sizeof(previous_text), "Previous Value: %.0f ms", previous_latency_ms);
    lv_label_set_text(previous_latency_label, previous_text);

    apply_result_layout();
}

void AutoTuneScreen::show_failure_screen(const char* error_message) {
    current_state = AutoTuneScreenState::RESULT;

    // Hide console screen
    lv_obj_set_hidden(console_container, true);

    // Show result elements
    lv_obj_set_hidden(result_container, false);
    lv_obj_set_hidden(button_row, false);
    lv_obj_set_hidden(cancel_button, true);
    lv_obj_set_hidden(ok_button, false);

    lv_label_set_text(title_label, "Tune\nFailed");

    // Build error message
    char full_message[256];
    const char* failure_detail = (error_message && error_message[0] != '\0') ? error_message : nullptr;
    char detail_buffer[128] = {0};

    if (failure_detail) {
        size_t len = strlen(failure_detail);
        bool needs_period = failure_detail[len - 1] != '.' && failure_detail[len - 1] != '!';
        snprintf(detail_buffer, sizeof(detail_buffer), "%s%s", failure_detail, needs_period ? "." : "");
    }

    snprintf(full_message, sizeof(full_message),
             "Could not find reliable minimum pulse duration.");

    size_t used = strlen(full_message);
    if (detail_buffer[0] != '\0' && used < sizeof(full_message) - 1) {
        int written = snprintf(full_message + used, sizeof(full_message) - used,
                               " %s", detail_buffer);
        if (written > 0) {
            used = std::min(sizeof(full_message) - 1, used + static_cast<size_t>(written));
        }
    }

    if (used < sizeof(full_message) - 1) {
        snprintf(full_message + used, sizeof(full_message) - used,
                 " Check grinder power, confirm beans are in the hopper, and ensure a cup is on the scale.");
    }

    lv_label_set_text(message_label, full_message);
    lv_obj_align(message_label, LV_ALIGN_CENTER, 0, -20);

    char default_text[32];
    snprintf(default_text, sizeof(default_text), "%.0f ms", (float)GRIND_MOTOR_RESPONSE_LATENCY_DEFAULT_MS);
    lv_label_set_text(final_latency_label, default_text);
    lv_obj_set_style_text_color(final_latency_label, lv_color_hex(THEME_COLOR_WARNING), 0);
    lv_obj_align(final_latency_label, LV_ALIGN_CENTER, 0, 80);

    lv_label_set_text(previous_latency_label, "Using default:");
    lv_obj_align(previous_latency_label, LV_ALIGN_CENTER, 0, 50);
}

void AutoTuneScreen::append_console_message(const char* message) {
    if (current_state != AutoTuneScreenState::CONSOLE) {
        return;
    }

    // Append new message with newline
    lv_textarea_add_text(console_textarea, message);
    lv_textarea_add_text(console_textarea, "\n");

    // Auto-scroll to bottom
    lv_obj_scroll_to_y(console_textarea, LV_COORD_MAX, LV_ANIM_OFF);
}

void AutoTuneScreen::update_progress(const AutoTuneProgress& progress) {
    // Append new console messages if available
    if (progress.has_new_message && progress.last_message[0] != '\0') {
        append_console_message(progress.last_message);
        // Note: We can't clear the flag here since progress is const.
        // The flag will be cleared on the next log_message() call anyway,
        // which overwrites the buffer with new content.
    }
}
