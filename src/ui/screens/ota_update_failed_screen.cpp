#include "ota_update_failed_screen.h"
#include <Arduino.h>
#include "../../config/constants.h"
#include "../../config/build_info.h"
#include "../generated/screens.h"
#include "../ui_helpers.h"

void OtaUpdateFailedScreen::create() {
    // The page is generated from eez/ui.eez-project (chg028). EEZ builds top-level screens,
    // ours are child panels of the active screen: adopt the panel, drop the empty shell.
    // Only the page builder is used; the generated screen-list and init helpers
    // stay uncalled (they re-init the theme and use v8 names).
    create_screen_ota_update_failed();

    screen = objects.ota_failed_panel;
    lv_obj_set_parent(screen, lv_screen_active());
    lv_obj_delete(objects.ota_update_failed);
    objects.ota_update_failed = nullptr;

    details_label = objects.ota_failed_details;
    ok_button = objects.ota_failed_ok_button;

    visible = false;
    lv_obj_set_hidden(screen, true);
}

void OtaUpdateFailedScreen::show(const char* expected_build) {
    // Update details with build information
    char details_text[200];
    
    // Handle case where expected_build might be null or empty
    if (expected_build && strlen(expected_build) > 0) {
        // Check if expected_build looks like a version (contains dots) or build number (digits only)
        if (strchr(expected_build, '.') != nullptr) {
            snprintf(details_text, sizeof(details_text), 
                     "Expected: Version %s\nCurrent: Version %s\nBuild: #%d", 
                     expected_build, BUILD_FIRMWARE_VERSION, BUILD_NUMBER);
        } else {
            snprintf(details_text, sizeof(details_text), 
                     "Expected: Build #%s\nCurrent: Build #%d\nVersion: %s", 
                     expected_build, BUILD_NUMBER, BUILD_FIRMWARE_VERSION);
        }
    } else {
        snprintf(details_text, sizeof(details_text), 
                 "Update verification failed\nCurrent: Build #%d\nVersion: %s", 
                 BUILD_NUMBER, BUILD_FIRMWARE_VERSION);
    }
    
    set_label_text_if_changed(details_label, details_text);

    lv_obj_set_hidden(screen, false);
    visible = true;
}

void OtaUpdateFailedScreen::hide() {
    lv_obj_set_hidden(screen, true);
    visible = false;
}