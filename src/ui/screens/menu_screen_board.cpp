// MenuScreen: Hardware board page (the layout is the project page menu_board; this file keeps the live status).
#include "menu_screen.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../../hardware/board_detect.h"
#include "../event_bridge_lvgl.h"
#include "menu_widgets.h"


using namespace menu_ui;

void MenuScreen::update_board_page() {
    if (board_status_label) {
        char text[32];
        snprintf(text, sizeof(text), "%s (%s)", board().name(), board().source_name());
        lv_label_set_text(board_status_label, text);
    }
}
