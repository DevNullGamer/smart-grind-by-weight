// MenuScreen: Display page (brightness and screen timeout sliders, see menu_screen_settings.cpp).
#include "menu_screen.h"
#include "../../config/constants.h"
#include "menu_widgets.h"


using namespace menu_ui;

void MenuScreen::create_display_page(lv_obj_t* parent) {
    init_column_page(parent);

    create_setting_slider_row(parent, SliderSetting::BRIGHTNESS_NORMAL);
    create_setting_slider_row(parent, SliderSetting::BRIGHTNESS_SCREENSAVER);

    create_description_label(parent, "Dim and turn off the screen when nothing is touched or weighed. "
                                     "Touch the screen or put a cup on the scale to wake it.");
    create_setting_slider_row(parent, SliderSetting::SCREEN_DIM_TIMEOUT);
    create_setting_slider_row(parent, SliderSetting::SCREEN_OFF_TIMEOUT);
}
