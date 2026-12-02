#include "jgbw_messages.h"
#include <string.h>
#include "ble_json.h"

//------------------------------------------------------------------------------
// Names
//------------------------------------------------------------------------------
namespace {

const char* const kObjectNames[] = {"appHello", "grindProfile", "grindRun", "grindResult"};
const char* const kOpNames[] = {"", "handshake", "get", "set", "start", "stop"};

}  // namespace

const char* jgbw_object_name(JgbwObject object) {
    const size_t i = static_cast<size_t>(object);
    return i < static_cast<size_t>(JgbwObject::COUNT) ? kObjectNames[i] : "";
}

const char* jgbw_op_name(JgbwOp op) {
    const size_t i = static_cast<size_t>(op);
    return i < sizeof(kOpNames) / sizeof(kOpNames[0]) ? kOpNames[i] : "";
}

//------------------------------------------------------------------------------
// Request parser
//------------------------------------------------------------------------------
namespace {

constexpr int NO_OBJECT = -1;

bool fail_with(BleFailure& f, BleError code, const char* message, const char* field, int object) {
    return ble_set_failure(f, code, message, field, object);
}

// Field path "<key of node>" (the key charset is limited by the reader, so this is safe to echo).
bool fail_key(BleFailure& f, const BleJsonDoc& doc, int node, BleError code, const char* message, int object) {
    char key[JGBW_JSON_KEY_MAX_LEN + 1];
    ble_json_key(doc, node, key, sizeof(key));
    return fail_with(f, code, message, key, object);
}

// Reads the "op" member of `obj`: present and a string (the operation itself is matched by the caller).
bool read_op_node(const BleJsonDoc& doc, int obj, int object_id, int& node, BleFailure& f) {
    node = ble_json_find(doc, obj, "op");
    if (node < 0) return fail_with(f, BleError::MISSING_FIELD, jgbw_msg::OP_MISSING, "op", object_id);
    if (doc.nodes[node].type != BleJsonType::STRING) {
        return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::OP_NOT_STRING, "op", object_id);
    }
    return true;
}

bool unsupported_op(BleFailure& f, int object_id) {
    return fail_with(f, BleError::UNKNOWN_OP, jgbw_msg::OP_UNSUPPORTED, "op", object_id);
}

// Unknown keys are refused (INVALID_PARAM, field = the key), in message order.
bool check_keys(const BleJsonDoc& doc, int obj, const char* const* allowed, size_t n, int object_id, BleFailure& f) {
    for (int m = ble_json_first_member(doc, obj); m >= 0; m = ble_json_next_member(doc, obj, m)) {
        bool known = false;
        for (size_t i = 0; i < n && !known; i++) known = ble_json_key_is(doc, m, allowed[i]);
        if (!known) return fail_key(f, doc, m, BleError::INVALID_PARAM, jgbw_msg::UNKNOWN_KEY, object_id);
    }
    return true;
}

// A whole number in [lo, hi] as int32. Not a number / not whole: INVALID_PARAM; outside: OUT_OF_RANGE.
bool read_int32(const BleJsonDoc& doc, int node, int32_t lo, int32_t hi, const char* field, const char* not_whole,
                const char* range, int object_id, BleFailure& f, int32_t& out) {
    int64_t v = 0;
    if (doc.nodes[node].type != BleJsonType::NUMBER || !ble_json_number_integer(doc, node, &v)) {
        return fail_with(f, BleError::INVALID_PARAM, not_whole, field, object_id);
    }
    if (v < lo || v > hi) return fail_with(f, BleError::OUT_OF_RANGE, range, field, object_id);
    out = static_cast<int32_t>(v);
    return true;
}

// A number rounded to tenths and range checked after rounding.
bool read_tenths(const BleJsonDoc& doc, int node, int32_t lo, int32_t hi, const char* field, const char* not_number,
                 const char* range, int object_id, BleFailure& f, int32_t& out) {
    if (doc.nodes[node].type != BleJsonType::NUMBER) {
        return fail_with(f, BleError::INVALID_PARAM, not_number, field, object_id);
    }
    int64_t t = 0;
    ble_json_number_tenths(doc, node, &t);
    if (t < lo || t > hi) return fail_with(f, BleError::OUT_OF_RANGE, range, field, object_id);
    out = static_cast<int32_t>(t);
    return true;
}

bool unit_char_ok(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' ||
           c == '/' || c == '%' || c == '-' || c == '_';
}

// grindUnit: a string only (null is no clear); trimmed (spaces); type, then charset, then length (5.4).
bool read_unit(const BleJsonDoc& doc, int node, int object_id, BleFailure& f, JgbwRequest& req) {
    if (doc.nodes[node].type != BleJsonType::STRING) {
        return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::UNIT_NOT_STRING, "grindUnit", object_id);
    }
    char raw[JGBW_JSON_STRING_MAX_LEN + 1];
    size_t n = ble_json_string(doc, node, raw, sizeof(raw));
    size_t start = 0;
    while (start < n && raw[start] == ' ') start++;
    while (n > start && raw[n - 1] == ' ') n--;
    for (size_t i = start; i < n; i++) {
        if (!unit_char_ok(raw[i])) {
            return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::UNIT_BAD_CHAR, "grindUnit", object_id);
        }
    }
    if (n - start > JGBW_GRIND_UNIT_MAX_LEN) {
        return fail_with(f, BleError::OUT_OF_RANGE, jgbw_msg::UNIT_TOO_LONG, "grindUnit", object_id);
    }
    memcpy(req.grind_unit, raw + start, n - start);
    req.grind_unit[n - start] = '\0';
    req.has_grind_unit = true;
    return true;
}

// grindProfile set (5.4): the fields in the order dose, grindSize, grindUnit, rpm, select; a field whose capability flag
// is false is INVALID_PARAM at its place.
bool parse_set(const BleJsonDoc& doc, int obj, int oid, const JgbwCaps& caps, JgbwRequest& req, BleFailure& f) {
    static const char* const keys[] = {"op", "dose", "grindSize", "grindUnit", "rpm", "select"};
    if (!check_keys(doc, obj, keys, 6, oid, f)) return false;

    const int dose = ble_json_find(doc, obj, "dose");
    if (dose < 0) return fail_with(f, BleError::MISSING_FIELD, jgbw_msg::DOSE_MISSING, "dose", oid);
    if (!read_tenths(doc, dose, JGBW_DOSE_MIN_TENTHS, JGBW_DOSE_MAX_TENTHS, "dose", jgbw_msg::DOSE_NOT_NUMBER,
                     jgbw_msg::DOSE_RANGE, oid, f, req.dose_tenths)) {
        return false;
    }

    const int size = ble_json_find(doc, obj, "grindSize");
    if (size >= 0) {
        if (!caps.grind_size) return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::SIZE_NOT_SUPPORTED, "grindSize", oid);
        if (!read_tenths(doc, size, 0, JGBW_GRIND_SIZE_MAX_TENTHS, "grindSize", jgbw_msg::SIZE_NOT_NUMBER,
                         jgbw_msg::SIZE_RANGE, oid, f, req.grind_size_tenths)) {
            return false;
        }
        req.has_grind_size = true;
    }

    const int unit = ble_json_find(doc, obj, "grindUnit");
    if (unit >= 0) {
        if (!caps.grind_size) return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::UNIT_NOT_SUPPORTED, "grindUnit", oid);
        if (!read_unit(doc, unit, oid, f, req)) return false;
        if (req.grind_unit[0] != '\0' && !req.has_grind_size) {
            return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::UNIT_NEEDS_SIZE, "grindUnit", oid);
        }
    }

    const int rpm = ble_json_find(doc, obj, "rpm");
    if (rpm >= 0) {
        if (!caps.rpm) return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::RPM_NOT_SUPPORTED, "rpm", oid);
        if (!read_int32(doc, rpm, 0, JGBW_RPM_MAX_VALUE, "rpm", jgbw_msg::RPM_NOT_WHOLE, jgbw_msg::RPM_RANGE, oid, f,
                        req.rpm)) {
            return false;
        }
        req.has_rpm = true;
    }

    const int select = ble_json_find(doc, obj, "select");
    if (select >= 0) {
        const BleJsonType type = doc.nodes[select].type;
        if (type != BleJsonType::TRUE_VALUE && type != BleJsonType::FALSE_VALUE) {
            return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::SELECT_NOT_BOOL, "select", oid);
        }
        req.select = type == BleJsonType::TRUE_VALUE;
    }
    return true;
}

bool parse_start(const BleJsonDoc& doc, int obj, int oid, JgbwRequest& req, BleFailure& f) {
    static const char* const keys[] = {"op", "grams"};
    if (!check_keys(doc, obj, keys, 2, oid, f)) return false;
    const int grams = ble_json_find(doc, obj, "grams");
    if (grams < 0) return fail_with(f, BleError::MISSING_FIELD, jgbw_msg::GRAMS_MISSING, "grams", oid);
    return read_tenths(doc, grams, JGBW_DOSE_MIN_TENTHS, JGBW_DOSE_MAX_TENTHS, "grams", jgbw_msg::GRAMS_NOT_NUMBER,
                       jgbw_msg::GRAMS_RANGE, oid, f, req.grams_tenths);
}

// An operation that takes no fields besides "op" (grindProfile get, grindResult get)
bool parse_op_only(const BleJsonDoc& doc, int obj, int oid, BleFailure& f) {
    static const char* const keys[] = {"op"};
    return check_keys(doc, obj, keys, 1, oid, f);
}

}  // namespace

bool jgbw_parse_request(const char* text, size_t len, const JgbwCaps& caps, JgbwRequest& req, BleFailure& f) {
    req = JgbwRequest();
    f = BleFailure();
    if (len > JGBW_MAX_REQUEST_BYTES) {
        return fail_with(f, BleError::PAYLOAD_TOO_LARGE, jgbw_msg::TOO_LARGE, "", NO_OBJECT);
    }
    BleJsonDoc doc;
    if (!ble_json_parse(text, len, doc)) {
        return fail_with(f, BleError::MALFORMED_JSON, jgbw_msg::MALFORMED, "", NO_OBJECT);
    }

    // Envelope (4.1 step 3): the first top-level member that is not "request" is refused.
    for (int m = ble_json_first_member(doc, 0); m >= 0; m = ble_json_next_member(doc, 0, m)) {
        if (!ble_json_key_is(doc, m, "request")) {
            return fail_key(f, doc, m, BleError::INVALID_PARAM, jgbw_msg::UNKNOWN_TOP_LEVEL, NO_OBJECT);
        }
    }
    const int request = ble_json_find(doc, 0, "request");
    if (request < 0) return fail_with(f, BleError::MISSING_FIELD, jgbw_msg::REQUEST_MISSING, "request", NO_OBJECT);
    if (doc.nodes[request].type != BleJsonType::OBJECT) {
        return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::REQUEST_NOT_OBJECT, "request", NO_OBJECT);
    }
    const int count = doc.nodes[request].members;
    if (count == 0) return fail_with(f, BleError::MISSING_FIELD, jgbw_msg::NO_OBJECT, "request", NO_OBJECT);
    if (count > 1) return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::ONE_OBJECT, "request", NO_OBJECT);

    const int obj_node = ble_json_first_member(doc, request);
    int oid = NO_OBJECT;
    for (int i = 0; i < static_cast<int>(JgbwObject::COUNT); i++) {
        if (ble_json_key_is(doc, obj_node, kObjectNames[i])) oid = i;
    }
    if (oid == NO_OBJECT) return fail_with(f, BleError::UNKNOWN_OBJECT, jgbw_msg::UNKNOWN_OBJECT, "", NO_OBJECT);
    if (doc.nodes[obj_node].type != BleJsonType::OBJECT) {
        return fail_with(f, BleError::INVALID_PARAM, jgbw_msg::OBJECT_NOT_OBJECT, kObjectNames[oid], oid);
    }
    req.object = static_cast<JgbwObject>(oid);

    int op = -1;
    if (!read_op_node(doc, obj_node, oid, op, f)) return false;

    // A stop is executed whatever else the object contains (4.1 step 4), also when grindByWeight is false.
    if (req.object == JgbwObject::GRIND_RUN && ble_json_string_is(doc, op, "stop")) {
        req.op = JgbwOp::STOP;
        return true;
    }

    switch (req.object) {
        case JgbwObject::APP_HELLO:  // unknown keys are ignored
            if (!ble_json_string_is(doc, op, "handshake")) return unsupported_op(f, oid);
            req.op = JgbwOp::HANDSHAKE;
            return true;
        case JgbwObject::GRIND_RESULT:
            if (!ble_json_string_is(doc, op, "get")) return unsupported_op(f, oid);
            req.op = JgbwOp::GET;
            return parse_op_only(doc, obj_node, oid, f);
        case JgbwObject::GRIND_PROFILE:
            if (!caps.profile) return unsupported_op(f, oid);
            if (ble_json_string_is(doc, op, "get")) {
                req.op = JgbwOp::GET;
                return parse_op_only(doc, obj_node, oid, f);
            }
            if (ble_json_string_is(doc, op, "set")) {
                req.op = JgbwOp::SET;
                return parse_set(doc, obj_node, oid, caps, req, f);
            }
            return unsupported_op(f, oid);
        case JgbwObject::GRIND_RUN:
            if (!caps.grind_by_weight || !ble_json_string_is(doc, op, "start")) return unsupported_op(f, oid);
            req.op = JgbwOp::START;
            return parse_start(doc, obj_node, oid, req, f);
        case JgbwObject::COUNT: break;
    }
    return fail_with(f, BleError::UNKNOWN_OBJECT, jgbw_msg::UNKNOWN_OBJECT, "", NO_OBJECT);
}

//------------------------------------------------------------------------------
// Encoders
//------------------------------------------------------------------------------
namespace {

size_t finish(const BleJsonWriter& w, char* out, size_t cap) {
    if (w.ok() && w.length() <= JGBW_MAX_REPLY_BYTES) return w.length();
    if (out != nullptr && cap > 0) out[0] = '\0';
    return 0;
}

// {"response":{"<object>":{"result":"success","data": ...
void begin_success(BleJsonWriter& w, JgbwObject object) {
    w.begin_object().key("response").begin_object().key(jgbw_object_name(object)).begin_object();
    w.key("result").string("success").key("data");
}

void end_success(BleJsonWriter& w) { w.end_object().end_object().end_object(); }

// A field the profile does not have is absent, never null (5.4)
void write_entry_fields(BleJsonWriter& w, const BleProfileEntry& e) {
    w.key("dose").tenths(e.dose_tenths);
    if (e.has_grind_size) {
        w.key("grindSize").tenths(e.grind_size_tenths);
        if (e.grind_unit[0] != '\0') w.key("grindUnit").string(e.grind_unit);
    }
    if (e.has_rpm) w.key("rpm").integer(e.rpm);
}

// A time grind has no weight target: the target of a result is 0.0 then (the field is "target weight in g")
void write_result_fields(BleJsonWriter& w, const BleResultInfo& r) {
    w.key("seq").integer(r.seq);
    w.key("code").string(ble_result_code_name(r.code));
    w.key("target").tenths(r.mode == BleMode::WEIGHT ? r.target_tenths : 0);
    w.key("finalWeight").tenths(r.final_weight_tenths);
    w.key("weightSettled").boolean(r.weight_settled);
}

void write_caps(BleJsonWriter& w, const JgbwCaps& c) {
    w.key("caps").begin_object();
    w.key("grindByWeight").boolean(c.grind_by_weight);
    w.key("profile").boolean(c.profile);
    w.key("grindSize").boolean(c.grind_size);
    w.key("rpm").boolean(c.rpm);
    w.key("doseMin").tenths(JGBW_DOSE_MIN_TENTHS);
    w.key("doseMax").tenths(JGBW_DOSE_MAX_TENTHS);
    w.key("grindSizeMax").tenths(JGBW_GRIND_SIZE_MAX_TENTHS);
    w.key("rpmMax").integer(JGBW_RPM_MAX_VALUE);
    w.end_object();
}

}  // namespace

size_t jgbw_encode_error(char* out, size_t cap, int object, BleError code, const char* message, const char* field) {
    BleJsonWriter w(out, cap);
    const char* name = (object >= 0 && object < static_cast<int>(JgbwObject::COUNT))
                           ? jgbw_object_name(static_cast<JgbwObject>(object))
                           : "error";
    w.begin_object().key("response").begin_object().key(name).begin_object();
    w.key("result").string("fail").key("error").begin_object();
    w.key("code").string(ble_error_code(code)).key("message").string(message);
    if (field != nullptr && field[0] != '\0') w.key("field").string(field);
    w.end_object().end_object().end_object().end_object();
    return finish(w, out, cap);
}

size_t jgbw_encode_failure(char* out, size_t cap, const BleFailure& f) {
    return jgbw_encode_error(out, cap, f.object, f.code, f.message, f.field);
}

size_t jgbw_encode_profile_get(char* out, size_t cap, const BleProfileEntry& entry) {
    BleJsonWriter w(out, cap);
    begin_success(w, JgbwObject::GRIND_PROFILE);
    w.begin_object();
    write_entry_fields(w, entry);
    w.end_object();
    end_success(w);
    return finish(w, out, cap);
}

size_t jgbw_encode_profile_set(char* out, size_t cap, const BleProfileEntry& entry, bool changed, bool stored,
                               bool selected) {
    BleJsonWriter w(out, cap);
    begin_success(w, JgbwObject::GRIND_PROFILE);
    w.begin_object();
    write_entry_fields(w, entry);
    w.key("changed").boolean(changed).key("stored").boolean(stored).key("selected").boolean(selected);
    w.end_object();
    end_success(w);
    return finish(w, out, cap);
}

size_t jgbw_encode_start(char* out, size_t cap, uint32_t lead_in_ms) {
    BleJsonWriter w(out, cap);
    begin_success(w, JgbwObject::GRIND_RUN);
    w.begin_object().key("leadInMs").integer(lead_in_ms).end_object();
    end_success(w);
    return finish(w, out, cap);
}

size_t jgbw_encode_stop(char* out, size_t cap) {
    BleJsonWriter w(out, cap);
    begin_success(w, JgbwObject::GRIND_RUN);
    w.begin_object().key("accepted").boolean(true).end_object();
    end_success(w);
    return finish(w, out, cap);
}

size_t jgbw_encode_result_get(char* out, size_t cap, const BleResultInfo& result) {
    BleJsonWriter w(out, cap);
    begin_success(w, JgbwObject::GRIND_RESULT);
    w.begin_object();
    write_result_fields(w, result);
    w.end_object();
    end_success(w);
    return finish(w, out, cap);
}

size_t jgbw_encode_base_info(char* out, size_t cap, const JgbwBaseInfo& info) {
    BleJsonWriter w(out, cap);
    w.begin_object().key("broadcast").begin_object().key("baseInfo").begin_object();
    w.key("device").string(JGBW_PROTOCOL_NAME);
    w.key("proto").integer(JGBW_PROTO_VERSION);
    w.key("fwVersion").string(info.fw_version);
    w.key("releaseVer").integer(info.release_ver);
    w.key("snCode").string(info.sn_code);
    w.key("maxRequestBytes").integer(JGBW_MAX_REQUEST_BYTES);
    write_caps(w, info.caps);
    w.end_object().end_object().end_object();
    return finish(w, out, cap);
}

size_t jgbw_encode_period_info(char* out, size_t cap, const BlePeriodInfo& p) {
    BleJsonWriter w(out, cap);
    w.begin_object().key("broadcast").begin_object().key("periodInfo").begin_object();
    w.key("devState").string(ble_dev_state_name(p.dev_state));
    w.key("weight");
    if (p.weight_valid) {
        w.tenths(p.weight_tenths);
    } else {
        w.null();
    }
    if (p.phase != BlePhase::NONE) w.key("phase").string(ble_phase_name(p.phase));
    // target is a weight in g: a time grind (started by touch or the web panel) has none
    if (p.has_target && p.mode == BleMode::WEIGHT) w.key("target").tenths(p.target_tenths);
    if (p.has_lead_in) w.key("leadInMs").integer(p.lead_in_ms);
    w.key("blocked");
    if (p.blocked == BleError::NONE) {
        w.null();
    } else {
        w.string(ble_error_code(p.blocked));
    }
    w.key("resultSeq").integer(p.result_seq);
    w.key("profileRev").integer(p.profile_rev);
    w.end_object().end_object().end_object();
    return finish(w, out, cap);
}

size_t jgbw_encode_result_broadcast(char* out, size_t cap, const BleResultInfo& result) {
    BleJsonWriter w(out, cap);
    w.begin_object().key("broadcast").begin_object().key("grindResult").begin_object();
    write_result_fields(w, result);
    w.end_object().end_object().end_object();
    return finish(w, out, cap);
}
