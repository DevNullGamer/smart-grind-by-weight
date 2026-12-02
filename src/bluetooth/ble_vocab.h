#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../config/bluetooth.h"

// Protocol-neutral vocabulary of the grinder's Bluetooth link (chg006 step 4): the error codes, the refusal record,
// the device-state / phase / result / origin / mode vocabularies, the profile / period / result records and the
// screen classes of the write rules. Declarations only (names, enums, plain structs, one inline class), shared by the
// jaapp-gbw layer and its UI controller. Pure: no Arduino/ESP dependencies, no heap. The functions declared here are
// defined in ble_vocab.cpp.

constexpr size_t BLE_UNIT_BUF = JGBW_GRIND_UNIT_MAX_LEN + 1;
constexpr size_t BLE_FIELD_BUF = 48;              // "selector." plus a 32 character key, with room

//------------------------------------------------------------------------------
// Error codes (6.4) and the refusal record
//------------------------------------------------------------------------------
enum class BleError : uint8_t {
    NONE = 0,  // no error; as a `blocked` value it means null
    INVALID_PARAM,
    MISSING_FIELD,
    OUT_OF_RANGE,
    INVALID_STATE,
    NOT_FOUND,
    CONFLICT,
    MALFORMED_JSON,
    UNKNOWN_OBJECT,
    UNKNOWN_OP,
    PAYLOAD_TOO_LARGE,
    BUSY,
    UI_BUSY,
    STORE_FAILED,
    RATE_LIMITED,
    PROFILE_READ_ONLY,
    EDIT_IN_PROGRESS,
    PROFILE_NOT_SET,
    NOT_READY,
    UPDATING,
    MOTOR_DISABLED,
    LOAD_CELL_NOT_CONNECTED,
    LOAD_CELL_NO_DATA,
    LOAD_CELL_RATE_INVALID,
    COMMAND_IN_FLIGHT,
    COUNT
};

const char* ble_error_code(BleError error);  // wire name ("OUT_OF_RANGE"); NONE gives "NONE"

// One refusal: error code, text and optional field path ("" = none). Also the result of a failed parse.
struct BleFailure {
    BleError code = BleError::NONE;
    const char* message = "";
    char field[BLE_FIELD_BUF] = {};
    // The object the failure is answered under: a JgbwObject value, or -1 for the pseudo-object "error".
    int object = -1;
};

// Fills a failure (field may be nullptr or ""; object is a JgbwObject value or -1). Always returns false.
bool ble_set_failure(BleFailure& failure, BleError code, const char* message, const char* field, int object);

//------------------------------------------------------------------------------
// Vocabularies (6.1 to 6.3, origin, mode)
//------------------------------------------------------------------------------
enum class BleDevState : uint8_t { IDLE, STARTING, GRINDING, DONE, SETTING, UPDATING, WARNING, UNKNOWN, COUNT };
enum class BlePhase : uint8_t {
    NONE,  // absent in periodInfo
    INITIALIZING,
    SETUP,
    TARING,
    TARE_CONFIRM,
    PREDICTIVE,
    PULSE_DECISION,
    PULSE_EXECUTE,
    PULSE_SETTLING,
    FINAL_SETTLING,
    TIME_GRINDING,
    TIME_ADDITIONAL_PULSE,
    PRIME,
    PRIME_SETTLING,
    PURGE_CONFIRM,
    COUNT
};
enum class BleResultCode : uint8_t {
    OK,
    OVERSHOOT,
    MAX_PULSES,
    TIMEOUT,
    ERR_STALLED,
    ERR_NO_FLOW,
    ERR_SENSOR,
    ERR_TARE,
    ERR_MOTOR,
    ERR_NEG_WEIGHT,
    STOPPED,
    UPDATE,
    COUNT
};
enum class BleOrigin : uint8_t { BLE, TOUCH, WEB, COUNT };
enum class BleMode : uint8_t { WEIGHT, TIME, COUNT };

const char* ble_dev_state_name(BleDevState state);
const char* ble_phase_name(BlePhase phase);  // NONE gives ""
const char* ble_result_code_name(BleResultCode code);
const char* ble_origin_name(BleOrigin origin);
const char* ble_mode_name(BleMode mode);

//------------------------------------------------------------------------------
// Profile, period and result records
//------------------------------------------------------------------------------
struct BleProfileEntry {
    uint8_t index = 0;
    int32_t dose_tenths = 0;
    bool has_grind_size = false;
    int32_t grind_size_tenths = 0;
    char grind_unit[BLE_UNIT_BUF] = {};  // "" = none (only with a size)
    bool has_rpm = false;                  // written only when set (1.2)
    int32_t rpm = 0;
};

struct BlePeriodInfo {
    BleDevState dev_state = BleDevState::UNKNOWN;
    bool weight_valid = false;
    int32_t weight_tenths = 0;
    uint8_t select_profile = 0;
    BlePhase phase = BlePhase::NONE;
    bool has_target = false;  // target and mode go together
    int32_t target_tenths = 0;
    BleMode mode = BleMode::WEIGHT;
    bool has_lead_in = false;
    uint32_t lead_in_ms = 0;
    BleError blocked = BleError::NONE;  // NONE = null
    uint32_t result_seq = 0;
    uint32_t profile_rev = 0;
};

struct BleResultInfo {
    uint32_t seq = 0;
    BleResultCode code = BleResultCode::OK;
    BleOrigin origin = BleOrigin::BLE;
    uint8_t profile = 0;
    BleMode mode = BleMode::WEIGHT;
    int32_t target_tenths = 0;
    int32_t final_weight_tenths = 0;
    bool weight_settled = false;
    uint32_t pulses = 0;
    uint32_t duration_ms = 0;
    uint32_t motor_ms = 0;
};

//------------------------------------------------------------------------------
// Screen classes, operation classes and start block of the write / start rules (7.1, 7.2)
//------------------------------------------------------------------------------
// The state classes of the table in 7.1.
enum class BleScreen : uint8_t {
    LEAD_IN,   // a remote start lead-in is running
    UPDATING,  // any firmware update or its prompt
    READY,     // READY screen without a dialog
    MENU,
    EDIT,
    GRINDING,  // a grind, autotune or motor run in progress
    DONE,      // grind-complete and timeout screens
    OTHER,     // calibration, dialogs and every other screen
    COUNT
};

// The grinder's own start block (7.2 items 7 to 11), in the order they are checked.
enum class BleStartBlock : uint8_t {
    NONE,
    MOTOR_DISABLED,
    UPDATE_LOCK,
    LOAD_CELL_NOT_CONNECTED,
    LOAD_CELL_NO_DATA,
    LOAD_CELL_RATE_INVALID,
    MOTOR_FAULT  // latched deadman fault; answered as NOT_READY (the protocol has no motor fault code)
};

// 7.3: may a stored change be made now? have_last false = none since boot. Wrap-safe millisecond clock.
bool ble_write_interval_ok(bool have_last, uint32_t last_store_ms, uint32_t now_ms);

// The UI task's memory of the last stored change: wraps ble_write_interval_ok with the clock value, so the rule is one
// object a host test can drive with a fake clock. note_store() on every flash write attempt (a failed one counts too).
class BleWriteLimiter {
public:
    bool ok(uint32_t now_ms) const { return ble_write_interval_ok(have_last_, last_ms_, now_ms); }
    void note_store(uint32_t now_ms) {
        have_last_ = true;
        last_ms_ = now_ms;
    }

private:
    bool have_last_ = false;
    uint32_t last_ms_ = 0;
};

//------------------------------------------------------------------------------
// devState and blocked (6.1, 6.5)
//------------------------------------------------------------------------------
BleDevState ble_dev_state(BleScreen screen, BleStartBlock block);

// The `blocked` value of periodInfo: BleError::NONE = null.
BleError ble_blocked(BleDevState state, BleStartBlock block);

// The error code a start block stands for (NONE gives BleError::NONE); the texts belong to each protocol.
BleError ble_start_block_code(BleStartBlock block);
