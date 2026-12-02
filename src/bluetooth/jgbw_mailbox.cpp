#include "jgbw_mailbox.h"

namespace {

bool elapsed_at_least(uint32_t since_ms, uint32_t now_ms, uint32_t limit_ms) {
    return static_cast<uint32_t>(now_ms - since_ms) >= limit_ms;
}

}  // namespace

bool jgbw_mailbox_submit(JgbwMailbox* box, const JgbwRequest& request, uint32_t now_ms) {
    if (box->state != JgbwMailboxState::IDLE) return false;
    box->request = request;
    box->abandoned = false;
    box->queued_at_ms = now_ms;
    box->state = JgbwMailboxState::QUEUED;
    return true;
}

JgbwMailboxWait jgbw_mailbox_poll(JgbwMailbox* box, uint32_t now_ms, uint32_t pickup_timeout_ms,
                                    uint32_t run_timeout_ms, JgbwMailboxResult* out) {
    switch (box->state) {
        case JgbwMailboxState::IDLE: return JgbwMailboxWait::TIMEOUT;
        case JgbwMailboxState::QUEUED:
            if (!elapsed_at_least(box->queued_at_ms, now_ms, pickup_timeout_ms)) return JgbwMailboxWait::WAITING;
            box->state = JgbwMailboxState::IDLE;  // withdrawn: nothing happened, the UI task cannot take it any more
            return JgbwMailboxWait::TIMEOUT;
        case JgbwMailboxState::TAKEN:
            if (!elapsed_at_least(box->taken_at_ms, now_ms, run_timeout_ms)) return JgbwMailboxWait::WAITING;
            box->abandoned = true;  // complete() will drop the answer
            return JgbwMailboxWait::TIMEOUT;
        case JgbwMailboxState::DONE:
            if (out) *out = box->result;
            box->state = JgbwMailboxState::IDLE;
            return JgbwMailboxWait::DONE;
    }
    return JgbwMailboxWait::TIMEOUT;
}

bool jgbw_mailbox_take(JgbwMailbox* box, JgbwRequest* out, uint32_t now_ms, uint32_t pickup_timeout_ms) {
    if (box->state != JgbwMailboxState::QUEUED) return false;
    if (elapsed_at_least(box->queued_at_ms, now_ms, pickup_timeout_ms)) return false;
    if (out) *out = box->request;
    box->taken_at_ms = now_ms;
    box->state = JgbwMailboxState::TAKEN;
    return true;
}

void jgbw_mailbox_complete(JgbwMailbox* box, const JgbwMailboxResult& result) {
    if (box->state != JgbwMailboxState::TAKEN) return;
    if (box->abandoned) {
        box->abandoned = false;
        box->state = JgbwMailboxState::IDLE;
        return;
    }
    box->result = result;
    box->state = JgbwMailboxState::DONE;
}

bool jgbw_snapshot_fresh(bool published, uint32_t published_ms, uint32_t now_ms, uint32_t stale_ms) {
    return published && static_cast<uint32_t>(now_ms - published_ms) < stale_ms;
}
