#include <unity.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>
#include "bluetooth/ble_tx_power.h"
#include "config/grind_control.h"
#include "config/portal.h"
#include "config/user.h"
#include "network/portal_api.h"
#include "network/wifi_credentials.h"
#include "portal_vectors.h"
#include "system/menu_setting_models.h"
#include "system/menu_setting_table.h"
#include "system/screen_power.h"
#include "system/settings_store.h"
#include "system/ui_settings.h"

namespace {

const float kEps = 1e-4f;

// In-memory store with legacy defaults (an empty store reads the factory defaults)
class MapStore : public SettingsStore {
public:
    std::map<std::string, bool> bools;
    std::map<std::string, int32_t> ints;
    std::map<std::string, float> floats;
    static std::string k(const char* ns, const char* key) { return std::string(ns) + "/" + key; }

    bool get_bool(const char* ns, const char* key, bool d) override {
        auto it = bools.find(k(ns, key));
        return it == bools.end() ? d : it->second;
    }
    bool put_bool(const char* ns, const char* key, bool v) override { bools[k(ns, key)] = v; return true; }
    int32_t get_int(const char* ns, const char* key, int32_t d) override {
        auto it = ints.find(k(ns, key));
        return it == ints.end() ? d : it->second;
    }
    bool put_int(const char* ns, const char* key, int32_t v) override { ints[k(ns, key)] = v; return true; }
    float get_float(const char* ns, const char* key, float d) override {
        auto it = floats.find(k(ns, key));
        return it == floats.end() ? d : it->second;
    }
    bool put_float(const char* ns, const char* key, float v) override { floats[k(ns, key)] = v; return true; }
};

PortalError error_from_code(const std::string& code) {
    for (size_t i = 0; i < static_cast<size_t>(PortalError::COUNT); i++) {
        if (code == portal_error_info(static_cast<PortalError>(i)).code) return static_cast<PortalError>(i);
    }
    TEST_FAIL_MESSAGE(code.c_str());
    return PortalError::NONE;
}

int index_of(const char* key) {
    const int i = portal_field_find(key, strlen(key));
    if (i < 0) TEST_FAIL_MESSAGE(key);
    return i;
}

// The vector's value as a normalised float: bool 0/1, enum choice index, number as is
float expected_value(size_t field, const PJson& v) {
    const PortalField& f = portal_field(field);
    switch (v.kind) {
        case PJson::BOOL: return v.b ? 1.0f : 0.0f;
        case PJson::NUM: return static_cast<float>(v.n);
        case PJson::STR:
            for (uint8_t i = 0; i < f.choice_count; i++) if (v.s == f.choices[i]) return static_cast<float>(i);
            break;
        default: break;
    }
    TEST_FAIL_MESSAGE(f.key);
    return 0;
}

const char* type_name(PortalFieldType t) {
    switch (t) {
        case PortalFieldType::BOOL: return "bool";
        case PortalFieldType::INT: return "int";
        case PortalFieldType::NUMBER: return "number";
        case PortalFieldType::ENUM: return "enum";
        case PortalFieldType::STRING: return "string";
    }
    return "";
}

// Body as an exact, non-NUL-terminated buffer (like the HTTP layer hands it over)
PortalError parse_patch_text(const std::string& body, PortalPatch* out) {
    std::vector<char> buf(body.begin(), body.end());
    return portal_parse_patch(buf.data(), buf.size(), out);
}

PortalError parse_command_text(const std::string& body, PortalCommandRequest* out) {
    std::vector<char> buf(body.begin(), body.end());
    return portal_parse_command(buf.data(), buf.size(), out);
}

}  // namespace

static void test_error_table_matches_vectors() {
    const PJson& errors = portal_vectors().at("errors");
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(PortalError::COUNT) - 1, errors.a.size());
    for (size_t i = 0; i < errors.a.size(); i++) {
        const PortalErrorInfo& info = portal_error_info(static_cast<PortalError>(i + 1));
        TEST_ASSERT_EQUAL_STRING(errors.a[i].at("error").s.c_str(), info.code);
        TEST_ASSERT_EQUAL_INT(static_cast<int>(errors.a[i].at("status").n), info.status);
        TEST_ASSERT_TRUE(strlen(info.reason) > 0);
    }
    TEST_ASSERT_EQUAL_INT(200, portal_error_info(PortalError::NONE).status);
    TEST_ASSERT_EQUAL_INT(200, portal_error_info(PortalError::COUNT).status);  // out of range maps to NONE
}

static void test_field_table_matches_vectors() {
    const PJson& fields = portal_vectors().at("fields");
    TEST_ASSERT_EQUAL_UINT32(PORTAL_FIELD_COUNT, fields.a.size());
    const PortalValues defaults = portal_default_values();
    for (size_t i = 0; i < fields.a.size(); i++) {
        const PJson& v = fields.a[i];
        const PortalField& f = portal_field(i);
        TEST_ASSERT_EQUAL_STRING(v.at("key").s.c_str(), f.key);
        TEST_ASSERT_EQUAL_STRING(v.at("type").s.c_str(), type_name(f.type));
        TEST_ASSERT_EQUAL_STRING(v.at("group").s.c_str(), portal_field_group(i));
        TEST_ASSERT_EQUAL_STRING(v.find("unit") ? v.at("unit").s.c_str() : "", f.unit);
        if (f.type == PortalFieldType::INT || f.type == PortalFieldType::NUMBER || f.type == PortalFieldType::STRING) {
            TEST_ASSERT_FLOAT_WITHIN(kEps, static_cast<float>(v.at("min").n), f.min);
            TEST_ASSERT_FLOAT_WITHIN(kEps, static_cast<float>(v.at("max").n), f.max);
            TEST_ASSERT_FLOAT_WITHIN(kEps, v.find("step") ? static_cast<float>(v.at("step").n) : 0.0f, f.step);
        }
        if (f.type == PortalFieldType::ENUM) {
            const PJson& choices = v.at("choices");
            TEST_ASSERT_EQUAL_UINT32(f.choice_count, choices.a.size());
            for (size_t c = 0; c < choices.a.size(); c++) TEST_ASSERT_EQUAL_STRING(choices.a[c].s.c_str(), f.choices[c]);
        }
        if (f.type == PortalFieldType::STRING) {
            TEST_ASSERT_EQUAL_STRING(v.at("default").s.c_str(), defaults.device_name);
            continue;
        }
        TEST_ASSERT_FLOAT_WITHIN(kEps, expected_value(i, v.at("default")), f.def);
        TEST_ASSERT_FLOAT_WITHIN(kEps, f.def, defaults.v[i]);
    }
    const PJson& names = portal_vectors().at("profile_names");
    for (size_t i = 0; i < names.a.size(); i++) TEST_ASSERT_EQUAL_STRING(names.a[i].s.c_str(), portal_profile_name(static_cast<int>(i)));
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", portal_profile_name(3));
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", portal_profile_name(-1));
    TEST_ASSERT_EQUAL_INT(1, defaults.current_profile);
}

static void test_field_find() {
    TEST_ASSERT_EQUAL_INT(PF_LOGGING, portal_field_find("logging", 7));
    TEST_ASSERT_EQUAL_INT(PF_CUSTOM_TIME_S, portal_field_find("custom_time_s", 13));
    TEST_ASSERT_EQUAL_INT(-1, portal_field_find("logging", 6));      // prefix
    TEST_ASSERT_EQUAL_INT(-1, portal_field_find("loggingx", 8));
    TEST_ASSERT_EQUAL_INT(-1, portal_field_find("Logging", 7));
    TEST_ASSERT_EQUAL_INT(-1, portal_field_find("", 0));
    TEST_ASSERT_EQUAL_INT(-1, portal_field_find(nullptr, 0));
}

static void test_patch_vectors() {
    const PJson& cases = portal_vectors().at("patch_cases");
    TEST_ASSERT_TRUE(cases.a.size() > 100);
    for (const PJson& c : cases.a) {
        const std::string& name = c.at("name").s;
        PortalPatch patch;
        patch.present = 0xFFFFFFFFu;  // must be reset by the parser
        const PortalError err = parse_patch_text(c.at("body").s, &patch);
        if (!c.at("error").is_null()) {
            TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(error_from_code(c.at("error").s)), static_cast<int>(err), name.c_str());
            TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, patch.present, name.c_str());  // all or nothing
            TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, patch.adjusted, name.c_str());
            continue;
        }
        TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(PortalError::NONE), static_cast<int>(err), name.c_str());
        uint32_t want_present = 0, want_adjusted = 0;
        for (const auto& kv : c.at("values").o) {
            const int idx = index_of(kv.first.c_str());
            want_present |= 1u << idx;
            TEST_ASSERT_TRUE_MESSAGE(patch.has(idx), name.c_str());
            if (portal_field(idx).type == PortalFieldType::STRING) {
                TEST_ASSERT_EQUAL_STRING_MESSAGE(kv.second.s.c_str(), patch.device_name, name.c_str());
                continue;
            }
            TEST_ASSERT_FLOAT_WITHIN_MESSAGE(kEps, expected_value(idx, kv.second), patch.v[idx], name.c_str());
        }
        for (const PJson& k : c.at("adjusted").a) want_adjusted |= 1u << index_of(k.s.c_str());
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(want_present, patch.present, name.c_str());
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(want_adjusted, patch.adjusted, name.c_str());
    }
}

static void test_command_vectors() {
    const PJson& cases = portal_vectors().at("command_cases");
    TEST_ASSERT_TRUE(cases.a.size() > 30);
    for (const PJson& c : cases.a) {
        const std::string& name = c.at("name").s;
        PortalCommandRequest req;
        req.cmd = PortalCommand::MOTOR_TEST;
        req.profile = 7;
        const PortalError err = parse_command_text(c.at("body").s, &req);
        if (!c.at("error").is_null()) {
            TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(error_from_code(c.at("error").s)), static_cast<int>(err), name.c_str());
            TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(PortalCommand::STOP), static_cast<int>(req.cmd), name.c_str());  // reset
            TEST_ASSERT_EQUAL_INT_MESSAGE(-1, req.profile, name.c_str());
            continue;
        }
        TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(PortalError::NONE), static_cast<int>(err), name.c_str());
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c.at("cmd").s.c_str(), portal_command_name(req.cmd), name.c_str());
        TEST_ASSERT_EQUAL_INT_MESSAGE(c.at("profile").is_null() ? -1 : static_cast<int>(c.at("profile").n), req.profile, name.c_str());
    }
}

static void test_parse_null_and_empty_inputs() {
    PortalPatch patch;
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::EMPTY_BODY), static_cast<int>(portal_parse_patch(nullptr, 0, &patch)));
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::EMPTY_BODY), static_cast<int>(portal_parse_patch("{}", 0, &patch)));
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::EMPTY_PATCH), static_cast<int>(portal_parse_patch("{}", 2, nullptr)));
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch("{\"logging\":true}", 16, nullptr)));
    PortalCommandRequest req;
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::EMPTY_BODY), static_cast<int>(portal_parse_command(nullptr, 0, &req)));
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_command("{\"cmd\":\"stop\"}", 14, nullptr)));
}

static void test_parse_ignores_bytes_past_len() {
    // The buffer continues with a valid-looking tail; only len bytes count
    const char body[] = "{\"logging\":true}{\"swipe\":true}";
    PortalPatch patch;
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, 16, &patch)));
    TEST_ASSERT_TRUE(patch.has(PF_LOGGING));
    TEST_ASSERT_FALSE(patch.has(PF_SWIPE));
    // A NUL inside the body is never valid
    const char with_nul[] = {'{', '"', 'l', 'o', 'g', 'g', 'i', 'n', 'g', '"', ':', 't', 'r', 'u', 'e', '\0', '}'};
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::MALFORMED_JSON), static_cast<int>(portal_parse_patch(with_nul, sizeof(with_nul), &patch)));
    // Non-ASCII bytes in a string are refused too
    const char utf8[] = "{\"grind_mode\":\"w\xC3\xA9\"}";
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::MALFORMED_JSON), static_cast<int>(portal_parse_patch(utf8, sizeof(utf8) - 1, &patch)));
}

static void test_brightness_clamps_exactly_like_the_menu_slider() {
    // Every whole input from far below to far above the slider: result == menu clamp of the slider position
    for (int in = -300; in <= 400; in++) {
        const SliderSettingDef& def = slider_setting_def(SliderSetting::BRIGHTNESS_NORMAL);
        int pos = in < def.min ? def.min : (in > def.max ? def.max : in);
        pos = def.clamp_pos(pos);
        char body[64];
        snprintf(body, sizeof(body), "{\"brightness_normal\":%d}", in);
        PortalPatch patch;
        TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)));
        TEST_ASSERT_EQUAL_INT_MESSAGE(pos, static_cast<int>(patch.v[PF_BRIGHTNESS_NORMAL]), body);
    }
    for (int in = -300; in <= 400; in += 7) {
        const SliderSettingDef& def = slider_setting_def(SliderSetting::BRIGHTNESS_SCREENSAVER);
        int pos = in < def.min ? def.min : (in > def.max ? def.max : in);
        pos = def.clamp_pos(pos);
        char body[64];
        snprintf(body, sizeof(body), "{\"brightness_screensaver\":%d}", in);
        PortalPatch patch;
        TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)));
        TEST_ASSERT_EQUAL_INT_MESSAGE(pos, static_cast<int>(patch.v[PF_BRIGHTNESS_SCREENSAVER]), body);
    }
}

static void test_purge_amount_matches_every_slider_position() {
    const SliderSettingDef& def = slider_setting_def(SliderSetting::PURGE_AMOUNT);
    for (int pos = def.min; pos <= def.max; pos++) {
        char body[64];
        snprintf(body, sizeof(body), "{\"purge_amount_g\":%.1f}", pos / 10.0);
        PortalPatch patch;
        TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)));
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(kEps, purge_amount_from_slider(pos), patch.v[PF_PURGE_AMOUNT_G], body);
        TEST_ASSERT_FALSE_MESSAGE((patch.adjusted >> PF_PURGE_AMOUNT_G) & 1u, body);
    }
    // Hundredths: the same slider position as the menu would pick
    for (int hundredths = -20; hundredths <= 400; hundredths++) {
        char body[64];
        snprintf(body, sizeof(body), "{\"purge_amount_g\":%.2f}", hundredths / 100.0);
        PortalPatch patch;
        TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)));
        const float expected = purge_amount_from_slider(purge_slider_from_amount(static_cast<float>(hundredths / 100.0)));
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(kEps, expected, patch.v[PF_PURGE_AMOUNT_G], body);
        TEST_ASSERT_TRUE(patch.v[PF_PURGE_AMOUNT_G] >= GRIND_PURGE_AMOUNT_MIN_G - kEps);
        TEST_ASSERT_TRUE(patch.v[PF_PURGE_AMOUNT_G] <= GRIND_PURGE_AMOUNT_MAX_G + kEps);
    }
}

static void test_freshness_lands_on_a_menu_step() {
    for (int tenths = -10; tenths <= 600; tenths++) {
        char body[64];
        snprintf(body, sizeof(body), "{\"freshness_hours\":%.1f}", tenths / 10.0);
        PortalPatch patch;
        TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)));
        const float result = patch.v[PF_FRESHNESS_HOURS];
        bool is_step = false;
        for (int i = 0; i < kFreshnessStepCount; i++) is_step = is_step || fabsf(result - kFreshnessStepsHours[i]) < kEps;
        TEST_ASSERT_TRUE_MESSAGE(is_step, body);
        // The menu would load the stored value back to the same step
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(kEps, result, freshness_hours_from_index(freshness_index_from_hours(result)), body);
    }
}

static void test_profile_limits_follow_the_firmware_constants() {
    TEST_ASSERT_EQUAL_FLOAT(USER_MIN_TARGET_WEIGHT_G, portal_field(PF_SINGLE_WEIGHT_G).min);
    TEST_ASSERT_EQUAL_FLOAT(USER_MAX_TARGET_WEIGHT_G, portal_field(PF_CUSTOM_WEIGHT_G).max);
    TEST_ASSERT_EQUAL_FLOAT(USER_MIN_TARGET_TIME_S, portal_field(PF_DOUBLE_TIME_S).min);
    TEST_ASSERT_EQUAL_FLOAT(USER_MAX_TARGET_TIME_S, portal_field(PF_CUSTOM_TIME_S).max);
    TEST_ASSERT_EQUAL_FLOAT(USER_SINGLE_ESPRESSO_WEIGHT_G, portal_field(PF_SINGLE_WEIGHT_G).def);
    TEST_ASSERT_EQUAL_FLOAT(USER_DOUBLE_ESPRESSO_TIME_S, portal_field(PF_DOUBLE_TIME_S).def);
    TEST_ASSERT_EQUAL_FLOAT(USER_CUSTOM_PROFILE_WEIGHT_G, portal_field(PF_CUSTOM_WEIGHT_G).def);
    // The accepted range is [min, max] on the stored float, like ProfileController::is_*_valid
    PortalPatch patch;
    const char* just_below = "{\"single_weight_g\":4.999}";
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::OUT_OF_RANGE), static_cast<int>(portal_parse_patch(just_below, strlen(just_below), &patch)));
    const char* just_above = "{\"single_time_s\":25.001}";
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::OUT_OF_RANGE), static_cast<int>(portal_parse_patch(just_above, strlen(just_above), &patch)));
}

static void test_defaults_equal_an_empty_ui_settings_store() {
    MapStore store;
    UiSettings settings(store);
    PortalValues loaded = portal_default_values();
    for (size_t i = 0; i < PORTAL_SETTING_COUNT; i++) loaded.v[i] = -1.0f;
    portal_load_settings(settings, &loaded);
    const PortalValues defaults = portal_default_values();
    for (size_t i = 0; i < PORTAL_SETTING_COUNT; i++) {
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(kEps, defaults.v[i], loaded.v[i], portal_field(i).key);
    }
    // Profile targets are not part of UiSettings and stay untouched
    TEST_ASSERT_EQUAL_FLOAT(defaults.v[PF_SINGLE_WEIGHT_G], loaded.v[PF_SINGLE_WEIGHT_G]);
    portal_load_settings(settings, nullptr);  // must not crash
}

static void test_load_settings_converts_like_the_menu() {
    MapStore store;
    UiSettings settings(store);
    settings.set_ble_startup(false);
    settings.set_logging_enabled(true);
    settings.set_swipe_enabled(true);
    settings.set_auto_start(true);
    settings.set_auto_return(true);
    settings.set_brightness_normal(0.57f);
    settings.set_brightness_screensaver(0.0f);   // below the floor
    settings.set_purge_mode(0);
    settings.set_purge_amount_g(1.7f);
    settings.set_freshness_hours(12.0f);
    store.ints["grinder/grind_mode"] = 1;
    PortalValues v = portal_default_values();
    portal_load_settings(settings, &v);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v.v[PF_BLE_STARTUP]);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v.v[PF_LOGGING]);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v.v[PF_SWIPE]);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v.v[PF_AUTO_START]);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v.v[PF_AUTO_RETURN]);
    TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(brightness_percent_from_fraction(0.57f)), v.v[PF_BRIGHTNESS_NORMAL]);
    TEST_ASSERT_EQUAL_FLOAT(15.0f, v.v[PF_BRIGHTNESS_SCREENSAVER]);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v.v[PF_PURGE_MODE]);
    TEST_ASSERT_FLOAT_WITHIN(kEps, 1.7f, v.v[PF_PURGE_AMOUNT_G]);
    TEST_ASSERT_EQUAL_FLOAT(12.0f, v.v[PF_FRESHNESS_HOURS]);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v.v[PF_GRIND_MODE]);
    // Odd stored values: purge mode other than 0 reads as Remove, freshness off-step as the menu default (8 h)
    settings.set_purge_mode(7);
    settings.set_freshness_hours(5.5f);
    store.ints["grinder/grind_mode"] = 9;
    portal_load_settings(settings, &v);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v.v[PF_PURGE_MODE]);
    TEST_ASSERT_EQUAL_FLOAT(8.0f, v.v[PF_FRESHNESS_HOURS]);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v.v[PF_GRIND_MODE]);
}

static void test_device_name_validator_matches_wifi_manager_rule() {
    // Same characters and hyphen rule as wifi_validate_hostname (what WiFiManager accepts), but at most 24 long
    for (int len = 1; len <= 63; len++) {
        const std::string name(static_cast<size_t>(len), 'a');
        TEST_ASSERT_TRUE(wifi_validate_hostname(name.c_str()));
        TEST_ASSERT_EQUAL_MESSAGE(len <= 24, portal_device_name_valid(name.c_str()), name.c_str());
    }
    for (int c = 0; c < 256; c++) {
        const char text[4] = {'a', static_cast<char>(c), 'b', '\0'};
        if (c == 0) continue;
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        TEST_ASSERT_EQUAL_MESSAGE(ok, portal_device_name_valid(text), "character set");
        TEST_ASSERT_EQUAL(wifi_validate_hostname(text), portal_device_name_valid(text));
    }
    TEST_ASSERT_FALSE(portal_device_name_valid(nullptr));
    TEST_ASSERT_FALSE(portal_device_name_valid(""));
    TEST_ASSERT_FALSE(portal_device_name_valid("-a"));
    TEST_ASSERT_FALSE(portal_device_name_valid("a-"));
    TEST_ASSERT_FALSE(portal_device_name_valid("Grind"));  // refused, not folded
    TEST_ASSERT_TRUE(portal_device_name_valid("a--b"));
    TEST_ASSERT_TRUE(portal_device_name_valid(WIFI_DEFAULT_HOSTNAME));
    TEST_ASSERT_EQUAL_UINT32(PORTAL_DEVICE_NAME_MAX_LEN, 24);
    TEST_ASSERT_TRUE(strlen(WIFI_DEFAULT_HOSTNAME) <= PORTAL_DEVICE_NAME_MAX_LEN);
}

static void test_device_name_is_a_device_setting_not_a_ui_setting() {
    TEST_ASSERT_EQUAL_STRING("device", portal_field_group(PF_DEVICE_NAME));
    TEST_ASSERT_EQUAL_STRING("settings", portal_field_group(PF_GRIND_MODE));
    TEST_ASSERT_EQUAL_STRING("profile", portal_field_group(PF_SINGLE_WEIGHT_G));
    TEST_ASSERT_EQUAL_UINT32(PORTAL_FIELD_COUNT - 1, PF_DEVICE_NAME);
    PortalValues defaults = portal_default_values();
    TEST_ASSERT_EQUAL_STRING(WIFI_DEFAULT_HOSTNAME, defaults.device_name);
    // portal_load_settings leaves it to the caller (WiFiManager owns the name)
    MapStore store;
    UiSettings settings(store);
    strcpy(defaults.device_name, "kept");
    portal_load_settings(settings, &defaults);
    TEST_ASSERT_EQUAL_STRING("kept", defaults.device_name);
}

static void test_device_name_patch_sets_only_the_name() {
    PortalPatch patch;
    const char* body = "{\"device_name\":\"bar-1\"}";
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)));
    TEST_ASSERT_EQUAL_UINT32(1u << PF_DEVICE_NAME, patch.present);
    TEST_ASSERT_EQUAL_UINT32(0, patch.adjusted);  // never clamped
    TEST_ASSERT_EQUAL_STRING("bar-1", patch.device_name);
    // A failed patch leaves no name behind
    const char* bad = "{\"device_name\":\"Bar\"}";
    patch.device_name[0] = 'x';
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::INVALID_DEVICE_NAME), static_cast<int>(portal_parse_patch(bad, strlen(bad), &patch)));
    TEST_ASSERT_EQUAL_CHAR('\0', patch.device_name[0]);
    TEST_ASSERT_EQUAL_INT(400, portal_error_info(PortalError::INVALID_DEVICE_NAME).status);
    TEST_ASSERT_EQUAL_STRING("invalid_device_name", portal_error_info(PortalError::INVALID_DEVICE_NAME).code);
}

static void test_patch_reply_carries_the_new_address() {
    char buf[1024];
    PortalValues applied = portal_default_values();
    strcpy(applied.device_name, "bar-1");
    TEST_ASSERT_TRUE(portal_encode_patch_reply(applied, 0, buf, sizeof(buf), true));
    PJson j = portal_json_parse(buf);
    TEST_ASSERT_EQUAL_STRING("bar-1.local", j.at("address").s.c_str());
    TEST_ASSERT_EQUAL_STRING("bar-1", j.at("values").at("device_name").s.c_str());
    TEST_ASSERT_TRUE(portal_encode_patch_reply(applied, 0, buf, sizeof(buf)));
    j = portal_json_parse(buf);
    TEST_ASSERT_NULL(j.find("address"));  // only when the name changed
}

static void test_load_settings_off_grid_purge_amount() {
    MapStore store;
    UiSettings settings(store);
    PortalValues v;
    settings.set_purge_amount_g(1.74f);
    portal_load_settings(settings, &v);
    TEST_ASSERT_FLOAT_WITHIN(kEps, 1.7f, v.v[PF_PURGE_AMOUNT_G]);
    settings.set_purge_amount_g(5.0f);
    portal_load_settings(settings, &v);
    TEST_ASSERT_FLOAT_WITHIN(kEps, 2.5f, v.v[PF_PURGE_AMOUNT_G]);
}

static void test_brightness_store_round_trip_is_within_one_percent() {
    // What a PATCH applies (percent -> fraction -> store) reads back through the menu's own conversion
    // ((int)(fraction * 100) truncates), so some percentages come back one lower. The API reports the stored
    // reading (PORTAL-API.md "Brightness read-back"); this pins the size of that quirk.
    int off_by_one = 0;
    for (int pct = 15; pct <= 100; pct++) {
        MapStore store;
        UiSettings settings(store);
        settings.set_brightness_normal(brightness_fraction_from_percent(pct));
        PortalValues v;
        portal_load_settings(settings, &v);
        const int back = static_cast<int>(v.v[PF_BRIGHTNESS_NORMAL]);
        TEST_ASSERT_TRUE_MESSAGE(back == pct || back == pct - 1, "round trip");
        if (back != pct) off_by_one++;
    }
    TEST_ASSERT_TRUE(off_by_one <= 5);  // two today (53 and 59)
    TEST_ASSERT_EQUAL_INT(100, [] {  // the extremes are exact
        MapStore store;
        UiSettings settings(store);
        settings.set_brightness_normal(brightness_fraction_from_percent(100));
        PortalValues v;
        portal_load_settings(settings, &v);
        return static_cast<int>(v.v[PF_BRIGHTNESS_NORMAL]);
    }());
}

static bool encoded_is_json(const char* text, PJson* out) {
    *out = portal_json_parse(text);
    return out->kind == PJson::OBJ;
}

static void test_encode_error() {
    char buf[256];
    TEST_ASSERT_TRUE(portal_encode_error(PortalError::BAD_HOST, buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_EQUAL_STRING("bad_host", j.at("error").s.c_str());
    TEST_ASSERT_EQUAL_STRING(portal_error_info(PortalError::BAD_HOST).reason, j.at("reason").s.c_str());
    TEST_ASSERT_TRUE(portal_encode_error(PortalError::NONE, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true}", buf);
    // Every error encodes into a modest buffer as valid JSON
    for (size_t i = 1; i < static_cast<size_t>(PortalError::COUNT); i++) {
        TEST_ASSERT_TRUE(portal_encode_error(static_cast<PortalError>(i), buf, sizeof(buf)));
        TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
        TEST_ASSERT_EQUAL_STRING(portal_error_info(static_cast<PortalError>(i)).code, j.at("error").s.c_str());
    }
}

static void test_encode_values_round_trips_the_defaults() {
    char buf[1024];
    PortalValues values = portal_default_values();
    values.current_profile = 2;
    TEST_ASSERT_TRUE(portal_encode_values(values, buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_EQUAL_INT(2, static_cast<int>(j.at("current_profile").n));
    const PJson& v = j.at("values");
    TEST_ASSERT_EQUAL_UINT32(PORTAL_FIELD_COUNT, v.o.size());
    for (size_t i = 0; i < PORTAL_FIELD_COUNT; i++) {
        TEST_ASSERT_EQUAL_STRING(portal_field(i).key, v.o[i].first.c_str());  // table order
        if (portal_field(i).type == PortalFieldType::STRING) {
            TEST_ASSERT_EQUAL_STRING(values.device_name, v.o[i].second.s.c_str());
            continue;
        }
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(kEps, values.v[i], expected_value(i, v.o[i].second), portal_field(i).key);
    }
    // Typed like the contract says: booleans and strings, not 0/1
    TEST_ASSERT_EQUAL(static_cast<int>(PJson::BOOL), static_cast<int>(v.at("ble_startup").kind));
    TEST_ASSERT_EQUAL(static_cast<int>(PJson::STR), static_cast<int>(v.at("purge_mode").kind));
    TEST_ASSERT_EQUAL(static_cast<int>(PJson::NUM), static_cast<int>(v.at("brightness_normal").kind));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"single_weight_g\":9.0"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"custom_weight_g\":21.5"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"brightness_normal\":100"));
}

static void test_encode_values_enum_and_bool_out_of_range_are_clamped() {
    char buf[1024];
    PortalValues values = portal_default_values();
    values.v[PF_PURGE_MODE] = 7.0f;
    values.v[PF_GRIND_MODE] = -3.0f;
    TEST_ASSERT_TRUE(portal_encode_values(values, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"purge_mode\":\"remove\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"grind_mode\":\"weight\""));
}

static void test_encode_patch_reply_lists_adjusted_keys() {
    char buf[1024];
    PortalValues applied = portal_default_values();
    const uint32_t mask = (1u << PF_BRIGHTNESS_NORMAL) | (1u << PF_FRESHNESS_HOURS);
    TEST_ASSERT_TRUE(portal_encode_patch_reply(applied, mask, buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_TRUE(j.at("ok").b);
    TEST_ASSERT_EQUAL_UINT32(PORTAL_FIELD_COUNT, j.at("values").o.size());
    const PJson& adjusted = j.at("adjusted");
    TEST_ASSERT_EQUAL_UINT32(2, adjusted.a.size());
    TEST_ASSERT_EQUAL_STRING("brightness_normal", adjusted.a[0].s.c_str());
    TEST_ASSERT_EQUAL_STRING("freshness_hours", adjusted.a[1].s.c_str());
    TEST_ASSERT_TRUE(portal_encode_patch_reply(applied, 0, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"adjusted\":[]"));
}

static void test_encode_schema_matches_the_field_table() {
    static char buf[4096];
    TEST_ASSERT_TRUE(portal_encode_schema(buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    const PJson& fields = j.at("fields");
    TEST_ASSERT_EQUAL_UINT32(PORTAL_FIELD_COUNT, fields.a.size());
    const PJson& vec_fields = portal_vectors().at("fields");
    for (size_t i = 0; i < PORTAL_FIELD_COUNT; i++) {
        // The encoded schema carries exactly what the vectors list (key, type, group, unit, limits, choices, default)
        const PJson& got = fields.a[i];
        const PJson& want = vec_fields.a[i];
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(want.o.size(), got.o.size(), portal_field(i).key);
        for (const auto& kv : want.o) {
            const PJson& g = got.at(kv.first.c_str());
            TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(kv.second.kind), static_cast<int>(g.kind), kv.first.c_str());
            if (kv.second.kind == PJson::STR) TEST_ASSERT_EQUAL_STRING(kv.second.s.c_str(), g.s.c_str());
            if (kv.second.kind == PJson::NUM) TEST_ASSERT_FLOAT_WITHIN(kEps, static_cast<float>(kv.second.n), static_cast<float>(g.n));
            if (kv.second.kind == PJson::BOOL) TEST_ASSERT_EQUAL(kv.second.b, g.b);
        }
    }
    const PJson& profiles = j.at("profiles");
    TEST_ASSERT_EQUAL_UINT32(3, profiles.a.size());
    TEST_ASSERT_EQUAL_STRING("DOUBLE", profiles.a[1].at("name").s.c_str());
    TEST_ASSERT_EQUAL_STRING("double_weight_g", profiles.a[1].at("weight_key").s.c_str());
    TEST_ASSERT_EQUAL_STRING("custom_time_s", profiles.a[2].at("time_key").s.c_str());
}

static void test_encode_command_reply() {
    char buf[128];
    PortalCommandRequest req;
    req.cmd = PortalCommand::START;
    req.profile = 2;
    TEST_ASSERT_TRUE(portal_encode_command_reply(req, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true,\"cmd\":\"start\",\"profile\":2,\"lead_in_ms\":3000}", buf);
    req.cmd = PortalCommand::STOP;
    req.profile = -1;
    TEST_ASSERT_TRUE(portal_encode_command_reply(req, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true,\"cmd\":\"stop\"}", buf);
    req.cmd = PortalCommand::MOTOR_TEST;
    TEST_ASSERT_TRUE(portal_encode_command_reply(req, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true,\"cmd\":\"motor_test\"}", buf);
}

static void test_encode_status() {
    char buf[512];
    PortalStatus s;
    s.ui_state = "grinding";
    s.grind_phase = "predictive";
    s.busy = true;
    s.weight_g = 12.345f;
    s.motor_available = true;
    s.uptime_s = 4000000000u;
    s.build = 731;
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_EQUAL_STRING("grinding", j.at("ui_state").s.c_str());
    TEST_ASSERT_EQUAL_STRING("predictive", j.at("grind_phase").s.c_str());
    TEST_ASSERT_TRUE(j.at("busy").b);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 12.345f, static_cast<float>(j.at("weight_g").n));
    TEST_ASSERT_TRUE(j.at("start_block").is_null());
    TEST_ASSERT_TRUE(j.at("motor_test_block").is_null());
    TEST_ASSERT_TRUE(j.at("uptime_s").n == 4000000000.0);  // Unity double support is off
    TEST_ASSERT_EQUAL_INT(731, static_cast<int>(j.at("build").n));
    TEST_ASSERT_TRUE(j.at("web_interface").b);

    s.weight_g = NAN;
    s.build = -1;
    s.start_block = PortalError::LOAD_CELL_NO_DATA;
    s.motor_test_block = PortalError::MOTOR_FAULT;
    s.ui_state = "we\"ird";
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_TRUE(j.at("weight_g").is_null());
    TEST_ASSERT_TRUE(j.at("build").is_null());
    TEST_ASSERT_EQUAL_STRING("load_cell_no_data", j.at("start_block").s.c_str());
    TEST_ASSERT_EQUAL_STRING("motor_fault", j.at("motor_test_block").s.c_str());
    TEST_ASSERT_EQUAL_STRING("we\"ird", j.at("ui_state").s.c_str());  // escaped on the wire
    s.weight_g = INFINITY;
    s.ui_state = nullptr;
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
}

static PortalStatus status_from_vector(const PJson& in) {
    PortalStatus s;
    s.ui_state = in.at("ui_state").s.c_str();
    s.grind_phase = in.at("grind_phase").s.c_str();
    s.busy = in.at("busy").b;
    s.weight_g = in.at("weight_g").is_null() ? NAN : static_cast<float>(in.at("weight_g").n);
    s.motor_available = in.at("motor_available").b;
    s.start_block = in.at("start_block").is_null() ? PortalError::NONE : error_from_code(in.at("start_block").s);
    s.motor_test_block = in.at("motor_test_block").is_null() ? PortalError::NONE : error_from_code(in.at("motor_test_block").s);
    s.uptime_s = static_cast<uint32_t>(in.at("uptime_s").n);
    s.build = in.at("build").is_null() ? -1 : static_cast<int32_t>(in.at("build").n);
    s.web_interface = in.at("web_interface").b;
    for (const PJson& w : in.at("warnings").a) {
        const int index = portal_warning_index(w.s.c_str());
        if (index < 0) TEST_FAIL_MESSAGE(w.s.c_str());
        s.warnings = static_cast<uint16_t>(s.warnings | (1u << index));
    }
    return s;
}

static void test_status_vectors() {
    const PJson& cases = portal_vectors().at("status_cases");
    TEST_ASSERT_TRUE(cases.a.size() >= 9);
    for (const PJson& c : cases.a) {
        const std::string& name = c.at("name").s;
        const PortalStatus s = status_from_vector(c.at("input"));
        char buf[512];
        TEST_ASSERT_TRUE_MESSAGE(portal_encode_status(s, buf, sizeof(buf)), name.c_str());
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c.at("json").s.c_str(), buf, name.c_str());
    }
}

static void test_warning_table_is_unique_lower_snake_case() {
    for (size_t i = 0; i < PORTAL_WARNING_COUNT; i++) {
        const char* name = portal_warning_name(i);
        TEST_ASSERT_TRUE(strlen(name) > 0 && strlen(name) <= 32);
        for (const char* p = name; *p; p++) TEST_ASSERT_TRUE((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_');
        TEST_ASSERT_EQUAL_INT(static_cast<int>(i), portal_warning_index(name));  // unique: the first match is itself
    }
    TEST_ASSERT_EQUAL_STRING("", portal_warning_name(PORTAL_WARNING_COUNT));
    TEST_ASSERT_EQUAL_INT(-1, portal_warning_index("nope"));
    TEST_ASSERT_EQUAL_INT(-1, portal_warning_index(""));
    TEST_ASSERT_EQUAL_INT(-1, portal_warning_index(nullptr));
    TEST_ASSERT_EQUAL_STRING("motor_fault", portal_warning_name(1));
}

static void test_status_warnings_empty_ordered_and_bounded() {
    char buf[PORTAL_STATUS_JSON_MAX];
    PortalStatus s;
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, ",\"web_interface\":true,\"warnings\":[]}"));  // appended after web_interface

    s.warnings = static_cast<uint16_t>((1u << 8) | (1u << 1));  // bit order is the output order
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"warnings\":[\"motor_fault\",\"load_cell_not_calibrated\"]}"));

    s.warnings = 0xFFFF;  // unknown bits beyond the table are ignored, all nine known ones come out
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_EQUAL_UINT32(PORTAL_WARNING_COUNT, j.at("warnings").a.size());
    for (size_t i = 0; i < PORTAL_WARNING_COUNT; i++) {
        TEST_ASSERT_EQUAL_STRING(portal_warning_name(i), j.at("warnings").a[i].s.c_str());
    }
    s.warnings = static_cast<uint16_t>(0xFFFFu << PORTAL_WARNING_COUNT);  // only unknown bits
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"warnings\":[]}"));
}

static void test_status_worst_case_leaves_margin_in_its_buffer() {
    PortalStatus s;
    s.ui_state = "ota_update_failed";
    s.grind_phase = "time_additional_pulse";
    s.busy = true;
    s.weight_g = -1000.123f;
    s.start_block = PortalError::LOAD_CELL_NOT_CONNECTED;
    s.motor_test_block = PortalError::UPDATE_IN_PROGRESS;
    s.uptime_s = 4294967295u;
    s.build = 2147483647;
    s.warnings = 0xFFFF;
    char buf[PORTAL_STATUS_JSON_MAX];
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(strlen(buf) + 100 < PORTAL_STATUS_JSON_MAX);  // documented worst case 470 bytes, margin for later
}

static void test_status_truncates_safely_with_warnings() {
    PortalStatus s;
    s.warnings = 0xFFFF;
    char full[PORTAL_STATUS_JSON_MAX];
    TEST_ASSERT_TRUE(portal_encode_status(s, full, sizeof(full)));
    const size_t full_len = strlen(full);
    char buf[PORTAL_STATUS_JSON_MAX];
    for (size_t cap = 1; cap <= full_len; cap++) {  // every cut, including inside the warnings array
        memset(buf, 'x', sizeof(buf));
        TEST_ASSERT_FALSE(portal_encode_status(s, buf, cap));
        TEST_ASSERT_EQUAL_UINT32(cap - 1, strlen(buf));
    }
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, full_len + 1));  // exactly enough
    TEST_ASSERT_FALSE(portal_encode_status(s, buf, 0));
}

static float stat_float(const PJson& v) {
    if (v.kind == PJson::STR) return v.s == "nan" ? NAN : (v.s == "inf" ? INFINITY : -INFINITY);
    return static_cast<float>(v.n);
}

static PortalStats stats_from_vector(const PJson& in) {
    PortalStats s;
    s.total_grinds = static_cast<uint32_t>(in.at("total_grinds").n);
    s.single = static_cast<uint32_t>(in.at("single").n);
    s.double_shots = static_cast<uint32_t>(in.at("double").n);
    s.custom = static_cast<uint32_t>(in.at("custom").n);
    s.weight_mode = static_cast<uint32_t>(in.at("weight_mode").n);
    s.time_mode = static_cast<uint32_t>(in.at("time_mode").n);
    s.total_weight_kg = stat_float(in.at("total_weight_kg"));
    s.motor_runtime_s = static_cast<uint32_t>(in.at("motor_runtime_s").n);
    s.avg_abs_error_g = stat_float(in.at("avg_abs_error_g"));
    s.total_pulses = static_cast<uint32_t>(in.at("total_pulses").n);
    s.avg_pulses = stat_float(in.at("avg_pulses"));
    s.time_pulses = static_cast<uint32_t>(in.at("time_pulses").n);
    s.powered_minutes = static_cast<uint64_t>(in.at("powered_minutes").n);
    return s;
}

static PortalStats stats_at_every_maximum() {
    PortalStats s;
    s.total_grinds = s.single = s.double_shots = s.custom = s.weight_mode = s.time_mode = 4294967295u;
    s.motor_runtime_s = s.total_pulses = s.time_pulses = 4294967295u;
    s.total_weight_kg = s.avg_abs_error_g = s.avg_pulses = 3.0e38f;
    s.powered_minutes = 4294967295ull * 60ull + 59ull;
    return s;
}

static void test_stats_vectors() {
    const PJson& cases = portal_vectors().at("stats_cases");
    TEST_ASSERT_TRUE(cases.a.size() >= 10);
    for (const PJson& c : cases.a) {
        const std::string& name = c.at("name").s;
        char buf[PORTAL_STATS_JSON_MAX];
        TEST_ASSERT_TRUE_MESSAGE(portal_encode_stats(stats_from_vector(c.at("input")), buf, sizeof(buf)), name.c_str());
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c.at("json").s.c_str(), buf, name.c_str());
        PJson j;
        TEST_ASSERT_TRUE_MESSAGE(encoded_is_json(buf, &j), name.c_str());
    }
}

static void test_stats_zero_state_is_all_zero_and_valid_json() {
    char buf[PORTAL_STATS_JSON_MAX];
    TEST_ASSERT_TRUE(portal_encode_stats(PortalStats(), buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_EQUAL_UINT32(13, j.o.size());
    for (const auto& member : j.o) TEST_ASSERT_TRUE_MESSAGE(member.second.n == 0.0, member.first.c_str());
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"avg_abs_error_g\":0.0,"));  // no samples: 0.0, never NaN or null
}

static void test_stats_worst_case_fits_its_buffer_with_margin() {
    char buf[PORTAL_STATS_JSON_MAX];
    TEST_ASSERT_TRUE(portal_encode_stats(stats_at_every_maximum(), buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_TRUE(strlen(buf) + 100 < PORTAL_STATS_JSON_MAX);  // PORTAL-API.md documents the longest reply
    TEST_ASSERT_TRUE(j.at("total_weight_kg").n == PORTAL_STATS_FLOAT_MAX);
    TEST_ASSERT_TRUE(j.at("powered_minutes").n == 257698037759.0);
}

static void test_stats_truncation_never_yields_a_complete_reply() {
    const PortalStats s = stats_at_every_maximum();
    char full[PORTAL_STATS_JSON_MAX];
    TEST_ASSERT_TRUE(portal_encode_stats(s, full, sizeof(full)));
    const size_t full_len = strlen(full);
    char buf[PORTAL_STATS_JSON_MAX];
    for (size_t cap = 1; cap <= full_len; cap++) {  // every cut, including inside a number
        memset(buf, 'x', sizeof(buf));
        TEST_ASSERT_FALSE(portal_encode_stats(s, buf, cap));
        TEST_ASSERT_EQUAL_UINT32(cap - 1, strlen(buf));
    }
    TEST_ASSERT_TRUE(portal_encode_stats(s, buf, full_len + 1));
    TEST_ASSERT_FALSE(portal_encode_stats(s, buf, 0));
}

static void test_stats_fractions_are_bounded_one_by_one() {
    char buf[PORTAL_STATS_JSON_MAX];
    PortalStats s;
    s.total_weight_kg = NAN;
    s.avg_abs_error_g = -0.0f;
    s.avg_pulses = INFINITY;
    TEST_ASSERT_TRUE(portal_encode_stats(s, buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_TRUE(j.at("total_weight_kg").n == 0.0);
    TEST_ASSERT_TRUE(j.at("avg_abs_error_g").n == 0.0);
    TEST_ASSERT_TRUE(j.at("avg_pulses").n == 0.0);  // infinity is not a usable number either
}

static float diagnostics_float(const PJson& v) {
    if (v.kind == PJson::STR) return v.s == "nan" ? NAN : (v.s == "inf" ? INFINITY : -INFINITY);
    return static_cast<float>(v.n);
}

static PortalDiagnostics diagnostics_from_vector(const PJson& in) {
    PortalDiagnostics d;
    d.calibrated = in.at("calibrated").b;
    d.cal_factor = diagnostics_float(in.at("cal_factor"));
    d.std_dev_g = diagnostics_float(in.at("std_dev_g"));
    d.noise_ok = in.at("noise_ok").b;
    d.sample_rate_sps = diagnostics_float(in.at("sample_rate_sps"));
    d.motor_latency_ms = diagnostics_float(in.at("motor_latency_ms"));
    d.wifi_rssi_known = !in.at("wifi_rssi_dbm").is_null();
    if (d.wifi_rssi_known) d.wifi_rssi_dbm = static_cast<int32_t>(in.at("wifi_rssi_dbm").n);
    const std::string& ble = in.at("ble").s;
    bool found = false;
    for (size_t i = 0; i < PORTAL_BLE_STATE_COUNT; i++) {
        if (ble == portal_ble_state_name(static_cast<PortalBleState>(i))) {
            d.ble = static_cast<PortalBleState>(i);
            found = true;
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(found, ble.c_str());
    d.board = in.at("board").s.c_str();  // the vector outlives the encode call
    d.board_source = in.at("board_source").s.c_str();
    d.push_armed = in.at("push_armed").b;
    d.ble_rssi_known = !in.at("ble_rssi_dbm").is_null();
    if (d.ble_rssi_known) d.ble_rssi_dbm = static_cast<int32_t>(in.at("ble_rssi_dbm").n);
    d.ble_tx_known = !in.at("ble_tx_dbm").is_null();
    if (d.ble_tx_known) d.ble_tx_dbm = static_cast<int32_t>(in.at("ble_tx_dbm").n);
    return d;
}

static PortalDiagnostics diagnostics_at_every_maximum() {
    PortalDiagnostics d;
    d.calibrated = false;
    d.cal_factor = -3.0e38f;
    d.std_dev_g = d.sample_rate_sps = d.motor_latency_ms = 3.0e38f;
    d.noise_ok = false;
    d.wifi_rssi_known = true;
    d.wifi_rssi_dbm = INT32_MIN;
    d.ble = PortalBleState::LINK_CONNECTED;  // the longest words (14 characters; link_listening is as long)
    d.board = "UNKNOWN";
    d.board_source = "default";
    d.ble_rssi_known = true;
    d.ble_rssi_dbm = INT32_MIN;
    d.ble_tx_known = true;
    d.ble_tx_dbm = INT32_MIN;  // -24, as long as it gets
    return d;
}

static void test_diagnostics_vectors() {
    const PJson& cases = portal_vectors().at("diagnostics_cases");
    TEST_ASSERT_TRUE(cases.a.size() >= 20);
    for (const PJson& c : cases.a) {
        const std::string& name = c.at("name").s;
        char buf[PORTAL_DIAGNOSTICS_JSON_MAX];
        TEST_ASSERT_TRUE_MESSAGE(portal_encode_diagnostics(diagnostics_from_vector(c.at("input")), buf, sizeof(buf)),
                                 name.c_str());
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c.at("json").s.c_str(), buf, name.c_str());
        PJson j;
        TEST_ASSERT_TRUE_MESSAGE(encoded_is_json(buf, &j), name.c_str());
    }
}

static void test_diagnostics_default_state_is_valid_json_with_null_signal() {
    char buf[PORTAL_DIAGNOSTICS_JSON_MAX];
    TEST_ASSERT_TRUE(portal_encode_diagnostics(PortalDiagnostics(), buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_EQUAL_UINT32(13, j.o.size());
    TEST_ASSERT_TRUE(j.at("wifi_rssi_dbm").is_null());
    TEST_ASSERT_TRUE(j.at("ble_rssi_dbm").is_null());
    TEST_ASSERT_TRUE(j.at("ble_tx_dbm").is_null());
    TEST_ASSERT_EQUAL_STRING("off", j.at("ble").s.c_str());
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", j.at("board").s.c_str());
    TEST_ASSERT_EQUAL_STRING("none", j.at("board_source").s.c_str());
}

static void test_diagnostics_worst_case_is_under_384_bytes_with_margin() {
    char buf[PORTAL_DIAGNOSTICS_JSON_MAX];
    TEST_ASSERT_TRUE(portal_encode_diagnostics(diagnostics_at_every_maximum(), buf, sizeof(buf)));
    PJson j;
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_EQUAL_UINT32(384, PORTAL_DIAGNOSTICS_JSON_MAX);
    TEST_ASSERT_TRUE(strlen(buf) < 384);
    TEST_ASSERT_TRUE(strlen(buf) + 50 < PORTAL_DIAGNOSTICS_JSON_MAX);  // documented worst case about 290 bytes
    TEST_ASSERT_TRUE(j.at("ble_rssi_dbm").n == PORTAL_DIAGNOSTICS_RSSI_MIN_DBM);
    TEST_ASSERT_TRUE(j.at("ble_tx_dbm").n == PORTAL_DIAGNOSTICS_BLE_TX_MIN_DBM);
    TEST_ASSERT_TRUE(j.at("cal_factor").n == -PORTAL_DIAGNOSTICS_FLOAT_MAX);
    TEST_ASSERT_TRUE(j.at("std_dev_g").n == PORTAL_DIAGNOSTICS_FLOAT_MAX);
    TEST_ASSERT_TRUE(j.at("motor_latency_ms").n == 1000000.0);
    TEST_ASSERT_TRUE(j.at("wifi_rssi_dbm").n == PORTAL_DIAGNOSTICS_RSSI_MIN_DBM);
}

static void test_diagnostics_ble_link_numbers_clamp_and_null() {
    char buf[PORTAL_DIAGNOSTICS_JSON_MAX];
    PJson j;
    const struct { int32_t in; double rssi; double tx; } cases[] = {
        {-127, -127, -24}, {-128, -127, -24}, {-24, -24, -24}, {-25, -25, -24}, {0, 0, 0}, {5, 0, 5},
        {20, 0, 20},       {21, 0, 20},       {INT32_MIN, -127, -24}, {INT32_MAX, 0, 20}};
    for (const auto& c : cases) {
        PortalDiagnostics d;
        d.ble_rssi_known = d.ble_tx_known = true;
        d.ble_rssi_dbm = d.ble_tx_dbm = c.in;
        TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
        TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
        TEST_ASSERT_TRUE(j.at("ble_rssi_dbm").n == c.rssi);
        TEST_ASSERT_TRUE(j.at("ble_tx_dbm").n == c.tx);
    }
    PortalDiagnostics d;  // unknown is null whatever the stored number
    d.ble_rssi_dbm = d.ble_tx_dbm = -50;
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_TRUE(j.at("ble_rssi_dbm").is_null() && j.at("ble_tx_dbm").is_null());
}

static void test_diagnostics_longest_ble_word_is_the_one_the_worst_case_uses() {
    size_t longest = 0;
    for (size_t i = 0; i < PORTAL_BLE_STATE_COUNT; i++) {
        const size_t n = strlen(portal_ble_state_name(static_cast<PortalBleState>(i)));
        if (n > longest) longest = n;
    }
    TEST_ASSERT_EQUAL_UINT32(strlen(portal_ble_state_name(PortalBleState::LINK_CONNECTED)), longest);
    TEST_ASSERT_EQUAL_STRING("off", portal_ble_state_name(PortalBleState::OFF));
    TEST_ASSERT_EQUAL_STRING("advertising", portal_ble_state_name(PortalBleState::ADVERTISING));
    TEST_ASSERT_EQUAL_STRING("connected", portal_ble_state_name(PortalBleState::CONNECTED));
    TEST_ASSERT_EQUAL_STRING("link_listening", portal_ble_state_name(PortalBleState::LINK_LISTENING));
    TEST_ASSERT_EQUAL_STRING("link_connected", portal_ble_state_name(PortalBleState::LINK_CONNECTED));
    TEST_ASSERT_EQUAL_STRING("link_linked", portal_ble_state_name(PortalBleState::LINK_LINKED));
    TEST_ASSERT_EQUAL_STRING("off", portal_ble_state_name(PortalBleState::COUNT));  // out of range reads as off
    TEST_ASSERT_EQUAL_STRING("off", portal_ble_state_name(static_cast<PortalBleState>(200)));
}

static void test_diagnostics_truncation_never_yields_a_complete_reply() {
    const PortalDiagnostics d = diagnostics_at_every_maximum();
    char full[PORTAL_DIAGNOSTICS_JSON_MAX];
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, full, sizeof(full)));
    const size_t full_len = strlen(full);
    char buf[PORTAL_DIAGNOSTICS_JSON_MAX];
    for (size_t cap = 1; cap <= full_len; cap++) {  // every cut, including inside a number and inside a word
        memset(buf, 'x', sizeof(buf));
        TEST_ASSERT_FALSE(portal_encode_diagnostics(d, buf, cap));
        TEST_ASSERT_EQUAL_UINT32(cap - 1, strlen(buf));
    }
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, full_len + 1));
    TEST_ASSERT_FALSE(portal_encode_diagnostics(d, buf, 0));
    // the same for the default (null signal) reply
    const PortalDiagnostics dflt;
    TEST_ASSERT_TRUE(portal_encode_diagnostics(dflt, full, sizeof(full)));
    const size_t dflt_len = strlen(full);
    for (size_t cap = 1; cap <= dflt_len; cap++) {
        memset(buf, 'x', sizeof(buf));
        TEST_ASSERT_FALSE(portal_encode_diagnostics(dflt, buf, cap));
        TEST_ASSERT_EQUAL_UINT32(cap - 1, strlen(buf));
    }
}

static void test_diagnostics_numbers_are_bounded_one_by_one() {
    char buf[PORTAL_DIAGNOSTICS_JSON_MAX];
    PJson j;
    PortalDiagnostics d;
    d.cal_factor = NAN;
    d.std_dev_g = -INFINITY;
    d.sample_rate_sps = INFINITY;
    d.motor_latency_ms = NAN;
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_TRUE(j.at("cal_factor").n == 0.0 && j.at("std_dev_g").n == 0.0);
    TEST_ASSERT_TRUE(j.at("sample_rate_sps").n == 0.0 && j.at("motor_latency_ms").n == 0.0);

    d = PortalDiagnostics();
    d.cal_factor = -0.0f;
    d.std_dev_g = -0.0f;
    d.motor_latency_ms = -INFINITY;
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
    TEST_ASSERT_NULL(strstr(buf, "-0"));  // never "-0.0"
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));

    d = PortalDiagnostics();
    d.cal_factor = INFINITY;  // an infinite factor is not a usable number: 0, not the bound
    d.motor_latency_ms = INFINITY;
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_TRUE(j.at("cal_factor").n == 0.0 && j.at("motor_latency_ms").n == 0.0);

    d = PortalDiagnostics();
    d.wifi_rssi_known = true;
    d.wifi_rssi_dbm = 5;
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"wifi_rssi_dbm\":0,"));
    d.wifi_rssi_dbm = -58;
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"wifi_rssi_dbm\":-58,"));
}

static void test_diagnostics_board_words_outside_the_vocabulary_are_replaced() {
    char buf[PORTAL_DIAGNOSTICS_JSON_MAX];
    PJson j;
    PortalDiagnostics d;
    d.board = "a\"b\\c\n and a very long board name that must never reach the wire";
    d.board_source = nullptr;
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", j.at("board").s.c_str());
    TEST_ASSERT_EQUAL_STRING("none", j.at("board_source").s.c_str());
    d.board = nullptr;
    d.board_source = "v1";  // case matters: the words are exactly the ones BoardConfig spells
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_EQUAL_STRING("UNKNOWN", j.at("board").s.c_str());
    TEST_ASSERT_EQUAL_STRING("none", j.at("board_source").s.c_str());
    const char* const boards[] = {"V1", "V2", "UNKNOWN"};
    const char* const sources[] = {"none", "probe", "user", "cached", "default"};
    for (const char* b : boards) {
        for (const char* s : sources) {
            d.board = b;
            d.board_source = s;
            TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
            TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
            TEST_ASSERT_EQUAL_STRING(b, j.at("board").s.c_str());
            TEST_ASSERT_EQUAL_STRING(s, j.at("board_source").s.c_str());
        }
    }
}

static void check_diag_order(const PJson& j) {
    static const char* const keys[] = {"calibrated", "cal_factor", "std_dev_g", "noise_ok", "sample_rate_sps",
                                       "motor_latency_ms", "wifi_rssi_dbm", "ble", "board", "board_source", "push_armed",
                                       "ble_rssi_dbm", "ble_tx_dbm"};
    TEST_ASSERT_EQUAL_UINT32(13, j.o.size());
    for (size_t i = 0; i < 13; i++) TEST_ASSERT_EQUAL_STRING(keys[i], j.o[i].first.c_str());
}

static void test_diagnostics_g3a_edge_matrix() {
    char buf[PORTAL_DIAGNOSTICS_JSON_MAX];
    PJson j;
    // every ble state, in order, and unknown rssi is null whatever the stored number
    for (int st = 0; st < static_cast<int>(PORTAL_BLE_STATE_COUNT); st++) {
        PortalDiagnostics d;
        d.ble = static_cast<PortalBleState>(st);
        for (int32_t junk : {0, 99, -50, INT32_MIN, INT32_MAX}) {
            d.wifi_rssi_known = false;
            d.wifi_rssi_dbm = junk;
            TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
            TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
            check_diag_order(j);
            TEST_ASSERT_TRUE(j.at("wifi_rssi_dbm").is_null());
            TEST_ASSERT_EQUAL_STRING(portal_ble_state_name(d.ble), j.at("ble").s.c_str());
        }
    }
    // rssi clamp
    const struct { int32_t in; double out; } rssi[] = {{-127, -127}, {-128, -127}, {5, 0}, {0, 0}, {INT32_MIN, -127},
                                                       {INT32_MAX, 0}, {-1, -1}};
    for (const auto& r : rssi) {
        PortalDiagnostics d;
        d.wifi_rssi_known = true;
        d.wifi_rssi_dbm = r.in;
        TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
        TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
        TEST_ASSERT_TRUE(j.at("wifi_rssi_dbm").n == r.out);
    }
    // cal_factor
    const struct { float in; double out; } cal[] = {{NAN, 0}, {INFINITY, 0}, {-INFINITY, 0}, {-0.0f, 0}, {1e9f, 1e9},
                                                    {-1e9f, -1e9}, {1e10f, 1e9}, {-1e10f, -1e9}, {1e-9f, 0}};
    for (const auto& c : cal) {
        PortalDiagnostics d;
        d.cal_factor = c.in;
        TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
        TEST_ASSERT_NULL(strstr(buf, "-0.0"));
        TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
        TEST_ASSERT_TRUE(j.at("cal_factor").n == c.out);
    }
    // latency
    const struct { float in; double out; } lat[] = {{-5, 0}, {0, 0}, {0.4999f, 0}, {0.5f, 1}, {1e6f, 1e6}, {1e7f, 1e6},
                                                    {NAN, 0}, {INFINITY, 0}, {-INFINITY, 0}};
    for (const auto& c : lat) {
        PortalDiagnostics d;
        d.motor_latency_ms = c.in;
        TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
        TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
        TEST_ASSERT_TRUE(j.at("motor_latency_ms").n == c.out);
    }
    // std_dev negative, rate huge
    PortalDiagnostics d;
    d.std_dev_g = -3.0f;
    d.sample_rate_sps = 3e38f;
    TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
    TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
    TEST_ASSERT_TRUE(j.at("std_dev_g").n == 0.0);
    TEST_ASSERT_TRUE(j.at("sample_rate_sps").n == 1e9);
    // words with an empty string, a quote or a backslash never reach the wire
    const char* const bad[] = {"", "\"", "\\", "v2", "V2 ", "X\"Y\\"};
    for (const char* b : bad) {
        d = PortalDiagnostics();
        d.board = b;
        d.board_source = b;
        TEST_ASSERT_TRUE(portal_encode_diagnostics(d, buf, sizeof(buf)));
        TEST_ASSERT_TRUE(encoded_is_json(buf, &j));
        TEST_ASSERT_EQUAL_STRING("UNKNOWN", j.at("board").s.c_str());
        TEST_ASSERT_EQUAL_STRING("none", j.at("board_source").s.c_str());
        TEST_ASSERT_NULL(strchr(buf, 92));  // 92 is the backslash
    }
}

static void test_diagnostics_g3a_truncation_canary_every_capacity() {
    PortalDiagnostics worst;
    worst.cal_factor = -1e10f;
    worst.std_dev_g = 1e10f;
    worst.sample_rate_sps = 1e10f;
    worst.motor_latency_ms = 1e7f;
    worst.wifi_rssi_known = true;
    worst.wifi_rssi_dbm = INT32_MIN;
    worst.ble_rssi_known = true;
    worst.ble_rssi_dbm = INT32_MIN;
    worst.ble_tx_known = true;
    worst.ble_tx_dbm = INT32_MIN;
    worst.ble = PortalBleState::LINK_CONNECTED;
    worst.board_source = "default";
    const PortalDiagnostics cases[] = {worst, PortalDiagnostics()};
    for (const auto& d : cases) {
        char full[PORTAL_DIAGNOSTICS_JSON_MAX];
        TEST_ASSERT_TRUE(portal_encode_diagnostics(d, full, sizeof(full)));
        const size_t len = strlen(full);
        for (size_t cap = 0; cap <= len + 1; cap++) {
            char region[PORTAL_DIAGNOSTICS_JSON_MAX + 16];
            memset(region, 0x5A, sizeof(region));
            char* buf = region + 8;
            const bool ok = portal_encode_diagnostics(d, buf, cap);
            for (size_t k = cap; k < cap + 8; k++) TEST_ASSERT_EQUAL_UINT8(0x5A, static_cast<uint8_t>(buf[k]));
            for (size_t k = 0; k < 8; k++) TEST_ASSERT_EQUAL_UINT8(0x5A, static_cast<uint8_t>(region[k]));
            if (ok) {
                TEST_ASSERT_TRUE(cap == len + 1);
                TEST_ASSERT_EQUAL_STRING(full, buf);
            } else {
                TEST_ASSERT_TRUE(cap <= len);
                if (cap > 0) {  // a strict prefix of the document: cannot be a complete object
                    TEST_ASSERT_EQUAL_UINT32(cap - 1, strlen(buf));
                    TEST_ASSERT_EQUAL_INT(0, strncmp(buf, full, cap - 1));
                    TEST_ASSERT_TRUE(strlen(buf) == 0 || buf[strlen(buf) - 1] != '}');
                }
            }
        }
    }
}

static void test_encode_escapes_control_characters() {
    char buf[256];
    PortalStatus s;
    s.ui_state = "a\x01" "b\n\\";
    TEST_ASSERT_TRUE(portal_encode_status(s, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, "a\\u0001b"));
    PJson j = portal_json_parse(buf);
    TEST_ASSERT_EQUAL_STRING("a\x01" "b\n\\", j.at("ui_state").s.c_str());
}

static void test_encoders_truncate_safely() {
    char buf[64];
    PortalValues values = portal_default_values();
    for (size_t cap = 1; cap < sizeof(buf); cap += 7) {
        memset(buf, 'x', sizeof(buf));
        TEST_ASSERT_FALSE(portal_encode_values(values, buf, cap));
        TEST_ASSERT_EQUAL_UINT32(cap - 1, strlen(buf));  // cut at the buffer, NUL-terminated
        memset(buf, 'x', sizeof(buf));
        TEST_ASSERT_FALSE(portal_encode_schema(buf, cap));
        TEST_ASSERT_EQUAL_UINT32(cap - 1, strlen(buf));
    }
    TEST_ASSERT_FALSE(portal_encode_error(PortalError::BUSY, buf, 0));  // no room at all, no write
    TEST_ASSERT_FALSE(portal_encode_error(PortalError::BUSY, nullptr, 0));
    char tiny[1] = {'x'};
    TEST_ASSERT_FALSE(portal_encode_error(PortalError::BUSY, tiny, sizeof(tiny)));
    TEST_ASSERT_EQUAL_CHAR('\0', tiny[0]);
}

static void test_encoded_sizes_fit_a_reasonable_buffer() {
    // Documented buffer sizes of PORTAL-API.md: values/patch reply 1 KB, schema 4 KB
    static char buf[4096];
    PortalValues values = portal_default_values();
    TEST_ASSERT_TRUE(portal_encode_values(values, buf, 1024));
    values.v[PF_SINGLE_WEIGHT_G] = 1000.0f;
    TEST_ASSERT_TRUE(portal_encode_patch_reply(values, (1u << PORTAL_FIELD_COUNT) - 1, buf, 1024));
    TEST_ASSERT_TRUE(portal_encode_schema(buf, 4096));
    TEST_ASSERT_TRUE(strlen(buf) < 4096);
}

//------------------------------------------------------------------------------
// Screen timeouts (chg018 step 4)
//------------------------------------------------------------------------------
namespace {
// The slider position the portal UI controller stores for a normalised API value (slider_position() there)
int screen_position(bool dim, float value) {
    return dim ? screen_minutes_to_index(static_cast<int>(lroundf(value)), kDimMinutesSteps, kDimMinutesStepCount)
               : screen_minutes_to_index(static_cast<int>(lroundf(value)), kOffMinutesSteps, kOffMinutesStepCount);
}
}  // namespace

static void test_screen_timeout_fields_sit_after_grind_mode_and_move_the_rest() {
    TEST_ASSERT_EQUAL_UINT32(14, PORTAL_SETTING_COUNT);
    TEST_ASSERT_EQUAL_UINT32(21, PORTAL_FIELD_COUNT);
    TEST_ASSERT_EQUAL_UINT32(4, PORTAL_ENUM_MAX_CHOICES);
    TEST_ASSERT_EQUAL_UINT32(10, PF_GRIND_MODE);
    TEST_ASSERT_EQUAL_UINT32(11, PF_SCREEN_DIM_MIN);
    TEST_ASSERT_EQUAL_UINT32(12, PF_SCREEN_OFF_MIN);
    TEST_ASSERT_EQUAL_UINT32(13, PF_BLE_TX_POWER);
    TEST_ASSERT_EQUAL_UINT32(14, PF_SINGLE_WEIGHT_G);
    TEST_ASSERT_EQUAL_UINT32(19, PF_CUSTOM_TIME_S);
    TEST_ASSERT_EQUAL_UINT32(20, PF_DEVICE_NAME);
    // Every key finds its own index (no stale literal index anywhere in the table)
    for (size_t i = 0; i < PORTAL_FIELD_COUNT; i++) {
        const char* key = portal_field(i).key;
        TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(i), portal_field_find(key, strlen(key)), key);
    }
    const char* profile_keys[] = {"single_weight_g", "single_time_s", "double_weight_g",
                                  "double_time_s",   "custom_weight_g", "custom_time_s"};
    for (size_t i = 0; i < 6; i++) TEST_ASSERT_EQUAL_STRING(profile_keys[i], portal_field(PF_SINGLE_WEIGHT_G + i).key);
    TEST_ASSERT_EQUAL_STRING("screen_dim_min", portal_field(PF_SCREEN_DIM_MIN).key);
    TEST_ASSERT_EQUAL_STRING("screen_off_min", portal_field(PF_SCREEN_OFF_MIN).key);
    TEST_ASSERT_EQUAL_STRING("ble_tx_power", portal_field(PF_BLE_TX_POWER).key);
    TEST_ASSERT_EQUAL_STRING("settings", portal_field_group(PF_BLE_TX_POWER));
    TEST_ASSERT_EQUAL_STRING("device_name", portal_field(PF_DEVICE_NAME).key);
    TEST_ASSERT_EQUAL_STRING("settings", portal_field_group(PF_SCREEN_OFF_MIN));
    TEST_ASSERT_EQUAL_STRING("profile", portal_field_group(PF_SINGLE_WEIGHT_G));
    TEST_ASSERT_EQUAL_STRING("device", portal_field_group(PF_DEVICE_NAME));
    TEST_ASSERT_EQUAL_INT(-1, portal_field_find("screen_dim", 10));
    TEST_ASSERT_EQUAL_INT(-1, portal_field_find("screen_on_min", 13));
}

// Bluetooth power (chg027): the choices are the pure module's preset names, the index is the stored value
static void test_ble_tx_power_field_matches_the_presets() {
    const PortalField& f = portal_field(PF_BLE_TX_POWER);
    TEST_ASSERT_EQUAL_UINT32(BLE_TX_PRESET_COUNT, f.choice_count);
    TEST_ASSERT_TRUE(f.choice_count <= PORTAL_ENUM_MAX_CHOICES);
    for (int i = 0; i < BLE_TX_PRESET_COUNT; i++) {
        TEST_ASSERT_EQUAL_STRING(ble_tx_preset_name(static_cast<BleTxPreset>(i)), f.choices[i]);
    }
    TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(BLE_TX_PRESET_DEFAULT), f.def);
    TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(BLE_TX_PRESET_DEFAULT), portal_default_values().v[PF_BLE_TX_POWER]);
}

static void test_load_settings_reads_the_ble_tx_power_preset() {
    MapStore store;
    UiSettings settings(store);
    PortalValues v = portal_default_values();
    v.v[PF_BLE_TX_POWER] = -1.0f;
    portal_load_settings(settings, &v);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v.v[PF_BLE_TX_POWER]);  // absent = Medium
    for (int stored = 0; stored < BLE_TX_PRESET_COUNT; stored++) {
        TEST_ASSERT_TRUE(settings.set_ble_tx_power(stored));
        portal_load_settings(settings, &v);
        TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(stored), v.v[PF_BLE_TX_POWER]);
    }
    store.ints["bluetooth/tx_power"] = 7;  // outside 0..3 reads as Medium
    portal_load_settings(settings, &v);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, v.v[PF_BLE_TX_POWER]);
}

static void test_screen_timeouts_default_to_5_and_60() {
    TEST_ASSERT_EQUAL_FLOAT(5.0f, portal_default_values().v[PF_SCREEN_DIM_MIN]);
    TEST_ASSERT_EQUAL_FLOAT(60.0f, portal_default_values().v[PF_SCREEN_OFF_MIN]);
    MapStore store;
    UiSettings settings(store);
    PortalValues v = portal_default_values();
    v.v[PF_SCREEN_DIM_MIN] = v.v[PF_SCREEN_OFF_MIN] = -1.0f;
    portal_load_settings(settings, &v);
    TEST_ASSERT_EQUAL_FLOAT(5.0f, v.v[PF_SCREEN_DIM_MIN]);
    TEST_ASSERT_EQUAL_FLOAT(60.0f, v.v[PF_SCREEN_OFF_MIN]);
}

static void test_load_settings_screen_timeouts_unlisted_read_as_default_never_as_zero() {
    MapStore store;
    UiSettings settings(store);
    PortalValues v = portal_default_values();
    // Unlisted stored values (7 min is on neither list) read back as the default step, like the menu slider
    store.ints["screen/dim_min"] = 7;
    store.ints["screen/off_min"] = 7;
    portal_load_settings(settings, &v);
    TEST_ASSERT_EQUAL_FLOAT(5.0f, v.v[PF_SCREEN_DIM_MIN]);
    TEST_ASSERT_EQUAL_FLOAT(60.0f, v.v[PF_SCREEN_OFF_MIN]);
    const int unlisted[] = {-4, -1, 3, 45, 61, 90, 479, 481, 100000};
    for (int stored : unlisted) {
        store.ints["screen/dim_min"] = stored;
        store.ints["screen/off_min"] = stored;
        portal_load_settings(settings, &v);
        char msg[32];
        snprintf(msg, sizeof(msg), "stored %d", stored);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(5.0f, v.v[PF_SCREEN_DIM_MIN], msg);
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(60.0f, v.v[PF_SCREEN_OFF_MIN], msg);
    }
    // Never (0) reads back as 0 for both
    store.ints["screen/dim_min"] = 0;
    store.ints["screen/off_min"] = 0;
    portal_load_settings(settings, &v);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v.v[PF_SCREEN_DIM_MIN]);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, v.v[PF_SCREEN_OFF_MIN]);
    // Every listed step reads back as itself; the two keys are independent
    for (int i = 0; i < kDimMinutesStepCount; i++) {
        for (int j = 0; j < kOffMinutesStepCount; j++) {
            store.ints["screen/dim_min"] = kDimMinutesSteps[i];
            store.ints["screen/off_min"] = kOffMinutesSteps[j];
            portal_load_settings(settings, &v);
            TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(kDimMinutesSteps[i]), v.v[PF_SCREEN_DIM_MIN]);
            TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(kOffMinutesSteps[j]), v.v[PF_SCREEN_OFF_MIN]);
        }
    }
    // The other settings are untouched by the screen values
    TEST_ASSERT_EQUAL_FLOAT(portal_default_values().v[PF_FRESHNESS_HOURS], v.v[PF_FRESHNESS_HOURS]);
    TEST_ASSERT_EQUAL_FLOAT(portal_default_values().v[PF_GRIND_MODE], v.v[PF_GRIND_MODE]);
}

static void test_a_patched_screen_timeout_is_stored_through_the_slider_and_reads_back() {
    // PATCH value -> normalised -> slider position -> slider store (what write_field does) -> load: the same step
    for (int dim = 0; dim < 2; dim++) {
        const int count = dim ? kDimMinutesStepCount : kOffMinutesStepCount;
        const int* steps = dim ? kDimMinutesSteps : kOffMinutesSteps;
        const size_t field = dim ? PF_SCREEN_DIM_MIN : PF_SCREEN_OFF_MIN;
        const SliderSetting id = dim ? SliderSetting::SCREEN_DIM_TIMEOUT : SliderSetting::SCREEN_OFF_TIMEOUT;
        const char* other_key = dim ? "screen/off_min" : "screen/dim_min";
        const char* own_key = dim ? "screen/dim_min" : "screen/off_min";
        for (int i = 0; i < count; i++) {
            MapStore store;
            UiSettings settings(store);
            char body[64];
            snprintf(body, sizeof(body), "{\"%s\":%d}", portal_field(field).key, steps[i]);
            PortalPatch patch;
            TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)));
            TEST_ASSERT_EQUAL_FLOAT_MESSAGE(static_cast<float>(steps[i]), patch.v[field], body);
            TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, patch.adjusted, body);
            const int pos = screen_position(dim, patch.v[field]);
            TEST_ASSERT_EQUAL_INT_MESSAGE(i, pos, body);
            TEST_ASSERT_TRUE(slider_setting_def(id).store(settings, pos));
            // exactly one integer written, nothing else; the other key is untouched
            TEST_ASSERT_EQUAL_UINT32(1, store.ints.size());
            TEST_ASSERT_EQUAL_UINT32(0, store.floats.size() + store.bools.size());
            TEST_ASSERT_TRUE(store.ints.count(own_key) == 1);
            TEST_ASSERT_EQUAL_INT(steps[i], store.ints[own_key]);
            TEST_ASSERT_TRUE(store.ints.count(other_key) == 0);
            PortalValues v = portal_default_values();
            portal_load_settings(settings, &v);
            TEST_ASSERT_EQUAL_FLOAT_MESSAGE(static_cast<float>(steps[i]), v.v[field], body);
            // the sibling still reads its default
            TEST_ASSERT_EQUAL_FLOAT(dim ? 60.0f : 5.0f, v.v[dim ? PF_SCREEN_OFF_MIN : PF_SCREEN_DIM_MIN]);
        }
    }
}

static void test_any_patched_screen_value_stores_on_a_listed_step() {
    // Whatever the input (fractions, negatives, huge) the position the controller stores is in range and is the very
    // step the reply reports (no second snap on the way to the store)
    const double inputs[] = {-1e30, -100, -5, -0.5, 0, 0.1, 0.4, 0.5, 0.6, 1, 1.5, 2.5, 3, 4.4, 4.6, 5, 7, 8,
                             9.99, 10, 15.5, 20, 25, 45, 59.4, 60, 61, 100, 119, 481, 99999, 1e30};
    for (int dim = 0; dim < 2; dim++) {
        const size_t field = dim ? PF_SCREEN_DIM_MIN : PF_SCREEN_OFF_MIN;
        const int* steps = dim ? kDimMinutesSteps : kOffMinutesSteps;
        const int count = dim ? kDimMinutesStepCount : kOffMinutesStepCount;
        for (double in : inputs) {
            char body[96];
            snprintf(body, sizeof(body), "{\"%s\":%g}", portal_field(field).key, in);
            PortalPatch patch;
            TEST_ASSERT_EQUAL_MESSAGE(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)), body);
            const int minutes = static_cast<int>(lroundf(patch.v[field]));
            const int pos = screen_position(dim, patch.v[field]);
            TEST_ASSERT_TRUE_MESSAGE(pos >= 0 && pos < count, body);
            TEST_ASSERT_EQUAL_INT_MESSAGE(minutes, steps[pos], body);
        }
    }
}

static void test_values_text_has_the_screen_timeouts_as_integers_in_table_order() {
    char buf[PORTAL_VALUES_JSON_MAX];
    PortalValues values = portal_default_values();
    TEST_ASSERT_TRUE(portal_encode_values(values, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"grind_mode\":\"weight\",\"screen_dim_min\":5,\"screen_off_min\":60,\"ble_tx_power\":\"medium\",\"single_weight_g\":9.0"));
    values.v[PF_SCREEN_DIM_MIN] = 0.0f;
    values.v[PF_SCREEN_OFF_MIN] = 480.0f;
    TEST_ASSERT_TRUE(portal_encode_values(values, buf, sizeof(buf)));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"screen_dim_min\":0,\"screen_off_min\":480,"));
    PJson j = portal_json_parse(buf);
    TEST_ASSERT_EQUAL(static_cast<int>(PJson::NUM), static_cast<int>(j.at("values").at("screen_dim_min").kind));
}

static void test_schema_describes_the_screen_timeouts() {
    static char buf[PORTAL_SCHEMA_JSON_MAX];
    TEST_ASSERT_TRUE(portal_encode_schema(buf, sizeof(buf)));
    PJson j = portal_json_parse(buf);
    const PJson& fields = j.at("fields");
    TEST_ASSERT_EQUAL_STRING("screen_dim_min", fields.a[11].at("key").s.c_str());
    TEST_ASSERT_EQUAL_STRING("screen_off_min", fields.a[12].at("key").s.c_str());
    TEST_ASSERT_EQUAL_STRING("int", fields.a[11].at("type").s.c_str());
    TEST_ASSERT_EQUAL_STRING("min", fields.a[12].at("unit").s.c_str());
    TEST_ASSERT_EQUAL_INT(0, static_cast<int>(fields.a[11].at("min").n));
    TEST_ASSERT_EQUAL_INT(60, static_cast<int>(fields.a[11].at("max").n));
    TEST_ASSERT_EQUAL_INT(480, static_cast<int>(fields.a[12].at("max").n));
    TEST_ASSERT_EQUAL_INT(5, static_cast<int>(fields.a[11].at("default").n));
    TEST_ASSERT_EQUAL_INT(60, static_cast<int>(fields.a[12].at("default").n));
    // The profile entries still point at the profile keys after the shift
    const PJson& profiles = j.at("profiles");
    TEST_ASSERT_EQUAL_STRING("single_weight_g", profiles.a[0].at("weight_key").s.c_str());
    TEST_ASSERT_EQUAL_STRING("single_time_s", profiles.a[0].at("time_key").s.c_str());
    TEST_ASSERT_EQUAL_STRING("custom_weight_g", profiles.a[2].at("weight_key").s.c_str());
}

static void test_values_patch_reply_and_schema_keep_a_margin_in_their_buffers() {
    static char buf[PORTAL_SCHEMA_JSON_MAX];
    PortalValues values = portal_default_values();
    values.v[PF_SINGLE_WEIGHT_G] = values.v[PF_DOUBLE_WEIGHT_G] = values.v[PF_CUSTOM_WEIGHT_G] = 1000.0f;
    values.v[PF_SCREEN_OFF_MIN] = 480.0f;
    strcpy(values.device_name, "abcdefghijklmnopqrstuvwx");  // 24 characters
    TEST_ASSERT_TRUE(portal_encode_values(values, buf, PORTAL_VALUES_JSON_MAX));
    TEST_ASSERT_TRUE_MESSAGE(strlen(buf) + 300 < PORTAL_VALUES_JSON_MAX, "values reply margin");
    TEST_ASSERT_TRUE(portal_encode_patch_reply(values, (1u << PORTAL_FIELD_COUNT) - 1, buf, PORTAL_VALUES_JSON_MAX, true));
    TEST_ASSERT_TRUE_MESSAGE(strlen(buf) + 100 < PORTAL_VALUES_JSON_MAX, "patch reply margin");
    TEST_ASSERT_TRUE(portal_encode_schema(buf, PORTAL_SCHEMA_JSON_MAX));
    TEST_ASSERT_TRUE_MESSAGE(strlen(buf) + 500 < PORTAL_SCHEMA_JSON_MAX, "schema margin");
}

static void test_ble_tx_power_patch_sets_only_its_bit_and_index() {
    PortalPatch patch;
    const char* body = "{\"ble_tx_power\":\"max\",\"screen_off_min\":30,\"single_weight_g\":10}";
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)));
    TEST_ASSERT_EQUAL_UINT32((1u << PF_BLE_TX_POWER) | (1u << PF_SCREEN_OFF_MIN) | (1u << PF_SINGLE_WEIGHT_G), patch.present);
    TEST_ASSERT_EQUAL_UINT32(0, patch.adjusted);
    TEST_ASSERT_EQUAL_FLOAT(3.0f, patch.v[PF_BLE_TX_POWER]);  // the choice index is the stored preset
    TEST_ASSERT_EQUAL_FLOAT(30.0f, patch.v[PF_SCREEN_OFF_MIN]);
    const char* names[] = {"low", "medium", "high", "max"};
    for (int i = 0; i < 4; i++) {
        char one[48];
        snprintf(one, sizeof(one), "{\"ble_tx_power\":\"%s\"}", names[i]);
        TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(one, strlen(one), &patch)));
        TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(i), patch.v[PF_BLE_TX_POWER]);
    }
}

static void test_screen_patch_bits_do_not_collide_with_profile_or_name_bits() {
    PortalPatch patch;
    const char* body = "{\"device_name\":\"x\",\"single_weight_g\":10,\"screen_off_min\":30,\"custom_time_s\":4}";
    TEST_ASSERT_EQUAL(static_cast<int>(PortalError::NONE), static_cast<int>(portal_parse_patch(body, strlen(body), &patch)));
    TEST_ASSERT_EQUAL_UINT32((1u << PF_DEVICE_NAME) | (1u << PF_SINGLE_WEIGHT_G) | (1u << PF_SCREEN_OFF_MIN) | (1u << PF_CUSTOM_TIME_S), patch.present);
    TEST_ASSERT_FALSE(patch.has(PF_SCREEN_DIM_MIN));
    TEST_ASSERT_EQUAL_FLOAT(10.0f, patch.v[PF_SINGLE_WEIGHT_G]);
    TEST_ASSERT_EQUAL_FLOAT(30.0f, patch.v[PF_SCREEN_OFF_MIN]);
    TEST_ASSERT_EQUAL_FLOAT(4.0f, patch.v[PF_CUSTOM_TIME_S]);
    TEST_ASSERT_EQUAL_STRING("x", patch.device_name);
}

void run_portal_api_tests() {
    RUN_TEST(test_screen_timeout_fields_sit_after_grind_mode_and_move_the_rest);
    RUN_TEST(test_ble_tx_power_field_matches_the_presets);
    RUN_TEST(test_load_settings_reads_the_ble_tx_power_preset);
    RUN_TEST(test_screen_timeouts_default_to_5_and_60);
    RUN_TEST(test_load_settings_screen_timeouts_unlisted_read_as_default_never_as_zero);
    RUN_TEST(test_a_patched_screen_timeout_is_stored_through_the_slider_and_reads_back);
    RUN_TEST(test_any_patched_screen_value_stores_on_a_listed_step);
    RUN_TEST(test_values_text_has_the_screen_timeouts_as_integers_in_table_order);
    RUN_TEST(test_schema_describes_the_screen_timeouts);
    RUN_TEST(test_values_patch_reply_and_schema_keep_a_margin_in_their_buffers);
    RUN_TEST(test_ble_tx_power_patch_sets_only_its_bit_and_index);
    RUN_TEST(test_screen_patch_bits_do_not_collide_with_profile_or_name_bits);
    RUN_TEST(test_error_table_matches_vectors);
    RUN_TEST(test_field_table_matches_vectors);
    RUN_TEST(test_field_find);
    RUN_TEST(test_patch_vectors);
    RUN_TEST(test_command_vectors);
    RUN_TEST(test_parse_null_and_empty_inputs);
    RUN_TEST(test_parse_ignores_bytes_past_len);
    RUN_TEST(test_brightness_clamps_exactly_like_the_menu_slider);
    RUN_TEST(test_purge_amount_matches_every_slider_position);
    RUN_TEST(test_freshness_lands_on_a_menu_step);
    RUN_TEST(test_profile_limits_follow_the_firmware_constants);
    RUN_TEST(test_defaults_equal_an_empty_ui_settings_store);
    RUN_TEST(test_load_settings_converts_like_the_menu);
    RUN_TEST(test_device_name_validator_matches_wifi_manager_rule);
    RUN_TEST(test_device_name_is_a_device_setting_not_a_ui_setting);
    RUN_TEST(test_device_name_patch_sets_only_the_name);
    RUN_TEST(test_patch_reply_carries_the_new_address);
    RUN_TEST(test_load_settings_off_grid_purge_amount);
    RUN_TEST(test_brightness_store_round_trip_is_within_one_percent);
    RUN_TEST(test_encode_error);
    RUN_TEST(test_encode_values_round_trips_the_defaults);
    RUN_TEST(test_encode_values_enum_and_bool_out_of_range_are_clamped);
    RUN_TEST(test_encode_patch_reply_lists_adjusted_keys);
    RUN_TEST(test_encode_schema_matches_the_field_table);
    RUN_TEST(test_encode_command_reply);
    RUN_TEST(test_encode_status);
    RUN_TEST(test_status_vectors);
    RUN_TEST(test_warning_table_is_unique_lower_snake_case);
    RUN_TEST(test_status_warnings_empty_ordered_and_bounded);
    RUN_TEST(test_status_worst_case_leaves_margin_in_its_buffer);
    RUN_TEST(test_status_truncates_safely_with_warnings);
    RUN_TEST(test_stats_vectors);
    RUN_TEST(test_stats_zero_state_is_all_zero_and_valid_json);
    RUN_TEST(test_stats_worst_case_fits_its_buffer_with_margin);
    RUN_TEST(test_stats_truncation_never_yields_a_complete_reply);
    RUN_TEST(test_stats_fractions_are_bounded_one_by_one);
    RUN_TEST(test_diagnostics_vectors);
    RUN_TEST(test_diagnostics_default_state_is_valid_json_with_null_signal);
    RUN_TEST(test_diagnostics_worst_case_is_under_384_bytes_with_margin);
    RUN_TEST(test_diagnostics_ble_link_numbers_clamp_and_null);
    RUN_TEST(test_diagnostics_longest_ble_word_is_the_one_the_worst_case_uses);
    RUN_TEST(test_diagnostics_truncation_never_yields_a_complete_reply);
    RUN_TEST(test_diagnostics_numbers_are_bounded_one_by_one);
    RUN_TEST(test_diagnostics_board_words_outside_the_vocabulary_are_replaced);
    RUN_TEST(test_diagnostics_g3a_edge_matrix);
    RUN_TEST(test_diagnostics_g3a_truncation_canary_every_capacity);
    RUN_TEST(test_encode_escapes_control_characters);
    RUN_TEST(test_encoders_truncate_safely);
    RUN_TEST(test_encoded_sizes_fit_a_reasonable_buffer);
}
