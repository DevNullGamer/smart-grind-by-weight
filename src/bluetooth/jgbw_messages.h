#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../config/bluetooth.h"
#include "ble_json.h"
#include "ble_vocab.h"

// jaapp-gbw messages (docs/JAAPP-GBW-PROTOCOL.md sections 4 to 6): the error messages, the strict request parser (typed
// struct) and the response / broadcast encoders; the shared vocabulary is in ble_vocab.h (Ble* names). Pure: no
// Arduino/ESP dependencies, no heap, unit tested on the host against tools/tests/jgbw_vectors.json. Numbers (dose, grams,
// grind size, weight, target) are scaled integers in tenths, so nothing here depends on binary floating point.

//------------------------------------------------------------------------------
// Limits derived from the constants in config/bluetooth.h (in tenths of a gram)
//------------------------------------------------------------------------------
constexpr int32_t JGBW_DOSE_MIN_TENTHS = 50;          // JGBW_DOSE_MIN_G * 10
constexpr int32_t JGBW_DOSE_MAX_TENTHS = 600;         // JGBW_DOSE_MAX_G * 10
constexpr int32_t JGBW_GRIND_SIZE_MAX_TENTHS = 9999;  // JGBW_GRIND_SIZE_MAX * 10
constexpr int32_t JGBW_RPM_MAX_VALUE = JGBW_RPM_MAX;  // whole number, not tenths
static_assert(JGBW_DOSE_MIN_G * 10 == 50.0f && JGBW_DOSE_MAX_G * 10 == 600.0f, "dose limits in tenths");

// The shared modules (ble_json, ble_frame, ble_vocab buffers) still read the GLINK_* twins until step 12d: the jaapp-gbw limits
// must equal them, and every buffer must hold what the limits allow.
static_assert(BLE_UNIT_BUF == JGBW_GRIND_UNIT_MAX_LEN + 1, "grindUnit buffer");
static_assert(JGBW_GRIND_UNIT_MAX_LEN <= JGBW_JSON_STRING_MAX_LEN, "a unit fits the reader's string limit");
static_assert(BLE_FIELD_BUF >= JGBW_JSON_KEY_MAX_LEN + 1, "an echoed key fits the error field");
static_assert(JGBW_JSON_KEY_MAX_LEN == GLINK_JSON_KEY_MAX_LEN && JGBW_JSON_STRING_MAX_LEN == GLINK_JSON_STRING_MAX_LEN &&
                  JGBW_JSON_NUMBER_MAX_LEN == GLINK_JSON_NUMBER_MAX_LEN && JGBW_JSON_MAX_DEPTH == GLINK_JSON_MAX_DEPTH,
              "reader limits equal the ones ble_json enforces");
static_assert(JGBW_FRAME_HEADER_BYTES == GLINK_FRAME_HEADER_BYTES && JGBW_FRAME_MAGIC == GLINK_FRAME_MAGIC &&
                  JGBW_FRAME_VERSION == GLINK_FRAME_VERSION && JGBW_MAX_PACKET_BYTES == GLINK_MAX_PACKET_BYTES &&
                  JGBW_MAX_MESSAGE_BYTES == GLINK_MAX_MESSAGE_BYTES && JGBW_MAX_REQUEST_BYTES == GLINK_MAX_REQUEST_BYTES &&
                  JGBW_REASSEMBLY_TIMEOUT_MS == GLINK_REASSEMBLY_TIMEOUT_MS && JGBW_BAD_FRAME_LIMIT == GLINK_BAD_FRAME_LIMIT &&
                  JGBW_BAD_FRAME_WINDOW_MS == GLINK_BAD_FRAME_WINDOW_MS,
              "frame limits equal the ones ble_frame enforces");
static_assert(JGBW_MAX_REQUEST_BYTES / 6 + 1 <= BLE_JSON_MAX_NODES, "a full request fits the reader's node table");
static_assert(JGBW_MAX_REPLY_BYTES <= JGBW_MAX_MESSAGE_BYTES, "a reply fits the frame limit");

//------------------------------------------------------------------------------
// Error messages (the codes themselves are in ble_vocab.h)
//------------------------------------------------------------------------------

// The short English texts of the "message" field (not a contract; the vectors pin them for the host tests).
namespace jgbw_msg {
constexpr const char* MALFORMED = "malformed json";
constexpr const char* TOO_LARGE = "request larger than 512 bytes";
constexpr const char* UNKNOWN_OBJECT = "unknown object";
constexpr const char* UNKNOWN_TOP_LEVEL = "unknown top-level member";
constexpr const char* REQUEST_MISSING = "request missing";
constexpr const char* REQUEST_NOT_OBJECT = "request must be an object";
constexpr const char* NO_OBJECT = "no object in request";
constexpr const char* ONE_OBJECT = "exactly one object per request";
constexpr const char* OBJECT_NOT_OBJECT = "object must be an object";
constexpr const char* OP_MISSING = "op missing";
constexpr const char* OP_NOT_STRING = "op must be a string";
constexpr const char* OP_UNSUPPORTED = "op not supported";
constexpr const char* UNKNOWN_KEY = "unknown key";
constexpr const char* DOSE_MISSING = "dose missing";
constexpr const char* DOSE_NOT_NUMBER = "dose must be a number";
constexpr const char* DOSE_RANGE = "dose out of range";
constexpr const char* GRAMS_MISSING = "grams missing";
constexpr const char* GRAMS_NOT_NUMBER = "grams must be a number";
constexpr const char* GRAMS_RANGE = "grams out of range";
constexpr const char* SIZE_NOT_SUPPORTED = "grindSize not supported";
constexpr const char* SIZE_NOT_NUMBER = "grindSize must be a number";
constexpr const char* SIZE_RANGE = "grindSize out of range";
constexpr const char* UNIT_NOT_SUPPORTED = "grindUnit not supported";
constexpr const char* UNIT_NOT_STRING = "grindUnit must be a string";
constexpr const char* UNIT_BAD_CHAR = "grindUnit has a bad character";
constexpr const char* UNIT_TOO_LONG = "grindUnit too long";
constexpr const char* UNIT_NEEDS_SIZE = "grindUnit needs grindSize";
constexpr const char* RPM_NOT_SUPPORTED = "rpm not supported";
constexpr const char* RPM_NOT_WHOLE = "rpm must be a whole number";
constexpr const char* RPM_RANGE = "rpm out of range";
constexpr const char* SELECT_NOT_BOOL = "select must be a boolean";
constexpr const char* PROFILE_NOT_SET = "profile not set";
constexpr const char* NO_RESULT = "no result since boot";
constexpr const char* HANDSHAKE_REQUIRED = "handshake required";
constexpr const char* BUSY = "previous request still pending";
constexpr const char* UI_BUSY = "ui task did not answer in time";
constexpr const char* STORE_FAILED = "could not store the value";
constexpr const char* RATE_LIMITED = "stored changes at most once per second";
constexpr const char* NOT_READY_READY = "not on the ready screen";
constexpr const char* NOT_READY_READY_OR_MENU = "not on the ready or menu screen";
constexpr const char* EDIT_IN_PROGRESS = "profile is being edited on the grinder";
constexpr const char* IN_FLIGHT = "a start is in flight";
constexpr const char* UPDATING = "firmware update in progress";
constexpr const char* MOTOR_DISABLED = "motor disabled";
constexpr const char* LOAD_CELL_NOT_CONNECTED = "load cell not connected";
constexpr const char* LOAD_CELL_NO_DATA = "load cell sends no data";
constexpr const char* LOAD_CELL_RATE_INVALID = "load cell sample rate invalid";
constexpr const char* MOTOR_FAULT = "motor fault, restart the grinder";
}  // namespace jgbw_msg

//------------------------------------------------------------------------------
// Request objects, operations and capabilities
//------------------------------------------------------------------------------
enum class JgbwObject : uint8_t { APP_HELLO, GRIND_PROFILE, GRIND_RUN, GRIND_RESULT, COUNT };
enum class JgbwOp : uint8_t { NONE, HANDSHAKE, GET, SET, START, STOP };

const char* jgbw_object_name(JgbwObject object);  // "appHello", ...
const char* jgbw_op_name(JgbwOp op);              // "handshake", ...

// What this grinder accepts (the `caps` flags of baseInfo, 5.2). An operation whose flag is false is UNKNOWN_OP.
struct JgbwCaps {
    bool grind_by_weight = false;  // grindRun start
    bool profile = false;          // grindProfile get and set
    bool grind_size = false;       // set accepts grindSize and grindUnit
    bool rpm = false;              // set accepts rpm
};

struct JgbwRequest {
    JgbwObject object = JgbwObject::APP_HELLO;
    JgbwOp op = JgbwOp::NONE;
    // grindProfile set (absent means none: the request replaces the whole Profile Dose)
    int32_t dose_tenths = 0;
    bool has_grind_size = false;
    int32_t grind_size_tenths = 0;
    bool has_grind_unit = false;  // grind_unit is "" for an empty / spaces-only unit (no unit)
    char grind_unit[BLE_UNIT_BUF] = {};
    bool has_rpm = false;
    int32_t rpm = 0;
    bool select = false;
    // grindRun start
    int32_t grams_tenths = 0;
};

// Parses one request message (4.1 steps 1 to 5): size, reader, envelope, operation (capability flags), unknown keys,
// required fields, types, capability flags of the fields and ranges, in that order. true = the request is valid and
// `request` is filled; false = `failure` holds the first error (its `object` is a JgbwObject value, or -1 for the
// pseudo-object "error"). A `stop` is valid whatever else the object contains (executed before the handshake gate).
bool jgbw_parse_request(const char* text, size_t len, const JgbwCaps& caps, JgbwRequest& request, BleFailure& failure);

//------------------------------------------------------------------------------
// Response and broadcast encoders. Each returns the message length, or 0 if it would not fit in `cap` bytes or in
// JGBW_MAX_REPLY_BYTES. The output is NUL-terminated (the NUL is not counted).
//------------------------------------------------------------------------------
struct JgbwBaseInfo {
    uint32_t release_ver = 0;
    const char* sn_code = "";
    const char* fw_version = "";
    JgbwCaps caps;
};

// {"response":{"<object>":{"result":"fail","error":{...}}}}; object < 0 uses the pseudo-object "error".
size_t jgbw_encode_failure(char* out, size_t cap, const BleFailure& failure);
size_t jgbw_encode_error(char* out, size_t cap, int object, BleError code, const char* message, const char* field);

// grindProfile get: the Profile Dose (only the fields it has) and set: the same plus changed / stored / selected
size_t jgbw_encode_profile_get(char* out, size_t cap, const BleProfileEntry& entry);
size_t jgbw_encode_profile_set(char* out, size_t cap, const BleProfileEntry& entry, bool changed, bool stored,
                               bool selected);
size_t jgbw_encode_start(char* out, size_t cap, uint32_t lead_in_ms);
size_t jgbw_encode_stop(char* out, size_t cap);
size_t jgbw_encode_result_get(char* out, size_t cap, const BleResultInfo& result);

size_t jgbw_encode_base_info(char* out, size_t cap, const JgbwBaseInfo& info);
size_t jgbw_encode_period_info(char* out, size_t cap, const BlePeriodInfo& info);
size_t jgbw_encode_result_broadcast(char* out, size_t cap, const BleResultInfo& result);
