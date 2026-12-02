#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include "jgbw_mailbox.h"
#include "jgbw_snapshot.h"

/**
 * JgbwCommandGate - thread-safe hand-over between the Bluetooth task and the UI task for jaapp-gbw
 * (docs/JAAPP-GBW-PROTOCOL.md 4.1 step 8, 7.4). Modelled on PortalCommandGate: the pure state machine lives in
 * jgbw_mailbox.*, this wrapper adds the lock and the clock. Every critical section is a few struct copies
 * (spinlock, no blocking call inside).
 *
 *  - Reads: the UI task publishes a snapshot; the Bluetooth task copies it (periodInfo, grindProfile get, grindResult get).
 *    The Bluetooth task never calls LVGL, the controllers, the profiles or NVS.
 *  - Writes: the Bluetooth task files one request (submit) and polls for the answer on its next ticks; the UI task takes
 *    it, applies it and completes it. One request is in flight at a time.
 *
 * Until the UI controller calls attach_ui(true) nothing can be answered: reads and submits fail (UI_BUSY).
 */
class JgbwCommandGate {
public:
    // ---- Bluetooth task ----
    // False when no fresh snapshot exists (UI task not running or stuck)
    bool read_snapshot(JgbwSnapshot* out);
    // False when the UI task is not attached or the mailbox is still busy (an abandoned request)
    bool submit(const JgbwRequest& request);
    JgbwMailboxWait poll(JgbwMailboxResult* out);

    // ---- UI task ----
    bool take(JgbwRequest* out);
    // A request is filed and not yet taken (QUEUED); the UI task uses it to keep a pending stop for the lead-in it may start
    bool request_queued();
    void complete(const JgbwMailboxResult& result);
    void publish(const JgbwSnapshot& snapshot);
    void attach_ui(bool attached);

private:
    portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
    JgbwMailbox mailbox_;
    JgbwSnapshot snapshot_;
    bool published_ = false;
    uint32_t published_ms_ = 0;
    volatile bool ui_attached_ = false;
};

extern JgbwCommandGate jgbw_command_gate;
