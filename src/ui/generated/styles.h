#ifndef EEZ_LVGL_UI_STYLES_H
#define EEZ_LVGL_UI_STYLES_H

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Style: dialog_row
lv_style_t *get_style_dialog_row_MAIN_DEFAULT();
void add_style_dialog_row(lv_obj_t *obj);
void remove_style_dialog_row(lv_obj_t *obj);

// Style: dialog_button
lv_style_t *get_style_dialog_button_MAIN_DEFAULT();
void add_style_dialog_button(lv_obj_t *obj);
void remove_style_dialog_button(lv_obj_t *obj);

// Style: menu_row
lv_style_t *get_style_menu_row_MAIN_DEFAULT();
lv_style_t *get_style_menu_row_MAIN_PRESSED();
void add_style_menu_row(lv_obj_t *obj);
void remove_style_menu_row(lv_obj_t *obj);

// Style: menu_row_chevron
lv_style_t *get_style_menu_row_chevron_MAIN_DEFAULT();
void add_style_menu_row_chevron(lv_obj_t *obj);
void remove_style_menu_row_chevron(lv_obj_t *obj);

// Style: menu_separator
lv_style_t *get_style_menu_separator_MAIN_DEFAULT();
void add_style_menu_separator(lv_obj_t *obj);
void remove_style_menu_separator(lv_obj_t *obj);

// Style: menu_separator_line
lv_style_t *get_style_menu_separator_line_MAIN_DEFAULT();
void add_style_menu_separator_line(lv_obj_t *obj);
void remove_style_menu_separator_line(lv_obj_t *obj);

// Style: menu_separator_label
lv_style_t *get_style_menu_separator_label_MAIN_DEFAULT();
void add_style_menu_separator_label(lv_obj_t *obj);
void remove_style_menu_separator_label(lv_obj_t *obj);

// Style: menu_setting_row
lv_style_t *get_style_menu_setting_row_MAIN_DEFAULT();
void add_style_menu_setting_row(lv_obj_t *obj);
void remove_style_menu_setting_row(lv_obj_t *obj);

// Style: menu_slider
lv_style_t *get_style_menu_slider_MAIN_DEFAULT();
lv_style_t *get_style_menu_slider_KNOB_DEFAULT();
void add_style_menu_slider(lv_obj_t *obj);
void remove_style_menu_slider(lv_obj_t *obj);

// Style: menu_radio_button
lv_style_t *get_style_menu_radio_button_MAIN_DEFAULT();
lv_style_t *get_style_menu_radio_button_MAIN_CHECKED();
void add_style_menu_radio_button(lv_obj_t *obj);
void remove_style_menu_radio_button(lv_obj_t *obj);

// Style: menu_radio_group
lv_style_t *get_style_menu_radio_group_MAIN_DEFAULT();
void add_style_menu_radio_group(lv_obj_t *obj);
void remove_style_menu_radio_group(lv_obj_t *obj);

// Style: menu_description
lv_style_t *get_style_menu_description_MAIN_DEFAULT();
void add_style_menu_description(lv_obj_t *obj);
void remove_style_menu_description(lv_obj_t *obj);

// Style: menu_description_text
lv_style_t *get_style_menu_description_text_MAIN_DEFAULT();
void add_style_menu_description_text(lv_obj_t *obj);
void remove_style_menu_description_text(lv_obj_t *obj);

// Style: menu_data_row
lv_style_t *get_style_menu_data_row_MAIN_DEFAULT();
void add_style_menu_data_row(lv_obj_t *obj);
void remove_style_menu_data_row(lv_obj_t *obj);

// Style: menu_data_name
lv_style_t *get_style_menu_data_name_MAIN_DEFAULT();
void add_style_menu_data_name(lv_obj_t *obj);
void remove_style_menu_data_name(lv_obj_t *obj);

// Style: menu_data_value
lv_style_t *get_style_menu_data_value_MAIN_DEFAULT();
void add_style_menu_data_value(lv_obj_t *obj);
void remove_style_menu_data_value(lv_obj_t *obj);

// Style: menu_button
lv_style_t *get_style_menu_button_MAIN_DEFAULT();
void add_style_menu_button(lv_obj_t *obj);
void remove_style_menu_button(lv_obj_t *obj);

// Style: menu_data_row_stacked
lv_style_t *get_style_menu_data_row_stacked_MAIN_DEFAULT();
void add_style_menu_data_row_stacked(lv_obj_t *obj);
void remove_style_menu_data_row_stacked(lv_obj_t *obj);

// Style: menu_data_value_stacked
lv_style_t *get_style_menu_data_value_stacked_MAIN_DEFAULT();
void add_style_menu_data_value_stacked(lv_obj_t *obj);
void remove_style_menu_data_value_stacked(lv_obj_t *obj);

// Style: progress_arc
lv_style_t *get_style_progress_arc_MAIN_DEFAULT();
lv_style_t *get_style_progress_arc_INDICATOR_DEFAULT();
void add_style_progress_arc(lv_obj_t *obj);
void remove_style_progress_arc(lv_obj_t *obj);

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_STYLES_H*/