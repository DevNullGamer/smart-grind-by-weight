#include "eez_demo.h"

#if DEBUG_EEZ_SCREEN_DEMO

// Screen demo for the EEZ Studio conversion (chg029 step 0C). Only the ...-eez-demo env builds this file's body.
//
// Safety rules (checked by tools/tests/test_eez_demo_guard.py and the Auditor):
//   - Display-only: UIManager::init() does not register any controller event, UIManager::update() returns at once,
//     menu_ui::bind_event() binds nothing. A touch can scroll and press visually, nothing more.
//   - This file only sets texts and states on the screens through their public display API and switch_to_state().
//     It never calls a grind, pulse, autotune, motor test, calibration, tare, update, WiFi, Bluetooth or NVS function.
//   - Menu page opens go through MenuNav, whose page-changed callback (MenuScreen::on_page_changed)
//     runs as on the grinder (statistics refresh with the LOADING STATISTICS overlay, scale reset, an unhandled
//     MENU_SCALE_OPEN that only logs, WiFi window check). They read or display only; nothing writes or drives hardware.
//   - The one hardware call is Grinder::lock_out() at start (belt and braces): it refuses starts while set, but
//     ota_handler.cpp, update_guard.cpp and task_manager.cpp can call unlock() after a failed update. The real
//     guarantee is that the demo has no start path.
//   - BLE, WiFi push and the web server still run in the demo image, so a BLE or WiFi update can replace it. Bench only.
//
// Input (no touch needed, nothing is drawn on the screen so photos stay clean):
//   BOOT button (GPIO0): short press = next, press longer than 0.7 s = back.
//   Serial: n next, p back, r show again, l list, <number> + Enter jump, h help.
//   -DDEBUG_EEZ_DEMO_AUTO_MS=<ms> advances by itself.
// Menu pages are "next" steps too: each press first scrolls the page one screen down, then moves on.

#include <Arduino.h>
#include <cstdio>
#include <esp_heap_caps.h>
#include "../hardware/hardware_manager.h"
#include "components/blocking_overlay.h"
#include "ui_manager.h"

#ifndef DEBUG_EEZ_DEMO_AUTO_MS
    #define DEBUG_EEZ_DEMO_AUTO_MS 0
#endif

class EezDemo {
public:
    struct Scenario {
        const char* name;
        void (*apply)(UIManager&);
        int menu_page;  // >= 0: a menu page, "next" scrolls it before moving on
    };

    static void start(UIManager* ui);

    // Helpers of the scenario table (public so that its captureless lambdas can call them)
    static void clean_slate(UIManager& ui);
    static void ready(UIManager& ui, int tab, GrindMode mode, bool with_dose_page);
    static void edit(UIManager& ui, GrindMode mode, float target, const char* grind_text);
    static void grind(UIManager& ui, UIState state, GrindMode mode, const char* name, float target, float weight,
                      int progress, const char* target_text);
    static void purge(UIManager& ui, const char* message, bool checked);
    static void ota(UIManager& ui, bool data_export, int percent, const char* status);
    static void overlay(UIManager& ui, const char* message, bool with_stop);
    static void calibration(UIManager& ui, CalibrationStep step);
    static void autotune_console(UIManager& ui, int lines);
    static void menu(UIManager& ui, int page);
    static void ready_rebuild_loop(UIManager& ui, int count);

private:
    static const Scenario* table(size_t* count);
    static void tick(lv_timer_t* timer);
    static void poll_button();
    static void poll_serial();
    static void next();
    static void back();
    static void go_to(size_t index);
    static void announce();
    static void list();
    static void help();

    static UIManager* ui_;
    static size_t index_;
    static int scroll_steps_;      // menu scroll steps taken on the current scenario
    static uint32_t started_ms_;
    static uint32_t last_change_ms_;
    static bool first_shown_;
    static bool button_down_;
    static bool long_fired_;
    static uint32_t button_edge_ms_;
    static uint32_t number_;
    static bool have_number_;
};

UIManager* EezDemo::ui_ = nullptr;
size_t EezDemo::index_ = 0;
int EezDemo::scroll_steps_ = 0;
uint32_t EezDemo::started_ms_ = 0;
uint32_t EezDemo::last_change_ms_ = 0;
bool EezDemo::first_shown_ = false;
bool EezDemo::button_down_ = false;
bool EezDemo::long_fired_ = false;
uint32_t EezDemo::button_edge_ms_ = 0;
uint32_t EezDemo::number_ = 0;
bool EezDemo::have_number_ = false;

namespace {

constexpr int kBootPin = 0;                  // BOOT button, active low, not used by anything else in the firmware
constexpr uint32_t kTickMs = 20;
constexpr uint32_t kFirstScenarioDelayMs = 1500;  // after init: lets the boot-time dialogs settle
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kLongPressMs = 700;

// Example lines of a pulse-tune run for the console view (display text only)
const char* const kAutoTuneLines[] = {
    "Starting pulse tune",
    "Taring scale...",
    "Pulse 1: 150 ms - no grounds",
    "Pulse 2: 120 ms - no grounds",
    "Pulse 3: 90 ms - grounds",
    "Pulse 4: 70 ms - no grounds",
    "Pulse 5: 80 ms - grounds",
    "Verifying 80 ms (1/3)",
    "Verifying 80 ms (2/3)",
    "Verifying 80 ms (3/3)",
    "Latency found: 80 ms",
};

}  // namespace

//------------------------------------------------------------------------------
// Scenario helpers
//------------------------------------------------------------------------------

// Everything a previous scenario may have left behind that a real flow would not show with the next one
void EezDemo::clean_slate(UIManager& ui) {
    BlockingOperationOverlay::getInstance().hide();
    if (auto* failed = ui.get_ota_data_export_controller()) {
        failed->set_failure_info(nullptr);
    }
    if (ui.ready_screen.has_dose_page()) {
        ui.ready_screen.rebuild(false);
    }
    ui.current_mode = GrindMode::WEIGHT;
    ui.current_tab = 0;
    ui.grinding_screen.set_mode(GrindMode::WEIGHT);
}

// tab < 0 selects the MENU page
void EezDemo::ready(UIManager& ui, int tab, GrindMode mode, bool with_dose_page) {
    clean_slate(ui);
    if (ui.ready_screen.has_dose_page() != with_dose_page) {
        ui.ready_screen.rebuild(with_dose_page);
    }
    ui.current_mode = mode;
    ui.current_tab = tab < 0 ? ui.menu_tab_index() : tab;
    ui.grinding_screen.set_mode(mode);
    ui.switch_to_state(UIState::READY);
}

void EezDemo::edit(UIManager& ui, GrindMode mode, float target, const char* grind_text) {
    clean_slate(ui);
    ui.current_mode = mode;
    ui.switch_to_state(UIState::EDIT);
    ui.edit_screen.update_profile_name("DOUBLE");
    ui.edit_screen.set_mode(mode);
    ui.edit_screen.update_target(target);
    ui.edit_screen.update_grind_size_text(grind_text);
}

// A real grind screen state; target_text (when not null) replaces the target line (error text, TARE)
void EezDemo::grind(UIManager& ui, UIState state, GrindMode mode, const char* name, float target, float weight,
                    int progress, const char* target_text) {
    clean_slate(ui);
    ui.current_mode = mode;
    ui.switch_to_state(state);
    ui.grinding_screen.set_mode(mode);
    ui.grinding_screen.update_profile_name(name);
    if (target_text) {
        ui.grinding_screen.update_target_weight_text(target_text);
    } else if (mode == GrindMode::TIME) {
        ui.grinding_screen.update_target_time(target);
    } else {
        ui.grinding_screen.update_target_weight(target);
    }
    ui.grinding_screen.update_current_weight(weight);
    ui.grinding_screen.update_progress(progress);
}

void EezDemo::purge(UIManager& ui, const char* message, bool checked) {
    clean_slate(ui);
    ui.switch_to_state(UIState::GRINDING);  // a purge confirm follows a running grind: START button visible
    ui.switch_to_state(UIState::PURGE_CONFIRM);
    ui.purge_confirm_screen.set_message(message);
    if (checked && ui.purge_confirm_screen.get_checkbox()) {
        lv_obj_add_state(ui.purge_confirm_screen.get_checkbox(), LV_STATE_CHECKED);
    }
}

void EezDemo::ota(UIManager& ui, bool data_export, int percent, const char* status) {
    clean_slate(ui);
    if (data_export) {
        ui.ota_screen.show_data_export_mode();
    } else {
        ui.ota_screen.show_ota_mode();
    }
    ui.switch_to_state(UIState::OTA_UPDATE);  // resets the arc to 0
    ui.ota_screen.update_progress(percent);
    ui.ota_screen.update_status(status);
}

// The overlay sits on top of READY. show_with_stop() with a null callback gives a STOP button that does nothing.
void EezDemo::overlay(UIManager& ui, const char* message, bool with_stop) {
    ready(ui, 1, GrindMode::WEIGHT, false);
    auto& blocking = BlockingOperationOverlay::getInstance();
    if (with_stop) {
        blocking.show_with_stop(message, nullptr);
    } else {
        blocking.show_with_stop("", nullptr);  // sets the wrapped 240 px label that show_and_execute() uses ...
        blocking.show(message);                // ... then show() removes the STOP button and sets the text
    }
}

void EezDemo::calibration(UIManager& ui, CalibrationStep step) {
    clean_slate(ui);
    ui.switch_to_state(UIState::CALIBRATION);
    ui.calibration_screen.set_step(step);
    switch (step) {
        case CAL_STEP_EMPTY:
            ui.calibration_screen.update_current_weight(-8421.0f);  // raw ADC value as the step shows it
            break;
        case CAL_STEP_WEIGHT:
            ui.calibration_screen.update_calibration_weight(20.0f);
            ui.calibration_screen.set_ok_button_enabled(true);
            break;
        case CAL_STEP_COMPLETE:
            ui.calibration_screen.update_current_weight(20.1f);
            break;
        case CAL_STEP_NOISE_CHECK:
            break;
    }
}

// lines < 0: the success screen, lines == 0 the empty console, lines > 0 that many log lines
void EezDemo::autotune_console(UIManager& ui, int lines) {
    clean_slate(ui);
    ui.switch_to_state(UIState::MENU);  // the real flow comes from the menu: START button hidden
    ui.switch_to_state(UIState::AUTOTUNING);
    ui.autotune_screen.show_console_screen();
    const int available = static_cast<int>(sizeof(kAutoTuneLines) / sizeof(kAutoTuneLines[0]));
    for (int i = 0; i < lines && i < available; i++) {
        ui.autotune_screen.append_console_message(kAutoTuneLines[i]);
    }
}

void EezDemo::menu(UIManager& ui, int page) {
    clean_slate(ui);
    ui.switch_to_state(UIState::MENU);
    ui.menu_screen.set_dose_profile_row_visible(false);
    ui.menu_screen.debug_open_page(page);
    // Pages whose values the menu controller refreshes every frame in the real firmware (reads only)
    auto* sensor = ui.get_hardware_manager() ? ui.get_hardware_manager()->get_weight_sensor() : nullptr;
    if (sensor && page == 1) {
        ui.menu_screen.update_info(sensor, millis(), ESP.getFreeHeap());
    } else if (sensor && page == 10) {
        ui.menu_screen.update_diagnostics(sensor);
    }
}

// Leak check for the generated READY profile page (chg029 batch 5): ReadyUIController::sync_pages() rebuilds the READY
// screen at run time, and every rebuild builds each profile page from the generated builder (a temporary screen that
// adopt_eez_panel deletes again). The loop alternates with and without the PROFILE page, ends where it started and logs
// the free heap before, after a warm-up rebuild and after `count` rebuilds. Display-only: no event, motor or NVS path.
void EezDemo::ready_rebuild_loop(UIManager& ui, int count) {
    ready(ui, 0, GrindMode::WEIGHT, false);
    const bool start_with_dose_page = ui.ready_screen.has_dose_page();
    auto log_heap = [](const char* stage) {
        Serial.printf("[HEAP] ready rebuild %s: internal free %u, largest block %u, PSRAM free %u, PSRAM largest block %u\n",
                      stage, static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                      static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
                      static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                      static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)));
    };
    auto rebuild_once = [&ui](bool with_dose_page) {
        ui.ready_screen.rebuild(with_dose_page);
        lv_obj_update_layout(ui.ready_screen.get_screen());  // the layout pass allocates like a real frame
    };

    log_heap("before");
    rebuild_once(!start_with_dose_page);  // warm-up: first use of the builder may allocate once (caches, screen list)
    rebuild_once(start_with_dose_page);
    log_heap("after warm-up");
    for (int i = 0; i < count; i++) {
        rebuild_once(i % 2 == 0);
    }
    rebuild_once(start_with_dose_page);
    log_heap("after loop");
    Serial.printf("[EEZ-DEMO] ready rebuild loop: %d rebuilds done (compare the three [HEAP] lines)\n", count);
}

//------------------------------------------------------------------------------
// Scenario table: the order is the order of the photo set. Add new screens at the end of their group.
//------------------------------------------------------------------------------

const EezDemo::Scenario* EezDemo::table(size_t* count) {
    static const Scenario kScenarios[] = {
        // READY and its profile pages
        {"Ready: SINGLE page (weight mode)", [](UIManager& u) { ready(u, 0, GrindMode::WEIGHT, false); }, -1},
        {"Ready: DOUBLE page (weight mode)", [](UIManager& u) { ready(u, 1, GrindMode::WEIGHT, false); }, -1},
        {"Ready: CUSTOM page (weight mode)", [](UIManager& u) { ready(u, 2, GrindMode::WEIGHT, false); }, -1},
        {"Ready: MENU page", [](UIManager& u) { ready(u, -1, GrindMode::WEIGHT, false); }, -1},
        {"Ready: DOUBLE page (time mode)", [](UIManager& u) { ready(u, 1, GrindMode::TIME, false); }, -1},
        {"Ready: SINGLE page (time mode)", [](UIManager& u) { ready(u, 0, GrindMode::TIME, false); }, -1},
        // Only the dose profile (PROFILE page) shows a grind size and rpm line (chg029 F1)
        {"Ready: PROFILE page (GaggiMate dose, with grind size and rpm)",
         [](UIManager& u) {
             ready(u, 3, GrindMode::WEIGHT, true);
             u.ready_screen.update_grind_size_text(USER_DOSE_PROFILE_INDEX, "Grind: 14.5 um\n600 rpm");
         }, -1},
        {"Ready: MENU page (with PROFILE page)", [](UIManager& u) { ready(u, -1, GrindMode::WEIGHT, true); }, -1},

        // Edit
        {"Edit: Profile Dose, weight mode with grind line",
         [](UIManager& u) {
             edit(u, GrindMode::WEIGHT, 18.0f, "Grind: 14.5 um\n600 rpm");
             u.edit_screen.update_profile_name("PROFILE");
         }, -1},
        {"Edit: weight mode without grind line", [](UIManager& u) { edit(u, GrindMode::WEIGHT, 21.5f, ""); }, -1},
        {"Edit: time mode", [](UIManager& u) { edit(u, GrindMode::TIME, 12.5f, ""); }, -1},

        // Grind screen (the layout saved on the grinder: arc by default)
        {"Grind: weight mode, 47 percent",
         [](UIManager& u) { grind(u, UIState::GRINDING, GrindMode::WEIGHT, "DOUBLE", 18.0f, 8.4f, 47, nullptr); }, -1},
        {"Grind: taring (TARE)",
         [](UIManager& u) {
             grind(u, UIState::GRINDING, GrindMode::WEIGHT, "DOUBLE", 18.0f, 0.0f, 0, nullptr);
             u.grinding_screen.update_tare_display();
         }, -1},
        {"Grind: time mode, 40 percent",
         [](UIManager& u) { grind(u, UIState::GRINDING, GrindMode::TIME, "SINGLE", 12.5f, 5.0f, 40, nullptr); }, -1},
        {"Grind: complete (weight mode)",
         [](UIManager& u) { grind(u, UIState::GRIND_COMPLETE, GrindMode::WEIGHT, "DOUBLE", 18.0f, 18.0f, 100, nullptr); },
         -1},
        {"Grind: complete (time mode, pulse button)",
         [](UIManager& u) { grind(u, UIState::GRIND_COMPLETE, GrindMode::TIME, "SINGLE", 12.5f, 9.2f, 100, nullptr); },
         -1},
        {"Grind: error (Err: stalled)",
         [](UIManager& u) {
             grind(u, UIState::GRIND_TIMEOUT, GrindMode::WEIGHT, "ERROR", 18.0f, 3.2f, 18, "Err: stalled");
         }, -1},
        {"Grind: error with a long text",
         [](UIManager& u) {
             grind(u, UIState::GRIND_TIMEOUT, GrindMode::WEIGHT, "ERROR", 18.0f, 0.0f, 0,
                   "Err: no flow, check that the hopper holds beans");
         }, -1},

        // Purge confirm
        {"Purge confirm: short message",
         [](UIManager& u) { purge(u, "Previous grind time unknown. Remove the purge grinds if desired.", false); }, -1},
        {"Purge confirm: long message",
         [](UIManager& u) {
             purge(u,
                   "Last grind >12h ago. Remove the purge grinds if desired. The purge grinds clear old beans from the "
                   "burrs; with fresh beans in the hopper and a cup under the spout they can stay in the cup. This "
                   "text is long on purpose to show how the message area scrolls.",
                   false);
         }, -1},
        {"Purge confirm: checkbox ticked",
         [](UIManager& u) { purge(u, "Last grind >2h ago. Remove the purge grinds if desired.", true); }, -1},

        // Confirm dialog (UIManager::show_confirmation with no callbacks: the buttons do nothing in the demo)
        {"Confirm: two buttons, warning (Factory reset)",
         [](UIManager& u) {
             clean_slate(u);
             u.show_confirmation("FACTORY RESET",
                                 "This will reset all settings to factory defaults:\n\n"
                                 "\xE2\x80\xA2 Profile weights\n"
                                 "\xE2\x80\xA2 Calibration data\n"
                                 "\xE2\x80\xA2 Grind history\n"
                                 "\xE2\x80\xA2 Lifetime statistics\n\n"
                                 "This action cannot be undone.",
                                 "RESET", lv_color_hex(THEME_COLOR_ERROR), nullptr, "CANCEL", nullptr);
         }, -1},
        {"Confirm: two buttons, accent (Auto-Tune setup)",
         [](UIManager& u) {
             clean_slate(u);
             u.show_confirmation("Auto-Tune Setup",
                                 "Before starting:\n\n- Beans loaded\n- Cup on scale\n\nProcess takes ~1 min.", "START",
                                 lv_color_hex(THEME_COLOR_ACCENT), nullptr, "CANCEL", nullptr);
         }, -1},
        {"Confirm: two buttons with own captions (Select board)",
         [](UIManager& u) {
             clean_slate(u);
             u.show_confirmation("SELECT BOARD",
                                 "The board revision was not recognised.\n\nV1: standard board\nV2: board marked "
                                 "v1.1\n\nThe grinder output stays off until you choose.",
                                 "V1", lv_color_hex(THEME_COLOR_WARNING), nullptr, "V2", nullptr);
         }, -1},
        {"Confirm: single button, warning (Motor disabled)",
         [](UIManager& u) {
             clean_slate(u);
             u.show_motor_disabled_notice();
         }, -1},
        {"Confirm: single button, error (Can't start: motor fault)",
         [](UIManager& u) {
             clean_slate(u);
             u.show_start_blocked_notice(GrindStartBlock::MOTOR_FAULT);
         }, -1},
        {"Confirm: single button, calibration notice",
         [](UIManager& u) {
             clean_slate(u);
             u.show_calibration_failed_notice(CalibrationResult::SIGNAL_TOO_SMALL);
         }, -1},
        {"Confirm: single button, success title",
         [](UIManager& u) {
             clean_slate(u);
             u.show_confirmation("DONE", "Settings saved.", "OK", lv_color_hex(THEME_COLOR_SUCCESS), nullptr, nullptr,
                                 nullptr);
         }, -1},
        {"Confirm: long scrolling message",
         [](UIManager& u) {
             clean_slate(u);
             u.show_confirmation("PURGE LOGS",
                                 "This will remove all saved grind log files from flash.\n"
                                 "Lifetime statistics will be preserved.\n\n"
                                 "Line 1 of extra text so that the message needs scrolling.\n"
                                 "Line 2 of extra text so that the message needs scrolling.\n"
                                 "Line 3 of extra text so that the message needs scrolling.\n"
                                 "Line 4 of extra text so that the message needs scrolling.\n"
                                 "Line 5 of extra text so that the message needs scrolling.\n"
                                 "Line 6 of extra text so that the message needs scrolling.\n\n"
                                 "This action cannot be undone.",
                                 "PURGE LOGS", lv_color_hex(THEME_COLOR_ERROR), nullptr, "CANCEL", nullptr);
         }, -1},

        // OTA progress screen
        {"OTA progress: 0 percent", [](UIManager& u) { ota(u, false, 0, "Receiving update...."); }, -1},
        {"OTA progress: 47 percent", [](UIManager& u) { ota(u, false, 47, "Receiving update...."); }, -1},
        {"OTA progress: 100 percent", [](UIManager& u) { ota(u, false, 100, "Update received"); }, -1},
        {"OTA progress: Exporting Data, 63 percent", [](UIManager& u) { ota(u, true, 63, "Sending data...."); }, -1},

        // Blocking overlay (over READY)
        {"Overlay: plain message (TARING)", [](UIManager& u) { overlay(u, "TARING", false); }, -1},
        {"Overlay: two-line message", [](UIManager& u) { overlay(u, "Board saved.\nRestarting...", false); }, -1},
        {"Overlay: with STOP button", [](UIManager& u) { overlay(u, "MOTOR RUNNING\n2.4 s", true); }, -1},

        // Calibration
        {"Calibration: step 1, remove all weight", [](UIManager& u) { calibration(u, CAL_STEP_EMPTY); }, -1},
        {"Calibration: step 2, place known weight", [](UIManager& u) { calibration(u, CAL_STEP_WEIGHT); }, -1},
        {"Calibration: step 3, noise check (checking)", [](UIManager& u) { calibration(u, CAL_STEP_NOISE_CHECK); }, -1},
        {"Calibration: step 3, noise check (OK)",
         [](UIManager& u) {
             calibration(u, CAL_STEP_NOISE_CHECK);
             u.calibration_screen.update_noise_status("Status: OK", lv_color_hex(THEME_COLOR_SUCCESS));
             u.calibration_screen.update_noise_metric(0.0123f);
             u.calibration_screen.set_ok_button_enabled(true);
         }, -1},
        {"Calibration: step 3, noise check (too noisy)",
         [](UIManager& u) {
             calibration(u, CAL_STEP_NOISE_CHECK);
             u.calibration_screen.update_noise_status("Status: Too noisy", lv_color_hex(THEME_COLOR_ERROR));
             u.calibration_screen.update_noise_metric(0.4821f);
         }, -1},
        {"Calibration: step 4, complete", [](UIManager& u) { calibration(u, CAL_STEP_COMPLETE); }, -1},

        // Auto-Tune
        {"Auto-Tune: console, empty", [](UIManager& u) { autotune_console(u, 0); }, -1},
        {"Auto-Tune: console, several lines", [](UIManager& u) { autotune_console(u, 7); }, -1},
        {"Auto-Tune: console, full",
         [](UIManager& u) { autotune_console(u, 99); }, -1},
        {"Auto-Tune: success",
         [](UIManager& u) {
             autotune_console(u, 0);
             u.autotune_screen.show_success_screen(80.0f, 150.0f);
         }, -1},
        {"Auto-Tune: failure, short message",
         [](UIManager& u) {
             autotune_console(u, 0);
             u.autotune_screen.show_failure_screen("No grounds seen");
         }, -1},
        {"Auto-Tune: failure, long message",
         [](UIManager& u) {
             autotune_console(u, 0);
             u.autotune_screen.show_failure_screen(
                 "The scale reading stayed flat during every pulse and the last verification run was aborted");
         }, -1},

        // Update failed (build number, version, nothing)
        {"Update failed: expected build 123",
         [](UIManager& u) {
             clean_slate(u);
             u.get_ota_data_export_controller()->set_failure_info("123");
             u.switch_to_state(UIState::OTA_UPDATE_FAILED);
         }, -1},
        {"Update failed: expected version 1.5.0",
         [](UIManager& u) {
             clean_slate(u);
             u.get_ota_data_export_controller()->set_failure_info("1.5.0");
             u.switch_to_state(UIState::OTA_UPDATE_FAILED);
         }, -1},
        {"Update failed: no expected build",
         [](UIManager& u) {
             clean_slate(u);
             u.get_ota_data_export_controller()->set_failure_info("");
             u.switch_to_state(UIState::OTA_UPDATE_FAILED);
         }, -1},

        // Menu: every page; "next" scrolls a page before moving on
        {"Menu: main list", [](UIManager& u) { menu(u, 0); }, 0},
        {"Menu: Info", [](UIManager& u) { menu(u, 1); }, 1},
        {"Menu: Bluetooth", [](UIManager& u) { menu(u, 2); }, 2},
        // The Remove button is the last row, below the fold: this scenario starts scrolled to the end (chg029 F6)
        {"Menu: Bluetooth with GaggiMate profile row (scrolled to the button)",
         [](UIManager& u) {
             menu(u, 2);
             u.menu_screen.set_dose_profile_row_visible(true);
             for (int i = 0; i < 10 && u.menu_screen.debug_scroll_step(1); i++) {
             }
         }, 2},
        {"Menu: WiFi (not set up)", [](UIManager& u) { menu(u, 3); }, 3},
        {"Menu: Display", [](UIManager& u) { menu(u, 4); }, 4},
        {"Menu: Grind Settings", [](UIManager& u) { menu(u, 5); }, 5},
        {"Menu: Hardware board", [](UIManager& u) { menu(u, 6); }, 6},
        {"Menu: Scale", [](UIManager& u) { menu(u, 7); }, 7},
        {"Menu: Logs & Data", [](UIManager& u) { menu(u, 8); }, 8},
        {"Menu: Lifetime Stats", [](UIManager& u) { menu(u, 9); }, 9},
        {"Menu: Diagnostics", [](UIManager& u) { menu(u, 10); }, 10},

        // Bluetooth page states (made-up display states through MenuScreen::debug_show_ble_variant)
        {"Menu: Bluetooth on, advertising", [](UIManager& u) { menu(u, 2); u.menu_screen.debug_show_ble_variant(0); }, 2},
        {"Menu: Bluetooth on, connected", [](UIManager& u) { menu(u, 2); u.menu_screen.debug_show_ble_variant(1); }, 2},
        {"Menu: Bluetooth GaggiMate link listening", [](UIManager& u) { menu(u, 2); u.menu_screen.debug_show_ble_variant(2); }, 2},
        {"Menu: Bluetooth GaggiMate link linked", [](UIManager& u) { menu(u, 2); u.menu_screen.debug_show_ble_variant(3); }, 2},
        {"Menu: Bluetooth off", [](UIManager& u) { menu(u, 2); u.menu_screen.debug_show_ble_variant(4); }, 2},

        // WiFi page states (made-up display states through MenuScreen::debug_show_wifi_variant)
        {"Menu: WiFi state: not set up, Bluetooth off", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(0); }, 3},
        {"Menu: WiFi state: not set up", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(1); }, 3},
        {"Menu: WiFi state: connecting", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(2); }, 3},
        {"Menu: WiFi state: connected", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(3); }, 3},
        {"Menu: WiFi state: connected, Receive and Web on", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(4); }, 3},
        {"Menu: WiFi state: waiting to retry", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(5); }, 3},
        {"Menu: WiFi state: update available", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(6); }, 3},
        {"Menu: WiFi state: check failed", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(7); }, 3},
        {"Menu: WiFi state: checking, tap refused", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(8); }, 3},
        {"Menu: WiFi state: install failed", [](UIManager& u) { menu(u, 3); u.menu_screen.debug_show_wifi_variant(9); }, 3},

        // Arc family stress states (chg029 Batch 2): long and wide texts through the converted arc and overlay layouts
        {"OTA progress: long status text", [](UIManager& u) { ota(u, false, 12, "Receiving update, keep the grinder powered and do not touch the screen"); }, -1},
        {"Overlay: long message wraps (CALIBRATING)", [](UIManager& u) { overlay(u, "CALIBRATING THE SCALE, PLEASE DO NOT TOUCH THE GRINDER", false); }, -1},
        {"Overlay: long message with STOP button", [](UIManager& u) { overlay(u, "MOTOR RUNNING, STOP THE TEST WITH THE BUTTON BELOW\n2.4 s", true); }, -1},
        {"Grind: long profile name and target text",
         [](UIManager& u) {
             grind(u, UIState::GRINDING, GrindMode::WEIGHT, "A LONG PROFILE NAME", 18.0f, 8.4f, 47,
                   "Target: 18.0g with a long note that wraps");
         }, -1},
        {"Grind: three-digit weight, 87 percent",
         [](UIManager& u) { grind(u, UIState::GRINDING, GrindMode::WEIGHT, "CUSTOM", 120.0f, 104.5f, 87, nullptr); }, -1},

        // Scale page weight texts (chg029-M6): the live weight in the 56 pt label, widest cases
        {"Menu: Scale, 123.4 g", [](UIManager& u) { menu(u, 7); u.menu_screen.update_scale_weight(123.4f); }, 7},
        {"Menu: Scale, negative weight", [](UIManager& u) { menu(u, 7); u.menu_screen.update_scale_weight(-1234.5f); }, 7},

        // Edit and Calibration stress states (chg029 Batch 3): long name with the grind line, widest 56 pt texts
        {"Edit: long profile name with grind line",
         [](UIManager& u) {
             edit(u, GrindMode::WEIGHT, 18.0f, "Grind: 14.5 um\n600 rpm");
             u.edit_screen.update_profile_name("A VERY LONG PROFILE NAME");
         }, -1},
        {"Edit: three-digit weight",
         [](UIManager& u) {
             edit(u, GrindMode::WEIGHT, 120.5f, "");
             u.edit_screen.update_profile_name("CUSTOM");
         }, -1},
        {"Calibration: step 1, wide raw value",
         [](UIManager& u) {
             calibration(u, CAL_STEP_EMPTY);
             u.calibration_screen.update_current_weight(-1234567.0f);
         }, -1},
        {"Calibration: step 2, three-digit weight",
         [](UIManager& u) {
             calibration(u, CAL_STEP_WEIGHT);
             u.calibration_screen.update_calibration_weight(150.5f);
         }, -1},

        // Auto-Tune stress states (chg029 Batch 4): a console longer than its box (the last line must stay in view),
        // a three-digit result, the longest failure text
        {"Auto-Tune: console, scrolled to the last line",
         [](UIManager& u) {
             autotune_console(u, 99);
             for (int i = 1; i <= 8; i++) {
                 char line[48];
                 snprintf(line, sizeof(line), "Extra verify run %d: 80 ms", i);
                 u.autotune_screen.append_console_message(line);
             }
         }, -1},
        {"Auto-Tune: success, three-digit latency",
         [](UIManager& u) {
             autotune_console(u, 0);
             u.autotune_screen.show_success_screen(125.0f, 250.0f);
         }, -1},
        {"Auto-Tune: failure, longest message",
         [](UIManager& u) {
             autotune_console(u, 0);
             u.autotune_screen.show_failure_screen(
                 "The scale reading stayed flat during every pulse, the verification run was aborted twice and "
                 "the motor never produced a measurable grounds weight");
         }, -1},

        // Ready profile page (chg029 batch 5): grind line shown on a page that normally has none, the PROFILE page
        // without its line, widest texts, and the rebuild leak check (watch the three [HEAP] lines on serial)
        {"Ready: SINGLE page with a grind line",
         [](UIManager& u) {
             ready(u, 0, GrindMode::WEIGHT, false);
             u.ready_screen.update_grind_size_text(0, "Grind: 14.5 um\n600 rpm");
         }, -1},
        {"Ready: PROFILE page without a grind line",
         [](UIManager& u) {
             ready(u, 3, GrindMode::WEIGHT, true);
             u.ready_screen.update_grind_size_text(USER_DOSE_PROFILE_INDEX, "");
         }, -1},
        {"Ready: PROFILE page, grind line shown then hidden again",
         [](UIManager& u) {
             ready(u, 3, GrindMode::WEIGHT, true);
             u.ready_screen.update_grind_size_text(USER_DOSE_PROFILE_INDEX, "Grind: 14.5 um\n600 rpm");
             u.ready_screen.update_grind_size_text(USER_DOSE_PROFILE_INDEX, nullptr);
         }, -1},
        {"Ready: CUSTOM page, three-digit weight",
         [](UIManager& u) {
             ready(u, 2, GrindMode::WEIGHT, false);
             const float values[USER_PROFILE_COUNT] = {18.0f, 36.0f, 120.5f, 18.0f};
             u.ready_screen.update_profile_values(values, GrindMode::WEIGHT);
         }, -1},
        {"Ready: rebuild loop x50 (heap check on serial)", [](UIManager& u) { ready_rebuild_loop(u, 50); }, -1},
    };
    *count = sizeof(kScenarios) / sizeof(kScenarios[0]);
    return kScenarios;
}

//------------------------------------------------------------------------------
// Stepping
//------------------------------------------------------------------------------

void EezDemo::announce() {
    size_t count = 0;
    const Scenario* scenarios = table(&count);
    if (scroll_steps_ > 0) {
        Serial.printf("[EEZ-DEMO] %u/%u %s (scrolled %d)\n", static_cast<unsigned>(index_ + 1), static_cast<unsigned>(count),
                      scenarios[index_].name, scroll_steps_);
    } else {
        Serial.printf("[EEZ-DEMO] %u/%u %s\n", static_cast<unsigned>(index_ + 1), static_cast<unsigned>(count),
                      scenarios[index_].name);
    }
    last_change_ms_ = millis();
}

void EezDemo::go_to(size_t index) {
    size_t count = 0;
    const Scenario* scenarios = table(&count);
    if (index >= count) {
        Serial.printf("[EEZ-DEMO] no scenario %u (1..%u)\n", static_cast<unsigned>(index + 1), static_cast<unsigned>(count));
        return;
    }
    index_ = index;
    scroll_steps_ = 0;
    scenarios[index_].apply(*ui_);
    announce();
}

void EezDemo::next() {
    size_t count = 0;
    const Scenario* scenarios = table(&count);
    if (scenarios[index_].menu_page >= 0 && ui_->menu_screen.debug_scroll_step(1)) {
        scroll_steps_++;
        announce();
        return;
    }
    go_to((index_ + 1) % count);
}

void EezDemo::back() {
    size_t count = 0;
    const Scenario* scenarios = table(&count);
    if (scenarios[index_].menu_page >= 0 && scroll_steps_ > 0 && ui_->menu_screen.debug_scroll_step(-1)) {
        scroll_steps_--;
        announce();
        return;
    }
    go_to((index_ + count - 1) % count);
}

void EezDemo::list() {
    size_t count = 0;
    const Scenario* scenarios = table(&count);
    for (size_t i = 0; i < count; i++) {
        Serial.printf("[EEZ-DEMO] %u/%u %s%s\n", static_cast<unsigned>(i + 1), static_cast<unsigned>(count), scenarios[i].name,
                      scenarios[i].menu_page >= 0 ? " (scrolls)" : "");
    }
}

void EezDemo::help() {
    Serial.println("[EEZ-DEMO] BOOT short = next, BOOT long = back; serial: n next, p back, r again, l list, <number> Enter jump");
}

void EezDemo::poll_button() {
    const uint32_t now = millis();
    const bool down = digitalRead(kBootPin) == LOW;
    if (down != button_down_ && now - button_edge_ms_ >= kDebounceMs) {
        button_edge_ms_ = now;
        button_down_ = down;
        if (down) {
            long_fired_ = false;
        } else if (!long_fired_) {
            next();  // short press: released before the long-press time
        }
    }
    if (button_down_ && !long_fired_ && now - button_edge_ms_ >= kLongPressMs) {
        long_fired_ = true;
        back();
    }
}

void EezDemo::poll_serial() {
    while (Serial.available() > 0) {
        const int c = Serial.read();
        if (c >= '0' && c <= '9') {
            if (number_ < 100000) number_ = number_ * 10 + static_cast<uint32_t>(c - '0');
            have_number_ = true;
            continue;
        }
        if (c == '\r' || c == '\n') {
            if (have_number_ && number_ >= 1) go_to(number_ - 1);
            have_number_ = false;
            number_ = 0;
            continue;
        }
        have_number_ = false;
        number_ = 0;
        switch (c) {
            case 'n': next(); break;
            case 'p': back(); break;
            case 'r': go_to(index_); break;
            case 'l': list(); break;
            case 'h':
            case '?': help(); break;
            default: break;
        }
    }
}

void EezDemo::tick(lv_timer_t*) {
    const uint32_t now = millis();
    if (!first_shown_) {
        if (now - started_ms_ < kFirstScenarioDelayMs) return;
        first_shown_ = true;
        help();
        go_to(0);
        return;
    }
    poll_button();
    poll_serial();
#if DEBUG_EEZ_DEMO_AUTO_MS > 0
    if (now - last_change_ms_ >= static_cast<uint32_t>(DEBUG_EEZ_DEMO_AUTO_MS)) {
        next();
    }
#endif
}

void EezDemo::start(UIManager* ui) {
    if (!ui) return;
    ui_ = ui;
    started_ms_ = millis();

    // Belt and braces: while locked out the grinder refuses starts. unlock() can still run after a failed update
    // (see the header), so the demo's real guarantee is that it has no start path
    if (auto* hardware = ui->get_hardware_manager()) {
        if (auto* grinder = hardware->get_grinder()) {
            grinder->lock_out();
        }
    }

    pinMode(kBootPin, INPUT_PULLUP);
    lv_timer_create(tick, kTickMs, nullptr);
    Serial.printf("[EEZ-DEMO] screen demo started, motor locked out, display-only\n");
}

void eez_demo_start(UIManager* ui) {
    EezDemo::start(ui);
}

#endif  // DEBUG_EEZ_SCREEN_DEMO
