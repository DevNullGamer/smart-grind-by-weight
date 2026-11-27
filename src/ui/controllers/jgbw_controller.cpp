#include "jgbw_controller.h"

#include <Arduino.h>
#include <string.h>

#include "../../bluetooth/ble_forced_mode.h"
#include "../../bluetooth/ble_lead_in.h"
#include "../../bluetooth/ble_result.h"
#include "../../bluetooth/ble_screen.h"
#include "../../bluetooth/glink_session_map.h"
#include "../../bluetooth/jgbw_gate.h"
#include "../../bluetooth/manager.h"
#include "../../config/constants.h"
#include "../../controllers/grind_mode_traits.h"
#include "../../hardware/WeightSensor.h"
#include "../../hardware/display_manager.h"
#include "../../network/portal_command_gate.h"
#include "../../network/portal_mailbox.h"
#include "../../system/update_guard.h"
#include "../ui_manager.h"
#include "autotune_controller.h"

// The wire phase mapping relies on these GrindPhase numbers (bluetooth/ble_screen.cpp)
static_assert(static_cast<int>(GrindPhase::IDLE) == 0 && static_cast<int>(GrindPhase::INITIALIZING) == 1 &&
                  static_cast<int>(GrindPhase::TIME_ADDITIONAL_PULSE) == 11 &&
                  static_cast<int>(GrindPhase::COMPLETED) == 12 && static_cast<int>(GrindPhase::TIMEOUT) == 13 &&
                  static_cast<int>(GrindPhase::PRIME) == 14 && static_cast<int>(GrindPhase::PURGE_CONFIRM) == 16,
              "GrindPhase order changed: update the phase mapping in bluetooth/ble_screen.cpp");
// jgbw_decide.cpp names the Profile Dose as profile 3
static_assert(USER_DOSE_PROFILE_INDEX == 3 && USER_PROFILE_COUNT == 4, "jaapp-gbw profile index differs from the profile controller");

namespace {

constexpr int kDoseIndex = USER_DOSE_PROFILE_INDEX;

JgbwMailboxResult failure_result(BleError code, const char* message, int object, const char* field = "") {
    JgbwMailboxResult result;
    result.kind = JgbwReplyKind::FAILURE;
    ble_set_failure(result.failure, code, message, field, object);
    return result;
}

const char* op_name(JgbwOp op) { return jgbw_op_name(op); }

}  // namespace

JgbwUIController::JgbwUIController(UIManager* manager) : ui_manager_(manager) {}

JgbwUIController::~JgbwUIController() {
    // Nobody serves the mailbox or refreshes the snapshot any more: reads and requests fail with UI_BUSY
    jgbw_command_gate.attach_ui(false);
}

void JgbwUIController::update() {
    if (!ui_manager_ || !ui_manager_->state_machine || !ui_manager_->profile_controller) return;

    // First frame: the UI exists and is polled, so requests can be answered from here on
    if (!attached_) {
        attached_ = true;
        stop_seen_ = portal_command_gate.stop_seq();  // a stop from before the UI existed is not ours to replay
        if (ui_manager_->grind_controller) seen_result_count_ = ui_manager_->grind_controller->result_count();
        jgbw_command_gate.attach_ui(true);
    }

    // A stop is never queued: with no lead-in to cancel it is consumed here, so it cannot cancel a start accepted later
    if (ble_consume_idle_stop(lead_in_.active, jgbw_command_gate.request_queued())) {
        portal_stop_pending(portal_command_gate.stop_seq(), &stop_seen_);
    }

    serve_mailbox();
    run_lead_in();  // before the link check below: a lead-in that began runs to its end whether or not the client is still there
    watch_result();
    // The Profile Dose is watched whether or not a client is linked, so profileRev never misses a change a client could have
    // slept through (a touch edit, the web panel, a reset, GLink)
    profile_rev_.observe(dose_profile_state());

    auto* bt = ui_manager_->bluetooth_manager;
    const bool linked = bt && bt->is_connected();
    const bool just_linked = linked && !linked_;
    linked_ = linked;
    if (!linked) return;

    const uint32_t now = millis();
    const UIState state = ui_manager_->state_machine->get_current_state();
    const bool state_changed = state != last_state_;
    last_state_ = state;
    if (just_linked || state_changed || static_cast<uint32_t>(now - last_publish_ms_) >= BLE_JGBW_SNAPSHOT_PUBLISH_MS) {
        publish_snapshot(now);
    }
}

//------------------------------------------------------------------------------
// Snapshot
//------------------------------------------------------------------------------
BleScreen JgbwUIController::classify_screen(bool ignore_own_lead_in) const {
    auto* hardware = ui_manager_->hardware_manager;
    auto* grinder = hardware ? hardware->get_grinder() : nullptr;
    auto* autotune = hardware ? hardware->get_autotune_controller() : nullptr;
    auto* bt = ui_manager_->bluetooth_manager;
    auto* update_ui = ui_manager_->wifi_update_controller_.get();
    auto* portal = ui_manager_->portal_controller_.get();
    auto* glink = ui_manager_->glink_controller_.get();

    BleStateInputs in;
    in.ui_state = ui_manager_->state_machine->get_current_state();
    // Our own lead-in overlay is left out when the lead-in asks whether a start would still be allowed
    in.overlay_active = !ignore_own_lead_in && BlockingOperationOverlay::getInstance().is_operation_active();
    in.busy = (ui_manager_->grind_controller && ui_manager_->grind_controller->is_grind_running()) ||
              (autotune && autotune->is_active()) || (grinder && grinder->is_grinding());
    in.update_active = UpdateGuard::is_held() || (bt && bt->is_updating()) ||
                       (update_ui && (update_ui->progress_shown() || update_ui->prompt_shown()));
    // The web panel's and GLink's lead-ins always count (the three are exclusive; if two ever ran, ours would be dropped)
    in.lead_in_active = (!ignore_own_lead_in && lead_in_.active) || (portal && portal->lead_in_active()) ||
                        (glink && glink->lead_in_active());
    return ble_classify_screen(in);
}

BleStartBlock JgbwUIController::current_start_block() const {
    auto* grind = ui_manager_->grind_controller;
    return ble_start_block_from_grind(grind ? grind->start_block() : GrindStartBlock::MOTOR_DISABLED);
}

JgbwProfileState JgbwUIController::dose_profile_state() const {
    auto* profiles = ui_manager_->profile_controller;
    JgbwProfileState state;
    state.exists = profiles->has_dose_profile();
    if (!state.exists) return state;
    state.dose_tenths = ble_tenths_from_float(profiles->get_profile_weight(kDoseIndex));
    const GrindSize& size = profiles->get_grind_size(kDoseIndex);
    state.has_grind_size = size.present;
    state.grind_size_tenths = size.present ? size.tenths : 0;
    if (size.present) strncpy(state.grind_unit, size.unit, sizeof(state.grind_unit) - 1);
    const GrindRpm& rpm = profiles->get_grind_rpm(kDoseIndex);
    state.has_rpm = rpm.present;
    state.rpm = rpm.present ? rpm.value : 0;
    return state;
}

// The Profile Dose as the wire shows it (the entry is valid only while it exists)
void JgbwUIController::fill_profile(JgbwSnapshot* out) const {
    const JgbwProfileState state = dose_profile_state();
    out->profile_exists = state.exists;
    out->profile = BleProfileEntry();
    out->profile.index = static_cast<uint8_t>(kDoseIndex);
    if (!state.exists) return;
    out->profile.dose_tenths = state.dose_tenths;
    out->profile.has_grind_size = state.has_grind_size;
    out->profile.grind_size_tenths = state.grind_size_tenths;
    strncpy(out->profile.grind_unit, state.grind_unit, sizeof(out->profile.grind_unit) - 1);
    out->profile.has_rpm = state.has_rpm;
    out->profile.rpm = state.rpm;
}

void JgbwUIController::publish_snapshot(uint32_t now_ms) {
    auto* grind = ui_manager_->grind_controller;
    auto* hardware = ui_manager_->hardware_manager;
    auto* sensor = hardware ? hardware->get_weight_sensor() : nullptr;

    snapshot_.screen = classify_screen();

    BlePeriodInputs in;
    in.screen = snapshot_.screen;
    in.block = current_start_block();
    in.grind_phase_id = grind ? grind->phase_value() : 0;
    in.weight_valid = sensor && !sensor->has_hardware_fault() && !sensor->is_sample_stale();
    in.weight_g = in.weight_valid ? sensor->get_display_weight() : 0.0f;
    in.select_profile = static_cast<uint8_t>(ui_manager_->profile_controller->get_current_profile());
    if (grind) {
        in.time_mode = grind->get_mode() == GrindMode::TIME;
        in.target = in.time_mode ? static_cast<float>(grind->get_target_time_ms()) / 1000.0f : grind->get_target_weight();
        in.result_seq = grind->result_count();
    }
    in.profile_rev = profile_rev_.value();
    fill_lead_in_period(&in, now_ms);
    snapshot_.period = ble_build_period(in);
    fill_profile(&snapshot_);

    jgbw_command_gate.publish(snapshot_);
    last_publish_ms_ = now_ms;
}

//------------------------------------------------------------------------------
// Mailbox: grindProfile set and grindRun start
//------------------------------------------------------------------------------
void JgbwUIController::serve_mailbox() {
    JgbwRequest request;
    if (jgbw_command_gate.take(&request)) handle_request(request);
}

void JgbwUIController::handle_request(const JgbwRequest& request) {
    const uint32_t now = millis();
    const BleScreen screen = classify_screen();
    JgbwMailboxResult result;
    if (request.object == JgbwObject::GRIND_PROFILE && request.op == JgbwOp::SET) {
        result = apply_set(request, screen, now);
    } else if (request.object == JgbwObject::GRIND_RUN && request.op == JgbwOp::START) {
        result = apply_start(request, screen);
    } else {  // stop is executed on the Bluetooth task and reads never reach the mailbox
        result = failure_result(BleError::UNKNOWN_OP, jgbw_msg::OP_UNSUPPORTED, static_cast<int>(request.object));
    }

    // The next get must see what was just written: refresh the copy before the answer is released
    profile_rev_.observe(dose_profile_state());
    if (linked_) publish_snapshot(now);
    LOG_BLE("[JGBW] %s %s\n", op_name(request.op),
            result.kind == JgbwReplyKind::FAILURE ? ble_error_code(result.failure.code) : "ok");
    jgbw_command_gate.complete(result);
}

// Writes the Profile Dose so that a failure part-way leaves what was there before (best effort for the grind size and rpm).
// The plan says which parts differ, so nothing unchanged is written.
bool JgbwUIController::store_dose_profile(const BleProfileEntry& wanted, const JgbwStorePlan& plan) {
    auto* profiles = ui_manager_->profile_controller;
    const float dose = static_cast<float>(wanted.dose_tenths) / 10.0f;
    GrindSize size;
    size.present = wanted.has_grind_size;
    if (size.present) {
        size.tenths = wanted.grind_size_tenths;
        strncpy(size.unit, wanted.grind_unit, sizeof(size.unit) - 1);
    }
    GrindRpm rpm;
    rpm.present = wanted.has_rpm;
    rpm.value = wanted.has_rpm ? wanted.rpm : 0;

    if (plan.create) {
        // The first dose creates the profile (and clears any size and rpm left from an earlier one); they follow
        if (!profiles->store_profile_weight(kDoseIndex, dose)) return false;
        if ((plan.size && !profiles->store_grind_size(kDoseIndex, size)) ||
            (plan.rpm && !profiles->store_grind_rpm(kDoseIndex, rpm))) {
            profiles->remove_dose_profile();
            return false;
        }
        return true;
    }

    const GrindSize old_size = profiles->get_grind_size(kDoseIndex);
    const GrindRpm old_rpm = profiles->get_grind_rpm(kDoseIndex);
    if (plan.size && !profiles->store_grind_size(kDoseIndex, size)) return false;
    if (plan.rpm && !profiles->store_grind_rpm(kDoseIndex, rpm)) {
        if (plan.size) profiles->store_grind_size(kDoseIndex, old_size);
        return false;
    }
    if (plan.dose && !profiles->store_profile_weight(kDoseIndex, dose)) {
        if (plan.size) profiles->store_grind_size(kDoseIndex, old_size);
        if (plan.rpm) profiles->store_grind_rpm(kDoseIndex, old_rpm);
        return false;
    }
    return true;
}

JgbwMailboxResult JgbwUIController::apply_set(const JgbwRequest& request, BleScreen screen, uint32_t now_ms) {
    const int object = static_cast<int>(JgbwObject::GRIND_PROFILE);
    JgbwMailboxResult result;
    const JgbwProfileState before = dose_profile_state();
    JgbwSetPlan plan;
    if (!jgbw_decide_set(screen, before, request, limiter_.ok(now_ms), plan, result.failure)) {
        result.kind = JgbwReplyKind::FAILURE;
        return result;
    }

    result.kind = JgbwReplyKind::PROFILE_SET;
    result.entry = plan.result;
    if (!plan.changed) return result;  // success without a flash write (changed, stored and selected false)

    // select:true may have to wait, and that is decided before anything is stored: a refused set changes nothing
    if (plan.select_page) {
        auto* ready = ui_manager_->ready_controller_.get();
        auto* menu = ui_manager_->menu_controller_.get();
        const bool page_missing = !ui_manager_->ready_screen.has_dose_page();
        const bool idle_enough = ready && ready->idle_for_rebuild();
        const bool menu_input = menu && menu->slider_held();
        if (!ready || jgbw_select_must_wait(screen, page_missing, idle_enough, menu_input)) {
            return failure_result(BleError::UI_BUSY, jgbw_msg::UI_BUSY, object);
        }
    }

    limiter_.note_store(now_ms);  // a failed attempt counts too: the flash was touched
    if (!store_dose_profile(plan.result, jgbw_plan_store(before, plan.result))) {
        return failure_result(BleError::STORE_FAILED, jgbw_msg::STORE_FAILED, object);
    }

    // Same refresh the touchscreen does after a value changed; sync_pages() adds or removes the PROFILE page later in the frame
    if (ui_manager_->ready_controller_) ui_manager_->ready_controller_->refresh_profiles();

    fill_profile(&snapshot_);
    result.entry = snapshot_.profile;  // what is stored now
    result.changed = true;
    result.stored = true;
    if (plan.select_page) {
        result.selected = ui_manager_->ready_controller_ && ui_manager_->ready_controller_->select_dose_page();
        if (!result.selected) LOG_BLE("[JGBW] select: the PROFILE page could not be shown\n");
    }
    return result;
}

//------------------------------------------------------------------------------
// Start: grindRun start, lead-in, result
//------------------------------------------------------------------------------
// Step 1 of a start, on the UI task: the whole decision of 7.2 on the real state, then the lead-in begins and the request
// is answered (accepted). The grind itself starts when the lead-in ends (run_lead_in). A start reads no profile.
JgbwMailboxResult JgbwUIController::apply_start(const JgbwRequest& request, BleScreen screen) {
    JgbwMailboxResult result;
    if (!jgbw_decide_start(screen, current_start_block(), result.failure)) {
        result.kind = JgbwReplyKind::FAILURE;
        LOG_BLE("[JGBW] start refused: %s\n", ble_error_code(result.failure.code));
        return result;
    }

    lead_in_grams_tenths_ = request.grams_tenths;
    portal_lead_in_begin(&lead_in_, millis());
    lead_in_shown_s_ = portal_lead_in_remaining_s(lead_in_, millis());
    char text[80];
    ble_lead_in_text_grams(text, sizeof(text), lead_in_grams_tenths_, lead_in_shown_s_);
    if (ui_manager_->screen_timeout_controller_) ui_manager_->screen_timeout_controller_->hold_awake_remote_start(true);
    PortalLeadIn* lead_in = &lead_in_;  // the overlay's STOP button cancels like a touch anywhere
    BlockingOperationOverlay::getInstance().show_with_stop(text, [lead_in]() { portal_lead_in_cancel(lead_in); });
    LOG_BLE("[JGBW] remote start: %d.%d g, grind starts in %u ms unless cancelled\n", static_cast<int>(lead_in_grams_tenths_ / 10),
            static_cast<int>(lead_in_grams_tenths_ % 10), static_cast<unsigned>(JGBW_START_LEAD_IN_MS));

    result.kind = JgbwReplyKind::START;
    result.lead_in_ms = JGBW_START_LEAD_IN_MS;
    return result;
}

void JgbwUIController::end_lead_in() {
    if (ui_manager_->screen_timeout_controller_) ui_manager_->screen_timeout_controller_->hold_awake_remote_start(false);
    BlockingOperationOverlay::getInstance().hide();
    lead_in_ = PortalLeadIn();
}

// Step 2: counts the lead-in down; any touch, the overlay's STOP, a stop request, the link being switched off or a state
// that no longer allows a start ends it. At GO the decision is made again.
void JgbwUIController::run_lead_in() {
    if (!lead_in_.active) return;
    const uint32_t now = millis();

    auto* hardware = ui_manager_->hardware_manager;
    auto* display = hardware ? hardware->get_display() : nullptr;
    auto* touch = display ? display->get_touch_driver() : nullptr;
    auto* bt = ui_manager_->bluetooth_manager;

    BleLeadInInputs in;
    in.touch_available = touch != nullptr;
    in.ms_since_last_touch = touch ? touch->get_ms_since_last_touch() : 0;
    in.stop_pending = portal_stop_pending(portal_command_gate.stop_seq(), &stop_seen_);
    in.link_enabled = bt && bt->link_mode() != BleLinkMode::OFF;
    // The same decision a start request gets, on the state without our own overlay; a start block (fault, update lock) that
    // appears now drops the start silently
    BleFailure refused;
    in.start_allowed = jgbw_decide_start(classify_screen(true), current_start_block(), refused);

    switch (ble_lead_in_step(&lead_in_, in, now)) {
        case BleLeadInEvent::WAITING: {
            const uint32_t remaining_s = portal_lead_in_remaining_s(lead_in_, now);
            if (remaining_s != lead_in_shown_s_) {
                lead_in_shown_s_ = remaining_s;
                char text[80];
                ble_lead_in_text_grams(text, sizeof(text), lead_in_grams_tenths_, remaining_s);
                BlockingOperationOverlay::getInstance().set_message(text);
            }
            return;
        }
        case BleLeadInEvent::GO:
            end_lead_in();
            start_after_lead_in();
            return;
        case BleLeadInEvent::DROPPED_STATE:
            end_lead_in();
            LOG_BLE("[JGBW] remote start dropped: %s\n", ble_error_code(refused.code));
            return;
        case BleLeadInEvent::DROPPED_LINK_OFF:
            end_lead_in();
            LOG_BLE("[JGBW] remote start dropped: link switched off\n");
            return;
        case BleLeadInEvent::CANCELLED_TOUCH:
        case BleLeadInEvent::CANCELLED_NO_TOUCH:
        case BleLeadInEvent::CANCELLED_STOP:
        case BleLeadInEvent::CANCELLED_USER:
            end_lead_in();
            LOG_BLE("[JGBW] remote start cancelled\n");
            return;
        case BleLeadInEvent::NONE:
            return;
    }
}

// Time is up: the overlay is gone (it classifies the screen as busy), the decision is made again on what is true now, and
// the grind starts through the shared start body.
void JgbwUIController::start_after_lead_in() {
    auto* grind = ui_manager_->grind_controller;
    auto* grinding = ui_manager_->grinding_controller_.get();
    if (!grind || !grinding) return;

    const BleScreen screen = classify_screen();
    const BleStartBlock block = current_start_block();
    BleFailure refused;
    if (!jgbw_decide_start(screen, block, refused)) {
        LOG_BLE("[JGBW] remote start refused: %s\n", ble_error_code(refused.code));
        // Only a start block opens the confirmation dialog (5.5); any other refusal shows nothing
        if (jgbw_refusal_shows_dialog(screen, block, refused)) ui_manager_->show_start_blocked_notice(grind->start_block());
        return;
    }
    LOG_BLE("[JGBW] remote start: starting grind, %d.%d g\n", static_cast<int>(lead_in_grams_tenths_ / 10),
            static_cast<int>(lead_in_grams_tenths_ % 10));
    const GrindStartBlock started = grinding->start_remote_grind(static_cast<float>(lead_in_grams_tenths_) / 10.0f);
    if (started == GrindStartBlock::NONE) {
        ble_session_id_ = grind->session_id();
        return;
    }
    // start_remote_grind() also refuses (generic MOTOR_DISABLED) for grams outside 5 to 60, which the BLE task already
    // excluded; the motor dialog opens only for a block the grind controller still reports
    LOG_BLE("[JGBW] remote start refused by the grind controller\n");
    if (grind->start_block() == started) ui_manager_->show_start_blocked_notice(started);
}

// What the Bluetooth task needs while STARTING: the time left and the target (5.3)
void JgbwUIController::fill_lead_in_period(BlePeriodInputs* in, uint32_t now_ms) const {
    if (in->screen != BleScreen::LEAD_IN) return;
    auto* profiles = ui_manager_->profile_controller;
    auto* portal = ui_manager_->portal_controller_.get();
    if (lead_in_.active) {
        in->lead_in_known = true;
        in->lead_in_ms = ble_lead_in_remaining_ms(lead_in_, now_ms);
        in->time_mode = false;
        in->target = static_cast<float>(lead_in_grams_tenths_) / 10.0f;
    } else if (portal && portal->lead_in_active()) {
        // The web panel's start grinds the profile target in the grinder's current mode
        in->lead_in_known = true;
        in->lead_in_ms = ble_lead_in_remaining_ms(portal->lead_in_state(), now_ms);
        in->time_mode = ui_manager_->current_mode == GrindMode::TIME;
        in->target = get_profile_target(*profiles, ui_manager_->current_mode, portal->lead_in_profile());
    }
    // A GLink lead-in (the old service, same window) is STARTING without leadInMs here: its timing is private to that controller
}

// Every finished grind (a normal end, an abort or a stop), whoever started it: read through the seam when result_count()
// moved, mapped to the wire result and published in the snapshot for the Bluetooth task.
void JgbwUIController::watch_result() {
    auto* grind = ui_manager_->grind_controller;
    if (!grind) return;
    const uint32_t count = grind->result_count();
    if (count == seen_result_count_) return;

    GrindController::GrindResult raw;
    if (!grind->read_last_result(&raw)) return;  // a writer was inside: try again on the next frame
    if (grind->result_count() != count) return;  // another result arrived meanwhile: the seq would not match

    const GrindSessionDescriptor& session = grind->get_session_descriptor();
    auto* portal = ui_manager_->portal_controller_.get();
    BleGrindRecord record;
    record.seq = count;
    record.outcome = static_cast<uint8_t>(raw.outcome);
    record.abort_reason = raw.abort_reason;
    record.stopped = raw.stopped;
    record.final_weight_g = raw.final_weight_g;
    record.pulses = raw.pulses;
    record.total_time_ms = raw.total_time_ms;
    record.motor_time_ms = raw.motor_time_ms;
    record.profile_id = session.profile_id;
    record.time_mode = session.mode == GrindMode::TIME;
    record.target_weight_g = session.target_weight;
    record.target_time_ms = session.target_time_ms;
    record.origin = ble_origin_of_session(raw.session_id, ble_session_id_, portal ? portal->web_session_id() : 0);

    snapshot_.last_result = ble_result_from_record(record);
    snapshot_.has_result = true;
    seen_result_count_ = count;
    LOG_BLE("[JGBW] grind result %u: %s (%s)\n", static_cast<unsigned>(count), ble_result_code_name(snapshot_.last_result.code),
            ble_origin_name(snapshot_.last_result.origin));
    if (linked_) publish_snapshot(millis());
}
