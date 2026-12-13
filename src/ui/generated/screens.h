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
    SCREEN_ID_MENU_DISPLAY = 6,
    SCREEN_ID_MENU_GRIND = 7,
    SCREEN_ID_MENU_BOARD = 8,
    SCREEN_ID_MENU_BLUETOOTH = 9,
    SCREEN_ID_MENU_DATA = 10,
    SCREEN_ID_MENU_WIFI = 11,
    SCREEN_ID_MENU_INFO = 12,
    SCREEN_ID_MENU_STATS = 13,
    SCREEN_ID_MENU_DIAG = 14,
    SCREEN_ID_MENU_SCALE = 15,
    SCREEN_ID_OTA_PROGRESS = 16,
    SCREEN_ID_BLOCKING_OVERLAY = 17,
    SCREEN_ID_GRIND_ARC = 18,
    SCREEN_ID_EDIT = 19,
    SCREEN_ID_CALIBRATION = 20,
    SCREEN_ID_AUTOTUNE = 21,
    SCREEN_ID_READY_PROFILE = 22,
    _SCREEN_ID_LAST = 22
};

typedef struct _objects_t {
    lv_obj_t *ota_update_failed;
    lv_obj_t *confirm;
    lv_obj_t *purge_confirm;
    lv_obj_t *menu_frame;
    lv_obj_t *menu_main;
    lv_obj_t *menu_display;
    lv_obj_t *menu_grind;
    lv_obj_t *menu_board;
    lv_obj_t *menu_bluetooth;
    lv_obj_t *menu_data;
    lv_obj_t *menu_wifi;
    lv_obj_t *menu_info;
    lv_obj_t *menu_stats;
    lv_obj_t *menu_diag;
    lv_obj_t *menu_scale;
    lv_obj_t *ota_progress;
    lv_obj_t *blocking_overlay;
    lv_obj_t *grind_arc;
    lv_obj_t *edit;
    lv_obj_t *calibration;
    lv_obj_t *autotune;
    lv_obj_t *ready_profile;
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
    lv_obj_t *menu_display_panel;
    lv_obj_t *menu_display_sl_brightness_normal_label;
    lv_obj_t *menu_display_sl_brightness_normal;
    lv_obj_t *menu_display_sl_brightness_screensaver_label;
    lv_obj_t *menu_display_sl_brightness_screensaver;
    lv_obj_t *menu_display_sl_screen_dim_timeout_label;
    lv_obj_t *menu_display_sl_screen_dim_timeout;
    lv_obj_t *menu_display_sl_screen_off_timeout_label;
    lv_obj_t *menu_display_sl_screen_off_timeout;
    lv_obj_t *menu_grind_panel;
    lv_obj_t *menu_grind_rg_grind_mode;
    lv_obj_t *menu_grind_rg_grind_mode_opt0;
    lv_obj_t *menu_grind_rg_grind_mode_opt0_label;
    lv_obj_t *menu_grind_rg_grind_mode_opt1;
    lv_obj_t *menu_grind_rg_grind_mode_opt1_label;
    lv_obj_t *menu_grind_swipe_hint;
    lv_obj_t *menu_grind_sw_swipe_label;
    lv_obj_t *menu_grind_sw_swipe;
    lv_obj_t *menu_grind_sw_auto_start_label;
    lv_obj_t *menu_grind_sw_auto_start;
    lv_obj_t *menu_grind_sw_auto_return_label;
    lv_obj_t *menu_grind_sw_auto_return;
    lv_obj_t *menu_grind_rg_purge_mode;
    lv_obj_t *menu_grind_rg_purge_mode_opt0;
    lv_obj_t *menu_grind_rg_purge_mode_opt0_label;
    lv_obj_t *menu_grind_rg_purge_mode_opt1;
    lv_obj_t *menu_grind_rg_purge_mode_opt1_label;
    lv_obj_t *menu_grind_sl_purge_amount_label;
    lv_obj_t *menu_grind_sl_purge_amount;
    lv_obj_t *menu_grind_sl_freshness_label;
    lv_obj_t *menu_grind_sl_freshness;
    lv_obj_t *menu_board_panel;
    lv_obj_t *menu_board_status_value;
    lv_obj_t *menu_board_rg_board_override;
    lv_obj_t *menu_board_rg_board_override_opt0;
    lv_obj_t *menu_board_rg_board_override_opt0_label;
    lv_obj_t *menu_board_rg_board_override_opt1;
    lv_obj_t *menu_board_rg_board_override_opt1_label;
    lv_obj_t *menu_board_rg_board_override_opt2;
    lv_obj_t *menu_board_rg_board_override_opt2_label;
    lv_obj_t *menu_bluetooth_panel;
    lv_obj_t *menu_bluetooth_sw_enabled_label;
    lv_obj_t *menu_bluetooth_sw_enabled;
    lv_obj_t *menu_bluetooth_sw_ble_startup_label;
    lv_obj_t *menu_bluetooth_sw_ble_startup;
    lv_obj_t *menu_bluetooth_sw_jgbw_link_label;
    lv_obj_t *menu_bluetooth_sw_jgbw_link;
    lv_obj_t *menu_bluetooth_status;
    lv_obj_t *menu_bluetooth_timer;
    lv_obj_t *menu_bluetooth_signal_value;
    lv_obj_t *menu_bluetooth_tx_value;
    lv_obj_t *menu_bluetooth_sl_ble_tx_power_label;
    lv_obj_t *menu_bluetooth_sl_ble_tx_power;
    lv_obj_t *menu_bluetooth_btn_remove_dose;
    lv_obj_t *menu_data_panel;
    lv_obj_t *menu_data_sw_logging_label;
    lv_obj_t *menu_data_sw_logging;
    lv_obj_t *menu_data_sessions_value;
    lv_obj_t *menu_data_events_value;
    lv_obj_t *menu_data_metrics_value;
    lv_obj_t *menu_data_btn_purge;
    lv_obj_t *menu_data_btn_reset;
    lv_obj_t *menu_wifi_panel;
    lv_obj_t *menu_wifi_status_value;
    lv_obj_t *menu_wifi_network_value;
    lv_obj_t *menu_wifi_ip_value;
    lv_obj_t *menu_wifi_signal_value;
    lv_obj_t *menu_wifi_name_value;
    lv_obj_t *menu_wifi_setup_block;
    lv_obj_t *menu_wifi_ble_warning_block;
    lv_obj_t *menu_wifi_ble_warning_block_text;
    lv_obj_t *menu_wifi_manage_block;
    lv_obj_t *menu_wifi_btn_forget;
    lv_obj_t *menu_wifi_sw_web_label;
    lv_obj_t *menu_wifi_sw_web;
    lv_obj_t *menu_wifi_web_block;
    lv_obj_t *menu_wifi_web_block_text;
    lv_obj_t *menu_wifi_sw_receive_label;
    lv_obj_t *menu_wifi_sw_receive;
    lv_obj_t *menu_wifi_confirm_block;
    lv_obj_t *menu_wifi_sw_confirm_label;
    lv_obj_t *menu_wifi_sw_confirm;
    lv_obj_t *menu_wifi_listen_block;
    lv_obj_t *menu_wifi_listen_block_text;
    lv_obj_t *menu_wifi_installed_value;
    lv_obj_t *menu_wifi_latest_value;
    lv_obj_t *menu_wifi_sw_beta_label;
    lv_obj_t *menu_wifi_sw_beta;
    lv_obj_t *menu_wifi_btn_check;
    lv_obj_t *menu_wifi_btn_check_label;
    lv_obj_t *menu_wifi_btn_install;
    lv_obj_t *menu_wifi_btn_install_label;
    lv_obj_t *menu_wifi_notice_block;
    lv_obj_t *menu_wifi_notice_block_text;
    lv_obj_t *menu_info_panel;
    lv_obj_t *menu_info_firmware_value;
    lv_obj_t *menu_info_build_value;
    lv_obj_t *menu_info_instant_value;
    lv_obj_t *menu_info_samples_value;
    lv_obj_t *menu_info_raw_value;
    lv_obj_t *menu_info_uptime_value;
    lv_obj_t *menu_info_ram_value;
    lv_obj_t *menu_stats_panel;
    lv_obj_t *menu_stats_total_grinds_value;
    lv_obj_t *menu_stats_shots_value;
    lv_obj_t *menu_stats_motor_runtime_value;
    lv_obj_t *menu_stats_device_uptime_value;
    lv_obj_t *menu_stats_total_weight_value;
    lv_obj_t *menu_stats_mode_grinds_value;
    lv_obj_t *menu_stats_avg_accuracy_value;
    lv_obj_t *menu_stats_total_pulses_value;
    lv_obj_t *menu_stats_btn_refresh;
    lv_obj_t *menu_diag_panel;
    lv_obj_t *menu_diag_status_value;
    lv_obj_t *menu_diag_cal_factor_value;
    lv_obj_t *menu_diag_info;
    lv_obj_t *menu_diag_btn_reset;
    lv_obj_t *menu_diag_std_dev_g_value;
    lv_obj_t *menu_diag_std_dev_adc_value;
    lv_obj_t *menu_diag_noise_level_value;
    lv_obj_t *menu_diag_calibration_hint;
    lv_obj_t *menu_diag_motor_latency_value;
    lv_obj_t *menu_scale_panel;
    lv_obj_t *menu_scale_subtitle;
    lv_obj_t *menu_scale_weight_font56;
    lv_obj_t *menu_scale_btn_tare;
    lv_obj_t *ota_progress_panel;
    lv_obj_t *ota_progress_title;
    lv_obj_t *ota_progress_arc;
    lv_obj_t *ota_progress_percentage_font56;
    lv_obj_t *ota_progress_status;
    lv_obj_t *blocking_overlay_panel;
    lv_obj_t *blocking_overlay_content;
    lv_obj_t *blocking_overlay_message;
    lv_obj_t *blocking_overlay_wait;
    lv_obj_t *blocking_overlay_stop_button;
    lv_obj_t *blocking_overlay_stop_label;
    lv_obj_t *grind_arc_panel;
    lv_obj_t *grind_arc_profile;
    lv_obj_t *grind_arc_target;
    lv_obj_t *grind_arc_arc;
    lv_obj_t *grind_arc_weight_font56;
    lv_obj_t *edit_panel;
    lv_obj_t *edit_top_row;
    lv_obj_t *edit_save_btn;
    lv_obj_t *edit_save_label;
    lv_obj_t *edit_cancel_btn;
    lv_obj_t *edit_cancel_label;
    lv_obj_t *edit_profile_block;
    lv_obj_t *edit_profile;
    lv_obj_t *edit_weight_font60;
    lv_obj_t *edit_grind;
    lv_obj_t *edit_bottom_row;
    lv_obj_t *edit_minus_btn;
    lv_obj_t *edit_minus_label;
    lv_obj_t *edit_plus_btn;
    lv_obj_t *edit_plus_label;
    lv_obj_t *calibration_panel;
    lv_obj_t *calibration_top_row;
    lv_obj_t *calibration_ok_button;
    lv_obj_t *calibration_ok_label;
    lv_obj_t *calibration_cancel_button;
    lv_obj_t *calibration_cancel_label;
    lv_obj_t *calibration_title;
    lv_obj_t *calibration_instruction;
    lv_obj_t *calibration_weight_font56;
    lv_obj_t *calibration_noise_status;
    lv_obj_t *calibration_noise_metric;
    lv_obj_t *calibration_bottom_row;
    lv_obj_t *calibration_minus_btn;
    lv_obj_t *calibration_minus_label;
    lv_obj_t *calibration_plus_btn;
    lv_obj_t *calibration_plus_label;
    lv_obj_t *autotune_panel;
    lv_obj_t *autotune_title;
    lv_obj_t *autotune_console;
    lv_obj_t *autotune_console_text;
    lv_obj_t *autotune_result;
    lv_obj_t *autotune_message;
    lv_obj_t *autotune_final_latency_font56;
    lv_obj_t *autotune_previous_latency;
    lv_obj_t *autotune_button_row;
    lv_obj_t *autotune_cancel_button;
    lv_obj_t *autotune_cancel_label;
    lv_obj_t *autotune_ok_button;
    lv_obj_t *autotune_ok_label;
    lv_obj_t *ready_profile_panel;
    lv_obj_t *ready_profile_name;
    lv_obj_t *ready_profile_weight_font60;
    lv_obj_t *ready_profile_grind;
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

void create_screen_menu_display();
void tick_screen_menu_display();

void create_screen_menu_grind();
void tick_screen_menu_grind();

void create_screen_menu_board();
void tick_screen_menu_board();

void create_screen_menu_bluetooth();
void tick_screen_menu_bluetooth();

void create_screen_menu_data();
void tick_screen_menu_data();

void create_screen_menu_wifi();
void tick_screen_menu_wifi();

void create_screen_menu_info();
void tick_screen_menu_info();

void create_screen_menu_stats();
void tick_screen_menu_stats();

void create_screen_menu_diag();
void tick_screen_menu_diag();

void create_screen_menu_scale();
void tick_screen_menu_scale();

void create_screen_ota_progress();
void tick_screen_ota_progress();

void create_screen_blocking_overlay();
void tick_screen_blocking_overlay();

void create_screen_grind_arc();
void tick_screen_grind_arc();

void create_screen_edit();
void tick_screen_edit();

void create_screen_calibration();
void tick_screen_calibration();

void create_screen_autotune();
void tick_screen_autotune();

void create_screen_ready_profile();
void tick_screen_ready_profile();

void tick_screen_by_id(enum ScreensEnum screenId);
void tick_screen(int screen_index);

void create_screens();

#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_SCREENS_H*/