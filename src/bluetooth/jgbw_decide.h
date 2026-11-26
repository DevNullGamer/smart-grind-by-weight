#pragma once
#include <stddef.h>
#include <stdint.h>
#include "ble_vocab.h"
#include "jgbw_messages.h"

// jaapp-gbw write / start decisions (docs/JAAPP-GBW-PROTOCOL.md sections 4.1 steps 6 to 8, 6.5, 7). Pure state tables and
// rules: the Bluetooth task routes a parsed request (jgbw_route), the UI task gathers the real state (screen, Profile Dose,
// start block, clock) and calls the decisions; they produce the exact error (code, message, field). No Arduino/ESP
// dependencies, unit tested on the host. The profile rules (state table, rounding, compare-first, rate limit) are carried
// over from the GLink decisions, with two changes the protocol makes: `set` replaces the whole Profile Dose (absent means
// none), and a menu page accepts `select`.

// The capabilities this firmware advertises (baseInfo.caps) and honours. `ui_wired` is the compile-time gate
// BLE_JGBW_UI_WIRED (config/bluetooth.h): until the UI task answers jaapp-gbw requests it is false and so is every
// capability, so a client never sees grind-by-weight or a profile transfer offered that nothing would carry out.
JgbwCaps jgbw_device_caps(bool ui_wired);

//------------------------------------------------------------------------------
// BLE-task routing (4.1 steps 6 to 8)
//------------------------------------------------------------------------------
// What the Bluetooth task does with a request that passed jgbw_parse_request. Evaluated in this order: the handshake gate
// and the pending-request rule (a stop passes both), then the handshake itself, the stop, an update in progress, and last
// the reads (served from the UI task's snapshot) and the writes (filed in the mailbox).
enum class JgbwRoute : uint8_t {
    REFUSE,        // answer `failure` (INVALID_STATE, BUSY or UPDATING)
    HANDSHAKE,     // appHello: open the gate, baseInfo and periodInfo follow, no direct response
    STOP,          // portal_stop_now() on this task, answer {"accepted":true}
    READ_PROFILE,  // grindProfile get from the snapshot
    READ_RESULT,   // grindResult get from the snapshot
    SUBMIT         // grindProfile set, grindRun start: the mailbox to the UI task
};

JgbwRoute jgbw_route(bool handshaken, bool request_pending, bool update_active, const JgbwRequest& request,
                     BleFailure& failure);

// 4.1 steps 6 and 7: INVALID_STATE before the handshake (appHello and a stop pass), BUSY while a request is pending.
// true = pass on. Call after jgbw_parse_request succeeded.
bool jgbw_gate(bool handshaken, bool request_pending, const JgbwRequest& request, BleFailure& failure);

//------------------------------------------------------------------------------
// State table (7.1)
//------------------------------------------------------------------------------
enum class JgbwOpClass : uint8_t { GET, SET, START };

// Refusal of an operation class in a screen state (message included). true = accept (for START this means "continue
// with the decide chain"). `object` is the JgbwObject the failure is answered under.
bool jgbw_state_check(BleScreen screen, JgbwOpClass op, int object, BleFailure& failure);

//------------------------------------------------------------------------------
// grindProfile set (5.4)
//------------------------------------------------------------------------------
struct JgbwProfileState {
    bool exists = false;  // the Profile Dose (profile 3): false until a dose has been set
    int32_t dose_tenths = 0;
    bool has_grind_size = false;
    int32_t grind_size_tenths = 0;
    char grind_unit[BLE_UNIT_BUF] = {};
    bool has_rpm = false;
    int32_t rpm = 0;
};

struct JgbwSetPlan {
    BleProfileEntry result;    // the resulting Profile Dose (index 3)
    bool changed = false;      // a value differs from before (or there was none); the caller stores only when true
    bool select_page = false;  // select:true and changed: bring the PROFILE page to the front after the store
};

// Order after the BLE-task validation: state rules (7.1), then RATE_LIMITED (only for a change). `request` is a valid
// set. The plan holds the resulting entry: the request replaces the whole profile, so a field it does not carry is
// cleared. `changed` false means success without a write (never rate limited). STORE_FAILED is the caller's (the flash
// write is the last step).
bool jgbw_decide_set(BleScreen screen, const JgbwProfileState& current, const JgbwRequest& request,
                     bool write_interval_ok, JgbwSetPlan& plan, BleFailure& failure);

//------------------------------------------------------------------------------
// grindRun start (7.2)
//------------------------------------------------------------------------------
// The whole order of 7.2 after the BLE task checked `grams`: COMMAND_IN_FLIGHT, UPDATING, NOT_READY, then the grinder's own
// start block. true = accepted (the lead-in may begin). A start never reads the Profile Dose.
bool jgbw_decide_start(BleScreen screen, BleStartBlock block, BleFailure& failure);

// The error (and message) a start block stands for. NONE gives BleError::NONE.
BleError jgbw_start_block_error(BleStartBlock block, const char** message);
