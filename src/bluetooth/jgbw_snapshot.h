#pragma once
#include <stddef.h>
#include <stdint.h>
#include "ble_vocab.h"
#include "jgbw_decide.h"
#include "jgbw_messages.h"

// What the UI task publishes for the Bluetooth task (docs/JAAPP-GBW-PROTOCOL.md 5.3, 5.4, 5.6): the screen class, the periodInfo
// fields, the Profile Dose and the last result. Reads (periodInfo, grindProfile get, grindResult get) are served from this copy
// on the Bluetooth task, which never touches the controllers, the profile or NVS. Pure and host-tested.
struct JgbwSnapshot {
    BleScreen screen = BleScreen::OTHER;
    BlePeriodInfo period;
    bool profile_exists = false;  // the Profile Dose (profile 3) exists
    BleProfileEntry profile;      // valid only if profile_exists
    bool has_result = false;      // a grind finished since boot
    BleResultInfo last_result;    // valid only if has_result
};

// grindProfile get from a snapshot: the state rules of 7.1 (UPDATING), NOT_FOUND while there is no Profile Dose, else the
// Profile Dose. Returns the message length, or 0 with `failure` set (also when the reply would not fit in `cap`).
size_t jgbw_serve_profile_get(const JgbwSnapshot& snapshot, char* out, size_t cap, BleFailure& failure);

// grindResult get from a snapshot (5.6): the state rules of 7.1 (UPDATING), NOT_FOUND before any result since boot, else the
// last result. Returns the message length, or 0 with `failure` set.
size_t jgbw_serve_result_get(const JgbwSnapshot& snapshot, char* out, size_t cap, BleFailure& failure);

// profileRev (5.3): a counter that rises whenever the stored Profile Dose (dose, grind size, unit, rpm) changes or comes into
// or goes out of existence, from any origin. The UI task calls observe() every frame with the Profile Dose as it is stored; the
// first call only records the baseline, so the counter is 0 after boot. Other profiles do not count.
class JgbwProfileRevision {
public:
    uint32_t value() const { return value_; }
    void observe(const JgbwProfileState& now);

private:
    uint32_t value_ = 0;
    bool seen_ = false;
    JgbwProfileState last_;
};
