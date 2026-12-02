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
static_assert(sizeof(kErrorNames) / sizeof(kErrorNames[0]) == static_cast<size_t>(BleError::COUNT),
              "error name table");

const char* const kDevStateNames[] = {"IDLE", "STARTING", "GRINDING", "DONE", "SETTING", "UPDATING", "WARNING", "UNKNOWN"};
const char* const kPhaseNames[] = {"", "INITIALIZING", "SETUP", "TARING", "TARE_CONFIRM", "PREDICTIVE", "PULSE_DECISION",
                                   "PULSE_EXECUTE", "PULSE_SETTLING", "FINAL_SETTLING", "TIME_GRINDING",
                                   "TIME_ADDITIONAL_PULSE", "PRIME", "PRIME_SETTLING", "PURGE_CONFIRM"};
const char* const kResultNames[] = {"OK", "OVERSHOOT", "MAX_PULSES", "TIMEOUT", "ERR_STALLED", "ERR_NO_FLOW", "ERR_SENSOR",
                                    "ERR_TARE", "ERR_MOTOR", "ERR_NEG_WEIGHT", "STOPPED", "UPDATE"};
const char* const kOriginNames[] = {"BLE", "TOUCH", "WEB"};
const char* const kModeNames[] = {"WEIGHT", "TIME"};

}  // namespace

const char* ble_error_code(BleError error) {
    const size_t i = static_cast<size_t>(error);
    return i < static_cast<size_t>(BleError::COUNT) ? kErrorNames[i] : "NONE";
}

const char* ble_dev_state_name(BleDevState state) {
    const size_t i = static_cast<size_t>(state);
    return i < static_cast<size_t>(BleDevState::COUNT) ? kDevStateNames[i] : "UNKNOWN";
}

const char* ble_phase_name(BlePhase phase) {
    const size_t i = static_cast<size_t>(phase);
    return i < static_cast<size_t>(BlePhase::COUNT) ? kPhaseNames[i] : "";
}

const char* ble_result_code_name(BleResultCode code) {
    const size_t i = static_cast<size_t>(code);
    return i < static_cast<size_t>(BleResultCode::COUNT) ? kResultNames[i] : "";
}

const char* ble_origin_name(BleOrigin origin) {
    const size_t i = static_cast<size_t>(origin);
    return i < static_cast<size_t>(BleOrigin::COUNT) ? kOriginNames[i] : "";
}

const char* ble_mode_name(BleMode mode) {
    const size_t i = static_cast<size_t>(mode);
    return i < static_cast<size_t>(BleMode::COUNT) ? kModeNames[i] : "";
}


//------------------------------------------------------------------------------
// Refusal record, write interval
//------------------------------------------------------------------------------
bool ble_set_failure(BleFailure& f, BleError code, const char* message, const char* field, int object) {
    f.code = code;
    f.message = message;
    f.object = object;
    size_t n = 0;
    if (field != nullptr) {
        while (field[n] != '\0' && n < BLE_FIELD_BUF - 1) {
            f.field[n] = field[n];
            n++;
        }
    }
    f.field[n] = '\0';
    return false;
}

bool ble_write_interval_ok(bool have_last, uint32_t last_store_ms, uint32_t now_ms) {
    return !have_last || static_cast<uint32_t>(now_ms - last_store_ms) >= JGBW_WRITE_MIN_INTERVAL_MS;
}

//------------------------------------------------------------------------------
// devState and blocked (6.1, 6.5)
//------------------------------------------------------------------------------
BleError ble_start_block_code(BleStartBlock block) {
    switch (block) {
        case BleStartBlock::NONE: return BleError::NONE;
        case BleStartBlock::MOTOR_DISABLED: return BleError::MOTOR_DISABLED;
        case BleStartBlock::UPDATE_LOCK: return BleError::UPDATING;
        case BleStartBlock::LOAD_CELL_NOT_CONNECTED: return BleError::LOAD_CELL_NOT_CONNECTED;
        case BleStartBlock::LOAD_CELL_NO_DATA: return BleError::LOAD_CELL_NO_DATA;
        case BleStartBlock::LOAD_CELL_RATE_INVALID: return BleError::LOAD_CELL_RATE_INVALID;
        case BleStartBlock::MOTOR_FAULT: return BleError::NOT_READY;  // the protocol has no motor fault code
    }
    return BleError::NONE;
}

BleDevState ble_dev_state(BleScreen screen, BleStartBlock block) {
    switch (screen) {
        case BleScreen::LEAD_IN: return BleDevState::STARTING;
        case BleScreen::UPDATING: return BleDevState::UPDATING;
        case BleScreen::READY: return block == BleStartBlock::NONE ? BleDevState::IDLE : BleDevState::WARNING;
        case BleScreen::MENU:
        case BleScreen::EDIT:
        case BleScreen::OTHER: return BleDevState::SETTING;
        case BleScreen::GRINDING: return BleDevState::GRINDING;
        case BleScreen::DONE: return BleDevState::DONE;
        case BleScreen::COUNT: break;
    }
    return BleDevState::UNKNOWN;
}

BleError ble_blocked(BleDevState state, BleStartBlock block) {
    switch (state) {
        case BleDevState::IDLE: return BleError::NONE;
        case BleDevState::STARTING: return BleError::COMMAND_IN_FLIGHT;
        case BleDevState::UPDATING: return BleError::UPDATING;
        case BleDevState::WARNING: return ble_start_block_code(block);
        case BleDevState::GRINDING:
        case BleDevState::DONE:
        case BleDevState::SETTING:
        case BleDevState::UNKNOWN:
        case BleDevState::COUNT: break;
    }
    return BleError::NOT_READY;
}
