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

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_STYLES_H*/