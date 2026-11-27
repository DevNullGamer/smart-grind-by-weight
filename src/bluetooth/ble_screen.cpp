#include "ble_screen.h"
#include <math.h>

BleScreen ble_classify_screen(const BleStateInputs& in) {
    if (in.lead_in_active) return BleScreen::LEAD_IN;
    if (in.update_active || in.ui_state == UIState::OTA_UPDATE) return BleScreen::UPDATING;
    switch (in.ui_state) {
        case UIState::GRINDING:
        case UIState::PURGE_CONFIRM: return BleScreen::GRINDING;
        case UIState::GRIND_COMPLETE:
        case UIState::GRIND_TIMEOUT: return BleScreen::DONE;
        case UIState::EDIT: return BleScreen::EDIT;
        case UIState::READY: return (in.overlay_active || in.busy) ? BleScreen::OTHER : BleScreen::READY;
        case UIState::MENU: return (in.overlay_active || in.busy) ? BleScreen::OTHER : BleScreen::MENU;
        default: break;  // calibration, confirm dialogs, autotune, failed update
    }
    return BleScreen::OTHER;
}

BleStartBlock ble_start_block_from_grind(GrindStartBlock block) {
    switch (block) {
        case GrindStartBlock::NONE: return BleStartBlock::NONE;
        case GrindStartBlock::MOTOR_DISABLED: return BleStartBlock::MOTOR_DISABLED;
        case GrindStartBlock::UPDATE_IN_PROGRESS: return BleStartBlock::UPDATE_LOCK;
        case GrindStartBlock::LOAD_CELL_NOT_CONNECTED: return BleStartBlock::LOAD_CELL_NOT_CONNECTED;
        case GrindStartBlock::LOAD_CELL_NO_DATA: return BleStartBlock::LOAD_CELL_NO_DATA;
        case GrindStartBlock::LOAD_CELL_RATE_INVALID: return BleStartBlock::LOAD_CELL_RATE_INVALID;
        case GrindStartBlock::MOTOR_FAULT: return BleStartBlock::MOTOR_FAULT;
    }
    return BleStartBlock::NONE;
}

// GrindPhase: IDLE 0, INITIALIZING 1 .. TIME_ADDITIONAL_PULSE 11 (same order as BlePhase), COMPLETED 12, TIMEOUT 13,
// PRIME 14, PRIME_SETTLING 15, PURGE_CONFIRM 16
BlePhase ble_phase_from_grind(int grind_phase_id) {
    if (grind_phase_id >= 1 && grind_phase_id <= 11) return static_cast<BlePhase>(grind_phase_id);
    if (grind_phase_id >= 14 && grind_phase_id <= 16) return static_cast<BlePhase>(grind_phase_id - 2);
    return BlePhase::NONE;
}

int32_t ble_tenths_from_float(float value) {
    if (!isfinite(value)) return 0;
    const float scaled = value * 10.0f;
    if (scaled >= 2147483000.0f) return 2147483000;
    if (scaled <= -2147483000.0f) return -2147483000;
    return static_cast<int32_t>(lroundf(scaled));
}

BlePeriodInfo ble_build_period(const BlePeriodInputs& in) {
    BlePeriodInfo info;
    info.dev_state = ble_dev_state(in.screen, in.block);
    info.weight_valid = in.weight_valid && isfinite(in.weight_g);
    info.weight_tenths = info.weight_valid ? ble_tenths_from_float(in.weight_g) : 0;
    info.select_profile = in.select_profile;
    if (info.dev_state == BleDevState::GRINDING) {
        info.phase = ble_phase_from_grind(in.grind_phase_id);
        info.has_target = true;
        info.target_tenths = ble_tenths_from_float(in.target);
        info.mode = in.time_mode ? BleMode::TIME : BleMode::WEIGHT;
    }
    if (info.dev_state == BleDevState::STARTING && in.lead_in_known) {
        info.has_lead_in = true;
        info.lead_in_ms = in.lead_in_ms;
        info.has_target = true;
        info.target_tenths = ble_tenths_from_float(in.target);
        info.mode = in.time_mode ? BleMode::TIME : BleMode::WEIGHT;
    }
    info.blocked = ble_blocked(info.dev_state, in.block);
    info.result_seq = in.result_seq;
    info.profile_rev = in.profile_rev;
    return info;
}
