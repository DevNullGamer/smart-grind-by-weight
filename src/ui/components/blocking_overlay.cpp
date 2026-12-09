#include "blocking_overlay.h"
#include "../../config/constants.h"
#include <lvgl.h>
#include <Arduino.h>
#include <utility>
#include "../generated/screens.h"
#include "../ui_helpers.h"

// Static instance
BlockingOperationOverlay* BlockingOperationOverlay::g_instance = nullptr;

void BlockingOperationOverlay::init() {
    // The layout comes from eez/ui.eez-project (page "blocking_overlay", chg029): full-screen overlay, centred
    // message with "Please Wait...", and the STOP button (a child of the overlay so it is reachable while the
    // overlay swallows all other touches; hidden unless show_with_stop() is used). The message width (240) is set
    // at run time in show_and_execute() and show_with_stop(), as before.
    create_screen_blocking_overlay();

    overlay = adopt_eez_panel(objects.blocking_overlay, objects.blocking_overlay_panel);
    label = objects.blocking_overlay_message;
    stop_button = objects.blocking_overlay_stop_button;

    // Ensure overlay is always on top by moving to foreground
    lv_obj_move_to_index(overlay, -1);

    lv_obj_add_event_cb(stop_button, stop_button_cb, LV_EVENT_CLICKED, this);
    stop_callback = nullptr;

    // Hide initially
    lv_obj_set_hidden(overlay, true);
    is_visible = false;
    operation_timer = nullptr;
}

void BlockingOperationOverlay::show_and_execute(BlockingOperation op_type, 
                                                OperationCallback operation_func,
                                                OperationCallback completion_func,
                                                const char* custom_message) {
    
    // Set appropriate message
    const char* message = get_operation_message(op_type, custom_message);
    lv_label_set_text(label, message);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(label, 240);
    
    set_stop_visible(false);

    // Store callbacks
    completion_callback = completion_func;
    operation_callback = operation_func;
    
    // Show overlay
    lv_obj_set_hidden(overlay, false);
    
    // Ensure overlay is on top when shown
    lv_obj_move_to_index(overlay, -1);
    
    is_visible = true;
    
    // Start operation after small delay to ensure overlay is visible
    if (operation_timer) {
        lv_timer_delete(operation_timer);
    }
    
    operation_timer = lv_timer_create(operation_timer_cb, 100, nullptr);
    lv_timer_set_repeat_count(operation_timer, 1);
}

void BlockingOperationOverlay::hide_and_complete() {
    // Hide overlay
    lv_obj_set_hidden(overlay, true);
    is_visible = false;
    
    // Clean up timer
    if (operation_timer) {
        lv_timer_delete(operation_timer);
        operation_timer = nullptr;
    }
    
    // Call completion callback if provided
    if (completion_callback) {
        completion_callback();
        completion_callback = nullptr;
    }
    
    // Clear operation callback
    operation_callback = nullptr;
}

const char* BlockingOperationOverlay::get_operation_message(BlockingOperation op_type, const char* custom_message) {
    if (custom_message) {
        return custom_message;
    }
    
    switch (op_type) {
        case BlockingOperation::TARING:
            return "TARING";
        case BlockingOperation::CALIBRATING:
            return "CALIBRATING";
        case BlockingOperation::SETTLING:
            return "SETTLING";
        case BlockingOperation::BLE_ENABLING:
            return "ENABLING BLUETOOTH";
        case BlockingOperation::LOADING_STATISTICS:
            return "LOADING STATISTICS";
        default:
            return "PROCESSING";
    }
}

void BlockingOperationOverlay::operation_timer_cb(lv_timer_t* timer) {
    auto* instance = &getInstance();
    
    // Execute the blocking operation
    if (instance->operation_callback) {
        instance->operation_callback();
    }
    
    // Hide overlay and call completion callback
    instance->hide_and_complete();
}

void BlockingOperationOverlay::show(const char* message) {
    set_stop_visible(false);

    // Set message
    lv_label_set_text(label, message);
    
    // Show overlay
    lv_obj_set_hidden(overlay, false);
    lv_obj_move_to_index(overlay, -1);
    is_visible = true;
}

void BlockingOperationOverlay::hide() {
    set_stop_visible(false);

    // Hide overlay
    lv_obj_set_hidden(overlay, true);
    is_visible = false;
}

void BlockingOperationOverlay::show_with_stop(const char* message, OperationCallback on_stop) {
    lv_label_set_text(label, message);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(label, 240);

    stop_callback = std::move(on_stop);
    set_stop_visible(true);

    lv_obj_set_hidden(overlay, false);
    lv_obj_move_to_index(overlay, -1);
    is_visible = true;
}

void BlockingOperationOverlay::set_message(const char* message) {
    lv_label_set_text(label, message);
}

void BlockingOperationOverlay::set_stop_visible(bool visible) {
    if (visible) {
        lv_obj_set_hidden(stop_button, false);
    } else {
        lv_obj_set_hidden(stop_button, true);
        stop_callback = nullptr;
    }
}

void BlockingOperationOverlay::stop_button_cb(lv_event_t* e) {
    auto* instance = static_cast<BlockingOperationOverlay*>(lv_event_get_user_data(e));
    if (!instance || !instance->stop_callback) {
        return;
    }
    // Move out first: the callback hides the overlay, which clears stop_callback
    auto callback = std::move(instance->stop_callback);
    instance->stop_callback = nullptr;
    callback();
}
