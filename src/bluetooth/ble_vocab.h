#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../config/bluetooth.h"

// Protocol-neutral vocabulary of the grinder's Bluetooth link (chg006 step 4): the error codes, the refusal record,
// the device-state / phase / result / origin / mode vocabularies, the profile / period / result records and the
// screen classes of the write rules. Declarations only (names, enums, plain structs, one inline class), shared by the
// GLink and the jaapp-gbw layers. Pure: no Arduino/ESP dependencies, no heap. The identifiers keep their historic
// glink_ names until the GLink layer is removed; the functions declared here are defined in ble_vocab.cpp.

constexpr size_t GLINK_UNIT_BUF = GLINK_GRIND_UNIT_MAX_LEN + 1;
constexpr size_t GLINK_FIELD_BUF = 48;              // "selector." plus a 32 character key, with room

//------------------------------------------------------------------------------
// Error codes (6.4) and the refusal record
//------------------------------------------------------------------------------
enum class GlinkError : uint8_t {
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

const char* glink_error_code(GlinkError error);  // wire name ("OUT_OF_RANGE"); NONE gives "NONE"

// One refusal: error code, text and optional field path ("" = none). Also the result of a failed parse.
struct GlinkFailure {
    GlinkError code = GlinkError::NONE;
    const char* message = "";
    char field[GLINK_FIELD_BUF] = {};
    // The object the failure is answered under: a GlinkObject value, or -1 for the pseudo-object "error".
    int object = -1;
};

// Fills a failure (field may be nullptr or ""; object is a GlinkObject value or -1). Always returns false.
bool glink_set_failure(GlinkFailure& failure, GlinkError code, const char* message, const char* field, int object);

//------------------------------------------------------------------------------
// Vocabularies (6.1 to 6.3, origin, mode)
//------------------------------------------------------------------------------
enum class GlinkDevState : uint8_t { IDLE, STARTING, GRINDING, DONE, SETTING, UPDATING, WARNING, UNKNOWN, COUNT };
enum class GlinkPhase : uint8_t {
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
enum class GlinkResultCode : uint8_t {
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
enum class GlinkOrigin : uint8_t { BLE, TOUCH, WEB, COUNT };
enum class GlinkMode : uint8_t { WEIGHT, TIME, COUNT };

const char* glink_dev_state_name(GlinkDevState state);
const char* glink_phase_name(GlinkPhase phase);  // NONE gives ""
const char* glink_result_code_name(GlinkResultCode code);
const char* glink_origin_name(GlinkOrigin origin);
const char* glink_mode_name(GlinkMode mode);
const char* glink_profile_name(uint8_t index);   // SINGLE, DOUBLE, CUSTOM, PROFILE; "" out of range

//------------------------------------------------------------------------------
// Profile, period and result records
//------------------------------------------------------------------------------
struct GlinkProfileEntry {
    uint8_t index = 0;
    int32_t dose_tenths = 0;
    bool has_grind_size = false;
    int32_t grind_size_tenths = 0;
    char grind_unit[GLINK_UNIT_BUF] = {};  // "" = none (only with a size)
    bool has_rpm = false;                  // written only when set (1.2)
    int32_t rpm = 0;
};

struct GlinkPeriodInfo {
    GlinkDevState dev_state = GlinkDevState::UNKNOWN;
    bool weight_valid = false;
    int32_t weight_tenths = 0;
    uint8_t select_profile = 0;
    GlinkPhase phase = GlinkPhase::NONE;
    bool has_target = false;  // target and mode go together
    int32_t target_tenths = 0;
    GlinkMode mode = GlinkMode::WEIGHT;
    bool has_lead_in = false;
    uint32_t lead_in_ms = 0;
    GlinkError blocked = GlinkError::NONE;  // NONE = null
    uint32_t result_seq = 0;
    uint32_t profile_rev = 0;
};

struct GlinkResultInfo {
    uint32_t seq = 0;
    GlinkResultCode code = GlinkResultCode::OK;
    GlinkOrigin origin = GlinkOrigin::BLE;
    uint8_t profile = 0;
    GlinkMode mode = GlinkMode::WEIGHT;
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
enum class GlinkScreen : uint8_t {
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

enum class GlinkOpClass : uint8_t { GET, UPDATE, SELECT, START };

// The grinder's own start block (7.2 items 7 to 11), in the order they are checked.
enum class GlinkStartBlock : uint8_t {
    NONE,
    MOTOR_DISABLED,
    UPDATE_LOCK,
    LOAD_CELL_NOT_CONNECTED,
    LOAD_CELL_NO_DATA,
    LOAD_CELL_RATE_INVALID,
    MOTOR_FAULT  // latched deadman fault; answered as NOT_READY (the protocol has no motor fault code)
};

// 7.3: may a stored change be made now? have_last false = none since boot. Wrap-safe millisecond clock.
bool glink_write_interval_ok(bool have_last, uint32_t last_store_ms, uint32_t now_ms);

// The UI task's memory of the last stored change: wraps glink_write_interval_ok with the clock value, so the rule is one
// object a host test can drive with a fake clock. note_store() on every flash write attempt (a failed one counts too).
class GlinkWriteLimiter {
public:
    bool ok(uint32_t now_ms) const { return glink_write_interval_ok(have_last_, last_ms_, now_ms); }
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
GlinkDevState glink_dev_state(GlinkScreen screen, GlinkStartBlock block);

// The `blocked` value of periodInfo: GlinkError::NONE = null.
GlinkError glink_blocked(GlinkDevState state, GlinkStartBlock block);

// The error code a start block stands for (NONE gives GlinkError::NONE); the texts belong to each protocol.
GlinkError ble_start_block_code(GlinkStartBlock block);

//------------------------------------------------------------------------------
// Neutral spellings (chg006 step 5)
//------------------------------------------------------------------------------
// The jaapp-gbw layer (jgbw_*) uses only these Ble* names and the JGBW_* / BLE_JGBW_* constants, so the GLink layer can be
// deleted and the Glink* names flipped to these without touching it. Purely additive: nothing above changes.
constexpr size_t BLE_UNIT_BUF = GLINK_UNIT_BUF;
constexpr size_t BLE_FIELD_BUF = GLINK_FIELD_BUF;

using BleError = GlinkError;
using BleFailure = GlinkFailure;
using BleDevState = GlinkDevState;
using BlePhase = GlinkPhase;
using BleResultCode = GlinkResultCode;
using BleOrigin = GlinkOrigin;
using BleMode = GlinkMode;
using BleProfileEntry = GlinkProfileEntry;
using BlePeriodInfo = GlinkPeriodInfo;
using BleResultInfo = GlinkResultInfo;
using BleScreen = GlinkScreen;
using BleStartBlock = GlinkStartBlock;
using BleWriteLimiter = GlinkWriteLimiter;

// The same for the functions (forwarders, so 12d only has to rename the bodies).
inline const char* ble_error_code(BleError error) { return glink_error_code(error); }
inline bool ble_set_failure(BleFailure& failure, BleError code, const char* message, const char* field, int object) {
    return glink_set_failure(failure, code, message, field, object);
}
inline const char* ble_dev_state_name(BleDevState state) { return glink_dev_state_name(state); }
inline const char* ble_phase_name(BlePhase phase) { return glink_phase_name(phase); }
inline const char* ble_result_code_name(BleResultCode code) { return glink_result_code_name(code); }
inline const char* ble_origin_name(BleOrigin origin) { return glink_origin_name(origin); }
inline bool ble_write_interval_ok(bool have_last, uint32_t last_store_ms, uint32_t now_ms) {
    return glink_write_interval_ok(have_last, last_store_ms, now_ms);
}
inline BleDevState ble_dev_state(BleScreen screen, BleStartBlock block) { return glink_dev_state(screen, block); }
inline BleError ble_blocked(BleDevState state, BleStartBlock block) { return glink_blocked(state, block); }
