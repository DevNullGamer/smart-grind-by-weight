#include "ble_vocab.h"

//------------------------------------------------------------------------------
// Names
//------------------------------------------------------------------------------
namespace {

const char* const kErrorNames[] = {"NONE", "INVALID_PARAM", "MISSING_FIELD", "OUT_OF_RANGE", "INVALID_STATE",
                                   "NOT_FOUND", "CONFLICT", "MALFORMED_JSON", "UNKNOWN_OBJECT", "UNKNOWN_OP",
                                   "PAYLOAD_TOO_LARGE", "BUSY", "UI_BUSY", "STORE_FAILED", "RATE_LIMITED",
                                   "PROFILE_READ_ONLY", "EDIT_IN_PROGRESS", "PROFILE_NOT_SET", "NOT_READY",
                                   "UPDATING", "MOTOR_DISABLED", "LOAD_CELL_NOT_CONNECTED", "LOAD_CELL_NO_DATA",
                                   "LOAD_CELL_RATE_INVALID", "COMMAND_IN_FLIGHT"};
static_assert(sizeof(kErrorNames) / sizeof(kErrorNames[0]) == static_cast<size_t>(GlinkError::COUNT),
              "error name table");

const char* const kDevStateNames[] = {"IDLE", "STARTING", "GRINDING", "DONE", "SETTING", "UPDATING", "WARNING", "UNKNOWN"};
const char* const kPhaseNames[] = {"", "INITIALIZING", "SETUP", "TARING", "TARE_CONFIRM", "PREDICTIVE", "PULSE_DECISION",
                                   "PULSE_EXECUTE", "PULSE_SETTLING", "FINAL_SETTLING", "TIME_GRINDING",
                                   "TIME_ADDITIONAL_PULSE", "PRIME", "PRIME_SETTLING", "PURGE_CONFIRM"};
const char* const kResultNames[] = {"OK", "OVERSHOOT", "MAX_PULSES", "TIMEOUT", "ERR_STALLED", "ERR_NO_FLOW", "ERR_SENSOR",
                                    "ERR_TARE", "ERR_MOTOR", "ERR_NEG_WEIGHT", "STOPPED", "UPDATE"};
const char* const kOriginNames[] = {"BLE", "TOUCH", "WEB"};
const char* const kModeNames[] = {"WEIGHT", "TIME"};
const char* const kProfileNames[] = {"SINGLE", "DOUBLE", "CUSTOM", "PROFILE"};

}  // namespace

const char* glink_error_code(GlinkError error) {
    const size_t i = static_cast<size_t>(error);
    return i < static_cast<size_t>(GlinkError::COUNT) ? kErrorNames[i] : "NONE";
}

const char* glink_dev_state_name(GlinkDevState state) {
    const size_t i = static_cast<size_t>(state);
    return i < static_cast<size_t>(GlinkDevState::COUNT) ? kDevStateNames[i] : "UNKNOWN";
}

const char* glink_phase_name(GlinkPhase phase) {
    const size_t i = static_cast<size_t>(phase);
    return i < static_cast<size_t>(GlinkPhase::COUNT) ? kPhaseNames[i] : "";
}

const char* glink_result_code_name(GlinkResultCode code) {
    const size_t i = static_cast<size_t>(code);
    return i < static_cast<size_t>(GlinkResultCode::COUNT) ? kResultNames[i] : "";
}

const char* glink_origin_name(GlinkOrigin origin) {
    const size_t i = static_cast<size_t>(origin);
    return i < static_cast<size_t>(GlinkOrigin::COUNT) ? kOriginNames[i] : "";
}

const char* glink_mode_name(GlinkMode mode) {
    const size_t i = static_cast<size_t>(mode);
    return i < static_cast<size_t>(GlinkMode::COUNT) ? kModeNames[i] : "";
}

const char* glink_profile_name(uint8_t index) { return index < GLINK_PROFILE_COUNT_MAX ? kProfileNames[index] : ""; }

//------------------------------------------------------------------------------
// Refusal record, write interval
//------------------------------------------------------------------------------
bool glink_set_failure(GlinkFailure& f, GlinkError code, const char* message, const char* field, int object) {
    f.code = code;
    f.message = message;
    f.object = object;
    size_t n = 0;
    if (field != nullptr) {
        while (field[n] != '\0' && n < GLINK_FIELD_BUF - 1) {
            f.field[n] = field[n];
            n++;
        }
    }
    f.field[n] = '\0';
    return false;
}

bool glink_write_interval_ok(bool have_last, uint32_t last_store_ms, uint32_t now_ms) {
    return !have_last || static_cast<uint32_t>(now_ms - last_store_ms) >= GLINK_WRITE_MIN_INTERVAL_MS;
}

//------------------------------------------------------------------------------
// devState and blocked (6.1, 6.5)
//------------------------------------------------------------------------------
GlinkError ble_start_block_code(GlinkStartBlock block) {
    switch (block) {
        case GlinkStartBlock::NONE: return GlinkError::NONE;
        case GlinkStartBlock::MOTOR_DISABLED: return GlinkError::MOTOR_DISABLED;
        case GlinkStartBlock::UPDATE_LOCK: return GlinkError::UPDATING;
        case GlinkStartBlock::LOAD_CELL_NOT_CONNECTED: return GlinkError::LOAD_CELL_NOT_CONNECTED;
        case GlinkStartBlock::LOAD_CELL_NO_DATA: return GlinkError::LOAD_CELL_NO_DATA;
        case GlinkStartBlock::LOAD_CELL_RATE_INVALID: return GlinkError::LOAD_CELL_RATE_INVALID;
        case GlinkStartBlock::MOTOR_FAULT: return GlinkError::NOT_READY;  // the protocol has no motor fault code
    }
    return GlinkError::NONE;
}

GlinkDevState glink_dev_state(GlinkScreen screen, GlinkStartBlock block) {
    switch (screen) {
        case GlinkScreen::LEAD_IN: return GlinkDevState::STARTING;
        case GlinkScreen::UPDATING: return GlinkDevState::UPDATING;
        case GlinkScreen::READY: return block == GlinkStartBlock::NONE ? GlinkDevState::IDLE : GlinkDevState::WARNING;
        case GlinkScreen::MENU:
        case GlinkScreen::EDIT:
        case GlinkScreen::OTHER: return GlinkDevState::SETTING;
        case GlinkScreen::GRINDING: return GlinkDevState::GRINDING;
        case GlinkScreen::DONE: return GlinkDevState::DONE;
        case GlinkScreen::COUNT: break;
    }
    return GlinkDevState::UNKNOWN;
}

GlinkError glink_blocked(GlinkDevState state, GlinkStartBlock block) {
    switch (state) {
        case GlinkDevState::IDLE: return GlinkError::NONE;
        case GlinkDevState::STARTING: return GlinkError::COMMAND_IN_FLIGHT;
        case GlinkDevState::UPDATING: return GlinkError::UPDATING;
        case GlinkDevState::WARNING: return ble_start_block_code(block);
        case GlinkDevState::GRINDING:
        case GlinkDevState::DONE:
        case GlinkDevState::SETTING:
        case GlinkDevState::UNKNOWN:
        case GlinkDevState::COUNT: break;
    }
    return GlinkError::NOT_READY;
}
