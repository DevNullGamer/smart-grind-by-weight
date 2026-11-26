#include "jgbw_session.h"
#include <string.h>

//------------------------------------------------------------------------------
// Modes and filter
//------------------------------------------------------------------------------
bool jgbw_char_access_allowed(BleLinkMode mode, BleChar ch, BleAccess access) {
    if (static_cast<uint8_t>(ch) >= static_cast<uint8_t>(BleChar::COUNT)) return false;
    if (mode == BleLinkMode::LINK_ONLY) {
        if (ch == BleChar::JGBW_RX) return access == BleAccess::WRITE;
        if (ch == BleChar::JGBW_TX) return access == BleAccess::READ || access == BleAccess::NOTIFY;
    }
    return ble_char_access_allowed(mode, ch, access);  // OFF, FULL and the GLink rows
}

//------------------------------------------------------------------------------
// RX
//------------------------------------------------------------------------------
JgbwRx::JgbwRx() : reasm_(reasm_buf_, sizeof(reasm_buf_)) {}

void JgbwRx::on_fragment(const uint8_t* packet, size_t len, uint32_t now_ms) {
    switch (reasm_.feed(packet, len, now_ms)) {
        case BleFragmentResult::COMPLETE:
            if (pending_len_ != 0) {
                overrun_ = true;
            } else {
                pending_len_ = reasm_.message_length();
                memcpy(pending_, reasm_.message(), pending_len_);
            }
            break;
        case BleFragmentResult::BAD_FRAGMENT:
            if (bad_window_.record(now_ms)) disconnect_ = true;
            break;
        case BleFragmentResult::PAYLOAD_TOO_LARGE:
            too_large_ = true;
            break;
        case BleFragmentResult::PARTIAL:
        case BleFragmentResult::DISCARDED:
            break;
    }
}

void JgbwRx::reset() {
    reasm_.reset();
    bad_window_.reset();
    pending_len_ = 0;
    too_large_ = false;
    overrun_ = false;
    disconnect_ = false;
}

bool JgbwRx::take_too_large() {
    const bool value = too_large_;
    too_large_ = false;
    return value;
}

bool JgbwRx::take_overrun() {
    const bool value = overrun_;
    overrun_ = false;
    return value;
}

//------------------------------------------------------------------------------
// TX
//------------------------------------------------------------------------------
JgbwTx::JgbwTx(uint8_t* storage, size_t capacity) : buf_(storage), cap_(capacity) {}

bool JgbwTx::begin(const char* message, size_t len, uint16_t sequence) {
    if (len_ != 0 || !message || len == 0 || len > cap_) return false;
    memcpy(buf_, message, len);
    return commit(len, sequence);
}

bool JgbwTx::commit(size_t len, uint16_t sequence) {
    if (len_ != 0 || len == 0 || len > cap_ || len > JGBW_MAX_MESSAGE_BYTES) return false;
    len_ = len;
    offset_ = 0;
    peek_payload_ = 0;
    sequence_ = sequence;
    return true;
}

size_t JgbwTx::peek(size_t packet_len, uint8_t* out, size_t out_cap) {
    if (len_ == 0) return 0;
    const size_t packet = ble_packet_size(packet_len);
    if (packet == 0) return 0;
    size_t payload = packet - JGBW_FRAME_HEADER_BYTES;
    if (payload > len_ - offset_) payload = len_ - offset_;
    const size_t total = JGBW_FRAME_HEADER_BYTES + payload;
    if (!out || out_cap < total) return 0;
    ble_frame_header_write(out, sequence_, static_cast<uint16_t>(len_), static_cast<uint16_t>(offset_));
    memcpy(out + JGBW_FRAME_HEADER_BYTES, buf_ + offset_, payload);
    peek_payload_ = payload;
    return total;
}

void JgbwTx::advance() {
    if (len_ == 0) return;
    offset_ += peek_payload_;
    peek_payload_ = 0;
    if (offset_ >= len_) abort();
}

void JgbwTx::abort() {
    len_ = 0;
    offset_ = 0;
    peek_payload_ = 0;
}

bool JgbwTxPacer::window_open(uint32_t now_ms) const {
    return started_ && static_cast<uint32_t>(now_ms - window_start_) < BLE_JGBW_TX_PACE_MS;
}

uint8_t JgbwTxPacer::allowance(uint32_t now_ms) const {
    if (!window_open(now_ms)) return BLE_JGBW_TX_FRAGMENTS_PER_PACE;
    return count_ >= BLE_JGBW_TX_FRAGMENTS_PER_PACE ? 0 : static_cast<uint8_t>(BLE_JGBW_TX_FRAGMENTS_PER_PACE - count_);
}

void JgbwTxPacer::note_sent(uint32_t now_ms, uint8_t fragments) {
    if (!window_open(now_ms)) {
        started_ = true;
        window_start_ = now_ms;
        count_ = 0;
    }
    const unsigned total = static_cast<unsigned>(count_) + fragments;
    count_ = total > 255 ? 255 : static_cast<uint8_t>(total);
}

//------------------------------------------------------------------------------
// Cadence
//------------------------------------------------------------------------------
bool JgbwPeriodCadence::due(uint32_t now_ms, const JgbwPeriodKey& key, bool weight_changed, uint16_t att_mtu) const {
    if (!have_sent_) return true;
    const uint32_t elapsed = now_ms - last_ms_;
    if (elapsed >= JGBW_PERIOD_HEARTBEAT_MS) return true;
    if (key.dev_state != last_key_.dev_state) return true;  // at once, also while GRINDING

    const bool grinding = key.dev_state == BleDevState::GRINDING;
    const uint32_t min_interval =
        !grinding ? 0 : (att_mtu >= JGBW_FAST_MTU_MIN ? JGBW_PERIOD_GRINDING_FAST_MS : JGBW_PERIOD_GRINDING_SLOW_MS);
    if (key != last_key_ || (grinding && weight_changed)) return elapsed >= min_interval;
    return false;
}

void JgbwPeriodCadence::mark_sent(uint32_t now_ms, const JgbwPeriodKey& key) {
    have_sent_ = true;
    last_ms_ = now_ms;
    last_key_ = key;
}

//------------------------------------------------------------------------------
// Session
//------------------------------------------------------------------------------
void JgbwSession::reset() {
    connected_ = false;
    subscribed_ = false;
    handshaken_ = false;
    hello_pending_ = false;
    mtu_ = 0;
    connect_ms_ = 0;
    clock_running_ = false;
    cadence_.reset();
}

void JgbwSession::on_connect(uint32_t now_ms, bool clock_from_connect) {
    reset();
    connected_ = true;
    connect_ms_ = now_ms;
    clock_running_ = clock_from_connect;
}

void JgbwSession::note_activity(uint32_t now_ms) {
    if (!connected_ || clock_running_) return;
    clock_running_ = true;
    connect_ms_ = now_ms;
}

uint16_t jgbw_effective_mtu(uint16_t reported_mtu, uint16_t stack_mtu) {
    return reported_mtu > stack_mtu ? reported_mtu : stack_mtu;
}

size_t JgbwSession::packet_len() const {
    if (mtu_ <= 3) return JGBW_DEFAULT_PACKET_BYTES;
    const size_t value = static_cast<size_t>(mtu_) - 3;
    return value > JGBW_MAX_PACKET_BYTES ? JGBW_MAX_PACKET_BYTES : value;
}

void JgbwSession::on_handshake() {
    if (!connected_) return;
    handshaken_ = true;
    hello_pending_ = true;
}

bool JgbwSession::handshake_timed_out(uint32_t now_ms) const {
    return connected_ && clock_running_ && !handshaken_ &&
           static_cast<uint32_t>(now_ms - connect_ms_) >= JGBW_HANDSHAKE_TIMEOUT_MS;
}

bool JgbwSession::period_due(uint32_t now_ms, const JgbwPeriodKey& key, bool weight_changed) const {
    if (!connected_ || !handshaken_ || !subscribed_ || hello_pending_) return false;
    return cadence_.due(now_ms, key, weight_changed, mtu_);
}
