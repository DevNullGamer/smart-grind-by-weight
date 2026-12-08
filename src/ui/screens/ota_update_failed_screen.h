#pragma once
#include <lvgl.h>
#include "../../config/constants.h"

class OtaUpdateFailedScreen {
private:
    lv_obj_t* screen;
    lv_obj_t* details_label;
    lv_obj_t* ok_button;
    bool visible;

public:
    void create();
    void show(const char* expected_build);
    void hide();
    
    bool is_visible() const { return visible; }
    lv_obj_t* get_screen() const { return screen; }
    lv_obj_t* get_ok_button() const { return ok_button; }
};