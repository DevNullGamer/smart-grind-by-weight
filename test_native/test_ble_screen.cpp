#include <unity.h>
#include <stdint.h>
#include "bluetooth/ble_screen.h"
#include "bluetooth/jgbw_decide.h"
#include "bluetooth/jgbw_messages.h"

// Host tests of the screen classification, the phase and start-block mapping and the periodInfo fields
// (src/bluetooth/ble_screen.*), carried over from the retired GLink hand-over tests (tag keep/glink-chg026) and run against
// the jaapp-gbw write table.

// ---- screen classification (7.1) ----
static BleScreen classify(UIState state, bool overlay = false, bool busy = false, bool update = false, bool lead_in = false) {
    BleStateInputs in;
    in.ui_state = state;
    in.overlay_active = overlay;
    in.busy = busy;
    in.update_active = update;
    in.lead_in_active = lead_in;
    return ble_classify_screen(in);
}

static void test_classify_screen() {
    TEST_ASSERT_EQUAL(BleScreen::READY, classify(UIState::READY));
    TEST_ASSERT_EQUAL(BleScreen::OTHER, classify(UIState::READY, true));          // a dialog or overlay
    TEST_ASSERT_EQUAL(BleScreen::OTHER, classify(UIState::READY, false, true));   // grinder busy
    TEST_ASSERT_EQUAL(BleScreen::MENU, classify(UIState::MENU));
    TEST_ASSERT_EQUAL(BleScreen::OTHER, classify(UIState::MENU, true));
    TEST_ASSERT_EQUAL(BleScreen::OTHER, classify(UIState::MENU, false, true));    // motor test
    TEST_ASSERT_EQUAL(BleScreen::EDIT, classify(UIState::EDIT));
    TEST_ASSERT_EQUAL(BleScreen::EDIT, classify(UIState::EDIT, true));
    TEST_ASSERT_EQUAL(BleScreen::GRINDING, classify(UIState::GRINDING, false, true));
    TEST_ASSERT_EQUAL(BleScreen::GRINDING, classify(UIState::GRINDING, true, true));
    TEST_ASSERT_EQUAL(BleScreen::GRINDING, classify(UIState::PURGE_CONFIRM));
    TEST_ASSERT_EQUAL(BleScreen::DONE, classify(UIState::GRIND_COMPLETE));
    TEST_ASSERT_EQUAL(BleScreen::DONE, classify(UIState::GRIND_TIMEOUT));
    TEST_ASSERT_EQUAL(BleScreen::OTHER, classify(UIState::CALIBRATION));
    TEST_ASSERT_EQUAL(BleScreen::OTHER, classify(UIState::CONFIRM));
    TEST_ASSERT_EQUAL(BleScreen::OTHER, classify(UIState::AUTOTUNING));
    TEST_ASSERT_EQUAL(BleScreen::OTHER, classify(UIState::OTA_UPDATE_FAILED));
}

static void test_classify_screen_update_and_lead_in_come_first() {
    TEST_ASSERT_EQUAL(BleScreen::UPDATING, classify(UIState::READY, false, false, true));
    TEST_ASSERT_EQUAL(BleScreen::UPDATING, classify(UIState::GRINDING, false, true, true));
    TEST_ASSERT_EQUAL(BleScreen::UPDATING, classify(UIState::OTA_UPDATE));
    TEST_ASSERT_EQUAL(BleScreen::LEAD_IN, classify(UIState::READY, true, false, false, true));
    TEST_ASSERT_EQUAL(BleScreen::LEAD_IN, classify(UIState::READY, true, false, true, true));  // row order of 7.1
}

static void test_screen_feeds_the_write_table() {
    BleFailure f;
    TEST_ASSERT_TRUE(jgbw_state_check(classify(UIState::READY), JgbwOpClass::SET, 1, f));
    TEST_ASSERT_TRUE(jgbw_state_check(classify(UIState::MENU), JgbwOpClass::SET, 1, f));
    TEST_ASSERT_FALSE(jgbw_state_check(classify(UIState::EDIT), JgbwOpClass::SET, 1, f));
    TEST_ASSERT_EQUAL(BleError::EDIT_IN_PROGRESS, f.code);
    TEST_ASSERT_FALSE(jgbw_state_check(classify(UIState::GRINDING, false, true), JgbwOpClass::SET, 1, f));
    TEST_ASSERT_EQUAL(BleError::NOT_READY, f.code);  // a set while GRINDING is NOT_READY (docs 7.1)
    TEST_ASSERT_FALSE(jgbw_state_check(classify(UIState::READY, false, false, true), JgbwOpClass::SET, 1, f));
    TEST_ASSERT_EQUAL(BleError::UPDATING, f.code);
    TEST_ASSERT_FALSE(jgbw_state_check(classify(UIState::READY, true, false, false, true), JgbwOpClass::SET, 1, f));
    TEST_ASSERT_EQUAL(BleError::COMMAND_IN_FLIGHT, f.code);
}

// ---- phase, start block, periodInfo ----
static void test_phase_mapping() {
    TEST_ASSERT_EQUAL(BlePhase::NONE, ble_phase_from_grind(0));   // IDLE
    TEST_ASSERT_EQUAL(BlePhase::INITIALIZING, ble_phase_from_grind(1));
    TEST_ASSERT_EQUAL(BlePhase::PREDICTIVE, ble_phase_from_grind(5));
    TEST_ASSERT_EQUAL(BlePhase::TIME_GRINDING, ble_phase_from_grind(10));
    TEST_ASSERT_EQUAL(BlePhase::TIME_ADDITIONAL_PULSE, ble_phase_from_grind(11));
    TEST_ASSERT_EQUAL(BlePhase::NONE, ble_phase_from_grind(12));  // COMPLETED
    TEST_ASSERT_EQUAL(BlePhase::NONE, ble_phase_from_grind(13));  // TIMEOUT
    TEST_ASSERT_EQUAL(BlePhase::PRIME, ble_phase_from_grind(14));
    TEST_ASSERT_EQUAL(BlePhase::PRIME_SETTLING, ble_phase_from_grind(15));
    TEST_ASSERT_EQUAL(BlePhase::PURGE_CONFIRM, ble_phase_from_grind(16));
    TEST_ASSERT_EQUAL(BlePhase::NONE, ble_phase_from_grind(17));
    TEST_ASSERT_EQUAL(BlePhase::NONE, ble_phase_from_grind(-1));
}

static void test_start_block_mapping() {
    TEST_ASSERT_EQUAL(BleStartBlock::NONE, ble_start_block_from_grind(GrindStartBlock::NONE));
    TEST_ASSERT_EQUAL(BleStartBlock::MOTOR_DISABLED, ble_start_block_from_grind(GrindStartBlock::MOTOR_DISABLED));
    TEST_ASSERT_EQUAL(BleStartBlock::UPDATE_LOCK, ble_start_block_from_grind(GrindStartBlock::UPDATE_IN_PROGRESS));
    TEST_ASSERT_EQUAL(BleStartBlock::LOAD_CELL_NOT_CONNECTED,
                      ble_start_block_from_grind(GrindStartBlock::LOAD_CELL_NOT_CONNECTED));
    TEST_ASSERT_EQUAL(BleStartBlock::LOAD_CELL_NO_DATA, ble_start_block_from_grind(GrindStartBlock::LOAD_CELL_NO_DATA));
    TEST_ASSERT_EQUAL(BleStartBlock::LOAD_CELL_RATE_INVALID,
                      ble_start_block_from_grind(GrindStartBlock::LOAD_CELL_RATE_INVALID));
    TEST_ASSERT_EQUAL(BleStartBlock::MOTOR_FAULT, ble_start_block_from_grind(GrindStartBlock::MOTOR_FAULT));
}

// The protocol has no motor fault code: a latched deadman fault is refused as NOT_READY, on a start and in periodInfo
static void test_motor_fault_start_block_is_not_ready() {
    const char* message = nullptr;
    TEST_ASSERT_EQUAL(BleError::NOT_READY, jgbw_start_block_error(BleStartBlock::MOTOR_FAULT, &message));
    TEST_ASSERT_EQUAL_STRING(jgbw_msg::MOTOR_FAULT, message);
    TEST_ASSERT_EQUAL(BleError::NOT_READY, ble_blocked(BleDevState::WARNING, BleStartBlock::MOTOR_FAULT));
    TEST_ASSERT_EQUAL(BleDevState::WARNING, ble_dev_state(BleScreen::READY, BleStartBlock::MOTOR_FAULT));
    BleFailure f;
    TEST_ASSERT_FALSE(jgbw_decide_start(BleScreen::READY, BleStartBlock::MOTOR_FAULT, f));
    TEST_ASSERT_EQUAL(BleError::NOT_READY, f.code);
}

static void test_period_idle_warning_and_grinding() {
    BlePeriodInputs in;
    in.screen = BleScreen::READY;
    in.weight_valid = true;
    in.weight_g = 7.34f;
    in.select_profile = 2;
    in.result_seq = 4;
    in.profile_rev = 9;
    BlePeriodInfo p = ble_build_period(in);
    TEST_ASSERT_EQUAL(BleDevState::IDLE, p.dev_state);
    TEST_ASSERT_TRUE(p.weight_valid);
    TEST_ASSERT_EQUAL_INT32(73, p.weight_tenths);
    TEST_ASSERT_EQUAL_UINT8(2, p.select_profile);
    TEST_ASSERT_EQUAL(BleError::NONE, p.blocked);
    TEST_ASSERT_FALSE(p.has_target);
    TEST_ASSERT_EQUAL(BlePhase::NONE, p.phase);
    TEST_ASSERT_EQUAL_UINT32(4, p.result_seq);
    TEST_ASSERT_EQUAL_UINT32(9, p.profile_rev);

    in.block = BleStartBlock::LOAD_CELL_NO_DATA;
    p = ble_build_period(in);
    TEST_ASSERT_EQUAL(BleDevState::WARNING, p.dev_state);
    TEST_ASSERT_EQUAL(BleError::LOAD_CELL_NO_DATA, p.blocked);

    in.screen = BleScreen::GRINDING;
    in.grind_phase_id = 5;
    in.target = 18.04f;
    p = ble_build_period(in);
    TEST_ASSERT_EQUAL(BleDevState::GRINDING, p.dev_state);
    TEST_ASSERT_EQUAL(BlePhase::PREDICTIVE, p.phase);
    TEST_ASSERT_TRUE(p.has_target);
    TEST_ASSERT_EQUAL_INT32(180, p.target_tenths);
    TEST_ASSERT_EQUAL(BleMode::WEIGHT, p.mode);
    TEST_ASSERT_EQUAL(BleError::NOT_READY, p.blocked);

    in.time_mode = true;
    in.target = 4.5f;
    p = ble_build_period(in);
    TEST_ASSERT_EQUAL(BleMode::TIME, p.mode);
    TEST_ASSERT_EQUAL_INT32(45, p.target_tenths);
}

static void test_period_weight_validity_and_rounding() {
    BlePeriodInputs in;
    in.screen = BleScreen::READY;
    in.weight_valid = false;
    in.weight_g = 5.0f;
    TEST_ASSERT_FALSE(ble_build_period(in).weight_valid);  // invalid reading: null
    in.weight_valid = true;
    in.weight_g = -0.05f;
    TEST_ASSERT_EQUAL_INT32(-1, ble_build_period(in).weight_tenths);  // half away from zero
    in.weight_g = 0.0f / 0.0f;
    TEST_ASSERT_FALSE(ble_build_period(in).weight_valid);  // NaN
    TEST_ASSERT_EQUAL_INT32(180, ble_tenths_from_float(18.0f));
    TEST_ASSERT_EQUAL_INT32(183, ble_tenths_from_float(18.3f));
}

static void test_period_states_without_grinding_have_no_phase_or_target() {
    const BleScreen screens[] = {BleScreen::MENU, BleScreen::EDIT, BleScreen::DONE, BleScreen::OTHER,
                                 BleScreen::UPDATING, BleScreen::LEAD_IN};
    for (BleScreen screen : screens) {
        BlePeriodInputs in;
        in.screen = screen;
        in.grind_phase_id = 5;
        const BlePeriodInfo p = ble_build_period(in);
        TEST_ASSERT_EQUAL(BlePhase::NONE, p.phase);
        TEST_ASSERT_FALSE(p.has_target);
    }
}

void run_ble_screen_tests() {
    RUN_TEST(test_classify_screen);
    RUN_TEST(test_classify_screen_update_and_lead_in_come_first);
    RUN_TEST(test_screen_feeds_the_write_table);
    RUN_TEST(test_phase_mapping);
    RUN_TEST(test_start_block_mapping);
    RUN_TEST(test_motor_fault_start_block_is_not_ready);
    RUN_TEST(test_period_idle_warning_and_grinding);
    RUN_TEST(test_period_weight_validity_and_rounding);
    RUN_TEST(test_period_states_without_grinding_have_no_phase_or_target);
}
