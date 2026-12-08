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

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_STYLES_H*/