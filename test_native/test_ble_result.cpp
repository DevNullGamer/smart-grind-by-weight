#include <unity.h>
#include <stdint.h>
#include <string>
#include "bluetooth/ble_result.h"
#include "bluetooth/ble_session_map.h"
#include "bluetooth/ble_lead_in.h"
#include "bluetooth/ble_forced_mode.h"
#include "bluetooth/jgbw_messages.h"
#include "network/portal_guard.h"

// Host tests of the result mapping (outcome x abort reason x stopped), the record to result conversion, the result feed, the
// lead-in timing with a fake clock and the forced weight mode (src/bluetooth/ble_result.*, ble_session_map.*, ble_lead_in.*,
// ble_forced_mode.h), carried over from the retired GLink tests (tag keep/glink-chg026).

namespace {

constexpr uint32_t kT0 = 10000;  // the fake clock when the lead-in begins

struct LeadInRun {
    BleLeadInEvent event = BleLeadInEvent::NONE;
    uint32_t at_ms = 0;  // milliseconds after the begin of the frame that ended the lead-in (or the last frame)
};

// Runs 1 ms frames from the begin until the lead-in ends. touch_at_ms < 0: never touched (the last touch is long ago).
LeadInRun run_lead_in(int32_t touch_at_ms, uint32_t begin_ms = kT0) {
    PortalLeadIn lead_in;
    portal_lead_in_begin(&lead_in, begin_ms);
    LeadInRun run;
    for (uint32_t k = 0; k <= 3100; k++) {
        const uint32_t now = begin_ms + k;
        BleLeadInInputs in;
        in.touch_available = true;
        in.ms_since_last_touch = (touch_at_ms >= 0 && k >= static_cast<uint32_t>(touch_at_ms))
                                     ? k - static_cast<uint32_t>(touch_at_ms)
                                     : 60000;
        run.event = ble_lead_in_step(&lead_in, in, now);
        run.at_ms = k;
        if (run.event != BleLeadInEvent::WAITING) break;
    }
    return run;
}

BleGrindRecord record(uint8_t outcome, GrindAbortReason reason = GrindAbortReason::NONE, bool stopped = false) {
    BleGrindRecord r;
    r.seq = 5;
    r.outcome = outcome;
    r.abort_reason = reason;
    r.stopped = stopped;
    r.final_weight_g = 18.1f;
    r.pulses = 2;
    r.total_time_ms = 14230;
    r.motor_time_ms = 11800;
    r.profile_id = 3;
    r.target_weight_g = 18.0f;
    r.origin = BleOrigin::BLE;
    return r;
}

}  // namespace

// ---- result mapping: every outcome times every abort reason times stopped ----
static void test_result_mapping_is_complete() {
    const BleOutcome outcomes[] = {BleOutcome::UNKNOWN, BleOutcome::SUCCESS, BleOutcome::OVERSHOOT,
                                   BleOutcome::MAX_PULSES, BleOutcome::TIMEOUT, BleOutcome::ERROR};
    const BleAbortReason reasons[] = {BleAbortReason::NONE,            BleAbortReason::SENSOR,
                                      BleAbortReason::TARE,            BleAbortReason::PRIME_FLOW,
                                      BleAbortReason::PREDICTIVE_FLOW, BleAbortReason::STALL,
                                      BleAbortReason::MOTOR_FAULT,     BleAbortReason::NEG_WEIGHT,
                                      BleAbortReason::UPDATE};
    for (BleOutcome o : outcomes) {
        for (BleAbortReason r : reasons) {
            for (bool stopped : {false, true}) {
                BleResultCode want;
                if (stopped && (o == BleOutcome::UNKNOWN || o == BleOutcome::TIMEOUT)) {
                    want = BleResultCode::STOPPED;
                } else if (o == BleOutcome::SUCCESS) {
                    want = BleResultCode::OK;
                } else if (o == BleOutcome::OVERSHOOT) {
                    want = BleResultCode::OVERSHOOT;
                } else if (o == BleOutcome::MAX_PULSES) {
                    want = BleResultCode::MAX_PULSES;
                } else if (o != BleOutcome::ERROR) {
                    want = BleResultCode::TIMEOUT;  // UNKNOWN / TIMEOUT without a stop
                } else {
                    switch (r) {
                        case BleAbortReason::STALL: want = BleResultCode::ERR_STALLED; break;
                        case BleAbortReason::PRIME_FLOW:
                        case BleAbortReason::PREDICTIVE_FLOW: want = BleResultCode::ERR_NO_FLOW; break;
                        case BleAbortReason::TARE: want = BleResultCode::ERR_TARE; break;
                        case BleAbortReason::MOTOR_FAULT: want = BleResultCode::ERR_MOTOR; break;
                        case BleAbortReason::NEG_WEIGHT: want = BleResultCode::ERR_NEG_WEIGHT; break;
                        case BleAbortReason::UPDATE: want = BleResultCode::UPDATE; break;
                        default: want = BleResultCode::ERR_SENSOR; break;
                    }
                }
                TEST_ASSERT_EQUAL(want, ble_result_code(o, r, stopped));
            }
        }
    }
}

static void test_result_mapping_pinned() {
    TEST_ASSERT_EQUAL(BleResultCode::STOPPED, ble_result_code(BleOutcome::UNKNOWN, BleAbortReason::NONE, true));
    TEST_ASSERT_EQUAL(BleResultCode::TIMEOUT, ble_result_code(BleOutcome::UNKNOWN, BleAbortReason::NONE, false));
    TEST_ASSERT_EQUAL(BleResultCode::OK, ble_result_code(BleOutcome::SUCCESS, BleAbortReason::NONE, true));  // a real outcome wins over a late stop
    TEST_ASSERT_EQUAL(BleResultCode::ERR_MOTOR, ble_result_code(BleOutcome::ERROR, BleAbortReason::MOTOR_FAULT, true));
    TEST_ASSERT_EQUAL(BleResultCode::ERR_SENSOR, ble_result_code(BleOutcome::ERROR, BleAbortReason::NONE, false));
    TEST_ASSERT_EQUAL(BleResultCode::ERR_NO_FLOW, ble_result_code(BleOutcome::ERROR, BleAbortReason::PRIME_FLOW, false));
    TEST_ASSERT_EQUAL(BleResultCode::ERR_NO_FLOW, ble_result_code(BleOutcome::ERROR, BleAbortReason::PREDICTIVE_FLOW, false));
    // weightSettled (5.6): true for OK, OVERSHOOT, MAX_PULSES only.
    for (int i = 0; i < static_cast<int>(BleResultCode::COUNT); i++) {
        const BleResultCode c = static_cast<BleResultCode>(i);
        const bool want = c == BleResultCode::OK || c == BleResultCode::OVERSHOOT || c == BleResultCode::MAX_PULSES;
        TEST_ASSERT_EQUAL(want, ble_result_weight_settled(c));
    }
}

// ---- record to result ----
static void test_result_fields_origin_mode_and_rounding() {
    BleGrindRecord r = record(1);
    r.origin = BleOrigin::WEB;
    r.profile_id = 2;
    r.time_mode = true;
    r.target_time_ms = 7500;
    r.final_weight_g = -0.3f;
    r.pulses = 255;
    BleResultInfo info = ble_result_from_record(r);
    TEST_ASSERT_EQUAL(BleOrigin::WEB, info.origin);
    TEST_ASSERT_EQUAL_UINT8(2, info.profile);
    TEST_ASSERT_EQUAL(BleMode::TIME, info.mode);
    TEST_ASSERT_EQUAL_INT32(75, info.target_tenths);  // seconds in TIME mode
    TEST_ASSERT_EQUAL_INT32(-3, info.final_weight_tenths);
    TEST_ASSERT_EQUAL_UINT32(255, info.pulses);
    TEST_ASSERT_EQUAL_UINT32(5, info.seq);
    r.final_weight_g = 1.0f / 0.0f;  // never a non-finite number on the wire
    info = ble_result_from_record(r);
    TEST_ASSERT_EQUAL_INT32(0, info.final_weight_tenths);
}

// ---- result feed ----
static void test_result_feed_forgets_everything_on_a_new_connection() {
    BleResultFeed feed;
    feed.on_handshake();
    feed.due(true, 3);
    feed.mark_sent(3);
    feed.reset();  // connect or disconnect
    feed.on_handshake();
    TEST_ASSERT_FALSE(feed.due(true, 3));  // the new client gets no replay of seq 3
    TEST_ASSERT_TRUE(feed.due(true, 4));
}

static void test_result_feed_repeated_hello_records_the_baseline_again() {
    BleResultFeed feed;
    feed.reset();
    feed.on_handshake();
    TEST_ASSERT_FALSE(feed.due(true, 4));  // seq 4 finished before this client handshook: resultSeq and get cover it
    TEST_ASSERT_FALSE(feed.due(true, 4));
    TEST_ASSERT_TRUE(feed.due(true, 5));
    feed.mark_sent(5);
    feed.on_handshake();  // a repeated appHello records the baseline again
    TEST_ASSERT_FALSE(feed.due(true, 5));
    TEST_ASSERT_TRUE(feed.due(true, 6));
}

static void test_result_feed_first_grind_after_boot_with_no_baseline_result() {
    BleResultFeed feed;
    feed.on_handshake();
    TEST_ASSERT_FALSE(feed.due(false, 0));
    TEST_ASSERT_TRUE(feed.due(true, 1));  // seq 1 is not mistaken for the baseline
    TEST_ASSERT_TRUE(feed.due(true, 1));  // and stays due until it is marked sent
    feed.mark_sent(1);
    TEST_ASSERT_FALSE(feed.due(true, 1));
}

// ---- lead-in with a fake clock (the cases the jaapp-gbw controller tests do not run) ----
static void test_lead_in_touch_at_3000_ms_still_wins_over_go() {
    const LeadInRun run = run_lead_in(3000);
    TEST_ASSERT_EQUAL(BleLeadInEvent::CANCELLED_TOUCH, run.event);  // same frame as the time-up: the cancel wins
    TEST_ASSERT_EQUAL_UINT32(3000, run.at_ms);
}

static void test_lead_in_old_touch_before_the_begin_does_not_cancel() {
    PortalLeadIn lead_in;
    portal_lead_in_begin(&lead_in, kT0);
    BleLeadInInputs in;
    in.touch_available = true;
    in.ms_since_last_touch = 1500;  // touched 1500 ms ago, the lead-in began 1000 ms ago
    TEST_ASSERT_EQUAL(BleLeadInEvent::WAITING, ble_lead_in_step(&lead_in, in, kT0 + 1000));
}

static void test_lead_in_runs_across_the_clock_wrap() {
    const uint32_t begin = 0xFFFFFF00u;
    const LeadInRun go = run_lead_in(-1, begin);
    TEST_ASSERT_EQUAL(BleLeadInEvent::GO, go.event);
    TEST_ASSERT_EQUAL_UINT32(3000, go.at_ms);
    const LeadInRun touched = run_lead_in(2000, begin);
    TEST_ASSERT_EQUAL(BleLeadInEvent::CANCELLED_TOUCH, touched.event);
    TEST_ASSERT_EQUAL_UINT32(2000, touched.at_ms);
}

// ---- forced weight mode ----
static void test_forced_mode_restores_the_mode_stored_at_the_end_not_at_the_start() {
    BleForcedMode guard;
    guard.arm();
    GrindMode restore = GrindMode::TIME;
    TEST_ASSERT_TRUE(guard.on_ready(GrindMode::WEIGHT, &restore));  // a weight-mode user: restored to the same value
    TEST_ASSERT_EQUAL(GrindMode::WEIGHT, restore);
}

void run_ble_result_tests() {
    RUN_TEST(test_result_mapping_is_complete);
    RUN_TEST(test_result_mapping_pinned);
    RUN_TEST(test_result_fields_origin_mode_and_rounding);
    RUN_TEST(test_result_feed_forgets_everything_on_a_new_connection);
    RUN_TEST(test_result_feed_repeated_hello_records_the_baseline_again);
    RUN_TEST(test_result_feed_first_grind_after_boot_with_no_baseline_result);
    RUN_TEST(test_lead_in_touch_at_3000_ms_still_wins_over_go);
    RUN_TEST(test_lead_in_old_touch_before_the_begin_does_not_cancel);
    RUN_TEST(test_lead_in_runs_across_the_clock_wrap);
    RUN_TEST(test_forced_mode_restores_the_mode_stored_at_the_end_not_at_the_start);
}
