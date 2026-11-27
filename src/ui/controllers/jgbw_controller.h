#pragma once

#include <stdint.h>
#include "../../bluetooth/ble_screen.h"
#include "../../bluetooth/jgbw_decide.h"
#include "../../bluetooth/jgbw_mailbox.h"
#include "../../bluetooth/jgbw_snapshot.h"
#include "../../network/portal_guard.h"
#include "../../system/state_machine.h"

class UIManager;

// UI side of jaapp-gbw (docs/JAAPP-GBW-PROTOCOL.md), polled from UIManager::update() on the UI task. The Bluetooth task never
// touches LVGL, the controllers, the profiles or NVS; it talks to this controller only through jgbw_command_gate. Carried
// over from GlinkUIController (which stays beside it until GLink is removed) with the protocol's changes:
//  - Snapshot: while a client is linked, republishes the screen class, the periodInfo fields, the Profile Dose and the last
//    result every BLE_JGBW_SNAPSHOT_PUBLISH_MS, on a screen change and right after a request; periodInfo, grindProfile get and
//    grindResult get are served from that copy. profileRev counts every change of the stored Profile Dose (dose, size, unit,
//    rpm, existence), whatever its origin, observed every frame whether or not a client is linked.
//  - grindProfile set: decided on the real screen state (jgbw_decide_set), applied through ProfileController (replace: what
//    the request leaves out is cleared; compare-first: an unchanged value writes no flash; stored changes at most once a
//    second), the READY page refreshed, a fresh snapshot published, and only then answered. With select:true and a stored
//    change the PROFILE page becomes the selected page, from READY and from a menu page, never while a grind runs, on the
//    done screen, the edit screen, calibration or a dialog. The set waits (UI_BUSY, nothing stored) while a menu slider is
//    held or the READY screen would be rebuilt under a finger (jgbw_select_must_wait).
//  - grindRun start: carries its own grams and never reads or writes a profile. Decided like the web panel's start, then a
//    JGBW_START_LEAD_IN_MS "Remote start" overlay that a touch, its STOP button or a stop cancels (portal_lead_in_* through
//    ble_lead_in_step). The lead-in is exclusive with the web panel's and GLink's: each counts the others' as in flight. At GO
//    the decision is made again and start_remote_grind() runs the shared start body (weight mode, start_block() checked again
//    inside the grind controller).
//  - Stop is never queued: the Bluetooth task calls portal_stop_now() at once; this controller only notices the counter
//    portal_command_gate raises, to cancel a lead-in.
//  - Result: a change of GrindController::result_count() is read through the seam, mapped to the wire result and published in
//    the snapshot, whoever started the grind (touch, web, Bluetooth); the Bluetooth task broadcasts it once.
// A link that drops changes nothing here: a lead-in and a grind in progress go on. Decisions and conversions are pure
// functions in bluetooth/jgbw_* and bluetooth/ble_*.
class JgbwUIController {
public:
    explicit JgbwUIController(UIManager* manager);
    ~JgbwUIController();

    void update();
    // A remote start (jaapp-gbw) is in its touch-to-cancel lead-in; the web panel and GLink count it as in flight
    bool lead_in_active() const { return lead_in_.active; }

private:
    void serve_mailbox();
    void handle_request(const JgbwRequest& request);
    JgbwMailboxResult apply_set(const JgbwRequest& request, BleScreen screen, uint32_t now_ms);
    bool store_dose_profile(const BleProfileEntry& wanted, const JgbwStorePlan& plan);
    JgbwProfileState dose_profile_state() const;
    void fill_profile(JgbwSnapshot* out) const;
    BleScreen classify_screen(bool ignore_own_lead_in = false) const;
    JgbwMailboxResult apply_start(const JgbwRequest& request, BleScreen screen);
    BleStartBlock current_start_block() const;
    void run_lead_in();
    void end_lead_in();
    void start_after_lead_in();
    void watch_result();
    void fill_lead_in_period(BlePeriodInputs* in, uint32_t now_ms) const;
    void publish_snapshot(uint32_t now_ms);

    UIManager* ui_manager_;
    bool attached_ = false;
    bool linked_ = false;               // a client was connected in the last frame
    UIState last_state_ = UIState::READY;
    uint32_t last_publish_ms_ = 0;
    BleWriteLimiter limiter_;
    JgbwProfileRevision profile_rev_;
    PortalLeadIn lead_in_;              // jaapp-gbw remote start waiting for its touch-to-cancel window
    int32_t lead_in_grams_tenths_ = 0;  // the grams of the start request
    uint32_t lead_in_shown_s_ = 0;      // seconds last written to the overlay text
    uint32_t stop_seen_ = 0;            // portal_command_gate.stop_seq() as last handled
    uint32_t seen_result_count_ = 0;    // GrindController::result_count() as last published
    uint32_t ble_session_id_ = 0;       // grind session started by a jaapp-gbw start (origin BLE)
    JgbwSnapshot snapshot_;             // member, not a local: the UI task stack is shared with LVGL
};
