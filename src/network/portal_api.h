#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../config/portal.h"
#include "portal_insights.h"

// Pure model of the web panel API (docs/PORTAL-API.md): the settings/profile field table, the strict parser
// for PATCH /api/settings and POST /api/command bodies, the error table and the JSON encoders. No
// Arduino/ESP/LVGL/NVS dependencies (unit tested on the host); the HTTP task only calls this module, the UI
// task applies a parsed patch through the same handlers as the touchscreen.

//------------------------------------------------------------------------------
// Errors: one table for every refusal (HTTP status, {"error"} code, {"reason"} text)
//------------------------------------------------------------------------------
enum class PortalError : uint8_t {
    NONE = 0,
    // Body (400/413)
    EMPTY_BODY,
    BODY_TOO_LARGE,
    MALFORMED_JSON,
    NESTED_VALUE,
    DUPLICATE_KEY,
    UNKNOWN_KEY,
    UNEXPECTED_FIELD,
    MISSING_FIELD,
    EMPTY_PATCH,
    WRONG_TYPE,
    INVALID_VALUE,
    OUT_OF_RANGE,
    UNKNOWN_COMMAND,
    INVALID_DEVICE_NAME,
    // Browser guards and the web interface gate (403/415)
    WEB_INTERFACE_OFF,
    BAD_HOST,
    BAD_ORIGIN,
    MISSING_CUSTOM_HEADER,
    UNSUPPORTED_MEDIA_TYPE,
    // Command / write decision (409)
    COMMAND_IN_FLIGHT,
    BUSY,
    NOT_READY,
    UPDATE_IN_PROGRESS,
    MOTOR_DISABLED,
    MOTOR_FAULT,
    LOAD_CELL_NOT_CONNECTED,
    LOAD_CELL_NO_DATA,
    LOAD_CELL_RATE_INVALID,
    // HTTP layer outcomes (decided outside the pure modules, listed so the table is complete)
    UI_BUSY,       // 503: the UI task did not pick the request up in time
    STORE_FAILED,  // 500: a value could not be persisted
    COUNT
};

struct PortalErrorInfo {
    int status;          // HTTP status code
    const char* code;    // machine-readable {"error"}
    const char* reason;  // plain text {"reason"}
};

// Status/code/reason of an error (NONE maps to 200 "ok"; out-of-range ids map to NONE)
const PortalErrorInfo& portal_error_info(PortalError error);

//------------------------------------------------------------------------------
// Field table: 14 menu settings (incl. grind mode and the two screen timeouts), 6 profile targets and the device name, all addressed by flat keys
//------------------------------------------------------------------------------
enum class PortalFieldType : uint8_t {
    BOOL,    // JSON true/false
    INT,     // JSON number, rounded to a whole number
    NUMBER,  // JSON number
    ENUM,    // JSON string, one of the choices (value = index of the choice)
    STRING   // JSON string (device_name only; PortalValues/PortalPatch::device_name)
};

constexpr size_t PORTAL_SETTING_COUNT = 14;
constexpr size_t PORTAL_PROFILE_FIELD_COUNT = 6;  // single/double/custom x weight/time
constexpr size_t PORTAL_DEVICE_FIELD_COUNT = 1;   // device_name: a "device setting", not a UiSettings value
constexpr size_t PORTAL_FIELD_COUNT = PORTAL_SETTING_COUNT + PORTAL_PROFILE_FIELD_COUNT + PORTAL_DEVICE_FIELD_COUNT;
constexpr size_t PORTAL_PROFILE_COUNT = 3;
constexpr size_t PORTAL_ENUM_MAX_CHOICES = 4;

// Field indices: the first PORTAL_SETTING_COUNT are settings, the rest profile targets
enum PortalFieldIndex : uint8_t {
    PF_BLE_STARTUP = 0,
    PF_LOGGING,
    PF_SWIPE,
    PF_AUTO_START,
    PF_AUTO_RETURN,
    PF_BRIGHTNESS_NORMAL,
    PF_BRIGHTNESS_SCREENSAVER,
    PF_PURGE_MODE,
    PF_PURGE_AMOUNT_G,
    PF_FRESHNESS_HOURS,
    PF_GRIND_MODE,
    PF_SCREEN_DIM_MIN,  // minutes, 0 = Never
    PF_SCREEN_OFF_MIN,  // minutes, 0 = Never
    PF_BLE_TX_POWER,    // Bluetooth TX power preset: 0 low, 1 medium, 2 high, 3 max
    PF_SINGLE_WEIGHT_G,
    PF_SINGLE_TIME_S,
    PF_DOUBLE_WEIGHT_G,
    PF_DOUBLE_TIME_S,
    PF_CUSTOM_WEIGHT_G,
    PF_CUSTOM_TIME_S,
    PF_DEVICE_NAME  // last: keeps the profile indices stable
};

struct PortalField {
    const char* key;
    PortalFieldType type;
    const char* unit;  // "" when unit-less
    float min;         // BOOL/ENUM: 0 and choice_count - 1 (informational)
    float max;
    float step;        // 0 = continuous / not applicable
    float def;         // factory default (BOOL 0/1, ENUM choice index)
    const char* choices[PORTAL_ENUM_MAX_CHOICES];
    uint8_t choice_count;
    bool is_profile;   // true: out-of-range is refused; false (settings): clamped like the menu
};

const PortalField& portal_field(size_t index);  // index must be below PORTAL_FIELD_COUNT
// "settings", "profile" or "device" (device_name)
const char* portal_field_group(size_t index);
// device_name rule: wifi_validate_hostname (lowercase a-z, 0-9, hyphen, no leading/trailing hyphen) and at most
// PORTAL_DEVICE_NAME_MAX_LEN characters. Uppercase is refused, never folded.
bool portal_device_name_valid(const char* name);
// Index of a key, or -1 (exact, case-sensitive match of key_len bytes)
int portal_field_find(const char* key, size_t key_len);
// Profile name by index (0 SINGLE, 1 DOUBLE, 2 CUSTOM); "UNKNOWN" for anything else
const char* portal_profile_name(int profile);

// Normalised values, one float per field: BOOL 0/1, ENUM choice index (= stored value: purge mode 0 Keep/Prime,
// 1 Remove/Purge; grind mode 0 Weight, 1 Time; Bluetooth power 0 Low .. 3 Max), brightness in percent, purge amount in grams, freshness in
// hours, screen timeouts in minutes (0 = Never), profile weights in grams and times in seconds.
struct PortalValues {
    float v[PORTAL_FIELD_COUNT] = {0};
    int current_profile = 1;  // read-only here (the selection on the screen)
    char device_name[PORTAL_DEVICE_NAME_MAX_LEN + 1] = {0};  // v[PF_DEVICE_NAME] is unused
};

// Values of a successfully parsed PATCH body. Only fields named in the body are present.
struct PortalPatch {
    uint32_t present = 0;   // bit per field index
    uint32_t adjusted = 0;  // subset of present: the value was clamped or snapped like the menu does
    float v[PORTAL_FIELD_COUNT] = {0};
    char device_name[PORTAL_DEVICE_NAME_MAX_LEN + 1] = {0};  // valid when has(PF_DEVICE_NAME)
    bool has(size_t index) const { return (present >> index) & 1u; }
};

// Factory defaults of every field (current_profile = 1, DOUBLE, like ProfileController)
PortalValues portal_default_values();

// Parses a PATCH /api/settings body (not NUL-terminated): a flat JSON object of known keys, at least one.
// All or nothing: on any error nothing is filled (*out is reset). Settings are clamped/snapped exactly like the
// menu (see PORTAL-API.md), profile targets outside their limits are refused (OUT_OF_RANGE).
PortalError portal_parse_patch(const char* body, size_t len, PortalPatch* out);

// Commands of POST /api/command
enum class PortalCommand : uint8_t { STOP, TARE, START, MOTOR_TEST };

struct PortalCommandRequest {
    PortalCommand cmd = PortalCommand::STOP;
    int profile = -1;  // START only: 0..2; -1 otherwise
};

// Parses {"cmd":"stop"|"tare"|"start"|"motor_test"[,"profile":0..2]}; "profile" is required for start and
// refused for the others. All or nothing.
PortalError portal_parse_command(const char* body, size_t len, PortalCommandRequest* out);
const char* portal_command_name(PortalCommand cmd);

//------------------------------------------------------------------------------
// Settings as stored (the facade the menu uses), converted exactly like the menu screens do
//------------------------------------------------------------------------------
class UiSettings;
// Fills the 14 settings of *values from UiSettings (profile targets and current_profile are left alone).
void portal_load_settings(const UiSettings& settings, PortalValues* values);

//------------------------------------------------------------------------------
// JSON encoders: write at most cap bytes, always NUL-terminate (cap > 0), return false when truncated
//------------------------------------------------------------------------------
// {"error":"code","reason":"text"} (NONE encodes {"ok":true})
bool portal_encode_error(PortalError error, char* out, size_t cap);
// {"values":{<21 flat keys>},"current_profile":N}  (GET /api/settings)
bool portal_encode_values(const PortalValues& values, char* out, size_t cap);
// {"ok":true,"values":{...},"current_profile":N,"adjusted":["key",...]}  (PATCH reply: the applied state);
// with device_name_changed also "address":"<name>.local" (the page must be reopened there)
bool portal_encode_patch_reply(const PortalValues& applied, uint32_t adjusted_mask, char* out, size_t cap,
                               bool device_name_changed = false);
// {"fields":[{"key","type","unit","min","max","step","default","choices"?,"group"}],"profiles":[{"index","name","weight_key","time_key"}]}
bool portal_encode_schema(char* out, size_t cap);
// {"ok":true,"cmd":"start","profile":1,"lead_in_ms":3000} (profile and lead_in_ms only for start)
bool portal_encode_command_reply(const PortalCommandRequest& request, char* out, size_t cap);
// HTTP status of an accepted command: 202 for start and motor_test (the action begins after the reply), 200 for
// stop and tare
int portal_command_success_status(PortalCommand cmd);

// GET /api/status snapshot (published by the UI task)
struct PortalStatus {
    const char* ui_state = "ready";     // lower-case snake_case name of UIState
    const char* grind_phase = "idle";   // lower-case snake_case name of GrindPhase
    bool busy = false;                  // grind, autotune or motor output active
    float weight_g = 0.0f;              // non-finite encodes null
    bool motor_available = false;
    PortalError start_block = PortalError::NONE;       // what a start would be refused with, NONE if allowed
    PortalError motor_test_block = PortalError::NONE;  // same for a motor test
    uint32_t uptime_s = 0;
    int32_t build = -1;                 // -1 encodes null
    bool web_interface = true;
    uint16_t warnings = 0;              // bit i = warning i of the table below (priority order); other bits are ignored
};
// "warnings":[...] member of the status: the active diagnostics as stable snake_case codes, highest priority first.
// The table is fixed (no text from the device); user-facing wording lives in the page.
constexpr size_t PORTAL_WARNING_COUNT = 9;
// Code of warning index 0 (highest priority) .. PORTAL_WARNING_COUNT - 1; "" for anything else
const char* portal_warning_name(size_t index);
// Index of a code, or -1 (exact match)
int portal_warning_index(const char* name);
bool portal_encode_status(const PortalStatus& status, char* out, size_t cap);

// GET /api/stats: the lifetime statistics of the grinder (StatisticsManager) as the UI task copied them. Counters are
// whole numbers; the three fractional values are bounded when encoded (not finite or negative = 0, above
// PORTAL_STATS_FLOAT_MAX = that maximum), so the reply is always valid JSON with numbers a page can show.
// single/double/custom are weight buckets of the final weight (<= 10 g, <= 22 g, larger), not profiles.
constexpr double PORTAL_STATS_FLOAT_MAX = 1000000000.0;
struct PortalStats {
    uint32_t total_grinds = 0;
    uint32_t single = 0;
    uint32_t double_shots = 0;
    uint32_t custom = 0;
    uint32_t weight_mode = 0;
    uint32_t time_mode = 0;
    float total_weight_kg = 0.0f;
    uint32_t motor_runtime_s = 0;     // whole seconds of motor run time, rounded down
    float avg_abs_error_g = 0.0f;     // mean |final - target| of the weight-mode grinds, 0 with no samples
    uint32_t total_pulses = 0;
    float avg_pulses = 0.0f;          // 0 with no samples
    uint32_t time_pulses = 0;
    uint64_t powered_minutes = 0;     // device_uptime_hrs * 60 + the minutes remainder
};
bool portal_encode_stats(const PortalStats& stats, char* out, size_t cap);

// GET /api/history: the newest grinds (at most PORTAL_HISTORY_MAX, newest first) as the UI task copied them. now_s is the
// uptime second of the request (esp_timer_get_time() / 1000000, the clock ended_s was taken from; no wrap for 136 years). age_s is now_s - ended_s, never
// negative, and null for an entry recorded before the last restart. Weights are bounded (not finite = 0, magnitude at
// most PORTAL_HISTORY_WEIGHT_MAX, under 0.0005 = 0.0), so the reply is always valid JSON. Time-mode grinds carry
// target_s and a null target_g, weight-mode grinds the reverse. No text from the device other than fixed names.
constexpr double PORTAL_HISTORY_WEIGHT_MAX = 1000000.0;
bool portal_encode_history(const PortalHistory& history, uint32_t now_s, char* out, size_t cap);

// GET /api/diagnostics: read-only health numbers the UI task gathered (load cell, motor latency, WiFi signal, Bluetooth
// state, board, firmware push). Nothing here is writable. Every number is bounded when encoded, so the reply is always
// valid JSON a page can show: floats that are not finite become 0.0 (cal_factor keeps its sign, std_dev_g and
// sample_rate_sps are never negative), magnitudes are cut at PORTAL_DIAGNOSTICS_FLOAT_MAX and a value under half a
// thousandth is 0.0; motor_latency_ms is a whole number from 0 to PORTAL_DIAGNOSTICS_LATENCY_MAX_MS; the RSSI is cut to
// PORTAL_DIAGNOSTICS_RSSI_MIN_DBM..0 and is null while unknown. No text from the device other than fixed words.
constexpr double PORTAL_DIAGNOSTICS_FLOAT_MAX = 1000000000.0;
constexpr float PORTAL_DIAGNOSTICS_LATENCY_MAX_MS = 1000000.0f;
constexpr int32_t PORTAL_DIAGNOSTICS_RSSI_MIN_DBM = -127;
constexpr int32_t PORTAL_DIAGNOSTICS_BLE_TX_MIN_DBM = -24;
constexpr int32_t PORTAL_DIAGNOSTICS_BLE_TX_MAX_DBM = 20;
// Bluetooth state in one word: the plain Bluetooth modes, then the GaggiMate link modes (LINK_ONLY)
enum class PortalBleState : uint8_t {
    OFF,
    ADVERTISING,
    CONNECTED,
    LINK_LISTENING,
    LINK_CONNECTED,
    LINK_LINKED,
    COUNT
};
constexpr size_t PORTAL_BLE_STATE_COUNT = static_cast<size_t>(PortalBleState::COUNT);
// "off", "advertising", "connected", "link_listening", "link_connected", "link_linked"; "off" for anything else
const char* portal_ble_state_name(PortalBleState state);
struct PortalDiagnostics {
    bool calibrated = false;
    float cal_factor = 0.0f;
    float std_dev_g = 0.0f;           // load cell noise, grams
    bool noise_ok = true;
    float sample_rate_sps = 0.0f;
    float motor_latency_ms = 0.0f;    // encoded as whole milliseconds
    bool wifi_rssi_known = false;     // false encodes "wifi_rssi_dbm":null; false when not connected to WiFi
                                      // (WiFiManager::rssi() reads 0 then: never send 0 dBm for "not connected")
    int32_t wifi_rssi_dbm = 0;
    PortalBleState ble = PortalBleState::OFF;
    // BoardConfig::name() ("V1", "V2", "UNKNOWN") and BoardConfig::source_name() ("none", "probe", "user", "cached",
    // "default"); any other text is encoded as "UNKNOWN" / "none" so the reply stays bounded
    const char* board = "UNKNOWN";
    const char* board_source = "none";
    bool push_armed = false;          // Receive toggle (firmware push), read-only here
    bool ble_rssi_known = false;      // false encodes "ble_rssi_dbm":null (no client, no fresh sample, read failed)
    int32_t ble_rssi_dbm = 0;         // clamped to -127..0 when encoded
    bool ble_tx_known = false;        // false encodes "ble_tx_dbm":null (Bluetooth not serving, not sampled yet)
    int32_t ble_tx_dbm = 0;           // clamped to PORTAL_DIAGNOSTICS_BLE_TX_MIN_DBM..MAX_DBM when encoded
};
bool portal_encode_diagnostics(const PortalDiagnostics& diagnostics, char* out, size_t cap);
