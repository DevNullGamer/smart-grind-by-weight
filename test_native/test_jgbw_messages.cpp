#include <unity.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "bluetooth/jgbw_messages.h"
#include "bluetooth/ble_json.h"
#include "jgbw_vectors.h"

// Host tests of the jaapp-gbw messages (src/bluetooth/jgbw_messages.*): the strict reader against the conformance vectors,
// the request parser (every number, unit, rpm and select case of the vectors, the capability flags, the order of the
// checks) and the response / broadcast encoders (byte for byte against the vectors).

static const JgbwCaps ALL = {true, true, true, true};

// "18.0" for 180, "-0.3" for -3 (the one-decimal text of the wire)
static std::string tenths_text(int32_t v) {
    char buf[24];
    const int abs_v = v < 0 ? -v : v;
    snprintf(buf, sizeof(buf), "%s%d.%d", v < 0 ? "-" : "", abs_v / 10, abs_v % 10);
    return buf;
}

static int32_t tenths_of(double n) { return static_cast<int32_t>(llround(n * 10.0)); }

static BleError error_from_name(const std::string& n) {
    for (int i = 1; i < static_cast<int>(BleError::COUNT); i++) {
        if (n == ble_error_code(static_cast<BleError>(i))) return static_cast<BleError>(i);
    }
    TEST_FAIL_MESSAGE(n.c_str());
    return BleError::NONE;
}

// ---- reader ----
static void test_reader_cases_match_vectors() {
    const JJson& cases = jgbw_vectors().at("reader_cases");
    TEST_ASSERT_TRUE(cases.a.size() > 30);
    for (const JJson& c : cases.a) {
        const std::string& text = c.at("text").s;
        BleJsonDoc doc;
        TEST_ASSERT_EQUAL_MESSAGE(c.at("accepted").b, ble_json_parse(text.data(), text.size(), doc), c.at("name").s.c_str());
    }
}

// ---- one field of a request, from the vector lists ----
// `before` / `after` wrap the vector's JSON text of the field into a full request message.
struct FieldCase {
    const char* list;
    const char* before;
    const char* after;
    const char* field;
};

// The request carries the value; what the parser stored is compared as text with `value` of the vector.
static std::string stored_value(const FieldCase& fc, const JgbwRequest& req) {
    const std::string field = fc.field;
    if (field == "dose") return tenths_text(req.dose_tenths);
    if (field == "grams") return tenths_text(req.grams_tenths);
    if (field == "grindSize") return tenths_text(req.grind_size_tenths);
    if (field == "grindUnit") return req.grind_unit;
    if (field == "rpm") return std::to_string(req.rpm);
    return req.select ? "true" : "false";
}

static void run_field_cases(const FieldCase& fc) {
    const JJson& cases = jgbw_vectors().at(fc.list);
    TEST_ASSERT_TRUE(cases.a.size() > 5);
    for (const JJson& c : cases.a) {
        const std::string label = std::string(fc.list) + "/" + c.at("name").s;
        const std::string text = std::string(fc.before) + c.at("json").s + fc.after;
        JgbwRequest req;
        BleFailure f;
        const bool ok = jgbw_parse_request(text.data(), text.size(), ALL, req, f);
        const JJson& expect = c.at("expect");
        TEST_ASSERT_EQUAL_MESSAGE(expect.at("ok").b, ok, label.c_str());
        if (ok) {
            const JJson& value = expect.at("value");
            std::string want;
            if (value.kind == JJson::STR) want = value.s;
            else if (value.kind == JJson::BOOL) want = value.b ? "true" : "false";
            else want = "";  // a unit that means none
            TEST_ASSERT_EQUAL_STRING_MESSAGE(want.c_str(), stored_value(fc, req).c_str(), label.c_str());
        } else {
            TEST_ASSERT_EQUAL_STRING_MESSAGE(expect.at("error").s.c_str(), ble_error_code(f.code), label.c_str());
            if (const JJson* field = expect.find("field")) {
                TEST_ASSERT_EQUAL_STRING_MESSAGE(field->s.c_str(), f.field, label.c_str());
            }
        }
    }
}

static void test_dose_cases() {
    run_field_cases({"dose_cases", "{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":", "}}}", "dose"});
}
static void test_grams_cases() {
    run_field_cases({"grams_cases", "{\"request\":{\"grindRun\":{\"op\":\"start\",\"grams\":", "}}}", "grams"});
}
static void test_grind_size_cases() {
    run_field_cases({"grind_size_cases", "{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.0,\"grindSize\":", "}}}", "grindSize"});
}
static void test_grind_unit_cases() {
    run_field_cases({"grind_unit_cases",
                     "{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.0,\"grindSize\":14.5,\"grindUnit\":", "}}}",
                     "grindUnit"});
}
static void test_rpm_cases() {
    run_field_cases({"rpm_cases", "{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.0,\"rpm\":", "}}}", "rpm"});
}
static void test_select_cases() {
    run_field_cases({"select_cases", "{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.0,\"select\":", "}}}", "select"});
}

// ---- the parser written out ----
static bool parse(const char* text, const JgbwCaps& caps, JgbwRequest& req, BleFailure& f) {
    return jgbw_parse_request(text, strlen(text), caps, req, f);
}

static void test_parse_set_fills_every_field() {
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_TRUE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.05,\"grindSize\":14.54,"
                           "\"grindUnit\":\" um \",\"rpm\":600.0,\"select\":true}}}",
                           ALL, req, f));
    TEST_ASSERT_EQUAL(JgbwObject::GRIND_PROFILE, req.object);
    TEST_ASSERT_EQUAL(JgbwOp::SET, req.op);
    TEST_ASSERT_EQUAL_INT32(181, req.dose_tenths);  // half away from zero
    TEST_ASSERT_TRUE(req.has_grind_size);
    TEST_ASSERT_EQUAL_INT32(145, req.grind_size_tenths);
    TEST_ASSERT_TRUE(req.has_grind_unit);
    TEST_ASSERT_EQUAL_STRING("um", req.grind_unit);
    TEST_ASSERT_TRUE(req.has_rpm);
    TEST_ASSERT_EQUAL_INT32(600, req.rpm);
    TEST_ASSERT_TRUE(req.select);
    // a dose-only set carries nothing else
    TEST_ASSERT_TRUE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18}}}", ALL, req, f));
    TEST_ASSERT_FALSE(req.has_grind_size);
    TEST_ASSERT_FALSE(req.has_grind_unit);
    TEST_ASSERT_FALSE(req.has_rpm);
    TEST_ASSERT_FALSE(req.select);
}

static void test_parse_start_and_other_ops() {
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_TRUE(parse("{\"request\":{\"grindRun\":{\"op\":\"start\",\"grams\":22.5}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(JgbwOp::START, req.op);
    TEST_ASSERT_EQUAL_INT32(225, req.grams_tenths);
    TEST_ASSERT_TRUE(parse("{\"request\":{\"grindProfile\":{\"op\":\"get\"}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(JgbwOp::GET, req.op);
    TEST_ASSERT_TRUE(parse("{\"request\":{\"grindResult\":{\"op\":\"get\"}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(JgbwObject::GRIND_RESULT, req.object);
    TEST_ASSERT_TRUE(parse("{\"request\":{\"appHello\":{\"op\":\"handshake\",\"extra\":[1]}}}", ALL, req, f) == false);  // an array is a reader error
    TEST_ASSERT_TRUE(parse("{\"request\":{\"appHello\":{\"op\":\"handshake\",\"extra\":1}}}", ALL, req, f));  // unknown keys of appHello are ignored
    TEST_ASSERT_EQUAL(JgbwOp::HANDSHAKE, req.op);
}

static void test_stop_is_valid_whatever_the_object_contains() {
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_TRUE(parse("{\"request\":{\"grindRun\":{\"op\":\"stop\",\"reason\":\"x\",\"grams\":\"no\"}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(JgbwOp::STOP, req.op);
    // also with every capability off: a stop is never refused
    TEST_ASSERT_TRUE(parse("{\"request\":{\"grindRun\":{\"op\":\"stop\"}}}", JgbwCaps(), req, f));
    TEST_ASSERT_EQUAL(JgbwOp::STOP, req.op);
}

static void test_capability_flags_make_operations_unknown() {
    JgbwRequest req;
    BleFailure f;
    const JgbwCaps none;  // every flag false
    const char* const refused[] = {
        "{\"request\":{\"grindProfile\":{\"op\":\"get\"}}}",
        "{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.0}}}",
        "{\"request\":{\"grindRun\":{\"op\":\"start\",\"grams\":18.0}}}",
    };
    for (const char* text : refused) {
        TEST_ASSERT_FALSE(parse(text, none, req, f));
        TEST_ASSERT_EQUAL(BleError::UNKNOWN_OP, f.code);
        TEST_ASSERT_EQUAL_STRING("op", f.field);
    }
    // the objects without a flag still work
    TEST_ASSERT_TRUE(parse("{\"request\":{\"appHello\":{\"op\":\"handshake\"}}}", none, req, f));
    TEST_ASSERT_TRUE(parse("{\"request\":{\"grindResult\":{\"op\":\"get\"}}}", none, req, f));
    // size and rpm need `profile` and their own flag; the unit follows the size flag
    JgbwCaps profile_only;
    profile_only.profile = true;
    TEST_ASSERT_TRUE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.0}}}", profile_only, req, f));
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.0,\"rpm\":1}}}", profile_only, req, f));
    TEST_ASSERT_EQUAL_STRING("rpm", f.field);
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.0,\"grindUnit\":\"\"}}}", profile_only, req, f));
    TEST_ASSERT_EQUAL_STRING("grindUnit", f.field);
}

static void test_order_of_the_checks() {
    JgbwRequest req;
    BleFailure f;
    // op first, then unknown keys, then the fields in order: dose, grindSize, grindUnit, rpm, select
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindProfile\":{\"dose\":61,\"colour\":1}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::MISSING_FIELD, f.code);
    TEST_ASSERT_EQUAL_STRING("op", f.field);
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":61,\"colour\":1}}}", ALL, req, f));
    TEST_ASSERT_EQUAL_STRING("colour", f.field);
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"grindSize\":1000,\"rpm\":10000}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::MISSING_FIELD, f.code);  // dose is required first
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18,\"grindSize\":1000,\"rpm\":10000}}}", ALL, req, f));
    TEST_ASSERT_EQUAL_STRING("grindSize", f.field);
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18,\"grindUnit\":\"um\",\"rpm\":10000}}}", ALL, req, f));
    TEST_ASSERT_EQUAL_STRING("grindUnit", f.field);  // a unit needs a size: before the rpm range
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18,\"rpm\":10000,\"select\":3}}}", ALL, req, f));
    TEST_ASSERT_EQUAL_STRING("rpm", f.field);
    // the grams field of start, and nothing of the profile
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindRun\":{\"op\":\"start\",\"grams\":18,\"profile\":3}}}", ALL, req, f));
    TEST_ASSERT_EQUAL_STRING("profile", f.field);
    TEST_ASSERT_EQUAL(static_cast<int>(JgbwObject::GRIND_RUN), f.object);
}

static void test_envelope_failures_are_addressed() {
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindPreset\":{\"op\":\"get\"}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::UNKNOWN_OBJECT, f.code);
    TEST_ASSERT_EQUAL_INT(-1, f.object);  // answered under the pseudo-object "error"
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindProfile\":5}}", ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::INVALID_PARAM, f.code);
    TEST_ASSERT_EQUAL(static_cast<int>(JgbwObject::GRIND_PROFILE), f.object);
    TEST_ASSERT_EQUAL_STRING("grindProfile", f.field);
    TEST_ASSERT_FALSE(parse("{\"request\":{\"grindRun\":{\"op\":\"pause\"}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::UNKNOWN_OP, f.code);
}

static void test_oversize_request_is_payload_too_large() {
    JgbwRequest req;
    BleFailure f;
    std::string big(JGBW_MAX_REQUEST_BYTES + 1, ' ');
    TEST_ASSERT_FALSE(jgbw_parse_request(big.data(), big.size(), ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::PAYLOAD_TOO_LARGE, f.code);
    std::string ok = "{\"request\":{\"appHello\":{\"op\":\"handshake\"}}}";
    ok.resize(JGBW_MAX_REQUEST_BYTES, ' ');  // exactly the limit is fine
    TEST_ASSERT_TRUE(jgbw_parse_request(ok.data(), ok.size(), ALL, req, f));
}

// ---- encoders ----
static BleProfileEntry entry(int32_t dose, bool size, int32_t size10, const char* unit, bool rpm, int32_t rpm_value) {
    BleProfileEntry e;
    e.index = 3;
    e.dose_tenths = dose;
    e.has_grind_size = size;
    e.grind_size_tenths = size10;
    snprintf(e.grind_unit, sizeof(e.grind_unit), "%s", unit);
    e.has_rpm = rpm;
    e.rpm = rpm_value;
    return e;
}

static std::string encoded(size_t n, const char* buf) {
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_EQUAL_UINT32(strlen(buf), n);
    return std::string(buf, n);
}

static void test_encode_profile_entries_list_only_the_fields_they_have() {
    char out[JGBW_MAX_REPLY_BYTES];
    TEST_ASSERT_EQUAL_STRING(
        "{\"response\":{\"grindProfile\":{\"result\":\"success\",\"data\":{\"dose\":18.0,\"grindSize\":14.5,\"grindUnit\":\"um\",\"rpm\":600}}}}",
        encoded(jgbw_encode_profile_get(out, sizeof(out), entry(180, true, 145, "um", true, 600)), out).c_str());
    TEST_ASSERT_EQUAL_STRING("{\"response\":{\"grindProfile\":{\"result\":\"success\",\"data\":{\"dose\":18.0}}}}",
                             encoded(jgbw_encode_profile_get(out, sizeof(out), entry(180, false, 0, "", false, 0)), out).c_str());
    // rpm without a size, and a size without a unit
    TEST_ASSERT_EQUAL_STRING("{\"response\":{\"grindProfile\":{\"result\":\"success\",\"data\":{\"dose\":18.0,\"rpm\":600}}}}",
                             encoded(jgbw_encode_profile_get(out, sizeof(out), entry(180, false, 0, "", true, 600)), out).c_str());
    TEST_ASSERT_EQUAL_STRING("{\"response\":{\"grindProfile\":{\"result\":\"success\",\"data\":{\"dose\":18.0,\"grindSize\":14.5}}}}",
                             encoded(jgbw_encode_profile_get(out, sizeof(out), entry(180, true, 145, "", false, 0)), out).c_str());
    // a unit of an entry without a size is never written
    TEST_ASSERT_EQUAL_STRING("{\"response\":{\"grindProfile\":{\"result\":\"success\",\"data\":{\"dose\":18.0}}}}",
                             encoded(jgbw_encode_profile_get(out, sizeof(out), entry(180, false, 0, "um", false, 0)), out).c_str());
    TEST_ASSERT_EQUAL_STRING(
        "{\"response\":{\"grindProfile\":{\"result\":\"success\",\"data\":{\"dose\":20.0,\"changed\":true,\"stored\":true,\"selected\":false}}}}",
        encoded(jgbw_encode_profile_set(out, sizeof(out), entry(200, false, 0, "", false, 0), true, true, false), out).c_str());
}

static void test_encode_start_stop_and_errors() {
    char out[JGBW_MAX_REPLY_BYTES];
    TEST_ASSERT_EQUAL_STRING("{\"response\":{\"grindRun\":{\"result\":\"success\",\"data\":{\"leadInMs\":3000}}}}",
                             encoded(jgbw_encode_start(out, sizeof(out), JGBW_START_LEAD_IN_MS), out).c_str());
    TEST_ASSERT_EQUAL_STRING("{\"response\":{\"grindRun\":{\"result\":\"success\",\"data\":{\"accepted\":true}}}}",
                             encoded(jgbw_encode_stop(out, sizeof(out)), out).c_str());
    TEST_ASSERT_EQUAL_STRING(
        "{\"response\":{\"error\":{\"result\":\"fail\",\"error\":{\"code\":\"PAYLOAD_TOO_LARGE\",\"message\":\"request larger than 512 bytes\"}}}}",
        encoded(jgbw_encode_error(out, sizeof(out), -1, BleError::PAYLOAD_TOO_LARGE, jgbw_msg::TOO_LARGE, nullptr), out).c_str());
    // an out-of-range object value is the pseudo-object too
    TEST_ASSERT_TRUE(strstr(encoded(jgbw_encode_error(out, sizeof(out), 99, BleError::BUSY, jgbw_msg::BUSY, ""), out).c_str(), "\"error\":{\"result\"") != nullptr);
}

static void test_encoders_refuse_a_buffer_that_is_too_small() {
    char out[16];
    memset(out, 'x', sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(0, jgbw_encode_stop(out, sizeof(out)));
    TEST_ASSERT_EQUAL_CHAR('\0', out[0]);  // never a half message
    BleProfileEntry e = entry(180, true, 145, "um", true, 600);
    TEST_ASSERT_EQUAL_UINT32(0, jgbw_encode_profile_get(out, sizeof(out), e));
}

// ---- baseInfo ----
static std::string base_info(const JgbwCaps& caps) {
    char out[JGBW_MAX_REPLY_BYTES];
    JgbwBaseInfo info;
    info.release_ver = 640;
    info.sn_code = "7c2a3f10b4d8";
    info.fw_version = "1.5.0";
    info.caps = caps;
    return encoded(jgbw_encode_base_info(out, sizeof(out), info), out);
}

static void test_base_info_matches_the_vectors() {
    // The device-side shapes of baseinfo_cases: the four capability combinations with the protocol limits.
    const char* const names[] = {"full_caps", "gbw_only_no_profile", "profile_only_no_grind_by_weight", "no_size_no_rpm"};
    int seen = 0;
    for (const JJson& c : jgbw_vectors().at("baseinfo_cases").a) {
        bool wanted = false;
        for (const char* n : names) wanted = wanted || c.at("name").s == n;
        if (!wanted) continue;
        const JJson& expect = c.at("expect");
        JgbwCaps caps;
        caps.grind_by_weight = expect.at("grindByWeight").b;
        caps.profile = expect.at("profile").b;
        caps.grind_size = expect.at("grindSize").b;
        caps.rpm = expect.at("rpm").b;
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c.at("message").s.c_str(), base_info(caps).c_str(), c.at("name").s.c_str());
        seen++;
    }
    TEST_ASSERT_EQUAL(4, seen);
    // the handshake pair's first broadcast is the full one
    for (const JJson& p : jgbw_vectors().at("pairs").a) {
        if (p.at("name").s != "appHello_handshake") continue;
        TEST_ASSERT_EQUAL_STRING(p.at("broadcasts").a[0].s.c_str(), base_info(ALL).c_str());
    }
}

static void test_base_info_with_no_capabilities_keeps_the_limits() {
    const std::string text = base_info(JgbwCaps());
    TEST_ASSERT_TRUE(text.find("\"caps\":{\"grindByWeight\":false,\"profile\":false,\"grindSize\":false,\"rpm\":false,"
                               "\"doseMin\":5.0,\"doseMax\":60.0,\"grindSizeMax\":999.9,\"rpmMax\":9999}") != std::string::npos);
    TEST_ASSERT_TRUE(text.find("\"device\":\"jaapp-gbw\",\"proto\":1,") != std::string::npos);
    TEST_ASSERT_TRUE(text.size() < JGBW_MAX_REPLY_BYTES);
}

// ---- periodInfo and grindResult broadcasts ----
static BleDevState dev_state_from(const std::string& n) {
    for (int i = 0; i < static_cast<int>(BleDevState::COUNT); i++) {
        if (n == ble_dev_state_name(static_cast<BleDevState>(i))) return static_cast<BleDevState>(i);
    }
    TEST_FAIL_MESSAGE(n.c_str());
    return BleDevState::UNKNOWN;
}

static BlePhase phase_from(const std::string& n) {
    for (int i = 1; i < static_cast<int>(BlePhase::COUNT); i++) {
        if (n == ble_phase_name(static_cast<BlePhase>(i))) return static_cast<BlePhase>(i);
    }
    TEST_FAIL_MESSAGE(n.c_str());
    return BlePhase::NONE;
}

static void test_period_info_matches_the_vectors() {
    const JJson& cases = jgbw_vectors().at("period_cases");
    TEST_ASSERT_TRUE(cases.a.size() >= 16);
    for (const JJson& c : cases.a) {
        const JJson doc = jgbw_json_parse_text(c.at("message").s);
        const JJson& p = doc.at("broadcast").at("periodInfo");
        BlePeriodInfo info;
        info.dev_state = dev_state_from(p.at("devState").s);
        info.weight_valid = !p.at("weight").is_null();
        info.weight_tenths = info.weight_valid ? tenths_of(p.at("weight").n) : 0;
        if (const JJson* v = p.find("phase")) info.phase = phase_from(v->s);
        if (const JJson* v = p.find("target")) {
            info.has_target = true;
            info.target_tenths = tenths_of(v->n);
        }
        if (const JJson* v = p.find("leadInMs")) {
            info.has_lead_in = true;
            info.lead_in_ms = static_cast<uint32_t>(v->n);
        }
        if (!p.at("blocked").is_null()) info.blocked = error_from_name(p.at("blocked").s);
        info.result_seq = static_cast<uint32_t>(p.at("resultSeq").n);
        info.profile_rev = static_cast<uint32_t>(p.at("profileRev").n);
        char out[JGBW_MAX_REPLY_BYTES];
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c.at("message").s.c_str(), encoded(jgbw_encode_period_info(out, sizeof(out), info), out).c_str(),
                                         c.at("name").s.c_str());
    }
}

static void test_period_info_has_no_target_for_a_time_grind() {
    BlePeriodInfo info;
    info.dev_state = BleDevState::GRINDING;
    info.has_target = true;
    info.target_tenths = 300;  // 30.0 s, not grams
    info.mode = BleMode::TIME;
    info.blocked = BleError::NOT_READY;
    char out[JGBW_MAX_REPLY_BYTES];
    const std::string text = encoded(jgbw_encode_period_info(out, sizeof(out), info), out);
    TEST_ASSERT_TRUE(text.find("target") == std::string::npos);
    TEST_ASSERT_TRUE(text.find("mode") == std::string::npos);
    TEST_ASSERT_TRUE(text.find("selectProfile") == std::string::npos);
    info.mode = BleMode::WEIGHT;
    TEST_ASSERT_TRUE(encoded(jgbw_encode_period_info(out, sizeof(out), info), out).find("\"target\":30.0") != std::string::npos);
}

static BleResultCode result_code_from(const std::string& n) {
    for (int i = 0; i < static_cast<int>(BleResultCode::COUNT); i++) {
        if (n == ble_result_code_name(static_cast<BleResultCode>(i))) return static_cast<BleResultCode>(i);
    }
    TEST_FAIL_MESSAGE(n.c_str());
    return BleResultCode::OK;
}

static BleResultInfo result_from(const JJson& r) {
    BleResultInfo info;
    info.seq = static_cast<uint32_t>(r.at("seq").n);
    info.code = result_code_from(r.at("code").s);
    info.target_tenths = tenths_of(r.at("target").n);
    info.final_weight_tenths = tenths_of(r.at("finalWeight").n);
    info.weight_settled = r.at("weightSettled").b;
    return info;
}

static void test_result_broadcasts_match_the_vectors() {
    const JJson& cases = jgbw_vectors().at("result_broadcasts");
    TEST_ASSERT_TRUE(cases.a.size() >= 6);
    for (const JJson& c : cases.a) {
        const JJson doc = jgbw_json_parse_text(c.at("message").s);
        const BleResultInfo info = result_from(doc.at("broadcast").at("grindResult"));
        char out[JGBW_MAX_REPLY_BYTES];
        TEST_ASSERT_EQUAL_STRING_MESSAGE(c.at("message").s.c_str(), encoded(jgbw_encode_result_broadcast(out, sizeof(out), info), out).c_str(),
                                         c.at("name").s.c_str());
    }
}

static void test_result_get_response_and_time_mode_target() {
    BleResultInfo info;
    info.seq = 5;
    info.code = BleResultCode::OK;
    info.target_tenths = 180;
    info.final_weight_tenths = 181;
    info.weight_settled = true;
    char out[JGBW_MAX_REPLY_BYTES];
    TEST_ASSERT_EQUAL_STRING(
        "{\"response\":{\"grindResult\":{\"result\":\"success\",\"data\":{\"seq\":5,\"code\":\"OK\",\"target\":18.0,\"finalWeight\":18.1,\"weightSettled\":true}}}}",
        encoded(jgbw_encode_result_get(out, sizeof(out), info), out).c_str());
    // the result of a time grind has no weight target
    info.mode = BleMode::TIME;
    info.target_tenths = 300;
    TEST_ASSERT_TRUE(encoded(jgbw_encode_result_broadcast(out, sizeof(out), info), out).find("\"target\":0.0") != std::string::npos);
    // the extra fields of the shared record (origin, profile, pulses, ...) never reach the wire
    const std::string text = encoded(jgbw_encode_result_broadcast(out, sizeof(out), info), out);
    TEST_ASSERT_TRUE(text.find("origin") == std::string::npos && text.find("pulses") == std::string::npos &&
                     text.find("profile") == std::string::npos && text.find("durationMs") == std::string::npos);
}

// ---- tables ----
static void test_names_and_limits() {
    TEST_ASSERT_EQUAL_STRING("grindRun", jgbw_object_name(JgbwObject::GRIND_RUN));
    TEST_ASSERT_EQUAL_STRING("", jgbw_object_name(JgbwObject::COUNT));
    TEST_ASSERT_EQUAL_STRING("set", jgbw_op_name(JgbwOp::SET));
    TEST_ASSERT_EQUAL_STRING("", jgbw_op_name(JgbwOp::NONE));
    const JJson& limits = jgbw_vectors().at("limits");
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(limits.at("JGBW_DOSE_MIN_G").n * 10), JGBW_DOSE_MIN_TENTHS);
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(limits.at("JGBW_DOSE_MAX_G").n * 10), JGBW_DOSE_MAX_TENTHS);
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(llround(limits.at("JGBW_GRIND_SIZE_MAX").n * 10)), JGBW_GRIND_SIZE_MAX_TENTHS);
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(limits.at("JGBW_RPM_MAX").n), JGBW_RPM_MAX_VALUE);
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(limits.at("JGBW_JSON_STRING_MAX_LEN").n), JGBW_JSON_STRING_MAX_LEN);
    // the error vocabulary of the vectors is the shared one, with no GLink-only code
    for (const JJson& e : jgbw_vectors().at("errorCode").a) (void)error_from_name(e.s);
    TEST_ASSERT_EQUAL_UINT32(21, jgbw_vectors().at("errorCode").a.size());
}

void run_jgbw_messages_tests() {
    RUN_TEST(test_reader_cases_match_vectors);
    RUN_TEST(test_dose_cases);
    RUN_TEST(test_grams_cases);
    RUN_TEST(test_grind_size_cases);
    RUN_TEST(test_grind_unit_cases);
    RUN_TEST(test_rpm_cases);
    RUN_TEST(test_select_cases);
    RUN_TEST(test_parse_set_fills_every_field);
    RUN_TEST(test_parse_start_and_other_ops);
    RUN_TEST(test_stop_is_valid_whatever_the_object_contains);
    RUN_TEST(test_capability_flags_make_operations_unknown);
    RUN_TEST(test_order_of_the_checks);
    RUN_TEST(test_envelope_failures_are_addressed);
    RUN_TEST(test_oversize_request_is_payload_too_large);
    RUN_TEST(test_encode_profile_entries_list_only_the_fields_they_have);
    RUN_TEST(test_encode_start_stop_and_errors);
    RUN_TEST(test_encoders_refuse_a_buffer_that_is_too_small);
    RUN_TEST(test_base_info_matches_the_vectors);
    RUN_TEST(test_base_info_with_no_capabilities_keeps_the_limits);
    RUN_TEST(test_period_info_matches_the_vectors);
    RUN_TEST(test_period_info_has_no_target_for_a_time_grind);
    RUN_TEST(test_result_broadcasts_match_the_vectors);
    RUN_TEST(test_result_get_response_and_time_mode_target);
    RUN_TEST(test_names_and_limits);
}
