#include <unity.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "bluetooth/ble_disconnect.h"
#include "bluetooth/ble_tx_power.h"

// Host tests of the Bluetooth TX power presets (src/bluetooth/ble_tx_power.*, chg027).

static const BleTxPreset kAll[4] = {BleTxPreset::TX_LOW, BleTxPreset::TX_MEDIUM, BleTxPreset::TX_HIGH,
                                    BleTxPreset::TX_MAX};

static void test_tx_level_mapping() {
    const int expect[4] = {8, 11, 13, 15};
    for (int i = 0; i < 4; i++) {
        int level = -1;
        TEST_ASSERT_TRUE(ble_tx_preset_level(kAll[i], &level));
        TEST_ASSERT_EQUAL_INT(expect[i], level);
    }
}

static void test_tx_dbm_mapping() {
    const int expect[4] = {0, 9, 15, 20};
    for (int i = 0; i < 4; i++) {
        int dbm = -99;
        TEST_ASSERT_TRUE(ble_tx_preset_dbm(kAll[i], &dbm));
        TEST_ASSERT_EQUAL_INT(expect[i], dbm);
    }
}

static void test_tx_invalid_preset_leaves_output_untouched() {
    const BleTxPreset bad[2] = {BleTxPreset::COUNT, static_cast<BleTxPreset>(200)};
    for (BleTxPreset b : bad) {
        int level = 1234, dbm = 5678;
        TEST_ASSERT_FALSE(ble_tx_preset_level(b, &level));
        TEST_ASSERT_EQUAL_INT(1234, level);
        TEST_ASSERT_FALSE(ble_tx_preset_dbm(b, &dbm));
        TEST_ASSERT_EQUAL_INT(5678, dbm);
        TEST_ASSERT_EQUAL_STRING("", ble_tx_preset_name(b));
    }
}

static void test_tx_nullptr_safe() {
    TEST_ASSERT_FALSE(ble_tx_preset_level(BleTxPreset::TX_MEDIUM, nullptr));
    TEST_ASSERT_FALSE(ble_tx_preset_dbm(BleTxPreset::TX_MEDIUM, nullptr));
}

static void test_tx_from_stored() {
    const int outside[5] = {-1, 4, 255, INT32_MIN, INT32_MAX};
    for (int v : outside) TEST_ASSERT_TRUE(BleTxPreset::TX_MEDIUM == ble_tx_preset_from_stored(v));
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_TRUE(kAll[i] == ble_tx_preset_from_stored(i));
        TEST_ASSERT_EQUAL_INT(i, static_cast<int>(ble_tx_preset_from_stored(i)));
    }
    TEST_ASSERT_TRUE(BLE_TX_PRESET_DEFAULT == BleTxPreset::TX_MEDIUM);
    TEST_ASSERT_EQUAL_INT(4, BLE_TX_PRESET_COUNT);
}

static void test_tx_names() {
    TEST_ASSERT_EQUAL_STRING("low", ble_tx_preset_name(BleTxPreset::TX_LOW));
    TEST_ASSERT_EQUAL_STRING("medium", ble_tx_preset_name(BleTxPreset::TX_MEDIUM));
    TEST_ASSERT_EQUAL_STRING("high", ble_tx_preset_name(BleTxPreset::TX_HIGH));
    TEST_ASSERT_EQUAL_STRING("max", ble_tx_preset_name(BleTxPreset::TX_MAX));
}

static void test_tx_labels_exact() {
    const char* expect[4] = {"TX: Low 0 dBm", "TX: Medium +9 dBm", "TX: High +15 dBm", "TX: Max +20 dBm"};
    char buf[32];
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_STRING(expect[i], ble_tx_power_label(buf, sizeof(buf), i));
        TEST_ASSERT_TRUE(strlen(buf) <= 18);
    }
}

// The dBm in each label is the one ble_tx_preset_dbm reports (0 without a sign, others signed)
static void test_tx_labels_match_preset_dbm() {
    char buf[32];
    for (int i = 0; i < 4; i++) {
        int dbm = 99;
        TEST_ASSERT_TRUE(ble_tx_preset_dbm(kAll[i], &dbm));
        char expect[16];
        snprintf(expect, sizeof(expect), dbm == 0 ? "%d dBm" : "%+d dBm", dbm);
        ble_tx_power_label(buf, sizeof(buf), i);
        const size_t el = strlen(expect), ll = strlen(buf);
        TEST_ASSERT_TRUE(ll > el);
        TEST_ASSERT_EQUAL_STRING(expect, buf + ll - el);
        // and the name matches the label's word
        char word[16];
        snprintf(word, sizeof(word), "TX: %c", ble_tx_preset_name(kAll[i])[0] - 32);
        TEST_ASSERT_EQUAL_INT(0, strncmp(buf, word, strlen(word)));
    }
}

static void test_tx_label_clamps() {
    char buf[32];
    TEST_ASSERT_EQUAL_STRING("TX: Low 0 dBm", ble_tx_power_label(buf, sizeof(buf), -1));
    TEST_ASSERT_EQUAL_STRING("TX: Low 0 dBm", ble_tx_power_label(buf, sizeof(buf), INT32_MIN));
    TEST_ASSERT_EQUAL_STRING("TX: Max +20 dBm", ble_tx_power_label(buf, sizeof(buf), 4));
    TEST_ASSERT_EQUAL_STRING("TX: Max +20 dBm", ble_tx_power_label(buf, sizeof(buf), INT32_MAX));
}

static void test_tx_label_small_caps_and_null() {
    char buf[8];
    memset(buf, 'Z', sizeof(buf));
    TEST_ASSERT_EQUAL_PTR(buf, ble_tx_power_label(buf, 0, 1));  // cap 0 writes nothing
    TEST_ASSERT_EQUAL_CHAR('Z', buf[0]);
    ble_tx_power_label(buf, 1, 1);
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);
    ble_tx_power_label(buf, sizeof(buf), 1);  // truncated, still terminated
    TEST_ASSERT_EQUAL_CHAR('\0', buf[sizeof(buf) - 1]);
    TEST_ASSERT_EQUAL_UINT(sizeof(buf) - 1, strlen(buf));
    TEST_ASSERT_NULL(ble_tx_power_label(nullptr, 32, 1));
}

void run_ble_tx_power_tests() {
    RUN_TEST(test_tx_level_mapping);
    RUN_TEST(test_tx_dbm_mapping);
    RUN_TEST(test_tx_invalid_preset_leaves_output_untouched);
    RUN_TEST(test_tx_nullptr_safe);
    RUN_TEST(test_tx_from_stored);
    RUN_TEST(test_tx_names);
    RUN_TEST(test_tx_labels_exact);
    RUN_TEST(test_tx_labels_match_preset_dbm);
    RUN_TEST(test_tx_label_clamps);
    RUN_TEST(test_tx_label_small_caps_and_null);
}
