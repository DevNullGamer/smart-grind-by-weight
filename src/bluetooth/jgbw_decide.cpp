#include "jgbw_decide.h"
#include <string.h>

namespace {

struct Refusal {
    BleError code;
    const char* message;
};

constexpr Refusal ACCEPT = {BleError::NONE, ""};
constexpr uint8_t PROFILE_DOSE_INDEX = 3;  // the Profile Dose is profile 3 on the grinder; the protocol never names it

// The table of 7.1, one row per screen state and one column per operation class. `set` is accepted on the READY screen and
// on a menu page (a push may pull the user out of a menu page to the PROFILE page); the GLink table refused that.
Refusal state_refusal(BleScreen screen, JgbwOpClass op) {
    switch (screen) {
        case BleScreen::LEAD_IN:
            if (op == JgbwOpClass::GET) return ACCEPT;
            return {BleError::COMMAND_IN_FLIGHT, jgbw_msg::IN_FLIGHT};
        case BleScreen::UPDATING: return {BleError::UPDATING, jgbw_msg::UPDATING};
        case BleScreen::READY: return ACCEPT;  // start continues with the decide chain
        case BleScreen::MENU:
            if (op == JgbwOpClass::GET || op == JgbwOpClass::SET) return ACCEPT;
            return {BleError::NOT_READY, jgbw_msg::NOT_READY_READY};
        case BleScreen::EDIT:
            if (op == JgbwOpClass::GET) return ACCEPT;
            if (op == JgbwOpClass::SET) return {BleError::EDIT_IN_PROGRESS, jgbw_msg::EDIT_IN_PROGRESS};
            return {BleError::NOT_READY, jgbw_msg::NOT_READY_READY};
        case BleScreen::GRINDING:
        case BleScreen::DONE:
        case BleScreen::OTHER:
            if (op == JgbwOpClass::GET) return ACCEPT;
            return {BleError::NOT_READY,
                    op == JgbwOpClass::SET ? jgbw_msg::NOT_READY_READY_OR_MENU : jgbw_msg::NOT_READY_READY};
        case BleScreen::COUNT: break;
    }
    return {BleError::NOT_READY, jgbw_msg::NOT_READY_READY};
}

// Copies a unit (at most JGBW_GRIND_UNIT_MAX_LEN characters) and terminates it.
void copy_unit(char* dst, const char* src) {
    size_t n = 0;
    while (src[n] != '\0' && n < JGBW_GRIND_UNIT_MAX_LEN) {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
}

bool refuse(BleFailure& f, const Refusal& r, const char* field, int object) {
    return ble_set_failure(f, r.code, r.message, field, object);
}

}  // namespace

JgbwCaps jgbw_device_caps(bool ui_wired) {
    JgbwCaps caps;
    caps.grind_by_weight = ui_wired;
    caps.profile = ui_wired;
    caps.grind_size = ui_wired;
    caps.rpm = ui_wired;
    return caps;
}

bool jgbw_state_check(BleScreen screen, JgbwOpClass op, int object, BleFailure& failure) {
    const Refusal r = state_refusal(screen, op);
    if (r.code == BleError::NONE) return true;
    return refuse(failure, r, "", object);
}

bool jgbw_gate(bool handshaken, bool request_pending, const JgbwRequest& request, BleFailure& failure) {
    const int object = static_cast<int>(request.object);
    if (request.object == JgbwObject::GRIND_RUN && request.op == JgbwOp::STOP) return true;
    if (!handshaken && request.object != JgbwObject::APP_HELLO) {
        return ble_set_failure(failure, BleError::INVALID_STATE, jgbw_msg::HANDSHAKE_REQUIRED, "", object);
    }
    if (request_pending) return ble_set_failure(failure, BleError::BUSY, jgbw_msg::BUSY, "", object);
    return true;
}

JgbwRoute jgbw_route(bool handshaken, bool request_pending, bool update_active, const JgbwRequest& request,
                     BleFailure& failure) {
    if (!jgbw_gate(handshaken, request_pending, request, failure)) return JgbwRoute::REFUSE;
    if (request.object == JgbwObject::APP_HELLO) return JgbwRoute::HANDSHAKE;
    if (request.object == JgbwObject::GRIND_RUN && request.op == JgbwOp::STOP) return JgbwRoute::STOP;
    if (update_active) {
        ble_set_failure(failure, BleError::UPDATING, jgbw_msg::UPDATING, "", static_cast<int>(request.object));
        return JgbwRoute::REFUSE;
    }
    if (request.object == JgbwObject::GRIND_PROFILE && request.op == JgbwOp::GET) return JgbwRoute::READ_PROFILE;
    if (request.object == JgbwObject::GRIND_RESULT) return JgbwRoute::READ_RESULT;
    return JgbwRoute::SUBMIT;
}

bool jgbw_decide_set(BleScreen screen, const JgbwProfileState& current, const JgbwRequest& request,
                     bool write_interval_ok, JgbwSetPlan& plan, BleFailure& failure) {
    const int object = static_cast<int>(JgbwObject::GRIND_PROFILE);
    if (!jgbw_state_check(screen, JgbwOpClass::SET, object, failure)) return false;

    // The resulting profile is exactly the request: absent size, unit and rpm are cleared. The BLE task has already
    // refused a unit without a size; a unit is stored only together with a size.
    BleProfileEntry r;
    r.index = PROFILE_DOSE_INDEX;
    r.dose_tenths = request.dose_tenths;
    r.has_grind_size = request.has_grind_size;
    r.grind_size_tenths = request.has_grind_size ? request.grind_size_tenths : 0;
    if (request.has_grind_size && request.has_grind_unit) copy_unit(r.grind_unit, request.grind_unit);
    r.has_rpm = request.has_rpm;
    r.rpm = request.has_rpm ? request.rpm : 0;

    plan.result = r;
    plan.changed = !current.exists || r.dose_tenths != current.dose_tenths ||
                   r.has_grind_size != current.has_grind_size ||
                   (r.has_grind_size && r.grind_size_tenths != current.grind_size_tenths) ||
                   strcmp(r.grind_unit, current.grind_unit) != 0 || r.has_rpm != current.has_rpm ||
                   (r.has_rpm && r.rpm != current.rpm);
    plan.select_page = request.select && plan.changed;

    if (plan.changed && !write_interval_ok) {
        plan.select_page = false;
        return ble_set_failure(failure, BleError::RATE_LIMITED, jgbw_msg::RATE_LIMITED, "", object);
    }
    return true;
}

BleError jgbw_start_block_error(BleStartBlock block, const char** message) {
    const char* unused = nullptr;
    if (message == nullptr) message = &unused;
    switch (block) {
        case BleStartBlock::NONE: *message = ""; break;
        case BleStartBlock::MOTOR_DISABLED: *message = jgbw_msg::MOTOR_DISABLED; break;
        case BleStartBlock::UPDATE_LOCK: *message = jgbw_msg::UPDATING; break;
        case BleStartBlock::LOAD_CELL_NOT_CONNECTED: *message = jgbw_msg::LOAD_CELL_NOT_CONNECTED; break;
        case BleStartBlock::LOAD_CELL_NO_DATA: *message = jgbw_msg::LOAD_CELL_NO_DATA; break;
        case BleStartBlock::LOAD_CELL_RATE_INVALID: *message = jgbw_msg::LOAD_CELL_RATE_INVALID; break;
        case BleStartBlock::MOTOR_FAULT: *message = jgbw_msg::MOTOR_FAULT; break;
    }
    return ble_start_block_code(block);
}

bool jgbw_decide_start(BleScreen screen, BleStartBlock block, BleFailure& failure) {
    const int object = static_cast<int>(JgbwObject::GRIND_RUN);
    if (!jgbw_state_check(screen, JgbwOpClass::START, object, failure)) return false;  // items 1 to 3
    const char* message = "";
    const BleError code = jgbw_start_block_error(block, &message);
    if (code != BleError::NONE) return ble_set_failure(failure, code, message, "", object);
    return true;
}

JgbwStorePlan jgbw_plan_store(const JgbwProfileState& before, const BleProfileEntry& wanted) {
    JgbwStorePlan plan;
    if (!before.exists) {
        plan.create = true;
        plan.dose = true;
        plan.size = wanted.has_grind_size;
        plan.rpm = wanted.has_rpm;
        return plan;
    }
    plan.dose = wanted.dose_tenths != before.dose_tenths;
    plan.size = wanted.has_grind_size != before.has_grind_size ||
                (wanted.has_grind_size && (wanted.grind_size_tenths != before.grind_size_tenths ||
                                           strcmp(wanted.grind_unit, before.grind_unit) != 0));
    plan.rpm = wanted.has_rpm != before.has_rpm || (wanted.has_rpm && wanted.rpm != before.rpm);
    return plan;
}

bool jgbw_select_must_wait(BleScreen screen, bool page_missing, bool idle_enough, bool menu_input_active) {
    switch (screen) {
        case BleScreen::READY: return page_missing && !idle_enough;
        case BleScreen::MENU: return menu_input_active;
        default: break;  // every other screen refuses the set before this is asked
    }
    return false;
}

bool jgbw_refusal_shows_dialog(BleScreen screen, BleStartBlock block, const BleFailure& failure) {
    if (screen != BleScreen::READY || block == BleStartBlock::NONE) return false;
    // The state checks come before the block in 7.2: a refusal of one of them shows nothing
    return failure.code != BleError::NONE && failure.code == jgbw_start_block_error(block, nullptr);
}
