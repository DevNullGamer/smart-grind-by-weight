#include <unity.h>
#include <stdint.h>
#include <string.h>
#include <string>
#include "bluetooth/ble_forced_mode.h"
#include "bluetooth/ble_lead_in.h"
#include "bluetooth/ble_result.h"
#include "bluetooth/ble_screen.h"
#include "bluetooth/glink_decide.h"
#include "bluetooth/glink_session_map.h"
#include "bluetooth/jgbw_decide.h"
#include "bluetooth/jgbw_mailbox.h"
#include "bluetooth/jgbw_snapshot.h"
#include "network/portal_guard.h"

// Host tests of the pure rules behind the UI task's jaapp-gbw controller (src/ui/controllers/jgbw_controller.*, chg006 step 7):
// what a set writes (replace, clear, compare-first, rate limit), profileRev, when `select:true` must wait, the decision table
// against the GLink one it was carried over from, the lead-in with a fake clock, the shared start/web exclusion, the result
// mapping and the periodInfo of a lead-in and a grind. The controller itself needs the UI and is checked as text
// (tools/tests/test_jgbw_controller_guard.py).

namespace {

constexpr uint32_t kT0 = 10000;  // the fake clock when the lead-in begins

BleProfileEntry entry(int32_t dose, bool size = false, int32_t size_tenths = 0, const char* unit = "", bool rpm = false,
                      int32_t rpm_value = 0) {
    BleProfileEntry e;
    e.index = 3;
    e.dose_tenths = dose;
    e.has_grind_size = size;
    e.grind_size_tenths = size_tenths;
    strncpy(e.grind_unit, unit, sizeof(e.grind_unit) - 1);
    e.has_rpm = rpm;
    e.rpm = rpm_value;
    return e;
}

JgbwProfileState state_of(const BleProfileEntry& e, bool exists = true) {
    JgbwProfileState s;
    s.exists = exists;
    s.dose_tenths = e.dose_tenths;
    s.has_grind_size = e.has_grind_size;
    s.grind_size_tenths = e.grind_size_tenths;
    strncpy(s.grind_unit, e.grind_unit, sizeof(s.grind_unit) - 1);
    s.has_rpm = e.has_rpm;
    s.rpm = e.rpm;
    return s;
}

JgbwRequest set_request(const BleProfileEntry& e, bool select = false) {
    JgbwRequest r;
    r.object = JgbwObject::GRIND_PROFILE;
    r.op = JgbwOp::SET;
    r.dose_tenths = e.dose_tenths;
    r.has_grind_size = e.has_grind_size;
    r.grind_size_tenths = e.grind_size_tenths;
    r.has_grind_unit = e.grind_unit[0] != '\0';
    strncpy(r.grind_unit, e.grind_unit, sizeof(r.grind_unit) - 1);
    r.has_rpm = e.has_rpm;
    r.rpm = e.rpm;
    r.select = select;
    return r;
}

int parts(const JgbwStorePlan& p) { return (p.dose ? 1 : 0) + (p.size ? 1 : 0) + (p.rpm ? 1 : 0); }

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

constexpr uint8_t kUnknown = 0, kSuccess = 1, kTimeout = 4, kError = 5;  // GrindController::GrindSessionResult numbering

BleLeadInInputs idle_inputs() {
    BleLeadInInputs in;
    in.touch_available = true;
    in.ms_since_last_touch = 60000;
    return in;
}

}  // namespace

// ---- what a set writes (replace, clear, compare-first) ----
static void test_store_plan_creates_the_profile_with_dose_only() {
    const JgbwProfileState none;  // does not exist
    const JgbwStorePlan p = jgbw_plan_store(none, entry(180));
    TEST_ASSERT_TRUE(p.create);
    TEST_ASSERT_TRUE(p.dose);
    TEST_ASSERT_FALSE(p.size);
    TEST_ASSERT_FALSE(p.rpm);
}

static void test_store_plan_creates_the_profile_with_size_and_rpm() {
    const JgbwStorePlan p = jgbw_plan_store(JgbwProfileState(), entry(200, true, 150, "um", true, 600));
    TEST_ASSERT_TRUE(p.create);
    TEST_ASSERT_TRUE(p.dose);
    TEST_ASSERT_TRUE(p.size);
    TEST_ASSERT_TRUE(p.rpm);
}

static void test_store_plan_unchanged_writes_nothing() {
    const BleProfileEntry e = entry(200, true, 150, "um", true, 600);
    const JgbwStorePlan p = jgbw_plan_store(state_of(e), e);
    TEST_ASSERT_FALSE(p.create);
    TEST_ASSERT_EQUAL_INT(0, parts(p));
}

static void test_store_plan_writes_only_the_part_that_differs() {
    const BleProfileEntry base = entry(200, true, 150, "um", true, 600);
    const JgbwProfileState before = state_of(base);

    JgbwStorePlan p = jgbw_plan_store(before, entry(201, true, 150, "um", true, 600));
    TEST_ASSERT_TRUE(p.dose);
    TEST_ASSERT_FALSE(p.size);
    TEST_ASSERT_FALSE(p.rpm);

    p = jgbw_plan_store(before, entry(200, true, 151, "um", true, 600));
    TEST_ASSERT_FALSE(p.dose);
    TEST_ASSERT_TRUE(p.size);
    TEST_ASSERT_FALSE(p.rpm);

    p = jgbw_plan_store(before, entry(200, true, 150, "mm", true, 600));  // the unit alone
    TEST_ASSERT_TRUE(p.size);
    TEST_ASSERT_EQUAL_INT(1, parts(p));

    p = jgbw_plan_store(before, entry(200, true, 150, "um", true, 601));
    TEST_ASSERT_TRUE(p.rpm);
    TEST_ASSERT_EQUAL_INT(1, parts(p));
}

static void test_store_plan_clears_what_the_request_leaves_out() {
    const JgbwProfileState before = state_of(entry(200, true, 150, "um", true, 600));
    const JgbwStorePlan p = jgbw_plan_store(before, entry(200));  // dose only: size, unit and rpm go
    TEST_ASSERT_FALSE(p.dose);
    TEST_ASSERT_TRUE(p.size);
    TEST_ASSERT_TRUE(p.rpm);
    // rpm 0 is a value, not "absent": a profile with rpm 0 and a request without one differ
    const JgbwStorePlan q = jgbw_plan_store(state_of(entry(200, false, 0, "", true, 0)), entry(200));
    TEST_ASSERT_TRUE(q.rpm);
    const JgbwStorePlan r = jgbw_plan_store(state_of(entry(200)), entry(200, false, 0, "", true, 0));
    TEST_ASSERT_TRUE(r.rpm);
}

static void test_store_plan_agrees_with_the_decision_over_a_grid() {
    // The plan and `changed` of jgbw_decide_set come from two functions: they must agree on every combination
    const BleProfileEntry values[] = {entry(180),
                                      entry(200),
                                      entry(200, true, 150, "um"),
                                      entry(200, true, 150, "mm"),
                                      entry(200, true, 0, ""),
                                      entry(200, false, 0, "", true, 0),
                                      entry(200, false, 0, "", true, 600),
                                      entry(200, true, 150, "um", true, 600)};
    int checked = 0;
    for (const BleProfileEntry& before : values) {
        for (const BleProfileEntry& wanted : values) {
            const JgbwProfileState state = state_of(before);
            JgbwSetPlan plan;
            BleFailure f;
            TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, state, set_request(wanted), true, plan, f));
            const JgbwStorePlan store = jgbw_plan_store(state, plan.result);
            TEST_ASSERT_EQUAL(plan.changed, parts(store) > 0);
            TEST_ASSERT_EQUAL_INT32(wanted.dose_tenths, plan.result.dose_tenths);
            checked++;
        }
    }
    TEST_ASSERT_EQUAL_INT(64, checked);
    // a missing profile always changes and always creates
    JgbwSetPlan plan;
    BleFailure f;
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, JgbwProfileState(), set_request(entry(180)), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    TEST_ASSERT_TRUE(jgbw_plan_store(JgbwProfileState(), plan.result).create);
}

static void test_set_is_rate_limited_only_when_it_changes_something() {
    const BleProfileEntry e = entry(200);
    JgbwSetPlan plan;
    BleFailure f;
    TEST_ASSERT_FALSE(jgbw_decide_set(BleScreen::READY, state_of(e), set_request(entry(201), true), false, plan, f));
    TEST_ASSERT_EQUAL(BleError::RATE_LIMITED, f.code);
    TEST_ASSERT_FALSE(plan.select_page);  // nothing is stored, so nothing moves
    BleFailure g;
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, state_of(e), set_request(e, true), false, plan, g));  // unchanged
    TEST_ASSERT_FALSE(plan.changed);
    TEST_ASSERT_FALSE(plan.select_page);  // selected:false for an unchanged set
}

static void test_write_limiter_allows_one_stored_change_per_second() {
    BleWriteLimiter limiter;
    TEST_ASSERT_TRUE(limiter.ok(1000));  // none since boot
    limiter.note_store(1000);
    TEST_ASSERT_FALSE(limiter.ok(1000));
    TEST_ASSERT_FALSE(limiter.ok(1000 + JGBW_WRITE_MIN_INTERVAL_MS - 1));
    TEST_ASSERT_TRUE(limiter.ok(1000 + JGBW_WRITE_MIN_INTERVAL_MS));
    limiter.note_store(UINT32_MAX - 10);  // across the clock wrap
    TEST_ASSERT_FALSE(limiter.ok(5));
    TEST_ASSERT_TRUE(limiter.ok(UINT32_MAX - 10 + JGBW_WRITE_MIN_INTERVAL_MS));
}

// ---- profileRev ----
static void test_profile_revision_starts_at_zero_and_ignores_the_baseline() {
    JgbwProfileRevision rev;
    TEST_ASSERT_EQUAL_UINT32(0, rev.value());
    rev.observe(state_of(entry(180)));  // the first look is the baseline, not a change
    TEST_ASSERT_EQUAL_UINT32(0, rev.value());
    rev.observe(state_of(entry(180)));
    TEST_ASSERT_EQUAL_UINT32(0, rev.value());
}

static void test_profile_revision_counts_every_stored_field_and_existence() {
    JgbwProfileRevision rev;
    rev.observe(JgbwProfileState());  // no profile at boot
    rev.observe(state_of(entry(180)));
    TEST_ASSERT_EQUAL_UINT32(1, rev.value());  // comes into existence (any origin)
    rev.observe(state_of(entry(181)));
    TEST_ASSERT_EQUAL_UINT32(2, rev.value());  // dose
    rev.observe(state_of(entry(181, true, 150, "um")));
    TEST_ASSERT_EQUAL_UINT32(3, rev.value());  // size appears
    rev.observe(state_of(entry(181, true, 151, "um")));
    TEST_ASSERT_EQUAL_UINT32(4, rev.value());  // size value
    rev.observe(state_of(entry(181, true, 151, "mm")));
    TEST_ASSERT_EQUAL_UINT32(5, rev.value());  // unit
    rev.observe(state_of(entry(181, true, 151, "mm", true, 600)));
    TEST_ASSERT_EQUAL_UINT32(6, rev.value());  // rpm appears
    rev.observe(state_of(entry(181, true, 151, "mm", true, 601)));
    TEST_ASSERT_EQUAL_UINT32(7, rev.value());  // rpm value
    rev.observe(state_of(entry(181, true, 151, "mm", true, 601)));
    TEST_ASSERT_EQUAL_UINT32(7, rev.value());  // unchanged: no rise
    rev.observe(state_of(entry(0), false));
    TEST_ASSERT_EQUAL_UINT32(8, rev.value());  // goes out of existence
    rev.observe(state_of(entry(0), false));
    TEST_ASSERT_EQUAL_UINT32(8, rev.value());
}

static void test_profile_revision_never_decreases_and_a_set_that_changes_nothing_does_not_raise_it() {
    JgbwProfileRevision rev;
    const JgbwProfileState before = state_of(entry(200, true, 150, "um", true, 600));
    rev.observe(before);
    const BleProfileEntry same = entry(200, true, 150, "um", true, 600);
    JgbwSetPlan plan;
    BleFailure f;
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, before, set_request(same), true, plan, f));
    TEST_ASSERT_FALSE(plan.changed);  // no store, so the stored state stays the same ...
    rev.observe(before);
    TEST_ASSERT_EQUAL_UINT32(0, rev.value());  // ... and so does the revision
    uint32_t last = rev.value();
    const int32_t doses[] = {201, 202, 201, 200, 200, 199};
    for (int32_t dose : doses) {
        rev.observe(state_of(entry(dose, true, 150, "um", true, 600)));
        TEST_ASSERT_TRUE(rev.value() >= last);
        last = rev.value();
    }
    TEST_ASSERT_EQUAL_UINT32(5, rev.value());
}

static void test_profile_revision_ignores_leftovers_of_a_profile_that_does_not_exist() {
    JgbwProfileRevision rev;
    JgbwProfileState gone;
    rev.observe(gone);
    gone.dose_tenths = 99;  // junk in a state that does not exist is not a stored value
    gone.rpm = 5;
    rev.observe(gone);
    TEST_ASSERT_EQUAL_UINT32(0, rev.value());
}

// ---- when select:true must wait (Q18) ----
static void test_select_waits_on_ready_only_for_a_missing_page_on_a_busy_screen() {
    TEST_ASSERT_FALSE(jgbw_select_must_wait(BleScreen::READY, false, false, false));  // page exists: nothing is rebuilt
    TEST_ASSERT_FALSE(jgbw_select_must_wait(BleScreen::READY, false, true, false));
    TEST_ASSERT_TRUE(jgbw_select_must_wait(BleScreen::READY, true, false, false));    // would rebuild under a finger
    TEST_ASSERT_FALSE(jgbw_select_must_wait(BleScreen::READY, true, true, false));    // idle: rebuilt now
    TEST_ASSERT_FALSE(jgbw_select_must_wait(BleScreen::READY, false, false, true));   // a menu control means nothing on READY
}

static void test_select_waits_on_a_menu_page_only_while_a_control_is_held() {
    TEST_ASSERT_TRUE(jgbw_select_must_wait(BleScreen::MENU, false, true, true));   // a slider is being dragged: not stored yet
    TEST_ASSERT_FALSE(jgbw_select_must_wait(BleScreen::MENU, false, true, false));
    TEST_ASSERT_FALSE(jgbw_select_must_wait(BleScreen::MENU, true, false, false)); // the menu rebuilds the screen without idle time
    TEST_ASSERT_FALSE(jgbw_select_must_wait(BleScreen::MENU, true, false, false));
}

static void test_select_never_waits_on_screens_that_refuse_the_set_anyway() {
    const BleScreen others[] = {BleScreen::LEAD_IN, BleScreen::UPDATING, BleScreen::EDIT,
                                BleScreen::GRINDING, BleScreen::DONE, BleScreen::OTHER};
    for (BleScreen screen : others) {
        TEST_ASSERT_FALSE(jgbw_select_must_wait(screen, true, false, true));
        BleFailure f;
        TEST_ASSERT_FALSE(jgbw_state_check(screen, JgbwOpClass::SET, 1, f));  // the table refused it before
    }
}

// ---- the decision table against the GLink one it was copied from ----
static void test_set_decisions_equal_the_glink_update_decisions_on_every_screen() {
    const BleScreen screens[] = {BleScreen::LEAD_IN, BleScreen::UPDATING, BleScreen::READY, BleScreen::MENU,
                                 BleScreen::EDIT, BleScreen::GRINDING, BleScreen::DONE, BleScreen::OTHER};
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(BleScreen::COUNT), sizeof(screens) / sizeof(screens[0]));
    const struct {
        JgbwOpClass j;
        GlinkOpClass g;
    } ops[] = {{JgbwOpClass::GET, GlinkOpClass::GET},
               {JgbwOpClass::SET, GlinkOpClass::UPDATE},
               {JgbwOpClass::START, GlinkOpClass::START}};
    for (BleScreen screen : screens) {
        for (const auto& op : ops) {
            BleFailure j;
            GlinkFailure g;
            const bool jok = jgbw_state_check(screen, op.j, 2, j);
            const bool gok = glink_state_check(screen, op.g, 2, g);
            TEST_ASSERT_EQUAL(gok, jok);
            if (!jok) TEST_ASSERT_EQUAL(static_cast<int>(g.code), static_cast<int>(j.code));
        }
    }
}

static void test_select_is_accepted_where_set_is_and_glink_select_differs_only_on_the_menu_and_edit_rows() {
    // jaapp-gbw `select:true` is part of `set` (7.1: exactly where set is). The GLink select op had its own column: READY only.
    const BleScreen screens[] = {BleScreen::LEAD_IN, BleScreen::UPDATING, BleScreen::READY, BleScreen::MENU,
                                 BleScreen::EDIT, BleScreen::GRINDING, BleScreen::DONE, BleScreen::OTHER};
    for (BleScreen screen : screens) {
        BleFailure j;
        GlinkFailure g;
        const bool jok = jgbw_state_check(screen, JgbwOpClass::SET, 2, j);
        const bool gok = glink_state_check(screen, GlinkOpClass::SELECT, 2, g);
        if (screen == BleScreen::MENU) {
            TEST_ASSERT_TRUE(jok);   // the deliberate change (Q18): a push may take the user out of a menu page
            TEST_ASSERT_FALSE(gok);  // GLink stays as it was (pinned by glink_vectors.json write_rules)
        } else if (screen == BleScreen::EDIT) {
            TEST_ASSERT_FALSE(jok);
            TEST_ASSERT_FALSE(gok);
            TEST_ASSERT_EQUAL(BleError::EDIT_IN_PROGRESS, j.code);  // set says why; GLink select said NOT_READY
            TEST_ASSERT_EQUAL(GlinkError::NOT_READY, g.code);
        } else {
            TEST_ASSERT_EQUAL(gok, jok);
            if (!jok) TEST_ASSERT_EQUAL(static_cast<int>(g.code), static_cast<int>(j.code));
        }
    }
    // never during a grind, on the done screen, in calibration or a dialog, a lead-in or an update
    BleFailure f;
    TEST_ASSERT_FALSE(jgbw_state_check(BleScreen::GRINDING, JgbwOpClass::SET, 2, f));
    TEST_ASSERT_FALSE(jgbw_state_check(BleScreen::DONE, JgbwOpClass::SET, 2, f));
    TEST_ASSERT_FALSE(jgbw_state_check(BleScreen::OTHER, JgbwOpClass::SET, 2, f));
    TEST_ASSERT_TRUE(jgbw_state_check(BleScreen::READY, JgbwOpClass::SET, 2, f));
}

static void test_start_decision_chain_matches_the_glink_order() {
    // 7.2 items 1 to 3 (state), then the start block in its order; the profile checks of GLink do not exist for a grams start
    const BleStartBlock blocks[] = {BleStartBlock::NONE,
                                    BleStartBlock::MOTOR_DISABLED,
                                    BleStartBlock::UPDATE_LOCK,
                                    BleStartBlock::LOAD_CELL_NOT_CONNECTED,
                                    BleStartBlock::LOAD_CELL_NO_DATA,
                                    BleStartBlock::LOAD_CELL_RATE_INVALID,
                                    BleStartBlock::MOTOR_FAULT};
    const BleScreen screens[] = {BleScreen::LEAD_IN, BleScreen::UPDATING, BleScreen::READY, BleScreen::MENU,
                                 BleScreen::EDIT, BleScreen::GRINDING, BleScreen::DONE, BleScreen::OTHER};
    for (BleScreen screen : screens) {
        for (BleStartBlock block : blocks) {
            BleFailure j;
            GlinkFailure g;
            GlinkStartInputs in;
            in.profile_exists = true;
            in.stored_dose_tenths = 180;
            in.block = block;
            const bool jok = jgbw_decide_start(screen, block, j);
            const bool gok = glink_decide_start(screen, in, g);
            TEST_ASSERT_EQUAL(gok, jok);
            if (!jok) {
                TEST_ASSERT_EQUAL(static_cast<int>(g.code), static_cast<int>(j.code));
                TEST_ASSERT_EQUAL_INT(static_cast<int>(JgbwObject::GRIND_RUN), j.object);
            }
        }
    }
}

static void test_start_never_looks_at_a_profile() {
    // jgbw_decide_start takes the screen and the block only: with no Profile Dose, or any stored one, the answer is the same
    BleFailure f;
    TEST_ASSERT_TRUE(jgbw_decide_start(BleScreen::READY, BleStartBlock::NONE, f));
    TEST_ASSERT_FALSE(jgbw_decide_start(BleScreen::READY, BleStartBlock::MOTOR_FAULT, f));
    TEST_ASSERT_EQUAL(BleError::NOT_READY, f.code);  // a latched motor fault is NOT_READY on the READY screen
}

// ---- lead-in ----
static void test_lead_in_text_names_the_grams() {
    char text[80];
    ble_lead_in_text_grams(text, sizeof(text), 180, 3);
    TEST_ASSERT_EQUAL_STRING("Remote start: 18.0 g in 3 s, touch to cancel", text);
    ble_lead_in_text_grams(text, sizeof(text), 55, 1);
    TEST_ASSERT_EQUAL_STRING("Remote start: 5.5 g in 1 s, touch to cancel", text);
    ble_lead_in_text_grams(text, sizeof(text), 600, 0);
    TEST_ASSERT_EQUAL_STRING("Remote start: 60.0 g in 0 s, touch to cancel", text);
    char tiny[8];
    ble_lead_in_text_grams(tiny, sizeof(tiny), 180, 3);  // always terminated, never beyond the buffer
    TEST_ASSERT_EQUAL_UINT32(7, strlen(tiny));
    ble_lead_in_text_grams(nullptr, 0, 180, 3);
}

static void test_lead_in_goes_after_exactly_the_protocol_time() {
    static_assert(JGBW_START_LEAD_IN_MS == PORTAL_LEAD_IN_MS, "the lead-in reuses portal_lead_in_*: same length");
    PortalLeadIn lead_in;
    portal_lead_in_begin(&lead_in, kT0);
    TEST_ASSERT_EQUAL(BleLeadInEvent::WAITING, ble_lead_in_step(&lead_in, idle_inputs(), kT0 + JGBW_START_LEAD_IN_MS - 1));
    TEST_ASSERT_EQUAL_UINT32(1, ble_lead_in_remaining_ms(lead_in, kT0 + JGBW_START_LEAD_IN_MS - 1));
    TEST_ASSERT_EQUAL(BleLeadInEvent::GO, ble_lead_in_step(&lead_in, idle_inputs(), kT0 + JGBW_START_LEAD_IN_MS));
    TEST_ASSERT_EQUAL(BleLeadInEvent::NONE, ble_lead_in_step(&lead_in, idle_inputs(), kT0 + JGBW_START_LEAD_IN_MS + 1));
}

static void test_lead_in_is_cancelled_by_touch_stop_and_the_overlay_button() {
    {
        PortalLeadIn lead_in;
        portal_lead_in_begin(&lead_in, kT0);
        BleLeadInInputs in = idle_inputs();
        in.ms_since_last_touch = 5;  // touched 5 ms ago: after the begin
        TEST_ASSERT_EQUAL(BleLeadInEvent::CANCELLED_TOUCH, ble_lead_in_step(&lead_in, in, kT0 + 1000));
        TEST_ASSERT_FALSE(lead_in.active);
    }
    {
        PortalLeadIn lead_in;
        portal_lead_in_begin(&lead_in, kT0);
        BleLeadInInputs in = idle_inputs();
        in.stop_pending = true;  // the stop request of jaapp-gbw, the web panel or the touch STOP
        TEST_ASSERT_EQUAL(BleLeadInEvent::CANCELLED_STOP, ble_lead_in_step(&lead_in, in, kT0 + JGBW_START_LEAD_IN_MS));  // wins over GO
    }
    {
        PortalLeadIn lead_in;
        portal_lead_in_begin(&lead_in, kT0);
        portal_lead_in_cancel(&lead_in);  // the overlay's STOP button
        TEST_ASSERT_EQUAL(BleLeadInEvent::CANCELLED_USER, ble_lead_in_step(&lead_in, idle_inputs(), kT0 + 100));
    }
    {
        PortalLeadIn lead_in;
        portal_lead_in_begin(&lead_in, kT0);
        BleLeadInInputs in = idle_inputs();
        in.touch_available = false;  // nobody could cancel: the start is dropped
        TEST_ASSERT_EQUAL(BleLeadInEvent::CANCELLED_NO_TOUCH, ble_lead_in_step(&lead_in, in, kT0 + 100));
    }
}

static void test_lead_in_is_dropped_when_the_start_is_no_longer_allowed_or_the_link_is_off() {
    PortalLeadIn lead_in;
    portal_lead_in_begin(&lead_in, kT0);
    BleLeadInInputs in = idle_inputs();
    // the same decision a start request gets, on the screen without the lead-in's own overlay
    BleFailure f;
    in.start_allowed = jgbw_decide_start(BleScreen::READY, BleStartBlock::NONE, f);
    TEST_ASSERT_EQUAL(BleLeadInEvent::WAITING, ble_lead_in_step(&lead_in, in, kT0 + 10));
    in.start_allowed = jgbw_decide_start(BleScreen::READY, BleStartBlock::LOAD_CELL_NO_DATA, f);  // a fault appears
    TEST_ASSERT_FALSE(in.start_allowed);
    TEST_ASSERT_EQUAL(BleLeadInEvent::DROPPED_STATE, ble_lead_in_step(&lead_in, in, kT0 + 20));

    portal_lead_in_begin(&lead_in, kT0);
    in = idle_inputs();
    in.start_allowed = jgbw_decide_start(BleScreen::UPDATING, BleStartBlock::NONE, f);  // an update starts
    TEST_ASSERT_EQUAL(BleLeadInEvent::DROPPED_STATE, ble_lead_in_step(&lead_in, in, kT0 + 20));

    portal_lead_in_begin(&lead_in, kT0);
    in = idle_inputs();
    in.link_enabled = false;
    TEST_ASSERT_EQUAL(BleLeadInEvent::DROPPED_LINK_OFF, ble_lead_in_step(&lead_in, in, kT0 + 20));
}

static void test_a_stop_with_no_lead_in_is_not_kept_for_a_later_start() {
    TEST_ASSERT_TRUE(ble_consume_idle_stop(false, false));   // nothing to cancel: forgotten
    TEST_ASSERT_FALSE(ble_consume_idle_stop(false, true));   // a start is queued and may begin a lead-in this frame: it sees the stop
    TEST_ASSERT_FALSE(ble_consume_idle_stop(true, false));   // a lead-in is running: it handles the stop
}

static void test_the_lead_in_excludes_other_starts_in_both_directions() {
    // web lead-in running: the screen is LEAD_IN and a jaapp-gbw start is COMMAND_IN_FLIGHT, a set too
    BleStateInputs state;
    state.ui_state = UIState::READY;
    state.overlay_active = true;
    state.lead_in_active = true;
    const BleScreen screen = ble_classify_screen(state);
    TEST_ASSERT_EQUAL(BleScreen::LEAD_IN, screen);
    BleFailure f;
    TEST_ASSERT_FALSE(jgbw_decide_start(screen, BleStartBlock::NONE, f));
    TEST_ASSERT_EQUAL(BleError::COMMAND_IN_FLIGHT, f.code);
    JgbwSetPlan plan;
    TEST_ASSERT_FALSE(jgbw_decide_set(screen, JgbwProfileState(), set_request(entry(180)), true, plan, f));
    TEST_ASSERT_EQUAL(BleError::COMMAND_IN_FLIGHT, f.code);
    // our own overlay and flag left out (is a start still allowed?): READY
    state.overlay_active = false;
    state.lead_in_active = false;
    TEST_ASSERT_EQUAL(BleScreen::READY, ble_classify_screen(state));

    // a jaapp-gbw lead-in running: the web panel counts it as a command in flight (PortalUIController::gather_decision)
    PortalDecisionInput web;
    web.ui = PortalUiMode::READY;
    web.command_in_flight = true;
    TEST_ASSERT_EQUAL(PortalError::COMMAND_IN_FLIGHT, portal_command_decide(PortalCommand::START, web));
    TEST_ASSERT_EQUAL(PortalError::COMMAND_IN_FLIGHT, portal_write_decide(web));
}

static void test_refusal_at_go_opens_the_dialog_only_for_a_start_block() {
    const BleStartBlock blocks[] = {BleStartBlock::MOTOR_DISABLED, BleStartBlock::UPDATE_LOCK,
                                    BleStartBlock::LOAD_CELL_NOT_CONNECTED, BleStartBlock::LOAD_CELL_NO_DATA,
                                    BleStartBlock::LOAD_CELL_RATE_INVALID, BleStartBlock::MOTOR_FAULT};
    for (BleStartBlock block : blocks) {
        BleFailure f;
        TEST_ASSERT_FALSE(jgbw_decide_start(BleScreen::READY, block, f));
        TEST_ASSERT_TRUE(jgbw_refusal_shows_dialog(BleScreen::READY, block, f));
    }
    // any other refusal (another screen, an update, a second lead-in) shows nothing, with or without a block
    const BleScreen others[] = {BleScreen::LEAD_IN, BleScreen::UPDATING, BleScreen::MENU, BleScreen::EDIT,
                                BleScreen::GRINDING, BleScreen::DONE, BleScreen::OTHER};
    for (BleScreen screen : others) {
        BleFailure f;
        TEST_ASSERT_FALSE(jgbw_decide_start(screen, BleStartBlock::MOTOR_DISABLED, f));
        TEST_ASSERT_FALSE(jgbw_refusal_shows_dialog(screen, BleStartBlock::MOTOR_DISABLED, f));
    }
    BleFailure none;  // accepted: no failure, nothing to show
    TEST_ASSERT_FALSE(jgbw_refusal_shows_dialog(BleScreen::READY, BleStartBlock::NONE, none));
    TEST_ASSERT_FALSE(jgbw_refusal_shows_dialog(BleScreen::READY, BleStartBlock::MOTOR_DISABLED, none));
}

// ---- forced weight mode ----
static void test_forced_mode_restores_the_user_mode_once_and_only_when_armed() {
    BleForcedMode forced;
    GrindMode restore = GrindMode::WEIGHT;
    TEST_ASSERT_FALSE(forced.on_ready(GrindMode::TIME, &restore));  // a touch or web grind: untouched
    forced.arm();
    TEST_ASSERT_TRUE(forced.armed());
    TEST_ASSERT_TRUE(forced.on_ready(GrindMode::TIME, &restore));
    TEST_ASSERT_EQUAL(GrindMode::TIME, restore);
    TEST_ASSERT_FALSE(forced.armed());
    TEST_ASSERT_FALSE(forced.on_ready(GrindMode::TIME, &restore));  // once
}

// ---- periodInfo of a lead-in and a grind ----
static void test_period_of_a_lead_in_carries_the_time_left_and_the_grams() {
    BlePeriodInputs in;
    in.screen = BleScreen::LEAD_IN;
    in.lead_in_known = true;
    in.lead_in_ms = 2400;
    in.target = 18.0f;
    in.weight_valid = true;
    in.weight_g = 0.04f;
    in.result_seq = 4;
    in.profile_rev = 2;
    const BlePeriodInfo p = ble_build_period(in);
    TEST_ASSERT_EQUAL(BleDevState::STARTING, p.dev_state);
    TEST_ASSERT_EQUAL(BleError::COMMAND_IN_FLIGHT, p.blocked);
    char out[JGBW_MAX_REPLY_BYTES + 1];
    const size_t n = jgbw_encode_period_info(out, sizeof(out), p);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_EQUAL_STRING(
        "{\"broadcast\":{\"periodInfo\":{\"devState\":\"STARTING\",\"weight\":0.0,\"target\":18.0,\"leadInMs\":2400,"
        "\"blocked\":\"COMMAND_IN_FLIGHT\",\"resultSeq\":4,\"profileRev\":2}}}",
        std::string(out, n).c_str());
}

static void test_period_of_a_grind_carries_phase_and_target_and_of_a_time_grind_no_target() {
    BlePeriodInputs in;
    in.screen = BleScreen::GRINDING;
    in.grind_phase_id = 5;  // PREDICTIVE
    in.weight_valid = true;
    in.weight_g = 7.3f;
    in.target = 18.0f;
    in.result_seq = 4;
    in.profile_rev = 2;
    BlePeriodInfo p = ble_build_period(in);
    char out[JGBW_MAX_REPLY_BYTES + 1];
    size_t n = jgbw_encode_period_info(out, sizeof(out), p);
    TEST_ASSERT_EQUAL_STRING(
        "{\"broadcast\":{\"periodInfo\":{\"devState\":\"GRINDING\",\"weight\":7.3,\"phase\":\"PREDICTIVE\",\"target\":18.0,"
        "\"blocked\":\"NOT_READY\",\"resultSeq\":4,\"profileRev\":2}}}",
        std::string(out, n).c_str());
    in.time_mode = true;  // a touch or web grind in TIME mode: seconds are not a weight target
    in.target = 25.0f;
    p = ble_build_period(in);
    n = jgbw_encode_period_info(out, sizeof(out), p);
    TEST_ASSERT_TRUE(std::string(out, n).find("\"target\"") == std::string::npos);
    in.screen = BleScreen::READY;  // READY: no phase, no target, blocked null
    in.time_mode = false;
    p = ble_build_period(in);
    n = jgbw_encode_period_info(out, sizeof(out), p);
    const std::string idle(out, n);
    TEST_ASSERT_TRUE(idle.find("\"devState\":\"IDLE\"") != std::string::npos);
    TEST_ASSERT_TRUE(idle.find("\"phase\"") == std::string::npos && idle.find("\"target\"") == std::string::npos);
    TEST_ASSERT_TRUE(idle.find("\"blocked\":null") != std::string::npos);
}

static void test_period_blocked_follows_the_start_block_on_ready() {
    BlePeriodInputs in;
    in.screen = BleScreen::READY;
    in.block = BleStartBlock::LOAD_CELL_NO_DATA;
    const BlePeriodInfo p = ble_build_period(in);
    TEST_ASSERT_EQUAL(BleDevState::WARNING, p.dev_state);
    TEST_ASSERT_EQUAL(BleError::LOAD_CELL_NO_DATA, p.blocked);
}

// ---- result mapping (every grind origin) ----
static void test_result_broadcast_for_every_origin() {
    const BleOrigin origins[] = {BleOrigin::BLE, BleOrigin::TOUCH, BleOrigin::WEB};
    for (BleOrigin origin : origins) {
        BleGrindRecord r = record(kSuccess);
        r.origin = origin;
        const BleResultInfo info = ble_result_from_record(r);
        TEST_ASSERT_EQUAL(origin, info.origin);
        char buf[JGBW_MAX_REPLY_BYTES + 1];
        const size_t n = jgbw_encode_result_broadcast(buf, sizeof(buf), info);
        TEST_ASSERT_EQUAL_STRING(
            "{\"broadcast\":{\"grindResult\":{\"seq\":5,\"code\":\"OK\",\"target\":18.0,\"finalWeight\":18.1,"
            "\"weightSettled\":true}}}",
            std::string(buf, n).c_str());
    }
}

static void test_result_codes_for_every_outcome() {
    struct Case {
        uint8_t outcome;
        GrindAbortReason reason;
        bool stopped;
        BleResultCode code;
        bool settled;
    };
    const Case cases[] = {
        {kSuccess, GrindAbortReason::NONE, false, BleResultCode::OK, true},
        {kTimeout, GrindAbortReason::NONE, false, BleResultCode::TIMEOUT, false},
        {kUnknown, GrindAbortReason::NONE, true, BleResultCode::STOPPED, false},
        {kSuccess, GrindAbortReason::NONE, true, BleResultCode::OK, true},  // a real end beats a racing stop
        {kError, GrindAbortReason::STALL, false, BleResultCode::ERR_STALLED, false},
        {kError, GrindAbortReason::MOTOR_FAULT, false, BleResultCode::ERR_MOTOR, false},
        {kError, GrindAbortReason::UPDATE, false, BleResultCode::UPDATE, false},
    };
    for (const Case& c : cases) {
        const BleResultInfo info = ble_result_from_record(record(c.outcome, c.reason, c.stopped));
        TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(c.code), static_cast<int>(info.code), ble_result_code_name(c.code));
        TEST_ASSERT_EQUAL_MESSAGE(c.settled, info.weight_settled, ble_result_code_name(c.code));
    }
}

static void test_result_of_a_time_grind_has_no_weight_target() {
    BleGrindRecord r = record(kSuccess);
    r.time_mode = true;  // a touch or web grind in time mode: its target is seconds
    r.target_time_ms = 7500;
    r.origin = BleOrigin::TOUCH;
    char buf[JGBW_MAX_REPLY_BYTES + 1];
    const size_t n = jgbw_encode_result_broadcast(buf, sizeof(buf), ble_result_from_record(r));
    const std::string text(buf, n);
    TEST_ASSERT_TRUE(text.find("\"target\":0.0") != std::string::npos);
    TEST_ASSERT_TRUE(text.find("7.5") == std::string::npos);
}

static void test_the_result_origin_follows_the_session_that_started_the_grind() {
    TEST_ASSERT_EQUAL(BleOrigin::BLE, ble_origin_of_session(7, 7, 3));
    TEST_ASSERT_EQUAL(BleOrigin::WEB, ble_origin_of_session(3, 7, 3));
    TEST_ASSERT_EQUAL(BleOrigin::TOUCH, ble_origin_of_session(8, 7, 3));
    TEST_ASSERT_EQUAL(BleOrigin::TOUCH, ble_origin_of_session(0, 0, 0));
}

// ---- the result feed: once per finished grind, whoever started it ----
static void test_result_feed_sends_each_grind_once_and_never_replays_an_old_one() {
    BleResultFeed feed;
    feed.reset();
    feed.on_handshake();
    TEST_ASSERT_FALSE(feed.due(true, 4));  // already existed at the handshake: covered by resultSeq and get
    TEST_ASSERT_FALSE(feed.due(true, 4));
    TEST_ASSERT_TRUE(feed.due(true, 5));   // finished while connected
    feed.mark_sent(5);
    TEST_ASSERT_FALSE(feed.due(true, 5));
    TEST_ASSERT_TRUE(feed.due(true, 6));   // the next one, from a touch or web start as well
}

// ---- mailbox: a set and a start are answered by the UI task through the same one-request box ----
static void test_mailbox_carries_the_set_and_the_start_answer() {
    JgbwMailbox box;
    JgbwRequest request = set_request(entry(180), true);
    TEST_ASSERT_TRUE(jgbw_mailbox_submit(&box, request, 100));
    TEST_ASSERT_FALSE(jgbw_mailbox_submit(&box, request, 100));  // one in flight
    JgbwRequest taken;
    TEST_ASSERT_TRUE(jgbw_mailbox_take(&box, &taken, 110, JGBW_UI_REPLY_TIMEOUT_MS));
    TEST_ASSERT_EQUAL(JgbwOp::SET, taken.op);
    TEST_ASSERT_TRUE(taken.select);
    JgbwMailboxResult result;
    result.kind = JgbwReplyKind::PROFILE_SET;
    result.entry = entry(180);
    result.changed = true;
    result.stored = true;
    result.selected = true;
    jgbw_mailbox_complete(&box, result);
    JgbwMailboxResult out;
    TEST_ASSERT_EQUAL(JgbwMailboxWait::DONE, jgbw_mailbox_poll(&box, 120, JGBW_UI_REPLY_TIMEOUT_MS, 2000, &out));
    TEST_ASSERT_EQUAL(JgbwReplyKind::PROFILE_SET, out.kind);
    TEST_ASSERT_TRUE(out.selected);

    JgbwRequest start;
    start.object = JgbwObject::GRIND_RUN;
    start.op = JgbwOp::START;
    start.grams_tenths = 180;
    TEST_ASSERT_TRUE(jgbw_mailbox_submit(&box, start, 200));
    TEST_ASSERT_TRUE(jgbw_mailbox_take(&box, &taken, 210, JGBW_UI_REPLY_TIMEOUT_MS));
    TEST_ASSERT_EQUAL_INT32(180, taken.grams_tenths);
    JgbwMailboxResult accepted;
    accepted.kind = JgbwReplyKind::START;
    accepted.lead_in_ms = JGBW_START_LEAD_IN_MS;
    jgbw_mailbox_complete(&box, accepted);
    TEST_ASSERT_EQUAL(JgbwMailboxWait::DONE, jgbw_mailbox_poll(&box, 220, JGBW_UI_REPLY_TIMEOUT_MS, 2000, &out));
    TEST_ASSERT_EQUAL_UINT32(3000, out.lead_in_ms);
    char buf[JGBW_MAX_REPLY_BYTES + 1];
    const size_t n = jgbw_encode_start(buf, sizeof(buf), out.lead_in_ms);
    TEST_ASSERT_EQUAL_STRING("{\"response\":{\"grindRun\":{\"result\":\"success\",\"data\":{\"leadInMs\":3000}}}}",
                             std::string(buf, n).c_str());
}

void run_jgbw_controller_tests() {
    RUN_TEST(test_store_plan_creates_the_profile_with_dose_only);
    RUN_TEST(test_store_plan_creates_the_profile_with_size_and_rpm);
    RUN_TEST(test_store_plan_unchanged_writes_nothing);
    RUN_TEST(test_store_plan_writes_only_the_part_that_differs);
    RUN_TEST(test_store_plan_clears_what_the_request_leaves_out);
    RUN_TEST(test_store_plan_agrees_with_the_decision_over_a_grid);
    RUN_TEST(test_set_is_rate_limited_only_when_it_changes_something);
    RUN_TEST(test_write_limiter_allows_one_stored_change_per_second);
    RUN_TEST(test_profile_revision_starts_at_zero_and_ignores_the_baseline);
    RUN_TEST(test_profile_revision_counts_every_stored_field_and_existence);
    RUN_TEST(test_profile_revision_never_decreases_and_a_set_that_changes_nothing_does_not_raise_it);
    RUN_TEST(test_profile_revision_ignores_leftovers_of_a_profile_that_does_not_exist);
    RUN_TEST(test_select_waits_on_ready_only_for_a_missing_page_on_a_busy_screen);
    RUN_TEST(test_select_waits_on_a_menu_page_only_while_a_control_is_held);
    RUN_TEST(test_select_never_waits_on_screens_that_refuse_the_set_anyway);
    RUN_TEST(test_set_decisions_equal_the_glink_update_decisions_on_every_screen);
    RUN_TEST(test_select_is_accepted_where_set_is_and_glink_select_differs_only_on_the_menu_and_edit_rows);
    RUN_TEST(test_start_decision_chain_matches_the_glink_order);
    RUN_TEST(test_start_never_looks_at_a_profile);
    RUN_TEST(test_lead_in_text_names_the_grams);
    RUN_TEST(test_lead_in_goes_after_exactly_the_protocol_time);
    RUN_TEST(test_lead_in_is_cancelled_by_touch_stop_and_the_overlay_button);
    RUN_TEST(test_lead_in_is_dropped_when_the_start_is_no_longer_allowed_or_the_link_is_off);
    RUN_TEST(test_a_stop_with_no_lead_in_is_not_kept_for_a_later_start);
    RUN_TEST(test_the_lead_in_excludes_other_starts_in_both_directions);
    RUN_TEST(test_refusal_at_go_opens_the_dialog_only_for_a_start_block);
    RUN_TEST(test_forced_mode_restores_the_user_mode_once_and_only_when_armed);
    RUN_TEST(test_period_of_a_lead_in_carries_the_time_left_and_the_grams);
    RUN_TEST(test_period_of_a_grind_carries_phase_and_target_and_of_a_time_grind_no_target);
    RUN_TEST(test_period_blocked_follows_the_start_block_on_ready);
    RUN_TEST(test_result_broadcast_for_every_origin);
    RUN_TEST(test_result_codes_for_every_outcome);
    RUN_TEST(test_result_of_a_time_grind_has_no_weight_target);
    RUN_TEST(test_the_result_origin_follows_the_session_that_started_the_grind);
    RUN_TEST(test_result_feed_sends_each_grind_once_and_never_replays_an_old_one);
    RUN_TEST(test_mailbox_carries_the_set_and_the_start_answer);
}
