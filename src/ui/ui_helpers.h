#pragma once
#include <lvgl.h>
#include "../config/constants.h"

// Function declarations
void style_as_button(lv_obj_t* object, int32_t width = THEME_CONTENT_INNER_WIDTH_PX, int32_t height = 80, const lv_font_t* font = &lv_font_montserrat_28);

lv_obj_t* create_button(lv_obj_t* parent, const char* text,
                       lv_color_t bg_color = lv_color_hex(THEME_COLOR_NEUTRAL),
                       int32_t width = THEME_CONTENT_INNER_WIDTH_PX, int32_t height = 80, 
                       const lv_font_t* font = &lv_font_montserrat_28);

// EEZ Studio pages (chg028/chg029): the generated builder makes a top-level screen holding one panel. Our screens
// are child panels of the active screen, so reparent the panel, delete the empty shell and null its slot.
// Call once per page, only inside create(), right after the generated create_screen_<page>(); copy every child
// pointer out of `objects` into members straight away (a reused page template overwrites the slots).
// Returns the panel (the slot is left set), or nullptr when the panel slot is null (e.g. already adopted and cleared
// by the caller) or the parent is null; a repeated call with the same slots is a safe no-op apart from the reparent.
// The 3-arg form adopts into `parent` (menu pages under the menu content container); the 2-arg form uses the active screen.
lv_obj_t* adopt_eez_panel(lv_obj_t*& screen_slot, lv_obj_t*& panel_slot, lv_obj_t* parent);
lv_obj_t* adopt_eez_panel(lv_obj_t*& screen_slot, lv_obj_t*& panel_slot);

// lv_label_set_text reallocates and invalidates on every call. Per-frame code must set label
// text through this helper. Returns true if the text changed (null-safe).
bool set_label_text_if_changed(lv_obj_t* label, const char* text);

void set_label_text_int(lv_obj_t* label, int32_t value, const char* unit = nullptr);

void set_label_text_float(lv_obj_t* label, float value, const char* unit = nullptr);

// grind_label (optional): a third line under the weight for the grind size (24 pt, secondary colour, clipped to the
// width). It starts empty and hidden; set it with set_label_text_if_changed and show it only while there is text.
lv_obj_t* create_profile_label(lv_obj_t* parent, lv_obj_t** profile_label, lv_obj_t** weight_label,
                               lv_obj_t** grind_label = nullptr);

lv_obj_t* create_dual_button_row(lv_obj_t* parent, lv_obj_t** left_button, lv_obj_t** right_button, 
                                const char* left_name, const char* right_name, 
                                lv_color_t left_color = lv_color_hex(THEME_COLOR_NEUTRAL), 
                                lv_color_t right_color = lv_color_hex(THEME_COLOR_NEUTRAL), 
                                int height = 80, const lv_font_t* font = &lv_font_montserrat_28);

lv_obj_t* create_data_label(lv_obj_t* parent, const char* name, lv_obj_t** value_label, bool stacked = false);

// Callback signature for radio button selection changes
typedef void (*radio_button_callback_t)(int selected_index, void* user_data);

// Radio button group helper
lv_obj_t* create_radio_button_group(
    lv_obj_t* parent,
    const char* const options[],           // Array of button labels
    int option_count,                // Number of options
    lv_flex_flow_t layout,          // LV_FLEX_FLOW_ROW or LV_FLEX_FLOW_COLUMN
    int initial_selection,           // Initially selected index (0-based)
    int32_t button_width,           // Width per button (-1 for auto)
    int32_t button_height,          // Height per button
    radio_button_callback_t callback, // Called when selection changes
    void* user_data                 // Passed to callback
);

// Radio button group utility functions
void radio_button_group_set_selection(lv_obj_t* group, int selected_index);
int radio_button_group_get_selection(lv_obj_t* group);
