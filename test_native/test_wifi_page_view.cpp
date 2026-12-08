#include <unity.h>
#include <string.h>
#include "ui/wifi_page_view.h"

// Host tests of the WiFi menu page view (src/ui/wifi_page_view.*, chg029-M4). The Firmware section itself is covered by
// test_pull_ui_text.cpp; here only that it is embedded and driven by the input.

static WifiPageView build(const WifiPageInput& in) {
    WifiPageView v;
    wifi_page_view_build(in, &v);
    return v;
}

// Credentials stored and connected, Receive/Web off
static WifiPageInput connected() {
    WifiPageInput in;
    in.has_credentials = true;
    in.state = WiFiState::CONNECTED;
    in.ssid_display = "HomeNetwork";
    in.ip = "192.168.1.42";
    in.rssi_dbm = -58;
    in.hostname = "grindbyweight";
    in.server_running = true;
    in.pull.wifi_connected = true;
    in.pull.ble_enabled = true;
    return in;
}

static void test_not_set_up() {
    WifiPageInput in;
    in.ssid_display = "StaleName";
    in.ip = "10.0.0.9";
    in.hostname = "grindbyweight";
    WifiPageView v = build(in);
    TEST_ASSERT_EQUAL_STRING("Not set up", v.status_text);
    TEST_ASSERT_TRUE(v.status_tone == PullTone::NORMAL);
    TEST_ASSERT_EQUAL_STRING("--", v.network_text);
    TEST_ASSERT_EQUAL_STRING("--", v.ip_text);
    TEST_ASSERT_EQUAL_STRING("--", v.signal_text);
    TEST_ASSERT_EQUAL_STRING("grindbyweight.local", v.name_text);
    TEST_ASSERT_TRUE(v.setup_block_visible);
    TEST_ASSERT_FALSE(v.manage_block_visible);
    TEST_ASSERT_TRUE(v.toggles_disabled);
}

static void test_state_is_ignored_without_credentials() {
    WifiPageInput in = connected();
    in.has_credentials = false;  // right after Forget: the radio still says CONNECTED
    in.push_enabled = true;
    in.web_enabled = true;
    WifiPageView v = build(in);
    TEST_ASSERT_EQUAL_STRING("Not set up", v.status_text);
    TEST_ASSERT_EQUAL_STRING("--", v.ip_text);
    TEST_ASSERT_FALSE(v.listen_visible);
    TEST_ASSERT_FALSE(v.web_visible);
    TEST_ASSERT_FALSE(v.push_checked);
    TEST_ASSERT_FALSE(v.web_checked);
}

static void test_ble_warning_follows_ble_off() {
    WifiPageInput in;
    in.ble_off = true;
    TEST_ASSERT_TRUE(build(in).ble_warning_visible);
    in.ble_off = false;
    TEST_ASSERT_FALSE(build(in).ble_warning_visible);
}

static void test_connected() {
    WifiPageView v = build(connected());
    TEST_ASSERT_EQUAL_STRING("Connected", v.status_text);
    TEST_ASSERT_TRUE(v.status_tone == PullTone::GOOD);
    TEST_ASSERT_EQUAL_STRING("HomeNetwork", v.network_text);
    TEST_ASSERT_EQUAL_STRING("192.168.1.42", v.ip_text);
    TEST_ASSERT_EQUAL_STRING("-58 dBm Good", v.signal_text);
    TEST_ASSERT_FALSE(v.setup_block_visible);
    TEST_ASSERT_TRUE(v.manage_block_visible);
    TEST_ASSERT_FALSE(v.toggles_disabled);
}

static void test_connecting_and_retry_are_warnings_with_dashes() {
    WifiPageInput in = connected();
    in.state = WiFiState::CONNECTING;
    WifiPageView v = build(in);
    TEST_ASSERT_EQUAL_STRING("Connecting...", v.status_text);
    TEST_ASSERT_TRUE(v.status_tone == PullTone::WARN);
    TEST_ASSERT_EQUAL_STRING("--", v.ip_text);
    TEST_ASSERT_EQUAL_STRING("--", v.signal_text);
    TEST_ASSERT_EQUAL_STRING("HomeNetwork", v.network_text);

    in.state = WiFiState::WAITING_RETRY;
    in.retry_in_ms = 18000;
    v = build(in);
    TEST_ASSERT_EQUAL_STRING("Retry in 18s", v.status_text);
    TEST_ASSERT_TRUE(v.status_tone == PullTone::WARN);
}

static void test_listening_needs_server_and_receive() {
    WifiPageInput in = connected();
    in.push_enabled = true;
    WifiPageView v = build(in);
    TEST_ASSERT_TRUE(v.listen_visible);
    TEST_ASSERT_EQUAL_STRING("Listening:\ngrindbyweight.local", v.listen_text);
    TEST_ASSERT_FALSE(v.web_visible);

    in.server_running = false;
    TEST_ASSERT_FALSE(build(in).listen_visible);
    in.server_running = true;
    in.push_enabled = false;
    TEST_ASSERT_FALSE(build(in).listen_visible);
}

static void test_web_text_needs_server_and_web_switch() {
    WifiPageInput in = connected();
    in.web_enabled = true;
    WifiPageView v = build(in);
    TEST_ASSERT_TRUE(v.web_visible);
    TEST_ASSERT_EQUAL_STRING("Web interface:\ngrindbyweight.local\n192.168.1.42", v.web_text);
    TEST_ASSERT_FALSE(v.listen_visible);

    in.server_running = false;
    TEST_ASSERT_FALSE(build(in).web_visible);
}

static void test_web_text_without_ip_has_two_rows() {
    WifiPageInput in = connected();
    in.web_enabled = true;
    in.state = WiFiState::WAITING_RETRY;
    in.ip = "";
    WifiPageView v = build(in);
    TEST_ASSERT_TRUE(v.web_visible);
    TEST_ASSERT_EQUAL_STRING("Web interface:\ngrindbyweight.local", v.web_text);
}

static void test_confirm_block_follows_the_receive_switch_not_the_setting() {
    WifiPageInput in = connected();
    in.push_enabled = true;
    in.push_toggle_checked = false;
    TEST_ASSERT_FALSE(build(in).confirm_block_visible);
    in.push_enabled = false;
    in.push_toggle_checked = true;
    TEST_ASSERT_TRUE(build(in).confirm_block_visible);
}

static void test_switch_states() {
    WifiPageInput in = connected();
    in.push_enabled = true;
    in.web_enabled = true;
    in.accept_required = false;
    in.beta_channel = true;
    WifiPageView v = build(in);
    TEST_ASSERT_TRUE(v.push_checked);
    TEST_ASSERT_TRUE(v.web_checked);
    TEST_ASSERT_FALSE(v.confirm_checked);
    TEST_ASSERT_TRUE(v.beta_checked);
    TEST_ASSERT_FALSE(v.toggles_disabled);
}

static void test_switches_without_credentials_are_off_and_greyed_but_confirm_keeps_its_value() {
    WifiPageInput in;
    in.push_enabled = true;
    in.web_enabled = true;
    in.accept_required = true;
    WifiPageView v = build(in);
    TEST_ASSERT_FALSE(v.push_checked);
    TEST_ASSERT_FALSE(v.web_checked);
    TEST_ASSERT_TRUE(v.confirm_checked);
    TEST_ASSERT_TRUE(v.toggles_disabled);
}

static void test_firmware_section_is_embedded() {
    WifiPageInput in = connected();
    in.pull.state = PullState::AVAILABLE;
    in.pull.offer_version = "1.5.0-rc.3";
    in.pull.result_ms = 1000;
    in.pull.now_ms = 2000;
    WifiPageView v = build(in);
    TEST_ASSERT_EQUAL_STRING("v1.5.0-rc.3", v.firmware.latest);
    TEST_ASSERT_TRUE(v.firmware.latest_tone == PullTone::GOOD);
    TEST_ASSERT_TRUE(v.firmware.show_install);
    TEST_ASSERT_EQUAL_STRING("Install v1.5.0-rc.3", v.firmware.install_label);
    TEST_ASSERT_TRUE(v.firmware.check_enabled);

    in.pull.state = PullState::CHECKING;
    v = build(in);
    TEST_ASSERT_EQUAL_STRING("Checking...", v.firmware.check_label);
    TEST_ASSERT_FALSE(v.firmware.check_enabled);
    TEST_ASSERT_FALSE(v.firmware.beta_enabled);
}

static void test_firmware_notice_shows_the_refusal() {
    WifiPageInput in = connected();
    in.pull.notice = PullFailure::BLE_CONNECTED;
    WifiPageView v = build(in);
    TEST_ASSERT_TRUE(v.firmware.notice[0] != '\0');
}

static void test_null_out_does_not_crash() {
    WifiPageInput in;
    wifi_page_view_build(in, nullptr);
    TEST_PASS();
}

static void test_null_texts_in_the_input_do_not_crash() {
    WifiPageInput in = connected();
    in.ssid_display = nullptr;
    in.ip = nullptr;
    in.hostname = nullptr;
    in.push_enabled = true;
    in.web_enabled = true;
    WifiPageView v = build(in);
    TEST_ASSERT_EQUAL_STRING("--", v.network_text);
    TEST_ASSERT_EQUAL_STRING(".local", v.name_text);
}

static void test_longest_hostname_fits_every_buffer() {
    char host[WIFI_HOSTNAME_MAX_LEN + 1];
    memset(host, 'h', WIFI_HOSTNAME_MAX_LEN);
    host[WIFI_HOSTNAME_MAX_LEN] = '\0';
    WifiPageInput in = connected();
    in.hostname = host;
    in.push_enabled = true;
    in.web_enabled = true;
    WifiPageView v = build(in);
    TEST_ASSERT_EQUAL_UINT(WIFI_HOSTNAME_MAX_LEN + 6, strlen(v.name_text));
    TEST_ASSERT_TRUE(strlen(v.listen_text) < sizeof(v.listen_text));
    TEST_ASSERT_TRUE(strlen(v.web_text) < sizeof(v.web_text));
}

static void test_build_overwrites_previous_content() {
    WifiPageView v;
    v.listen_visible = true;
    v.web_visible = true;
    v.ble_warning_visible = true;
    strcpy(v.listen_text, "stale");
    WifiPageInput in;
    wifi_page_view_build(in, &v);
    TEST_ASSERT_FALSE(v.listen_visible);
    TEST_ASSERT_FALSE(v.web_visible);
    TEST_ASSERT_FALSE(v.ble_warning_visible);
    TEST_ASSERT_EQUAL_STRING("", v.listen_text);
}

void run_wifi_page_view_tests() {
    RUN_TEST(test_not_set_up);
    RUN_TEST(test_state_is_ignored_without_credentials);
    RUN_TEST(test_ble_warning_follows_ble_off);
    RUN_TEST(test_connected);
    RUN_TEST(test_connecting_and_retry_are_warnings_with_dashes);
    RUN_TEST(test_listening_needs_server_and_receive);
    RUN_TEST(test_web_text_needs_server_and_web_switch);
    RUN_TEST(test_web_text_without_ip_has_two_rows);
    RUN_TEST(test_confirm_block_follows_the_receive_switch_not_the_setting);
    RUN_TEST(test_switch_states);
    RUN_TEST(test_switches_without_credentials_are_off_and_greyed_but_confirm_keeps_its_value);
    RUN_TEST(test_firmware_section_is_embedded);
    RUN_TEST(test_firmware_notice_shows_the_refusal);
    RUN_TEST(test_null_out_does_not_crash);
    RUN_TEST(test_null_texts_in_the_input_do_not_crash);
    RUN_TEST(test_longest_hostname_fits_every_buffer);
    RUN_TEST(test_build_overwrites_previous_content);
}
