#include "jgbw_snapshot.h"
#include <string.h>

size_t jgbw_serve_profile_get(const JgbwSnapshot& snapshot, char* out, size_t cap, BleFailure& failure) {
    const int object = static_cast<int>(JgbwObject::GRIND_PROFILE);
    if (!jgbw_state_check(snapshot.screen, JgbwOpClass::GET, object, failure)) return 0;
    if (!snapshot.profile_exists) {
        ble_set_failure(failure, BleError::NOT_FOUND, jgbw_msg::PROFILE_NOT_SET, "", object);
        return 0;
    }
    const size_t n = jgbw_encode_profile_get(out, cap, snapshot.profile);
    if (n == 0) ble_set_failure(failure, BleError::UI_BUSY, jgbw_msg::UI_BUSY, "", object);
    return n;
}

size_t jgbw_serve_result_get(const JgbwSnapshot& snapshot, char* out, size_t cap, BleFailure& failure) {
    const int object = static_cast<int>(JgbwObject::GRIND_RESULT);
    if (!jgbw_state_check(snapshot.screen, JgbwOpClass::GET, object, failure)) return 0;
    if (!snapshot.has_result) {
        ble_set_failure(failure, BleError::NOT_FOUND, jgbw_msg::NO_RESULT, "", object);
        return 0;
    }
    const size_t n = jgbw_encode_result_get(out, cap, snapshot.last_result);
    if (n == 0) ble_set_failure(failure, BleError::UI_BUSY, jgbw_msg::UI_BUSY, "", object);
    return n;
}

void JgbwProfileRevision::observe(const JgbwProfileState& now) {
    if (seen_) {
        // A profile that does not exist has no values worth comparing
        bool changed = now.exists != last_.exists;
        if (!changed && now.exists) {
            changed = now.dose_tenths != last_.dose_tenths || now.has_grind_size != last_.has_grind_size ||
                      (now.has_grind_size && now.grind_size_tenths != last_.grind_size_tenths) ||
                      strcmp(now.grind_unit, last_.grind_unit) != 0 || now.has_rpm != last_.has_rpm ||
                      (now.has_rpm && now.rpm != last_.rpm);
        }
        if (changed) value_++;
    }
    last_ = now;
    seen_ = true;
}
