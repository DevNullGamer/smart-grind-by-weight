#include <unity.h>
#include <string.h>
#include "ui/ble_status_view.h"

// Host tests of the Bluetooth menu page view (src/ui/ble_status_view.*, chg029-M3).

static BleStatusView build(const BleStatusInput& in) {
    BleStatusView v;
    ble_status_view_build(in, &v);
    return v;
}

static void test_link_only_listening() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::LINK_ONLY;
    BleStatusView v = build(in);
    TEST_ASSERT_TRUE(v.status_visible);
    TEST_ASSERT_EQUAL_STRING("GaggiMate: listening", v.status_text);
    TEST_ASSERT_FALSE(v.timer_visible);
}

static void test_link_only_connected() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::LINK_ONLY;
    in.connected = true;
    BleStatusView v = build(in);
    TEST_ASSERT_TRUE(v.status_visible);
    TEST_ASSERT_EQUAL_STRING("GaggiMate: connected", v.status_text);
    TEST_ASSERT_FALSE(v.timer_visible);
}

static void test_link_only_handshaken() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::LINK_ONLY;
    in.connected = true;
    in.link_handshaken = true;
    BleStatusView v = build(in);
    TEST_ASSERT_EQUAL_STRING("GaggiMate: linked", v.status_text);
    TEST_ASSERT_FALSE(v.timer_visible);
}

static void test_link_only_ignores_timer_even_if_enabled_flag_set() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::LINK_ONLY;
    in.enabled = true;
    in.timeout_remaining_ms = 600000;
    BleStatusView v = build(in);
    TEST_ASSERT_FALSE(v.timer_visible);
    TEST_ASSERT_TRUE(v.enabled_checked);
}

static void test_full_advertising() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::FULL;
    in.enabled = true;
    in.timeout_remaining_ms = 30UL * 60000UL;
    BleStatusView v = build(in);
    TEST_ASSERT_TRUE(v.status_visible);
    TEST_ASSERT_EQUAL_STRING("Advertising", v.status_text);
    TEST_ASSERT_TRUE(v.timer_visible);
    TEST_ASSERT_EQUAL_STRING("Auto-disable in: 30 min", v.timer_text);
}

static void test_full_connected() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::FULL;
    in.enabled = true;
    in.connected = true;
    in.timeout_remaining_ms = 5UL * 60000UL;
    BleStatusView v = build(in);
    TEST_ASSERT_EQUAL_STRING("Connected", v.status_text);
    TEST_ASSERT_EQUAL_STRING("Auto-disable in: 5 min", v.timer_text);
}

static void test_timer_minute_truncation() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::FULL;
    in.enabled = true;
    in.timeout_remaining_ms = 0;
    TEST_ASSERT_EQUAL_STRING("Auto-disable in: 0 min", build(in).timer_text);
    in.timeout_remaining_ms = 59999;
    TEST_ASSERT_EQUAL_STRING("Auto-disable in: 0 min", build(in).timer_text);
    in.timeout_remaining_ms = 60000;
    TEST_ASSERT_EQUAL_STRING("Auto-disable in: 1 min", build(in).timer_text);
}

static void test_disabled_hides_status_and_timer() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::OFF;
    in.enabled = false;
    in.timeout_remaining_ms = 60000;
    BleStatusView v = build(in);
    TEST_ASSERT_FALSE(v.status_visible);
    TEST_ASSERT_FALSE(v.timer_visible);
    TEST_ASSERT_FALSE(v.enabled_checked);
}

static void test_enabled_checked_follows_enabled() {
    BleStatusInput in;
    in.enabled = true;
    in.link_mode = BleLinkMode::FULL;
    TEST_ASSERT_TRUE(build(in).enabled_checked);
    in.enabled = false;
    in.link_mode = BleLinkMode::OFF;
    TEST_ASSERT_FALSE(build(in).enabled_checked);
}

static void test_signal_connected_with_sample() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::FULL;
    in.enabled = true;
    in.connected = true;
    in.rssi_known = true;
    in.rssi_dbm = -62;
    TEST_ASSERT_EQUAL_STRING("-62 dBm Good", build(in).signal_text);
}

static void test_signal_without_sample_or_connection() {
    BleStatusInput in;
    in.link_mode = BleLinkMode::FULL;
    in.enabled = true;
    in.connected = true;
    in.rssi_known = false;
    TEST_ASSERT_EQUAL_STRING("--", build(in).signal_text);
    in.connected = false;
    in.rssi_known = true;
    in.rssi_dbm = -62;
    TEST_ASSERT_EQUAL_STRING("--", build(in).signal_text);
}

static void test_tx_readback() {
    BleStatusInput in;
    in.tx_known = true;
    in.tx_dbm = 9;
    TEST_ASSERT_EQUAL_STRING("+9 dBm", build(in).tx_text);
    in.tx_dbm = 20;
    TEST_ASSERT_EQUAL_STRING("+20 dBm", build(in).tx_text);
}

static void test_tx_preset_fallback() {
    BleStatusInput in;
    in.tx_known = false;
    in.tx_preset = BleTxPreset::TX_MAX;
    TEST_ASSERT_EQUAL_STRING("+20 dBm (setting)", build(in).tx_text);
    in.tx_preset = BleTxPreset::TX_LOW;
    TEST_ASSERT_EQUAL_STRING("+0 dBm (setting)", build(in).tx_text);
}

static void test_tx_invalid_preset() {
    BleStatusInput in;
    in.tx_known = false;
    in.tx_preset = BleTxPreset::COUNT;
    TEST_ASSERT_EQUAL_STRING("--", build(in).tx_text);
}

static void test_tx_readback_wins_over_preset() {
    BleStatusInput in;
    in.tx_known = true;
    in.tx_dbm = 9;
    in.tx_preset = BleTxPreset::TX_MAX;
    TEST_ASSERT_EQUAL_STRING("+9 dBm", build(in).tx_text);
}

static void test_null_out_does_not_crash() {
    BleStatusInput in;
    ble_status_view_build(in, nullptr);
    TEST_PASS();
}

static void test_build_overwrites_previous_content() {
    BleStatusView v;
    v.status_visible = true;
    v.timer_visible = true;
    strcpy(v.timer_text, "stale");
    BleStatusInput in;
    ble_status_view_build(in, &v);
    TEST_ASSERT_FALSE(v.status_visible);
    TEST_ASSERT_FALSE(v.timer_visible);
    TEST_ASSERT_EQUAL_STRING("", v.timer_text);
}

void run_ble_status_view_tests() {
    RUN_TEST(test_link_only_listening);
    RUN_TEST(test_link_only_connected);
    RUN_TEST(test_link_only_handshaken);
    RUN_TEST(test_link_only_ignores_timer_even_if_enabled_flag_set);
    RUN_TEST(test_full_advertising);
    RUN_TEST(test_full_connected);
    RUN_TEST(test_timer_minute_truncation);
    RUN_TEST(test_disabled_hides_status_and_timer);
    RUN_TEST(test_enabled_checked_follows_enabled);
    RUN_TEST(test_signal_connected_with_sample);
    RUN_TEST(test_signal_without_sample_or_connection);
    RUN_TEST(test_tx_readback);
    RUN_TEST(test_tx_preset_fallback);
    RUN_TEST(test_tx_invalid_preset);
    RUN_TEST(test_tx_readback_wins_over_preset);
    RUN_TEST(test_null_out_does_not_crash);
    RUN_TEST(test_build_overwrites_previous_content);
}
