#pragma once
#include <stdint.h>
#include "../controllers/grind_session.h"
#include "ble_result.h"

// Maps the grind controller's records onto the mirror enums of ble_result.h. Pure (host-tested).
// The outcome comes in as the underlying value of GrindController::GrindSessionResult (a nested enum that cannot be
// included on the host); grind_controller.cpp static_asserts that the order matches BleOutcome.
BleOutcome ble_outcome_from_grind(uint8_t session_result);

// Unknown values map to NONE.
BleAbortReason ble_abort_reason_from_grind(GrindAbortReason reason);

// One finished grind as the UI task reads it from the seam (GrindController::GrindResult plus the session descriptor
// and the origin), flattened so it needs no controller header. `outcome` is the underlying value of GrindSessionResult.
struct BleGrindRecord {
    uint32_t seq = 0;                // GrindController::result_count() read with the result (the periodInfo resultSeq)
    uint8_t outcome = 0;
    GrindAbortReason abort_reason = GrindAbortReason::NONE;
    bool stopped = false;
    float final_weight_g = 0.0f;
    uint8_t pulses = 0;
    uint32_t total_time_ms = 0;
    uint32_t motor_time_ms = 0;
    uint8_t profile_id = 0;          // 0..3
    bool time_mode = false;
    float target_weight_g = 0.0f;
    uint32_t target_time_ms = 0;
    BleOrigin origin = BleOrigin::TOUCH;
};

// The wire result (docs/JAAPP-GBW-PROTOCOL.md 5.6): code from outcome / abort reason / stop (ble_result_code), settled
// flag from the code, weights and the target rounded half away from zero to tenths (seconds in TIME mode).
BleResultInfo ble_result_from_record(const BleGrindRecord& record);
