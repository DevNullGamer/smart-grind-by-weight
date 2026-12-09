#include "styles.h"
#include "fonts.h"

#include "screens.h"

//
// Style: dialog_row
//

void init_style_dialog_row_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, LV_OPA_TRANSP);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 0);
    lv_style_set_pad_top(style, 0);
    lv_style_set_pad_right(style, 0);
    lv_style_set_pad_bottom(style, 0);
    lv_style_set_layout(style, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(style, LV_FLEX_FLOW_ROW);
    lv_style_set_flex_main_place(style, LV_FLEX_ALIGN_SPACE_BETWEEN);
    lv_style_set_flex_cross_place(style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_pad_row(style, 10);
    lv_style_set_pad_column(style, 10);
};

lv_style_t *get_style_dialog_row_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_dialog_row_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_dialog_row(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_dialog_row_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_dialog_row(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_dialog_row_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: dialog_button
//

void init_style_dialog_button_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_radius(style, 20);
    lv_style_set_bg_opa(style, LV_OPA_COVER);
    lv_style_set_bg_color(style, lv_color_hex(0x666666));
    lv_style_set_text_color(style, lv_color_hex(0xffffff));
    lv_style_set_text_font(style, &lv_font_montserrat_28);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 20);
    lv_style_set_pad_right(style, 20);
};

lv_style_t *get_style_dialog_button_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_dialog_button_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_dialog_button(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_dialog_button_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_dialog_button(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_dialog_button_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_row
//

void init_style_menu_row_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_radius(style, 20);
    lv_style_set_bg_opa(style, LV_OPA_COVER);
    lv_style_set_bg_color(style, lv_color_hex(0x666666));
    lv_style_set_text_color(style, lv_color_hex(0xffffff));
    lv_style_set_text_font(style, &lv_font_montserrat_28);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 20);
    lv_style_set_pad_right(style, 20);
    lv_style_set_pad_top(style, 10);
    lv_style_set_pad_bottom(style, 10);
    lv_style_set_pad_row(style, 10);
    lv_style_set_pad_column(style, 10);
    lv_style_set_margin_bottom(style, 10);
    lv_style_set_layout(style, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(style, LV_FLEX_FLOW_ROW);
    lv_style_set_flex_main_place(style, LV_FLEX_ALIGN_SPACE_BETWEEN);
    lv_style_set_flex_cross_place(style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(style, LV_FLEX_ALIGN_CENTER);
};

lv_style_t *get_style_menu_row_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_row_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_menu_row_MAIN_PRESSED(lv_style_t *style) {
    lv_style_set_bg_color(style, lv_color_hex(0xaaaaaa));
    lv_style_set_bg_opa(style, LV_OPA_20);
};

lv_style_t *get_style_menu_row_MAIN_PRESSED() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_row_MAIN_PRESSED(style);
    }
    return style;
};

void add_style_menu_row(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_row_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_menu_row_MAIN_PRESSED(), LV_PART_MAIN | LV_STATE_PRESSED);
};

void remove_style_menu_row(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_row_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_menu_row_MAIN_PRESSED(), LV_PART_MAIN | LV_STATE_PRESSED);
};

//
// Style: menu_row_chevron
//

void init_style_menu_row_chevron_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_text_color(style, lv_color_hex(0xaaaaaa));
};

lv_style_t *get_style_menu_row_chevron_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_row_chevron_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_row_chevron(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_row_chevron_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_row_chevron(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_row_chevron_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_separator
//

void init_style_menu_separator_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, LV_OPA_TRANSP);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 16);
    lv_style_set_pad_right(style, 16);
    lv_style_set_pad_top(style, 16);
    lv_style_set_pad_bottom(style, 16);
    lv_style_set_pad_row(style, 10);
    lv_style_set_pad_column(style, 10);
    lv_style_set_layout(style, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(style, LV_FLEX_FLOW_ROW);
    lv_style_set_flex_main_place(style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_cross_place(style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(style, LV_FLEX_ALIGN_CENTER);
};

lv_style_t *get_style_menu_separator_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_separator_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_separator(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_separator_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_separator(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_separator_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_separator_line
//

void init_style_menu_separator_line_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, LV_OPA_COVER);
    lv_style_set_bg_color(style, lv_color_hex(0xcccccc));
    lv_style_set_border_width(style, 0);
    lv_style_set_flex_grow(style, 1);
    lv_style_set_pad_left(style, 16);
    lv_style_set_pad_right(style, 16);
};

lv_style_t *get_style_menu_separator_line_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_separator_line_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_separator_line(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_separator_line_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_separator_line(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_separator_line_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_separator_label
//

void init_style_menu_separator_label_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_text_font(style, &lv_font_montserrat_24);
    lv_style_set_text_color(style, lv_color_hex(0xcccccc));
    lv_style_set_pad_left(style, 10);
    lv_style_set_pad_right(style, 10);
};

lv_style_t *get_style_menu_separator_label_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_separator_label_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_separator_label(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_separator_label_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_separator_label(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_separator_label_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_setting_row
//

void init_style_menu_setting_row_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_radius(style, 20);
    lv_style_set_bg_opa(style, LV_OPA_COVER);
    lv_style_set_bg_color(style, lv_color_hex(0x666666));
    lv_style_set_text_color(style, lv_color_hex(0xffffff));
    lv_style_set_text_font(style, &lv_font_montserrat_28);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 20);
    lv_style_set_pad_right(style, 20);
    lv_style_set_margin_bottom(style, 10);
};

lv_style_t *get_style_menu_setting_row_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_setting_row_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_setting_row(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_setting_row_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_setting_row(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_setting_row_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_slider
//

void init_style_menu_slider_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_color(style, lv_color_hex(0x000000));
};

lv_style_t *get_style_menu_slider_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_slider_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_menu_slider_KNOB_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, LV_OPA_TRANSP);
};

lv_style_t *get_style_menu_slider_KNOB_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_slider_KNOB_DEFAULT(style);
    }
    return style;
};

void add_style_menu_slider(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_slider_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_menu_slider_KNOB_DEFAULT(), LV_PART_KNOB | LV_STATE_DEFAULT);
};

void remove_style_menu_slider(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_slider_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_menu_slider_KNOB_DEFAULT(), LV_PART_KNOB | LV_STATE_DEFAULT);
};

//
// Style: menu_radio_button
//

void init_style_menu_radio_button_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_radius(style, 20);
    lv_style_set_bg_opa(style, LV_OPA_COVER);
    lv_style_set_bg_color(style, lv_color_hex(0x666666));
    lv_style_set_text_color(style, lv_color_hex(0xffffff));
    lv_style_set_text_font(style, &lv_font_montserrat_24);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 20);
    lv_style_set_pad_right(style, 20);
};

lv_style_t *get_style_menu_radio_button_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_radio_button_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_menu_radio_button_MAIN_CHECKED(lv_style_t *style) {
    lv_style_set_bg_color(style, lv_color_hex(0xff3d00));
};

lv_style_t *get_style_menu_radio_button_MAIN_CHECKED() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_radio_button_MAIN_CHECKED(style);
    }
    return style;
};

void add_style_menu_radio_button(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_radio_button_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_menu_radio_button_MAIN_CHECKED(), LV_PART_MAIN | LV_STATE_CHECKED);
};

void remove_style_menu_radio_button(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_radio_button_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_menu_radio_button_MAIN_CHECKED(), LV_PART_MAIN | LV_STATE_CHECKED);
};

//
// Style: menu_radio_group
//

void init_style_menu_radio_group_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, LV_OPA_TRANSP);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 0);
    lv_style_set_pad_top(style, 0);
    lv_style_set_pad_right(style, 0);
    lv_style_set_pad_bottom(style, 0);
    lv_style_set_margin_left(style, 0);
    lv_style_set_margin_top(style, 0);
    lv_style_set_margin_right(style, 0);
    lv_style_set_margin_bottom(style, 10);
    lv_style_set_pad_column(style, 10);
    lv_style_set_layout(style, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(style, LV_FLEX_FLOW_ROW);
    lv_style_set_flex_main_place(style, LV_FLEX_ALIGN_SPACE_BETWEEN);
    lv_style_set_flex_cross_place(style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(style, LV_FLEX_ALIGN_CENTER);
};

lv_style_t *get_style_menu_radio_group_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_radio_group_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_radio_group(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_radio_group_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_radio_group(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_radio_group_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_description
//

void init_style_menu_description_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, LV_OPA_TRANSP);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 10);
    lv_style_set_pad_right(style, 14);
    lv_style_set_pad_top(style, 0);
    lv_style_set_pad_bottom(style, 0);
    lv_style_set_margin_top(style, 12);
    lv_style_set_margin_bottom(style, 12);
};

lv_style_t *get_style_menu_description_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_description_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_description(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_description_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_description(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_description_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_description_text
//

void init_style_menu_description_text_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_text_font(style, &lv_font_montserrat_24);
    lv_style_set_text_color(style, lv_color_hex(0xcccccc));
};

lv_style_t *get_style_menu_description_text_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_description_text_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_description_text(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_description_text_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_description_text(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_description_text_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_data_row
//

void init_style_menu_data_row_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, LV_OPA_TRANSP);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 10);
    lv_style_set_pad_right(style, 14);
    lv_style_set_pad_top(style, 2);
    lv_style_set_pad_bottom(style, 2);
    lv_style_set_margin_left(style, 0);
    lv_style_set_margin_top(style, 0);
    lv_style_set_margin_right(style, 0);
    lv_style_set_margin_bottom(style, 0);
    lv_style_set_layout(style, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(style, LV_FLEX_FLOW_ROW_WRAP);
    lv_style_set_flex_main_place(style, LV_FLEX_ALIGN_SPACE_BETWEEN);
    lv_style_set_flex_cross_place(style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(style, LV_FLEX_ALIGN_END);
};

lv_style_t *get_style_menu_data_row_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_data_row_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_data_row(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_data_row_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_data_row(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_data_row_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_data_name
//

void init_style_menu_data_name_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_text_font(style, &lv_font_montserrat_24);
    lv_style_set_text_color(style, lv_color_hex(0xffffff));
};

lv_style_t *get_style_menu_data_name_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_data_name_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_data_name(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_data_name_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_data_name(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_data_name_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_data_value
//

void init_style_menu_data_value_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_text_font(style, &lv_font_montserrat_24);
    lv_style_set_text_color(style, lv_color_hex(0xcccccc));
    lv_style_set_text_align(style, LV_TEXT_ALIGN_RIGHT);
};

lv_style_t *get_style_menu_data_value_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_data_value_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_data_value(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_data_value_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_data_value(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_data_value_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_button
//

void init_style_menu_button_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_radius(style, 20);
    lv_style_set_bg_opa(style, LV_OPA_COVER);
    lv_style_set_bg_color(style, lv_color_hex(0x666666));
    lv_style_set_text_color(style, lv_color_hex(0xffffff));
    lv_style_set_text_font(style, &lv_font_montserrat_28);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 20);
    lv_style_set_pad_right(style, 20);
};

lv_style_t *get_style_menu_button_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_button_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_button(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_button_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_button(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_button_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_data_row_stacked
//

void init_style_menu_data_row_stacked_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, LV_OPA_TRANSP);
    lv_style_set_border_width(style, 0);
    lv_style_set_pad_left(style, 10);
    lv_style_set_pad_right(style, 14);
    lv_style_set_pad_top(style, 2);
    lv_style_set_pad_bottom(style, 2);
    lv_style_set_margin_left(style, 0);
    lv_style_set_margin_top(style, 0);
    lv_style_set_margin_right(style, 0);
    lv_style_set_margin_bottom(style, 0);
    lv_style_set_layout(style, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(style, LV_FLEX_FLOW_COLUMN);
    lv_style_set_flex_main_place(style, LV_FLEX_ALIGN_START);
    lv_style_set_flex_cross_place(style, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(style, LV_FLEX_ALIGN_CENTER);
};

lv_style_t *get_style_menu_data_row_stacked_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_data_row_stacked_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_data_row_stacked(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_data_row_stacked_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_data_row_stacked(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_data_row_stacked_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: menu_data_value_stacked
//

void init_style_menu_data_value_stacked_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_text_font(style, &lv_font_montserrat_24);
    lv_style_set_text_color(style, lv_color_hex(0xcccccc));
    lv_style_set_text_align(style, LV_TEXT_ALIGN_RIGHT);
    lv_style_set_margin_top(style, 4);
};

lv_style_t *get_style_menu_data_value_stacked_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_menu_data_value_stacked_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_menu_data_value_stacked(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_menu_data_value_stacked_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_menu_data_value_stacked(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_menu_data_value_stacked_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: progress_arc
//

void init_style_progress_arc_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_arc_color(style, lv_color_hex(0x333333));
    lv_style_set_arc_width(style, 12);
};

lv_style_t *get_style_progress_arc_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_progress_arc_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_progress_arc_INDICATOR_DEFAULT(lv_style_t *style) {
    lv_style_set_arc_color(style, lv_color_hex(0xff3d00));
    lv_style_set_arc_width(style, 12);
};

lv_style_t *get_style_progress_arc_INDICATOR_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = (lv_style_t *)lv_malloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_progress_arc_INDICATOR_DEFAULT(style);
    }
    return style;
};

void add_style_progress_arc(lv_obj_t *obj) {
    (void)obj;
    lv_obj_add_style(obj, get_style_progress_arc_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_progress_arc_INDICATOR_DEFAULT(), LV_PART_INDICATOR | LV_STATE_DEFAULT);
};

void remove_style_progress_arc(lv_obj_t *obj) {
    (void)obj;
    lv_obj_remove_style(obj, get_style_progress_arc_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_progress_arc_INDICATOR_DEFAULT(), LV_PART_INDICATOR | LV_STATE_DEFAULT);
};

//
//
//

void add_style(lv_obj_t *obj, int32_t styleIndex) {
    typedef void (*AddStyleFunc)(lv_obj_t *obj);
    static const AddStyleFunc add_style_funcs[] = {
        add_style_dialog_row,
        add_style_dialog_button,
        add_style_menu_row,
        add_style_menu_row_chevron,
        add_style_menu_separator,
        add_style_menu_separator_line,
        add_style_menu_separator_label,
        add_style_menu_setting_row,
        add_style_menu_slider,
        add_style_menu_radio_button,
        add_style_menu_radio_group,
        add_style_menu_description,
        add_style_menu_description_text,
        add_style_menu_data_row,
        add_style_menu_data_name,
        add_style_menu_data_value,
        add_style_menu_button,
        add_style_menu_data_row_stacked,
        add_style_menu_data_value_stacked,
        add_style_progress_arc,
    };
    add_style_funcs[styleIndex](obj);
}

void remove_style(lv_obj_t *obj, int32_t styleIndex) {
    typedef void (*RemoveStyleFunc)(lv_obj_t *obj);
    static const RemoveStyleFunc remove_style_funcs[] = {
        remove_style_dialog_row,
        remove_style_dialog_button,
        remove_style_menu_row,
        remove_style_menu_row_chevron,
        remove_style_menu_separator,
        remove_style_menu_separator_line,
        remove_style_menu_separator_label,
        remove_style_menu_setting_row,
        remove_style_menu_slider,
        remove_style_menu_radio_button,
        remove_style_menu_radio_group,
        remove_style_menu_description,
        remove_style_menu_description_text,
        remove_style_menu_data_row,
        remove_style_menu_data_name,
        remove_style_menu_data_value,
        remove_style_menu_button,
        remove_style_menu_data_row_stacked,
        remove_style_menu_data_value_stacked,
        remove_style_progress_arc,
    };
    remove_style_funcs[styleIndex](obj);
}