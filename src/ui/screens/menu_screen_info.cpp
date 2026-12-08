// MenuScreen: Info page (the layout is the project page menu_info; this file keeps the live values).
#include "menu_screen.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../generated/screens.h"
#include "menu_widgets.h"


using namespace menu_ui;

// Slots of the page. Firmware and Build are fixed at compile time, so they are written once here.
void MenuScreen::bind_info_widgets() {
    instant_label = objects.menu_info_instant_value;
    samples_label = objects.menu_info_samples_value;
    raw_label = objects.menu_info_raw_value;
    uptime_label = objects.menu_info_uptime_value;
    memory_label = objects.menu_info_ram_value;

    char build_info[64];
    snprintf(build_info, sizeof(build_info), "#%d", BUILD_NUMBER);
    lv_label_set_text(objects.menu_info_firmware_value, "v" BUILD_FIRMWARE_VERSION);
    lv_label_set_text(objects.menu_info_build_value, build_info);
}

void MenuScreen::update_info(const WeightSensor* weight_sensor, unsigned long uptime_ms, size_t free_heap) {
    if (!visible) return;

    set_label_text_float(instant_label, weight_sensor->get_instant_weight(), "g");
    set_label_text_int(samples_label, weight_sensor->get_sample_count());
    set_label_text_int(raw_label, weight_sensor->get_raw_adc_instant());

    // Update uptime - use compact format to avoid horizontal scrolling
    unsigned long seconds = uptime_ms / 1000;
    unsigned long hours = seconds / 3600;
    unsigned long minutes = (seconds % 3600) / 60;
    seconds = seconds % 60;

    char uptime_text[48];
    snprintf(uptime_text, sizeof(uptime_text), "%02lu:%02lu:%02lu", hours, minutes, seconds);
    set_label_text_if_changed(uptime_label, uptime_text);

    set_label_text_int(memory_label, free_heap / 1024, "kB");
}
