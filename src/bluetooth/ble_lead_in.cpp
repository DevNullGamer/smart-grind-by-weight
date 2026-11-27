#include "ble_lead_in.h"

#include <stdio.h>

BleLeadInEvent ble_lead_in_step(PortalLeadIn* lead_in, const BleLeadInInputs& in, uint32_t now_ms) {
    if (!lead_in->active) return BleLeadInEvent::NONE;

    // Why it is cancelled, if this frame does it (the overlay's STOP button cancels from outside: CANCELLED_USER)
    BleLeadInEvent reason = BleLeadInEvent::NONE;
    if (!in.touch_available) {
        // Nobody could cancel by touch: fail safe, the start is dropped
        reason = BleLeadInEvent::CANCELLED_NO_TOUCH;
    } else if (portal_lead_in_touched(*lead_in, now_ms, in.ms_since_last_touch)) {
        reason = BleLeadInEvent::CANCELLED_TOUCH;
    } else if (in.stop_pending) {
        reason = BleLeadInEvent::CANCELLED_STOP;
    }
    if (reason != BleLeadInEvent::NONE) portal_lead_in_cancel(lead_in);

    switch (portal_lead_in_poll(lead_in, now_ms)) {  // clears the lead-in on CANCELLED and GO; CANCELLED wins over GO
        case PortalLeadInState::CANCELLED:
            return reason != BleLeadInEvent::NONE ? reason : BleLeadInEvent::CANCELLED_USER;
        case PortalLeadInState::GO:
            return BleLeadInEvent::GO;
        case PortalLeadInState::WAITING:
            if (!in.link_enabled) {
                *lead_in = PortalLeadIn();
                return BleLeadInEvent::DROPPED_LINK_OFF;
            }
            if (!in.start_allowed) {
                *lead_in = PortalLeadIn();
                return BleLeadInEvent::DROPPED_STATE;
            }
            return BleLeadInEvent::WAITING;
        case PortalLeadInState::IDLE:
            break;
    }
    return BleLeadInEvent::NONE;
}

uint32_t ble_lead_in_remaining_ms(const PortalLeadIn& lead_in, uint32_t now_ms) {
    if (!lead_in.active) return 0;
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - lead_in.start_ms);
    return elapsed >= PORTAL_LEAD_IN_MS ? 0 : PORTAL_LEAD_IN_MS - elapsed;
}

void ble_lead_in_text_grams(char* out, size_t cap, int32_t grams_tenths, uint32_t remaining_s) {
    if (!out || cap == 0) return;
    const int32_t whole = grams_tenths / 10;
    const int32_t frac = (grams_tenths < 0 ? -grams_tenths : grams_tenths) % 10;
    snprintf(out, cap, "Remote start: %d.%d g in %u s, touch to cancel", static_cast<int>(whole), static_cast<int>(frac),
             static_cast<unsigned>(remaining_s));
}
