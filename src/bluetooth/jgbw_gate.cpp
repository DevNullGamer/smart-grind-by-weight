#include "jgbw_gate.h"
#include "../config/bluetooth.h"

JgbwCommandGate jgbw_command_gate;

namespace {

// RAII spinlock section
struct Section {
    portMUX_TYPE* mux;
    explicit Section(portMUX_TYPE* m) : mux(m) { portENTER_CRITICAL(mux); }
    ~Section() { portEXIT_CRITICAL(mux); }
};

}  // namespace

bool JgbwCommandGate::read_snapshot(JgbwSnapshot* out) {
    Section section(&mux_);
    if (!ui_attached_ || !jgbw_snapshot_fresh(published_, published_ms_, millis(), BLE_JGBW_SNAPSHOT_STALE_MS)) {
        return false;
    }
    if (out) *out = snapshot_;
    return true;
}

bool JgbwCommandGate::submit(const JgbwRequest& request) {
    Section section(&mux_);
    if (!ui_attached_) return false;
    return jgbw_mailbox_submit(&mailbox_, request, millis());
}

JgbwMailboxWait JgbwCommandGate::poll(JgbwMailboxResult* out) {
    Section section(&mux_);
    return jgbw_mailbox_poll(&mailbox_, millis(), JGBW_UI_REPLY_TIMEOUT_MS, BLE_JGBW_UI_RUN_TIMEOUT_MS, out);
}

bool JgbwCommandGate::take(JgbwRequest* out) {
    Section section(&mux_);
    return jgbw_mailbox_take(&mailbox_, out, millis(), JGBW_UI_REPLY_TIMEOUT_MS);
}

bool JgbwCommandGate::request_queued() {
    Section section(&mux_);
    return mailbox_.state == JgbwMailboxState::QUEUED;
}

void JgbwCommandGate::complete(const JgbwMailboxResult& result) {
    Section section(&mux_);
    jgbw_mailbox_complete(&mailbox_, result);
}

void JgbwCommandGate::publish(const JgbwSnapshot& snapshot) {
    Section section(&mux_);
    snapshot_ = snapshot;
    published_ = true;
    published_ms_ = millis();
}

void JgbwCommandGate::attach_ui(bool attached) {
    Section section(&mux_);
    ui_attached_ = attached;
    if (!attached) published_ = false;  // a snapshot nobody refreshes any more is stale
}
