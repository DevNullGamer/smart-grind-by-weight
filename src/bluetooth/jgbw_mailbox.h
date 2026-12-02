#pragma once
#include <stdint.h>
#include "ble_vocab.h"
#include "jgbw_messages.h"

// Pure state machine of the one-request mailbox between the Bluetooth task and the UI task (docs/JAAPP-GBW-PROTOCOL.md 4.1
// step 8 and 7.4). No Arduino/ESP dependencies, unit tested on the host; time is injected and wrap-safe. Locking is the
// job of the wrapper in jgbw_gate.*. Same shape as network/portal_mailbox.*, but the Bluetooth task never waits: it
// files the request and polls on its next ticks.
//
//   IDLE --submit--> QUEUED --take--> TAKEN --complete--> DONE --poll--> IDLE
//
// A request is claimed by exactly one side. If the UI task takes it before the pickup deadline it is applied as decided,
// even if the client has gone meanwhile. If the deadline passes first, the poll withdraws it (UI_BUSY) and the UI task can
// no longer take it. A request the UI task took but did not finish within the run timeout is answered UI_BUSY by the poll
// and abandoned: the mailbox stays busy until the UI task completes it (the answer is then discarded).

enum class JgbwMailboxState : uint8_t { IDLE, QUEUED, TAKEN, DONE };

// What the UI task answers. START: accepted, the lead-in has begun (stop never goes through the mailbox).
enum class JgbwReplyKind : uint8_t { FAILURE, PROFILE_SET, START };

struct JgbwMailboxResult {
    JgbwReplyKind kind = JgbwReplyKind::FAILURE;
    BleFailure failure;         // FAILURE
    BleProfileEntry entry;      // PROFILE_SET: the Profile Dose after the set
    bool changed = false;       // PROFILE_SET
    bool stored = false;        // PROFILE_SET
    bool selected = false;      // PROFILE_SET: the PROFILE page is the selected page afterwards (select:true and a stored change)
    uint32_t lead_in_ms = 0;    // START
};

struct JgbwMailbox {
    JgbwMailboxState state = JgbwMailboxState::IDLE;
    bool abandoned = false;     // the Bluetooth task gave up on a TAKEN request
    uint32_t queued_at_ms = 0;
    uint32_t taken_at_ms = 0;
    JgbwRequest request;       // QUEUED, TAKEN
    JgbwMailboxResult result;  // DONE
};

// Bluetooth task: false unless the mailbox is IDLE (the request is then not filed)
bool jgbw_mailbox_submit(JgbwMailbox* box, const JgbwRequest& request, uint32_t now_ms);

enum class JgbwMailboxWait : uint8_t {
    WAITING,  // poll again on the next tick
    DONE,     // *out holds the answer and the mailbox is IDLE again
    TIMEOUT   // answer UI_BUSY: a QUEUED request was withdrawn, a TAKEN one is abandoned
};
// An IDLE mailbox (nothing was filed) reports TIMEOUT so a caller can never wait for nothing.
JgbwMailboxWait jgbw_mailbox_poll(JgbwMailbox* box, uint32_t now_ms, uint32_t pickup_timeout_ms,
                                    uint32_t run_timeout_ms, JgbwMailboxResult* out);

// UI task: QUEUED -> TAKEN and copies the request. False when nothing is queued or the pickup deadline has passed
// (the request is then for the poll to withdraw).
bool jgbw_mailbox_take(JgbwMailbox* box, JgbwRequest* out, uint32_t now_ms, uint32_t pickup_timeout_ms);
// UI task: TAKEN -> DONE (straight to IDLE when abandoned). Ignored in any other state.
void jgbw_mailbox_complete(JgbwMailbox* box, const JgbwMailboxResult& result);

inline bool jgbw_mailbox_busy(const JgbwMailbox& box) { return box.state != JgbwMailboxState::IDLE; }

// A snapshot published at published_ms is still good at now_ms (never published = not fresh; wrap-safe)
bool jgbw_snapshot_fresh(bool published, uint32_t published_ms, uint32_t now_ms, uint32_t stale_ms);
