#include <unity.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "bluetooth/jgbw_decide.h"
#include "bluetooth/jgbw_mailbox.h"
#include "bluetooth/jgbw_snapshot.h"
#include "jgbw_vectors.h"

// Host tests of the jaapp-gbw hand-over to the UI task: the one-request mailbox (one request in flight, abandoned after a deadline), the snapshot freshness
// and the reads served from the snapshot (grindProfile get, grindResult get), replayed against the vector pairs.

namespace {

constexpr uint32_t kPickup = 1000;
constexpr uint32_t kRun = 2000;

JgbwRequest set_request() {
    JgbwRequest r;
    r.object = JgbwObject::GRIND_PROFILE;
    r.op = JgbwOp::SET;
    r.dose_tenths = 180;
    return r;
}

JgbwMailboxResult set_result(bool selected) {
    JgbwMailboxResult r;
    r.kind = JgbwReplyKind::PROFILE_SET;
    r.changed = true;
    r.stored = true;
    r.selected = selected;
    return r;
}

BleProfileEntry entry(int32_t dose, bool size, int32_t size10, const char* unit, bool rpm, int32_t rpm_value) {
    BleProfileEntry e;
    e.index = 3;
    e.dose_tenths = dose;
    e.has_grind_size = size;
    e.grind_size_tenths = size10;
    snprintf(e.grind_unit, sizeof(e.grind_unit), "%s", unit);
    e.has_rpm = rpm;
    e.rpm = rpm_value;
    return e;
}

}  // namespace

// ---- mailbox: one in flight ----
static void test_mailbox_second_submit_is_refused_until_collected() {
    JgbwMailbox box;
    TEST_ASSERT_TRUE(jgbw_mailbox_submit(&box, set_request(), 100));
    TEST_ASSERT_FALSE(jgbw_mailbox_submit(&box, set_request(), 101));  // QUEUED: BUSY for the second
    JgbwRequest taken;
    TEST_ASSERT_TRUE(jgbw_mailbox_take(&box, &taken, 110, kPickup));
    TEST_ASSERT_EQUAL(JgbwOp::SET, taken.op);
    TEST_ASSERT_EQUAL_INT32(180, taken.dose_tenths);
    TEST_ASSERT_FALSE(jgbw_mailbox_submit(&box, set_request(), 111));  // TAKEN
    jgbw_mailbox_complete(&box, set_result(true));
    TEST_ASSERT_FALSE(jgbw_mailbox_submit(&box, set_request(), 112));  // DONE, not yet collected
    JgbwMailboxResult out;
    TEST_ASSERT_EQUAL(JgbwMailboxWait::DONE, jgbw_mailbox_poll(&box, 113, kPickup, kRun, &out));
    TEST_ASSERT_EQUAL(JgbwReplyKind::PROFILE_SET, out.kind);
    TEST_ASSERT_TRUE(out.selected);
    TEST_ASSERT_FALSE(jgbw_mailbox_busy(box));
    TEST_ASSERT_TRUE(jgbw_mailbox_submit(&box, set_request(), 114));
}

static void test_mailbox_take_only_once_and_only_queued() {
    JgbwMailbox box;
    JgbwRequest r;
    TEST_ASSERT_FALSE(jgbw_mailbox_take(&box, &r, 0, kPickup));  // idle
    jgbw_mailbox_submit(&box, set_request(), 0);
    TEST_ASSERT_TRUE(jgbw_mailbox_take(&box, &r, 1, kPickup));
    TEST_ASSERT_FALSE(jgbw_mailbox_take(&box, &r, 2, kPickup));  // already taken
}

static void test_mailbox_poll_waits_then_withdraws_a_request_nobody_took() {
    JgbwMailbox box;
    jgbw_mailbox_submit(&box, set_request(), 1000);
    JgbwMailboxResult out;
    TEST_ASSERT_EQUAL(JgbwMailboxWait::WAITING, jgbw_mailbox_poll(&box, 1999, kPickup, kRun, &out));
    TEST_ASSERT_EQUAL(JgbwMailboxWait::TIMEOUT, jgbw_mailbox_poll(&box, 2000, kPickup, kRun, &out));
    TEST_ASSERT_FALSE(jgbw_mailbox_busy(box));  // withdrawn: free again, nothing happened
    JgbwRequest r;
    TEST_ASSERT_FALSE(jgbw_mailbox_take(&box, &r, 2001, kPickup));
}

static void test_mailbox_ui_cannot_take_after_the_deadline() {
    JgbwMailbox box;
    jgbw_mailbox_submit(&box, set_request(), 0);
    JgbwRequest r;
    TEST_ASSERT_FALSE(jgbw_mailbox_take(&box, &r, kPickup, kPickup));  // late: the poll withdraws it, UI must not apply it
    JgbwMailboxResult out;
    TEST_ASSERT_EQUAL(JgbwMailboxWait::TIMEOUT, jgbw_mailbox_poll(&box, kPickup, kPickup, kRun, &out));
    TEST_ASSERT_FALSE(jgbw_mailbox_busy(box));
}

static void test_mailbox_taken_request_is_waited_for_then_abandoned() {
    JgbwMailbox box;
    jgbw_mailbox_submit(&box, set_request(), 0);
    JgbwRequest r;
    TEST_ASSERT_TRUE(jgbw_mailbox_take(&box, &r, 900, kPickup));
    JgbwMailboxResult out;
    TEST_ASSERT_EQUAL(JgbwMailboxWait::WAITING, jgbw_mailbox_poll(&box, 2899, kPickup, kRun, &out));
    TEST_ASSERT_EQUAL(JgbwMailboxWait::TIMEOUT, jgbw_mailbox_poll(&box, 2900, kPickup, kRun, &out));
    TEST_ASSERT_TRUE(jgbw_mailbox_busy(box));  // the UI task still owns it
    TEST_ASSERT_FALSE(jgbw_mailbox_submit(&box, set_request(), 3000));
    jgbw_mailbox_complete(&box, set_result(false));  // late: dropped, mailbox idle again
    TEST_ASSERT_FALSE(jgbw_mailbox_busy(box));
    TEST_ASSERT_TRUE(jgbw_mailbox_submit(&box, set_request(), 3001));
}

static void test_mailbox_idle_poll_reports_timeout_and_stray_complete_is_ignored() {
    JgbwMailbox box;
    JgbwMailboxResult out;
    TEST_ASSERT_EQUAL(JgbwMailboxWait::TIMEOUT, jgbw_mailbox_poll(&box, 0, kPickup, kRun, &out));
    jgbw_mailbox_complete(&box, set_result(false));
    TEST_ASSERT_FALSE(jgbw_mailbox_busy(box));
}

static void test_mailbox_is_wrap_safe() {
    JgbwMailbox box;
    const uint32_t start = 0xFFFFFF00u;
    jgbw_mailbox_submit(&box, set_request(), start);
    JgbwMailboxResult out;
    TEST_ASSERT_EQUAL(JgbwMailboxWait::WAITING, jgbw_mailbox_poll(&box, start + 999u, kPickup, kRun, &out));
    TEST_ASSERT_EQUAL(JgbwMailboxWait::TIMEOUT, jgbw_mailbox_poll(&box, start + 1000u, kPickup, kRun, &out));
}

static void test_mailbox_carries_a_failure_and_a_start_reply() {
    JgbwMailbox box;
    jgbw_mailbox_submit(&box, set_request(), 0);
    JgbwRequest r;
    jgbw_mailbox_take(&box, &r, 1, kPickup);
    JgbwMailboxResult fail;
    ble_set_failure(fail.failure, BleError::EDIT_IN_PROGRESS, jgbw_msg::EDIT_IN_PROGRESS, "", 1);
    jgbw_mailbox_complete(&box, fail);
    JgbwMailboxResult out;
    TEST_ASSERT_EQUAL(JgbwMailboxWait::DONE, jgbw_mailbox_poll(&box, 2, kPickup, kRun, &out));
    TEST_ASSERT_EQUAL(JgbwReplyKind::FAILURE, out.kind);
    TEST_ASSERT_EQUAL(BleError::EDIT_IN_PROGRESS, out.failure.code);

    JgbwRequest start;
    start.object = JgbwObject::GRIND_RUN;
    start.op = JgbwOp::START;
    start.grams_tenths = 180;
    TEST_ASSERT_TRUE(jgbw_mailbox_submit(&box, start, 10));
    TEST_ASSERT_TRUE(jgbw_mailbox_take(&box, &r, 11, kPickup));
    TEST_ASSERT_EQUAL(JgbwOp::START, r.op);
    TEST_ASSERT_EQUAL_INT32(180, r.grams_tenths);
    JgbwMailboxResult ok;
    ok.kind = JgbwReplyKind::START;
    ok.lead_in_ms = JGBW_START_LEAD_IN_MS;
    jgbw_mailbox_complete(&box, ok);
    TEST_ASSERT_EQUAL(JgbwMailboxWait::DONE, jgbw_mailbox_poll(&box, 12, kPickup, kRun, &out));
    TEST_ASSERT_EQUAL(JgbwReplyKind::START, out.kind);
    TEST_ASSERT_EQUAL_UINT32(3000, out.lead_in_ms);
}

// ---- snapshot freshness: stale means UI_BUSY ----
static void test_snapshot_freshness() {
    TEST_ASSERT_FALSE(jgbw_snapshot_fresh(false, 0, 10, 1000));  // never published
    TEST_ASSERT_TRUE(jgbw_snapshot_fresh(true, 100, 1099, 1000));
    TEST_ASSERT_FALSE(jgbw_snapshot_fresh(true, 100, 1100, 1000));
    TEST_ASSERT_TRUE(jgbw_snapshot_fresh(true, 0xFFFFFFF0u, 0x10u, 1000));  // wrap
}

// ---- reads served from the snapshot ----
static void test_profile_get_lists_only_the_fields_the_profile_has() {
    char out[JGBW_MAX_REPLY_BYTES];
    BleFailure f;
    JgbwSnapshot s;
    s.screen = BleScreen::READY;
    s.profile_exists = true;
    s.profile = entry(180, true, 145, "um", true, 600);
    TEST_ASSERT_TRUE(jgbw_serve_profile_get(s, out, sizeof(out), f) > 0);
    TEST_ASSERT_EQUAL_STRING("{\"response\":{\"grindProfile\":{\"result\":\"success\",\"data\":{\"dose\":18.0,\"grindSize\":14.5,\"grindUnit\":\"um\",\"rpm\":600}}}}", out);
    s.profile_exists = false;
    TEST_ASSERT_EQUAL_UINT32(0, jgbw_serve_profile_get(s, out, sizeof(out), f));
    TEST_ASSERT_EQUAL(BleError::NOT_FOUND, f.code);
    TEST_ASSERT_EQUAL_STRING("", f.field);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(JgbwObject::GRIND_PROFILE), f.object);
}

static void test_reads_follow_the_state_table() {
    char out[JGBW_MAX_REPLY_BYTES];
    for (int s = 0; s < static_cast<int>(BleScreen::COUNT); s++) {
        JgbwSnapshot snap;
        snap.screen = static_cast<BleScreen>(s);
        snap.profile_exists = true;
        snap.profile = entry(180, false, 0, "", false, 0);
        snap.has_result = true;
        BleFailure f, g;
        const size_t profile = jgbw_serve_profile_get(snap, out, sizeof(out), f);
        const size_t result = jgbw_serve_result_get(snap, out, sizeof(out), g);
        if (snap.screen == BleScreen::UPDATING) {
            TEST_ASSERT_EQUAL_UINT32(0, profile);
            TEST_ASSERT_EQUAL(BleError::UPDATING, f.code);
            TEST_ASSERT_EQUAL_UINT32(0, result);
            TEST_ASSERT_EQUAL(BleError::UPDATING, g.code);
        } else {
            TEST_ASSERT_TRUE_MESSAGE(profile > 0 && result > 0, "a read is allowed in every state but UPDATING");
        }
    }
}

static void test_reads_that_do_not_fit_are_ui_busy() {
    char out[24];
    BleFailure f;
    JgbwSnapshot s;
    s.screen = BleScreen::READY;
    s.profile_exists = true;
    s.profile = entry(180, true, 145, "um", true, 600);
    s.has_result = true;
    TEST_ASSERT_EQUAL_UINT32(0, jgbw_serve_profile_get(s, out, sizeof(out), f));
    TEST_ASSERT_EQUAL(BleError::UI_BUSY, f.code);
    TEST_ASSERT_EQUAL_UINT32(0, jgbw_serve_result_get(s, out, sizeof(out), f));
    TEST_ASSERT_EQUAL(BleError::UI_BUSY, f.code);
}

// The read pairs of the vectors (layer "ui", grindProfile get and grindResult get): the snapshot each state text stands for.
static void test_read_pairs_replayed() {
    struct Row {
        const char* name;
        BleScreen screen;
        bool profile;
        BleProfileEntry entry;
        bool result;
    };
    const Row rows[] = {
        {"profile_get", BleScreen::READY, true, entry(180, true, 145, "um", true, 600), false},
        {"profile_get_dose_only", BleScreen::READY, true, entry(180, false, 0, "", false, 0), false},
        {"profile_get_size_without_rpm", BleScreen::READY, true, entry(200, true, 150, "clicks", false, 0), false},
        {"profile_get_rpm_without_size", BleScreen::READY, true, entry(180, false, 0, "", true, 600), false},
        {"profile_get_not_set", BleScreen::READY, false, BleProfileEntry(), false},
        {"profile_get_while_updating", BleScreen::UPDATING, true, entry(180, true, 145, "um", true, 600), false},
        {"profile_get_during_lead_in", BleScreen::LEAD_IN, true, entry(180, true, 145, "um", true, 600), false},
        {"result_get", BleScreen::READY, false, BleProfileEntry(), true},
        {"result_get_none_since_boot", BleScreen::READY, false, BleProfileEntry(), false},
        {"result_get_while_updating", BleScreen::UPDATING, false, BleProfileEntry(), true},
    };
    size_t replayed = 0;
    for (const JJson& pair : jgbw_vectors().at("pairs").a) {
        const std::string name = pair.at("name").s;
        for (const Row& row : rows) {
            if (name != row.name) continue;
            JgbwSnapshot s;
            s.screen = row.screen;
            s.profile_exists = row.profile;
            s.profile = row.entry;
            s.has_result = row.result;
            s.last_result.seq = 5;
            s.last_result.code = BleResultCode::OK;
            s.last_result.target_tenths = 180;
            s.last_result.final_weight_tenths = 181;
            s.last_result.weight_settled = true;
            char out[JGBW_MAX_REPLY_BYTES];
            BleFailure f;
            const bool profile_read = name.rfind("profile_get", 0) == 0;
            size_t n = profile_read ? jgbw_serve_profile_get(s, out, sizeof(out), f) : jgbw_serve_result_get(s, out, sizeof(out), f);
            if (n == 0) n = jgbw_encode_failure(out, sizeof(out), f);
            // while updating, the BLE task answers UPDATING before the snapshot is read (jgbw_route); the snapshot says the same
            TEST_ASSERT_EQUAL_STRING_MESSAGE(pair.at("response").s.c_str(), std::string(out, n).c_str(), name.c_str());
            replayed++;
        }
    }
    TEST_ASSERT_EQUAL_UINT32(10, replayed);
}

void run_jgbw_gate_tests() {
    RUN_TEST(test_mailbox_second_submit_is_refused_until_collected);
    RUN_TEST(test_mailbox_take_only_once_and_only_queued);
    RUN_TEST(test_mailbox_poll_waits_then_withdraws_a_request_nobody_took);
    RUN_TEST(test_mailbox_ui_cannot_take_after_the_deadline);
    RUN_TEST(test_mailbox_taken_request_is_waited_for_then_abandoned);
    RUN_TEST(test_mailbox_idle_poll_reports_timeout_and_stray_complete_is_ignored);
    RUN_TEST(test_mailbox_is_wrap_safe);
    RUN_TEST(test_mailbox_carries_a_failure_and_a_start_reply);
    RUN_TEST(test_snapshot_freshness);
    RUN_TEST(test_profile_get_lists_only_the_fields_the_profile_has);
    RUN_TEST(test_reads_follow_the_state_table);
    RUN_TEST(test_reads_that_do_not_fit_are_ui_busy);
    RUN_TEST(test_read_pairs_replayed);
}
