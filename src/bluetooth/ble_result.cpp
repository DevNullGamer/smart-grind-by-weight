#include "ble_result.h"

BleResultCode ble_result_code(BleOutcome outcome, BleAbortReason reason, bool stopped) {
    if (stopped && (outcome == BleOutcome::UNKNOWN || outcome == BleOutcome::TIMEOUT)) {
        return BleResultCode::STOPPED;
    }
    switch (outcome) {
        case BleOutcome::SUCCESS: return BleResultCode::OK;
        case BleOutcome::OVERSHOOT: return BleResultCode::OVERSHOOT;
        case BleOutcome::MAX_PULSES: return BleResultCode::MAX_PULSES;
        case BleOutcome::TIMEOUT:
        case BleOutcome::UNKNOWN: return BleResultCode::TIMEOUT;
        case BleOutcome::ERROR: break;
    }
    switch (reason) {
        case BleAbortReason::STALL: return BleResultCode::ERR_STALLED;
        case BleAbortReason::PRIME_FLOW:
        case BleAbortReason::PREDICTIVE_FLOW: return BleResultCode::ERR_NO_FLOW;
        case BleAbortReason::TARE: return BleResultCode::ERR_TARE;
        case BleAbortReason::MOTOR_FAULT: return BleResultCode::ERR_MOTOR;
        case BleAbortReason::NEG_WEIGHT: return BleResultCode::ERR_NEG_WEIGHT;
        case BleAbortReason::UPDATE: return BleResultCode::UPDATE;
        case BleAbortReason::SENSOR:
        case BleAbortReason::NONE: return BleResultCode::ERR_SENSOR;
    }
    return BleResultCode::ERR_SENSOR;
}

bool ble_result_weight_settled(BleResultCode code) {
    return code == BleResultCode::OK || code == BleResultCode::OVERSHOOT || code == BleResultCode::MAX_PULSES;
}

BleOrigin ble_origin_of_session(uint32_t session_id, uint32_t ble_session_id, uint32_t web_session_id) {
    if (session_id != 0 && session_id == ble_session_id) return BleOrigin::BLE;
    if (session_id != 0 && session_id == web_session_id) return BleOrigin::WEB;
    return BleOrigin::TOUCH;
}
