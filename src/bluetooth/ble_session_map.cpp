#include "ble_session_map.h"
#include "ble_screen.h"

BleOutcome ble_outcome_from_grind(uint8_t session_result) {
    if (session_result > static_cast<uint8_t>(BleOutcome::ERROR)) return BleOutcome::UNKNOWN;
    return static_cast<BleOutcome>(session_result);
}

BleAbortReason ble_abort_reason_from_grind(GrindAbortReason reason) {
    if (static_cast<uint8_t>(reason) > static_cast<uint8_t>(BleAbortReason::UPDATE)) return BleAbortReason::NONE;
    return static_cast<BleAbortReason>(static_cast<uint8_t>(reason));
}

BleResultInfo ble_result_from_record(const BleGrindRecord& record) {
    BleResultInfo info;
    info.seq = record.seq;
    info.code = ble_result_code(ble_outcome_from_grind(record.outcome),
                                  ble_abort_reason_from_grind(record.abort_reason), record.stopped);
    info.origin = record.origin;
    info.profile = record.profile_id;
    info.mode = record.time_mode ? BleMode::TIME : BleMode::WEIGHT;
    info.target_tenths = ble_tenths_from_float(record.time_mode ? static_cast<float>(record.target_time_ms) / 1000.0f
                                                                  : record.target_weight_g);
    info.final_weight_tenths = ble_tenths_from_float(record.final_weight_g);
    info.weight_settled = ble_result_weight_settled(info.code);
    info.pulses = record.pulses;
    info.duration_ms = record.total_time_ms;
    info.motor_ms = record.motor_time_ms;
    return info;
}
