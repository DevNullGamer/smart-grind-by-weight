#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../network/portal_guard.h"
#include "ble_vocab.h"

// The pure touch-to-cancel lead-in of a remote (Bluetooth) start (docs/GLINK-PROTOCOL.md 5.5, plan chg020 4.6): the
// lead-in step and the text of its overlay. The UI task (ui/controllers/glink_controller.*) gathers the real state and
// calls these; time is injected and wrap-safe. No Arduino/LVGL/NVS, host tested in test_native/test_glink_start.cpp.

static_assert(GLINK_START_LEAD_IN_MS == PORTAL_LEAD_IN_MS,
              "the BLE lead-in reuses portal_lead_in_*: both must keep the same length");

enum class GlinkLeadInEvent : uint8_t {
    NONE,                  // no lead-in running
    WAITING,               // counting down
    GO,                    // time is up: decide again and start (reported once; the lead-in is cleared)
    CANCELLED_TOUCH,       // a touch after the lead-in began
    CANCELLED_NO_TOUCH,    // no touch driver: nobody could cancel, so the start is dropped
    CANCELLED_STOP,        // a stop request (BLE, web or touch STOP routed through the counter)
    CANCELLED_USER,        // the overlay's own STOP button
    DROPPED_LINK_OFF,      // the GaggiMate link / Bluetooth was switched off during the lead-in
    DROPPED_STATE          // the grinder state no longer allows a start (update, fault, another screen, ...)
};

struct GlinkLeadInInputs {
    bool touch_available = false;        // a touch driver exists to report the last touch
    uint32_t ms_since_last_touch = 0;    // the touch driver's age of its last touch
    bool stop_pending = false;           // a stop request arrived since it was last handled
    bool link_enabled = true;            // GLink is still served (Bluetooth / link switch on)
    bool start_allowed = true;           // the full start decision still passes (own overlay left out of the screen state)
};

// One frame of the lead-in. A cancellation of any kind wins over GO in the same frame, so a touch, STOP or `stop` that
// arrives exactly when the time is up still cancels. The lead-in is cleared on every result other than NONE/WAITING.
GlinkLeadInEvent glink_lead_in_step(PortalLeadIn* lead_in, const GlinkLeadInInputs& inputs, uint32_t now_ms);

// Milliseconds until the lead-in ends (0 when none runs or it is due)
uint32_t glink_lead_in_remaining_ms(const PortalLeadIn& lead_in, uint32_t now_ms);

// A stop with nothing to cancel is forgotten (never queued) - unless a request is queued that may begin a lead-in this
// very frame: that lead-in must see the stop that arrived before it.
inline bool glink_consume_idle_stop(bool lead_in_active, bool request_queued) { return !lead_in_active && !request_queued; }

// "Remote start: PROFILE 18.0 g in 3 s, touch to cancel" (dose in tenths of a gram)
void glink_lead_in_text(char* out, size_t cap, const char* profile_name, int32_t dose_tenths, uint32_t remaining_s);

// "Remote start: 18.0 g in 3 s, touch to cancel": the overlay text of a start that carries its own grams (jaapp-gbw; there is
// no profile to name). `grams_tenths` in tenths of a gram.
void ble_lead_in_text_grams(char* out, size_t cap, int32_t grams_tenths, uint32_t remaining_s);

// Neutral spellings for the jaapp-gbw layer and its UI controller (chg006 step 7; see ble_vocab.h).
using BleLeadInEvent = GlinkLeadInEvent;
using BleLeadInInputs = GlinkLeadInInputs;
inline BleLeadInEvent ble_lead_in_step(PortalLeadIn* lead_in, const BleLeadInInputs& inputs, uint32_t now_ms) {
    return glink_lead_in_step(lead_in, inputs, now_ms);
}
inline uint32_t ble_lead_in_remaining_ms(const PortalLeadIn& lead_in, uint32_t now_ms) {
    return glink_lead_in_remaining_ms(lead_in, now_ms);
}
inline bool ble_consume_idle_stop(bool lead_in_active, bool request_queued) {
    return glink_consume_idle_stop(lead_in_active, request_queued);
}
