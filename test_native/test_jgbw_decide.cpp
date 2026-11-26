#include <unity.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include "bluetooth/jgbw_decide.h"
#include "bluetooth/ble_frame.h"
#include "bluetooth/glink_decide.h"
#include "jgbw_vectors.h"

// Host tests of the jaapp-gbw decisions (src/bluetooth/jgbw_decide.*): the state table of 7.1 (against the vectors), the BLE-task
// routing (handshake gate, stop, update), the grindProfile set plan (replace and clear, compare-first, rate limit, select) and
// the start order of 7.2. The request/response pairs of the vectors are replayed through the parser, the router, the decisions
// and the encoders, so the bytes of every answer the grinder gives are checked.

static const JgbwCaps ALL = {true, true, true, true};

static BleScreen screen_from_name(const std::string& n) {
    static const char* const names[] = {"LEAD_IN", "UPDATING", "READY", "MENU", "EDIT", "GRINDING", "DONE", "OTHER"};
    for (int i = 0; i < 8; i++) {
        if (n == names[i]) return static_cast<BleScreen>(i);
    }
    TEST_FAIL_MESSAGE(n.c_str());
    return BleScreen::OTHER;
}

static JgbwRequest request_of(JgbwObject o, JgbwOp op) {
    JgbwRequest r;
    r.object = o;
    r.op = op;
    return r;
}

// ---- 7.1: every cell of the table ----
static void test_state_table_matches_vectors() {
    const JJson& rows = jgbw_vectors().at("write_rules");
    TEST_ASSERT_EQUAL_UINT32(static_cast<size_t>(BleScreen::COUNT), rows.a.size());
    const char* const cols[] = {"get", "set", "start"};
    for (const JJson& row : rows.a) {
        const BleScreen screen = screen_from_name(row.at("state").s);
        for (int c = 0; c < 3; c++) {
            const std::string want = row.at(cols[c]).s;
            BleFailure f;
            const bool ok = jgbw_state_check(screen, static_cast<JgbwOpClass>(c), 2, f);
            const std::string label = row.at("state").s + "/" + cols[c];
            if (want == "accept" || want == "decide") {
                TEST_ASSERT_TRUE_MESSAGE(ok, label.c_str());
            } else {
                TEST_ASSERT_FALSE_MESSAGE(ok, label.c_str());
                TEST_ASSERT_EQUAL_STRING_MESSAGE(want.c_str(), ble_error_code(f.code), label.c_str());
                TEST_ASSERT_EQUAL_INT(2, f.object);
                TEST_ASSERT_TRUE(f.message[0] != '\0');
            }
        }
    }
}

static void test_state_check_out_of_range_screen_refuses() {
    BleFailure f;
    TEST_ASSERT_FALSE(jgbw_state_check(BleScreen::COUNT, JgbwOpClass::GET, 1, f));
    TEST_ASSERT_EQUAL(BleError::NOT_READY, f.code);
}

// The one rule that differs from the GLink table: a menu page takes a set (and so a select).
static void test_menu_page_takes_a_set_but_never_a_start() {
    BleFailure f;
    TEST_ASSERT_TRUE(jgbw_state_check(BleScreen::MENU, JgbwOpClass::SET, 1, f));
    TEST_ASSERT_FALSE(jgbw_state_check(BleScreen::MENU, JgbwOpClass::START, 2, f));
    TEST_ASSERT_EQUAL(BleError::NOT_READY, f.code);
    TEST_ASSERT_FALSE(jgbw_state_check(BleScreen::EDIT, JgbwOpClass::SET, 1, f));
    TEST_ASSERT_EQUAL(BleError::EDIT_IN_PROGRESS, f.code);
    for (BleScreen s : {BleScreen::GRINDING, BleScreen::DONE, BleScreen::OTHER}) {
        TEST_ASSERT_FALSE(jgbw_state_check(s, JgbwOpClass::SET, 1, f));
        TEST_ASSERT_EQUAL(BleError::NOT_READY, f.code);
    }
    TEST_ASSERT_FALSE(jgbw_state_check(BleScreen::LEAD_IN, JgbwOpClass::SET, 1, f));
    TEST_ASSERT_EQUAL(BleError::COMMAND_IN_FLIGHT, f.code);
    TEST_ASSERT_FALSE(jgbw_state_check(BleScreen::UPDATING, JgbwOpClass::SET, 1, f));
    TEST_ASSERT_EQUAL(BleError::UPDATING, f.code);
}

// ---- gate and routing ----
static void test_gate() {
    BleFailure f;
    // appHello passes before the handshake; stop passes always, even while a request is pending.
    TEST_ASSERT_TRUE(jgbw_gate(false, false, request_of(JgbwObject::APP_HELLO, JgbwOp::HANDSHAKE), f));
    TEST_ASSERT_TRUE(jgbw_gate(false, true, request_of(JgbwObject::GRIND_RUN, JgbwOp::STOP), f));
    TEST_ASSERT_TRUE(jgbw_gate(true, true, request_of(JgbwObject::GRIND_RUN, JgbwOp::STOP), f));
    // Everything else needs the handshake first (INVALID_STATE wins over BUSY) ...
    for (JgbwObject o : {JgbwObject::GRIND_PROFILE, JgbwObject::GRIND_RUN, JgbwObject::GRIND_RESULT}) {
        BleFailure g;
        TEST_ASSERT_FALSE(jgbw_gate(false, true, request_of(o, JgbwOp::GET), g));
        TEST_ASSERT_EQUAL(BleError::INVALID_STATE, g.code);
        TEST_ASSERT_EQUAL_INT(static_cast<int>(o), g.object);
    }
    // ... and a second request while one is pending is BUSY.
    TEST_ASSERT_FALSE(jgbw_gate(true, true, request_of(JgbwObject::GRIND_PROFILE, JgbwOp::GET), f));
    TEST_ASSERT_EQUAL(BleError::BUSY, f.code);
    TEST_ASSERT_FALSE(jgbw_gate(true, true, request_of(JgbwObject::GRIND_RUN, JgbwOp::START), f));
    TEST_ASSERT_EQUAL(BleError::BUSY, f.code);
    TEST_ASSERT_TRUE(jgbw_gate(true, false, request_of(JgbwObject::GRIND_PROFILE, JgbwOp::GET), f));
    // A repeated appHello while one is pending is BUSY too.
    TEST_ASSERT_FALSE(jgbw_gate(true, true, request_of(JgbwObject::APP_HELLO, JgbwOp::HANDSHAKE), f));
    TEST_ASSERT_EQUAL(BleError::BUSY, f.code);
}

static void test_route_of_every_request() {
    BleFailure f;
    const JgbwRequest hello = request_of(JgbwObject::APP_HELLO, JgbwOp::HANDSHAKE);
    const JgbwRequest stop = request_of(JgbwObject::GRIND_RUN, JgbwOp::STOP);
    const JgbwRequest start = request_of(JgbwObject::GRIND_RUN, JgbwOp::START);
    const JgbwRequest set = request_of(JgbwObject::GRIND_PROFILE, JgbwOp::SET);
    const JgbwRequest get = request_of(JgbwObject::GRIND_PROFILE, JgbwOp::GET);
    const JgbwRequest result = request_of(JgbwObject::GRIND_RESULT, JgbwOp::GET);
    TEST_ASSERT_EQUAL(JgbwRoute::HANDSHAKE, jgbw_route(false, false, false, hello, f));
    TEST_ASSERT_EQUAL(JgbwRoute::HANDSHAKE, jgbw_route(true, false, true, hello, f));  // also during an update
    TEST_ASSERT_EQUAL(JgbwRoute::READ_PROFILE, jgbw_route(true, false, false, get, f));
    TEST_ASSERT_EQUAL(JgbwRoute::READ_RESULT, jgbw_route(true, false, false, result, f));
    TEST_ASSERT_EQUAL(JgbwRoute::SUBMIT, jgbw_route(true, false, false, set, f));
    TEST_ASSERT_EQUAL(JgbwRoute::SUBMIT, jgbw_route(true, false, false, start, f));
    // A stop is routed in every situation: before the handshake, with a request pending, during an update.
    for (bool handshaken : {false, true}) {
        for (bool pending : {false, true}) {
            for (bool update : {false, true}) {
                TEST_ASSERT_EQUAL(JgbwRoute::STOP, jgbw_route(handshaken, pending, update, stop, f));
            }
        }
    }
    // Before the handshake everything else is INVALID_STATE; pending is BUSY; an update is UPDATING.
    TEST_ASSERT_EQUAL(JgbwRoute::REFUSE, jgbw_route(false, false, false, set, f));
    TEST_ASSERT_EQUAL(BleError::INVALID_STATE, f.code);
    TEST_ASSERT_EQUAL(JgbwRoute::REFUSE, jgbw_route(true, true, false, get, f));
    TEST_ASSERT_EQUAL(BleError::BUSY, f.code);
    for (const JgbwRequest* r : {&get, &result, &set, &start}) {
        TEST_ASSERT_EQUAL(JgbwRoute::REFUSE, jgbw_route(true, false, true, *r, f));
        TEST_ASSERT_EQUAL(BleError::UPDATING, f.code);
        TEST_ASSERT_EQUAL_INT(static_cast<int>(r->object), f.object);
    }
}

// The firmware advertises a capability only when the UI task answers jaapp-gbw requests (BLE_JGBW_UI_WIRED).
static void test_device_caps_follow_the_ui_gate() {
    const JgbwCaps off = jgbw_device_caps(false);
    TEST_ASSERT_FALSE(off.grind_by_weight);
    TEST_ASSERT_FALSE(off.profile);
    TEST_ASSERT_FALSE(off.grind_size);
    TEST_ASSERT_FALSE(off.rpm);
    const JgbwCaps on = jgbw_device_caps(true);
    TEST_ASSERT_TRUE(on.grind_by_weight && on.profile && on.grind_size && on.rpm);
    // the build's own setting
    const JgbwCaps built = jgbw_device_caps(BLE_JGBW_UI_WIRED != 0);
    TEST_ASSERT_EQUAL(BLE_JGBW_UI_WIRED != 0, built.grind_by_weight);
    TEST_ASSERT_EQUAL(BLE_JGBW_UI_WIRED != 0, built.profile);
    // with the gate closed, a client that ignores baseInfo is still refused by the parser
    JgbwRequest req;
    BleFailure f;
    const char* start = "{\"request\":{\"grindRun\":{\"op\":\"start\",\"grams\":18.0}}}";
    TEST_ASSERT_FALSE(jgbw_parse_request(start, strlen(start), off, req, f));
    TEST_ASSERT_EQUAL(BleError::UNKNOWN_OP, f.code);
}

// ---- 7.3 ----
static void test_write_interval() {
    TEST_ASSERT_TRUE(ble_write_interval_ok(false, 0, 0));
    TEST_ASSERT_FALSE(ble_write_interval_ok(true, 5000, 5000));
    TEST_ASSERT_FALSE(ble_write_interval_ok(true, 5000, 5999));
    TEST_ASSERT_TRUE(ble_write_interval_ok(true, 5000, 5000 + JGBW_WRITE_MIN_INTERVAL_MS));
    // Clock wrap: 0xFFFFFF00 to 0x00000100 is 512 ms, to 0x00000300 is 1024 ms.
    TEST_ASSERT_FALSE(ble_write_interval_ok(true, 0xFFFFFF00u, 0x100u));
    TEST_ASSERT_TRUE(ble_write_interval_ok(true, 0xFFFFFF00u, 0x300u));
}

// ---- 7.2 start order ----
static void test_start_order_matches_vectors() {
    const JJson& order = jgbw_vectors().at("start_order");
    TEST_ASSERT_EQUAL_UINT32(8, order.a.size());
    struct Step {
        BleScreen screen;
        BleStartBlock block;
    };
    // Conditions that trigger refusal number i (0 based) of 7.2: the three state checks, then the start block in the
    // order the grinder checks it.
    const Step triggers[] = {
        {BleScreen::LEAD_IN, BleStartBlock::NONE},
        {BleScreen::UPDATING, BleStartBlock::NONE},
        {BleScreen::MENU, BleStartBlock::NONE},
        {BleScreen::READY, BleStartBlock::MOTOR_DISABLED},
        {BleScreen::READY, BleStartBlock::UPDATE_LOCK},
        {BleScreen::READY, BleStartBlock::LOAD_CELL_NOT_CONNECTED},
        {BleScreen::READY, BleStartBlock::LOAD_CELL_NO_DATA},
        {BleScreen::READY, BleStartBlock::LOAD_CELL_RATE_INVALID},
    };
    for (size_t i = 0; i < order.a.size(); i++) {
        BleFailure f;
        TEST_ASSERT_FALSE(jgbw_decide_start(triggers[i].screen, triggers[i].block, f));
        TEST_ASSERT_EQUAL_STRING_MESSAGE(order.a[i].s.c_str(), ble_error_code(f.code), order.a[i].s.c_str());
        TEST_ASSERT_EQUAL_INT(static_cast<int>(JgbwObject::GRIND_RUN), f.object);
    }
    // The state checks come before the start block: a blocked grinder on a menu page is NOT_READY, not MOTOR_DISABLED.
    BleFailure f;
    TEST_ASSERT_FALSE(jgbw_decide_start(BleScreen::MENU, BleStartBlock::MOTOR_DISABLED, f));
    TEST_ASSERT_EQUAL(BleError::NOT_READY, f.code);
    TEST_ASSERT_FALSE(jgbw_decide_start(BleScreen::LEAD_IN, BleStartBlock::LOAD_CELL_NO_DATA, f));
    TEST_ASSERT_EQUAL(BleError::COMMAND_IN_FLIGHT, f.code);
    // A latched motor fault is the first start block, answered NOT_READY with its own text.
    TEST_ASSERT_FALSE(jgbw_decide_start(BleScreen::READY, BleStartBlock::MOTOR_FAULT, f));
    TEST_ASSERT_EQUAL(BleError::NOT_READY, f.code);
    TEST_ASSERT_EQUAL_STRING("motor fault, restart the grinder", f.message);
    TEST_ASSERT_EQUAL_STRING("", f.field);
    TEST_ASSERT_TRUE(jgbw_decide_start(BleScreen::READY, BleStartBlock::NONE, f));
}

static void test_start_block_error() {
    const char* msg = nullptr;
    TEST_ASSERT_EQUAL(BleError::NONE, jgbw_start_block_error(BleStartBlock::NONE, &msg));
    TEST_ASSERT_EQUAL_STRING("", msg);
    TEST_ASSERT_EQUAL(BleError::MOTOR_DISABLED, jgbw_start_block_error(BleStartBlock::MOTOR_DISABLED, &msg));
    TEST_ASSERT_EQUAL_STRING("motor disabled", msg);
    TEST_ASSERT_EQUAL(BleError::UPDATING, jgbw_start_block_error(BleStartBlock::UPDATE_LOCK, nullptr));
    // Every blocked value of the vectors is the code of a start block or of a screen state.
    for (const JJson& b : jgbw_vectors().at("blocked").a) {
        bool found = b.s == "NOT_READY" || b.s == "COMMAND_IN_FLIGHT";
        for (int i = 1; i <= static_cast<int>(BleStartBlock::MOTOR_FAULT); i++) {
            found = found || b.s == ble_error_code(jgbw_start_block_error(static_cast<BleStartBlock>(i), &msg));
        }
        TEST_ASSERT_TRUE_MESSAGE(found, b.s.c_str());
    }
}

// The neutral helper the shared blocked mapping and the jaapp-gbw texts use equals the GLink code for every start block
static void test_start_block_code_equals_the_glink_one() {
    const char* msg = nullptr;
    for (int b = 0; b <= static_cast<int>(BleStartBlock::MOTOR_FAULT); b++) {
        const BleStartBlock block = static_cast<BleStartBlock>(b);
        TEST_ASSERT_EQUAL(glink_start_block_error(block, &msg), ble_start_block_code(block));
        TEST_ASSERT_EQUAL(glink_start_block_error(block, &msg), jgbw_start_block_error(block, &msg));
    }
}

// ---- devState and blocked (6.1, 6.5): `blocked` is the code a start would return right now ----
static void test_blocked_equals_the_start_refusal_on_every_screen() {
    for (int s = 0; s < static_cast<int>(BleScreen::COUNT); s++) {
        for (int b = 0; b <= static_cast<int>(BleStartBlock::MOTOR_FAULT); b++) {
            const BleScreen screen = static_cast<BleScreen>(s);
            const BleStartBlock block = static_cast<BleStartBlock>(b);
            BleFailure f;
            const BleError blocked = ble_blocked(ble_dev_state(screen, block), block);
            if (jgbw_decide_start(screen, block, f)) {
                TEST_ASSERT_EQUAL(BleError::NONE, blocked);
            } else {
                TEST_ASSERT_EQUAL_MESSAGE(f.code, blocked, "blocked equals the start refusal");
            }
        }
    }
    TEST_ASSERT_EQUAL(BleError::NOT_READY, ble_blocked(BleDevState::UNKNOWN, BleStartBlock::NONE));
    TEST_ASSERT_EQUAL(BleError::NOT_READY, ble_blocked(BleDevState::DONE, BleStartBlock::MOTOR_DISABLED));
}

// ---- set ----
static JgbwProfileState state_with(int32_t dose, bool size, int32_t size10, const char* unit, bool rpm, int32_t rpm_value) {
    JgbwProfileState s;
    s.exists = true;
    s.dose_tenths = dose;
    s.has_grind_size = size;
    s.grind_size_tenths = size10;
    snprintf(s.grind_unit, sizeof(s.grind_unit), "%s", unit);
    s.has_rpm = rpm;
    s.rpm = rpm_value;
    return s;
}

static JgbwRequest set_of(int32_t dose, bool size, int32_t size10, const char* unit, bool rpm, int32_t rpm_value,
                          bool select = false) {
    JgbwRequest r = request_of(JgbwObject::GRIND_PROFILE, JgbwOp::SET);
    r.dose_tenths = dose;
    r.has_grind_size = size;
    r.grind_size_tenths = size10;
    r.has_grind_unit = unit[0] != '\0';
    snprintf(r.grind_unit, sizeof(r.grind_unit), "%s", unit);
    r.has_rpm = rpm;
    r.rpm = rpm_value;
    r.select = select;
    return r;
}

static void test_set_replaces_the_whole_profile() {
    JgbwSetPlan plan;
    BleFailure f;
    const JgbwProfileState cur = state_with(180, true, 145, "um", true, 600);
    // A dose-only set clears size, unit and rpm (absent means none).
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(200, false, 0, "", false, 0), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    TEST_ASSERT_EQUAL_INT32(200, plan.result.dose_tenths);
    TEST_ASSERT_FALSE(plan.result.has_grind_size);
    TEST_ASSERT_EQUAL_STRING("", plan.result.grind_unit);
    TEST_ASSERT_FALSE(plan.result.has_rpm);
    TEST_ASSERT_EQUAL_UINT8(3, plan.result.index);
    // Size and unit without the rpm: the rpm is cleared.
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(180, true, 145, "um", false, 0), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    TEST_ASSERT_TRUE(plan.result.has_grind_size);
    TEST_ASSERT_EQUAL_STRING("um", plan.result.grind_unit);
    TEST_ASSERT_FALSE(plan.result.has_rpm);
    // The rpm without size: size and unit are cleared, the rpm stays.
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(180, false, 0, "", true, 600), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    TEST_ASSERT_FALSE(plan.result.has_grind_size);
    TEST_ASSERT_EQUAL_STRING("", plan.result.grind_unit);
    TEST_ASSERT_TRUE(plan.result.has_rpm);
    TEST_ASSERT_EQUAL_INT32(600, plan.result.rpm);
    // A size without a unit clears the unit; a size of 0.0 is a size, not none; an rpm of 0 is a value.
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(180, true, 145, "", true, 600), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    TEST_ASSERT_TRUE(plan.result.has_grind_size);
    TEST_ASSERT_EQUAL_STRING("", plan.result.grind_unit);
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, state_with(180, false, 0, "", false, 0), set_of(180, true, 0, "", true, 0), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    TEST_ASSERT_TRUE(plan.result.has_grind_size);
    TEST_ASSERT_TRUE(plan.result.has_rpm);
    // A unit is stored only with a size (the parser refuses the other case; the plan does not invent one).
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, state_with(180, false, 0, "", false, 0), set_of(180, false, 0, "um", false, 0), true, plan, f));
    TEST_ASSERT_EQUAL_STRING("", plan.result.grind_unit);
    TEST_ASSERT_FALSE(plan.changed);
}

static void test_set_compare_first_and_rate_limit() {
    JgbwSetPlan plan;
    BleFailure f;
    const JgbwProfileState cur = state_with(180, true, 145, "um", true, 600);
    // Identical values: success, nothing changed, never rate limited, nothing shown even with select.
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(180, true, 145, "um", true, 600, true), false, plan, f));
    TEST_ASSERT_FALSE(plan.changed);
    TEST_ASSERT_FALSE(plan.select_page);
    // A change within the interval is RATE_LIMITED and shows nothing.
    TEST_ASSERT_FALSE(jgbw_decide_set(BleScreen::READY, cur, set_of(190, true, 145, "um", true, 600, true), false, plan, f));
    TEST_ASSERT_EQUAL(BleError::RATE_LIMITED, f.code);
    TEST_ASSERT_FALSE(plan.select_page);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(JgbwObject::GRIND_PROFILE), f.object);
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(190, true, 145, "um", true, 600), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    // Every single field counts as a change.
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(180, true, 146, "um", true, 600), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(180, true, 145, "clicks", true, 600), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(180, true, 145, "um", true, 601), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    // Creating always changes.
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, JgbwProfileState(), set_of(180, false, 0, "", false, 0), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    // A leftover value of a missing profile is not a "current" value.
    JgbwProfileState ghost = state_with(180, false, 0, "", false, 0);
    ghost.exists = false;
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, ghost, set_of(180, false, 0, "", false, 0), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
}

static void test_set_select_follows_a_stored_change_only() {
    JgbwSetPlan plan;
    BleFailure f;
    const JgbwProfileState cur = state_with(180, false, 0, "", false, 0);
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(190, false, 0, "", false, 0, true), true, plan, f));
    TEST_ASSERT_TRUE(plan.select_page);
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::READY, cur, set_of(190, false, 0, "", false, 0, false), true, plan, f));
    TEST_ASSERT_FALSE(plan.select_page);
    // From a menu page too (a push may pull the user out of a menu page to the PROFILE page).
    TEST_ASSERT_TRUE(jgbw_decide_set(BleScreen::MENU, cur, set_of(190, false, 0, "", false, 0, true), true, plan, f));
    TEST_ASSERT_TRUE(plan.changed);
    TEST_ASSERT_TRUE(plan.select_page);
}

static void test_set_state_rules_come_first() {
    JgbwSetPlan plan;
    BleFailure f;
    const JgbwProfileState cur = state_with(180, true, 145, "um", true, 600);
    const JgbwRequest change = set_of(190, true, 145, "um", true, 600, true);
    const struct {
        BleScreen screen;
        BleError code;
    } cases[] = {
        {BleScreen::EDIT, BleError::EDIT_IN_PROGRESS}, {BleScreen::GRINDING, BleError::NOT_READY},
        {BleScreen::DONE, BleError::NOT_READY},        {BleScreen::OTHER, BleError::NOT_READY},
        {BleScreen::LEAD_IN, BleError::COMMAND_IN_FLIGHT}, {BleScreen::UPDATING, BleError::UPDATING},
    };
    for (const auto& c : cases) {
        // also when the rate limit would refuse as well
        TEST_ASSERT_FALSE(jgbw_decide_set(c.screen, cur, change, false, plan, f));
        TEST_ASSERT_EQUAL(c.code, f.code);
        TEST_ASSERT_FALSE(plan.select_page);
    }
}

// ---- the vectors replayed: parse, route, decide, encode ----
struct Scenario {
    BleScreen screen = BleScreen::READY;
    JgbwProfileState profile = state_with(180, true, 145, "um", true, 600);  // the default of states that name none
    bool rate_ok = true;
    BleStartBlock block = BleStartBlock::NONE;
    bool store_fails = false;
};

static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// The profile of "Profile Dose = 18.0 g 14.5 um 600 rpm" style state texts
static JgbwProfileState profile_from_state(const std::string& state) {
    if (has(state, "no Profile Dose")) return JgbwProfileState();
    const size_t at = state.find("Profile Dose = ");
    if (at == std::string::npos) return state_with(180, true, 145, "um", true, 600);
    std::vector<std::string> tokens;
    size_t i = at + strlen("Profile Dose = ");
    while (i < state.size()) {
        size_t j = state.find(' ', i);
        if (j == std::string::npos) j = state.size();
        if (j > i) tokens.push_back(state.substr(i, j - i));
        i = j + 1;
    }
    // tokens: <dose> g [<size> <unit>] [<rpm> rpm]
    TEST_ASSERT_TRUE(tokens.size() >= 2 && tokens[1] == "g");
    JgbwProfileState p = state_with(static_cast<int32_t>(atof(tokens[0].c_str()) * 10 + 0.5), false, 0, "", false, 0);
    std::vector<std::string> rest(tokens.begin() + 2, tokens.end());
    if (rest.size() >= 2 && rest.back() == "rpm") {
        p.has_rpm = true;
        p.rpm = atoi(rest[rest.size() - 2].c_str());
        rest.resize(rest.size() - 2);
    }
    if (rest.size() == 2) {
        p.has_grind_size = true;
        p.grind_size_tenths = static_cast<int32_t>(atof(rest[0].c_str()) * 10 + 0.5);
        snprintf(p.grind_unit, sizeof(p.grind_unit), "%s", rest[1].c_str());
    }
    return p;
}

static Scenario scenario_from_state(const std::string& state) {
    Scenario s;
    if (has(state, "update in progress")) s.screen = BleScreen::UPDATING;
    else if (has(state, "lead-in running")) s.screen = BleScreen::LEAD_IN;
    else if (has(state, "MENU page")) s.screen = BleScreen::MENU;
    else if (has(state, "GRINDING")) s.screen = BleScreen::GRINDING;
    else if (has(state, "grind-complete")) s.screen = BleScreen::DONE;
    else if (has(state, "calibration or a dialog")) s.screen = BleScreen::OTHER;
    else if (has(state, "edit screen")) s.screen = BleScreen::EDIT;
    s.profile = profile_from_state(state);
    if (has(state, "a stored change 300 ms ago")) s.rate_ok = false;
    if (has(state, "board not established")) s.block = BleStartBlock::MOTOR_DISABLED;
    else if (has(state, "load cell not connected")) s.block = BleStartBlock::LOAD_CELL_NOT_CONNECTED;
    else if (has(state, "load cell sends no data")) s.block = BleStartBlock::LOAD_CELL_NO_DATA;
    else if (has(state, "load cell rate invalid")) s.block = BleStartBlock::LOAD_CELL_RATE_INVALID;
    if (has(state, "flash write fails")) s.store_fails = true;
    return s;
}

static JgbwCaps caps_of_pair(const JJson& pair) {
    JgbwCaps caps = ALL;
    if (const JJson* c = pair.find("caps")) {
        if (const JJson* v = c->find("grindByWeight")) caps.grind_by_weight = v->b;
        if (const JJson* v = c->find("profile")) caps.profile = v->b;
        if (const JJson* v = c->find("grindSize")) caps.grind_size = v->b;
        if (const JJson* v = c->find("rpm")) caps.rpm = v->b;
    }
    return caps;
}

static std::string failure_text(const BleFailure& f) {
    char out[JGBW_MAX_REPLY_BYTES];
    const size_t n = jgbw_encode_failure(out, sizeof(out), f);
    TEST_ASSERT_TRUE(n > 0);
    return std::string(out, n);
}

static void test_pairs_replayed_through_parser_router_decisions_and_encoders() {
    const JJson& pairs = jgbw_vectors().at("pairs");
    TEST_ASSERT_TRUE(pairs.a.size() > 100);
    size_t checked = 0;
    size_t reads = 0;  // grindProfile get / grindResult get of the UI layer: served from the snapshot (test_jgbw_gate.cpp)
    for (const JJson& pair : pairs.a) {
        const std::string name = pair.at("name").s;
        const std::string layer = pair.at("layer").s;
        const std::string state = pair.at("state").s;
        const char* label = name.c_str();
        const JJson& req_node = pair.at("request");

        if (req_node.is_null()) {  // an oversize first fragment: answered by the reassembler, then the fixed error
            uint8_t store[JGBW_MAX_REQUEST_BYTES];
            BleReassembler r(store, sizeof(store));
            const std::string hex = pair.at("request_frames").a[0].s;
            std::vector<uint8_t> pkt;
            for (size_t i = 0; i + 1 < hex.size(); i += 2) pkt.push_back(static_cast<uint8_t>(strtoul(hex.substr(i, 2).c_str(), nullptr, 16)));
            TEST_ASSERT_EQUAL_MESSAGE(BleFragmentResult::PAYLOAD_TOO_LARGE, r.feed(pkt.data(), pkt.size(), 0), label);
            char out[JGBW_MAX_REPLY_BYTES];
            const size_t n = jgbw_encode_error(out, sizeof(out), -1, BleError::PAYLOAD_TOO_LARGE, jgbw_msg::TOO_LARGE, nullptr);
            TEST_ASSERT_EQUAL_STRING_MESSAGE(pair.at("response").s.c_str(), std::string(out, n).c_str(), label);
            checked++;
            continue;
        }

        const std::string& text = req_node.s;
        JgbwRequest req;
        BleFailure f;
        const bool parsed = jgbw_parse_request(text.data(), text.size(), caps_of_pair(pair), req, f);
        const bool handshaken = state.rfind("connected", 0) != 0;  // "connected, ..." = no appHello yet
        const bool pending = has(state, "still being processed");
        const bool updating = has(state, "update in progress");
        const std::string want = pair.at("response").is_null() ? std::string() : pair.at("response").s;

        if (layer == "stop") {
            TEST_ASSERT_TRUE_MESSAGE(parsed, label);
            TEST_ASSERT_EQUAL_MESSAGE(JgbwRoute::STOP, jgbw_route(handshaken, pending, updating, req, f), label);
            char out[JGBW_MAX_REPLY_BYTES];
            const size_t n = jgbw_encode_stop(out, sizeof(out));
            TEST_ASSERT_EQUAL_STRING_MESSAGE(want.c_str(), std::string(out, n).c_str(), label);
        } else if (!parsed) {  // layers "ble" and "envelope": the field checks answer before the gate
            TEST_ASSERT_EQUAL_STRING_MESSAGE(want.c_str(), failure_text(f).c_str(), label);
        } else {
            const JgbwRoute route = jgbw_route(handshaken, pending, updating, req, f);
            if (route == JgbwRoute::REFUSE) {  // the handshake gate and the pending rule
                TEST_ASSERT_EQUAL_STRING_MESSAGE(want.c_str(), failure_text(f).c_str(), label);
            } else if (route == JgbwRoute::HANDSHAKE) {
                TEST_ASSERT_TRUE_MESSAGE(pair.at("response").is_null() && pair.at("broadcasts").a.size() == 2, label);
            } else if (name == "envelope_ui_busy") {
                char out[JGBW_MAX_REPLY_BYTES];
                const size_t n = jgbw_encode_error(out, sizeof(out), static_cast<int>(req.object), BleError::UI_BUSY, jgbw_msg::UI_BUSY, nullptr);
                TEST_ASSERT_EQUAL_STRING_MESSAGE(want.c_str(), std::string(out, n).c_str(), label);
            } else if (route == JgbwRoute::READ_PROFILE || route == JgbwRoute::READ_RESULT) {
                reads++;
                continue;
            } else {
                // SUBMIT: the UI task decides from the scenario of the state text
                TEST_ASSERT_EQUAL_MESSAGE(JgbwRoute::SUBMIT, route, label);
                const Scenario sc = scenario_from_state(state);
                char out[JGBW_MAX_REPLY_BYTES];
                size_t n = 0;
                BleFailure df;
                if (req.op == JgbwOp::START) {
                    if (!jgbw_decide_start(sc.screen, sc.block, df)) {
                        n = jgbw_encode_failure(out, sizeof(out), df);
                    } else {
                        n = jgbw_encode_start(out, sizeof(out), JGBW_START_LEAD_IN_MS);
                    }
                } else {
                    JgbwSetPlan plan;
                    if (!jgbw_decide_set(sc.screen, sc.profile, req, sc.rate_ok, plan, df)) {
                        n = jgbw_encode_failure(out, sizeof(out), df);
                    } else if (plan.changed && sc.store_fails) {
                        n = jgbw_encode_error(out, sizeof(out), static_cast<int>(JgbwObject::GRIND_PROFILE), BleError::STORE_FAILED,
                                              jgbw_msg::STORE_FAILED, nullptr);
                    } else {
                        n = jgbw_encode_profile_set(out, sizeof(out), plan.result, plan.changed, plan.changed, plan.select_page);
                    }
                }
                TEST_ASSERT_EQUAL_STRING_MESSAGE(want.c_str(), std::string(out, n).c_str(), label);
            }
        }
        checked++;
    }
    TEST_ASSERT_EQUAL_UINT32(pairs.a.size(), checked + reads);
    TEST_ASSERT_EQUAL_UINT32(8, reads);
    TEST_ASSERT_TRUE(checked > 100);
}

void run_jgbw_decide_tests() {
    RUN_TEST(test_state_table_matches_vectors);
    RUN_TEST(test_state_check_out_of_range_screen_refuses);
    RUN_TEST(test_menu_page_takes_a_set_but_never_a_start);
    RUN_TEST(test_gate);
    RUN_TEST(test_route_of_every_request);
    RUN_TEST(test_device_caps_follow_the_ui_gate);
    RUN_TEST(test_write_interval);
    RUN_TEST(test_start_order_matches_vectors);
    RUN_TEST(test_start_block_error);
    RUN_TEST(test_start_block_code_equals_the_glink_one);
    RUN_TEST(test_blocked_equals_the_start_refusal_on_every_screen);
    RUN_TEST(test_set_replaces_the_whole_profile);
    RUN_TEST(test_set_compare_first_and_rate_limit);
    RUN_TEST(test_set_select_follows_a_stored_change_only);
    RUN_TEST(test_set_state_rules_come_first);
    RUN_TEST(test_pairs_replayed_through_parser_router_decisions_and_encoders);
}
