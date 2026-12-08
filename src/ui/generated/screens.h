#ifndef EEZ_LVGL_UI_SCREENS_H
#define EEZ_LVGL_UI_SCREENS_H

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Screens

enum ScreensEnum {
    _SCREEN_ID_FIRST = 1,
    SCREEN_ID_OTA_UPDATE_FAILED = 1,
    SCREEN_ID_CONFIRM = 2,
    SCREEN_ID_PURGE_CONFIRM = 3,
    SCREEN_ID_MENU_FRAME = 4,
    SCREEN_ID_MENU_MAIN = 5,
    _SCREEN_ID_LAST = 5
};

typedef struct _objects_t {
    lv_obj_t *ota_update_failed;
    lv_obj_t *confirm;
    lv_obj_t *purge_confirm;
    lv_obj_t *menu_frame;
    lv_obj_t *menu_main;
    lv_obj_t *ota_failed_panel;
    lv_obj_t *ota_failed_title;
    lv_obj_t *ota_failed_message;
    lv_obj_t *ota_failed_details;
    lv_obj_t *ota_failed_ok_button;
    lv_obj_t *ota_failed_ok_label;
    lv_obj_t *confirm_panel;
    lv_obj_t *confirm_title;
    lv_obj_t *confirm_message_container;
    lv_obj_t *confirm_message;
    lv_obj_t *confirm_button_row;
    lv_obj_t *confirm_confirm_button;
    lv_obj_t *confirm_confirm_label;
    lv_obj_t *confirm_cancel_button;
    lv_obj_t *confirm_cancel_label;
    lv_obj_t *purge_confirm_panel;
    lv_obj_t *purge_confirm_title;
    lv_obj_t *purge_confirm_message_container;
    lv_obj_t *purge_confirm_message;
    lv_obj_t *purge_confirm_checkbox;
    lv_obj_t *menu_frame_panel;
    lv_obj_t *menu_frame_header;
    lv_obj_t *menu_frame_back_btn;
    lv_obj_t *menu_frame_back_chevron;
    lv_obj_t *menu_frame_title;
    lv_obj_t *menu_frame_spacer;
    lv_obj_t *menu_frame_content;
    lv_obj_t *menu_main_panel;
    lv_obj_t *menu_main_row_scale;
    lv_obj_t *menu_main_row_calibrate;
    lv_obj_t *menu_main_row_autotune;
    lv_obj_t *menu_main_row_motor_test;
    lv_obj_t *menu_main_row_bluetooth;
    lv_obj_t *menu_main_row_wifi;
    lv_obj_t *menu_main_row_display;
    lv_obj_t *menu_main_row_grind;
    lv_obj_t *menu_main_row_board;
    lv_obj_t *menu_main_row_diagnostics;
    lv_obj_t *menu_main_row_info;
    lv_obj_t *menu_main_row_data;
    lv_obj_t *menu_main_row_stats;
} objects_t;

extern objects_t objects;

void create_screen_ota_update_failed();
void tick_screen_ota_update_failed();

void create_screen_confirm();
void tick_screen_confirm();

void create_screen_purge_confirm();
void tick_screen_purge_confirm();

void create_screen_menu_frame();
void tick_screen_menu_frame();

void create_screen_menu_main();
void tick_screen_menu_main();

void tick_screen_by_id(enum ScreensEnum screenId);
void tick_screen(int screen_index);

void create_screens();

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_SCREENS_H*/