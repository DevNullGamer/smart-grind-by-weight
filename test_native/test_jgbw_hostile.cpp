#include <unity.h>
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include "bluetooth/jgbw_messages.h"
#include "bluetooth/jgbw_session.h"
#include "bluetooth/ble_frame.h"

// Hostile-input tests of the jaapp-gbw reader and reassembler against docs/JAAPP-GBW-PROTOCOL.md 3.3 and 4.2: truncated,
// duplicate-key, deeply nested, escaped, binary and oversize JSON, garbage between fragments, discard-state edges, and a
// deterministic mutation sweep that must never crash and never fail without an error code.

static const JgbwCaps ALL = {true, true, true, true};
static const JgbwCaps NONE_CAPS = {false, false, false, false};

static bool parse_n(const std::string& s, const JgbwCaps& caps, JgbwRequest& req, BleFailure& f) {
    return jgbw_parse_request(s.data(), s.size(), caps, req, f);
}

static void expect_malformed(const std::string& s, const char* label) {
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_FALSE_MESSAGE(parse_n(s, ALL, req, f), label);
    TEST_ASSERT_EQUAL_MESSAGE(BleError::MALFORMED_JSON, f.code, label);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", f.field, label);
}

static const char* const VALID_SET =
    "{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18.0,\"grindSize\":14.5,\"grindUnit\":\"um\",\"rpm\":600,\"select\":true}}}";

static void test_every_truncation_of_a_valid_request_is_refused() {
    const std::string full = VALID_SET;
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_TRUE(parse_n(full, ALL, req, f));
    for (size_t n = 0; n < full.size(); n++) {
        const std::string cut = full.substr(0, n);
        TEST_ASSERT_FALSE_MESSAGE(parse_n(cut, ALL, req, f), cut.c_str());
        TEST_ASSERT_EQUAL_MESSAGE(BleError::MALFORMED_JSON, f.code, cut.c_str());
    }
}

static void test_duplicate_keys_at_every_level_are_refused() {
    expect_malformed("{\"request\":{\"appHello\":{\"op\":\"handshake\"}},\"request\":{\"appHello\":{\"op\":\"handshake\"}}}", "top");
    expect_malformed("{\"request\":{\"appHello\":{\"op\":\"handshake\"},\"appHello\":{\"op\":\"handshake\"}}}", "request");
    expect_malformed("{\"request\":{\"grindProfile\":{\"op\":\"get\",\"op\":\"set\"}}}", "object");
    expect_malformed("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18,\"dose\":19}}}", "field");
    expect_malformed("{\"request\":{\"appHello\":{\"op\":\"handshake\",\"x\":1,\"x\":2}}}", "ignored key");
}

static void test_nesting_beyond_depth_four_is_refused() {
    expect_malformed("{\"request\":{\"appHello\":{\"op\":\"handshake\",\"a\":{\"b\":{}}}}}", "depth 5");
    std::string deep_small;
    for (int i = 0; i < 60; i++) deep_small += "{\"a\":";
    deep_small += "1";
    for (int i = 0; i < 60; i++) deep_small += "}";
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_FALSE(parse_n(deep_small, ALL, req, f));
    TEST_ASSERT_TRUE(f.code == BleError::MALFORMED_JSON || f.code == BleError::PAYLOAD_TOO_LARGE);
    std::string deep_big;
    for (int i = 0; i < 200; i++) deep_big += "{\"a\":";
    deep_big += "1";
    for (int i = 0; i < 200; i++) deep_big += "}";
    TEST_ASSERT_FALSE(parse_n(deep_big, ALL, req, f));
    expect_malformed("{\"request\":{\"appHello\":{\"op\":\"handshake\",\"a\":[1]}}}", "array");
    expect_malformed("[{\"request\":{}}]", "top-level array");
}

static void test_escapes_control_bytes_and_bad_utf8_are_refused() {
    expect_malformed("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18,\"grindSize\":1,\"grindUnit\":\"a\\\"b\"}}}", "escaped quote");
    expect_malformed("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18,\"grindSize\":1,\"grindUnit\":\"\\u0041\"}}}", "unicode escape");
    expect_malformed("{\"request\":{\"grindProfile\":{\"op\":\"se\\nt\"}}}", "backslash n");
    expect_malformed("{\"request\":{\"grindProfile\":{\"op\":\"se\ttt\"}}}", "raw tab in string");
    expect_malformed("{\"request\":{\"grindProfile\":{\"op\":\"se\x01t\"}}}", "raw 0x01 in string");
    expect_malformed(std::string("\xEF\xBB\xBF") + VALID_SET, "BOM");
    expect_malformed(std::string(VALID_SET) + std::string(1, '\0'), "trailing NUL");
    expect_malformed(std::string(VALID_SET) + "x", "trailing text");
    expect_malformed(std::string(VALID_SET) + "{}", "second object");
    expect_malformed("", "empty");
    expect_malformed("   \r\n\t ", "whitespace only");
    expect_malformed(std::string("{\"request\":{\"appHello\":{\"op\":\"hand") + std::string(1, '\0') + "shake\"}}}", "embedded NUL");
    // high bytes are not validated by the reader but the grindUnit charset refuses them
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_FALSE(parse_n("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18,\"grindSize\":1,\"grindUnit\":\"\xC3\x28\"}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::INVALID_PARAM, f.code);
    TEST_ASSERT_EQUAL_STRING("grindUnit", f.field);
    TEST_ASSERT_FALSE(parse_n("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18,\"grindSize\":1,\"grindUnit\":\"\xC3\xB6m\"}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::INVALID_PARAM, f.code);
}

static void test_number_and_literal_grammar_is_strict() {
    const char* const bad[] = {"1e2", "1E2", "NaN", "Infinity", "+1", ".5", "5.", "018", "-", "--1", "0x10", "1.2.3", "TRUE", "True", "nul"};
    for (const char* v : bad) {
        const std::string s = std::string("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":") + v + "}}}";
        JgbwRequest req;
        BleFailure f;
        TEST_ASSERT_FALSE_MESSAGE(parse_n(s, ALL, req, f), v);
        TEST_ASSERT_EQUAL_MESSAGE(BleError::MALFORMED_JSON, f.code, v);
    }
    expect_malformed("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":1234567890.12345}}}", "16-char number");
    expect_malformed("{\"request\":{\"grindProfile\":{\"op\":\"set\",\"dose\":18,\"select\":TRUE}}}", "upper-case literal");
}

static void test_key_and_string_length_limits() {
    const std::string k32(32, 'k'), k33(33, 'k');
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_TRUE(parse_n("{\"request\":{\"appHello\":{\"op\":\"handshake\",\"" + k32 + "\":1}}}", ALL, req, f));
    expect_malformed("{\"request\":{\"appHello\":{\"op\":\"handshake\",\"" + k33 + "\":1}}}", "33-char key");
    expect_malformed("{\"request\":{\"appHello\":{\"op\":\"handshake\",\"a-b\":1}}}", "dash in key");
    expect_malformed("{\"request\":{\"appHello\":{\"op\":\"handshake\",\"\":1}}}", "empty key");
    expect_malformed("{\"request\":{\"appHello\":{\"op\":\"" + std::string(33, 'a') + "\"}}}", "33-byte string");
    // a 32-byte string is within the reader; it is then an unsupported op, not malformed
    TEST_ASSERT_FALSE(parse_n("{\"request\":{\"appHello\":{\"op\":\"" + std::string(32, 'a') + "\"}}}", ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::UNKNOWN_OP, f.code);
}

static void test_oversize_and_many_members_never_overflow() {
    std::string many = "{\"request\":{\"appHello\":{\"op\":\"handshake\"";
    for (int i = 0; i < 200; i++) many += ",\"k" + std::to_string(i) + "\":1";
    many += "}}}";
    JgbwRequest req;
    BleFailure f;
    TEST_ASSERT_FALSE(parse_n(many, ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::PAYLOAD_TOO_LARGE, f.code);
    // within 512 bytes but with as many nodes as fit: accepted or refused, never a crash
    std::string dense = "{\"request\":{\"appHello\":{\"op\":\"handshake\"";
    while (dense.size() < JGBW_MAX_REQUEST_BYTES - 12) dense += ",\"k\":1";
    dense += "}}}";
    parse_n(dense, ALL, req, f);
    const std::string braces(JGBW_MAX_REQUEST_BYTES, '{');
    TEST_ASSERT_FALSE(parse_n(braces, ALL, req, f));
    TEST_ASSERT_EQUAL(BleError::MALFORMED_JSON, f.code);
}

static void test_envelope_hostile_shapes() {
    JgbwRequest req;
    BleFailure f;
    const char* const shapes[] = {"{}", "{\"request\":null}", "{\"request\":[]}", "{\"request\":\"x\"}", "{\"request\":{}}",
                                  "{\"request\":{\"appHello\":{\"op\":\"handshake\"},\"grindRun\":{\"op\":\"stop\"}}}",
                                  "{\"response\":{}}", "{\"request\":{},\"x\":1}", "{\"request\":{\"appHello\":null}}",
                                  "{\"request\":{\"appHello\":{\"op\":5}}}", "{\"request\":{\"appHello\":{}}}",
                                  "{\"request\":{\"grindRun\":{\"op\":\"START\"}}}"};
    for (const char* s : shapes) {
        TEST_ASSERT_FALSE_MESSAGE(parse_n(s, ALL, req, f), s);
        TEST_ASSERT_TRUE_MESSAGE(f.code != BleError::NONE, s);
    }
}

// Closed gate: every capability operation is UNKNOWN_OP at the parser; handshake and stop still parse.
static void test_closed_gate_caps_refuse_every_capability_operation() {
    JgbwRequest req;
    BleFailure f;
    const char* const ops[] = {"{\"request\":{\"grindRun\":{\"op\":\"start\",\"grams\":18}}}", VALID_SET,
                               "{\"request\":{\"grindProfile\":{\"op\":\"get\"}}}"};
    for (const char* s : ops) {
        TEST_ASSERT_FALSE_MESSAGE(parse_n(s, NONE_CAPS, req, f), s);
        TEST_ASSERT_EQUAL_MESSAGE(BleError::UNKNOWN_OP, f.code, s);
    }
    TEST_ASSERT_TRUE(parse_n("{\"request\":{\"appHello\":{\"op\":\"handshake\"}}}", NONE_CAPS, req, f));
    TEST_ASSERT_TRUE(parse_n("{\"request\":{\"grindRun\":{\"op\":\"stop\"}}}", NONE_CAPS, req, f));
}

// Deterministic mutation sweep: no crash, and a refusal always carries a code.
static void test_mutation_sweep_is_stable() {
    uint32_t state = 0x12345678u;
    auto rnd = [&state]() {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    };
    const char* const seeds[] = {VALID_SET, "{\"request\":{\"appHello\":{\"op\":\"handshake\"}}}",
                                 "{\"request\":{\"grindRun\":{\"op\":\"start\",\"grams\":18.0}}}",
                                 "{\"request\":{\"grindResult\":{\"op\":\"get\"}}}"};
    const char* const inserts = "{}[]\":,\\-.e0 ";
    JgbwRequest req;
    BleFailure f;
    for (int i = 0; i < 20000; i++) {
        std::string s = seeds[rnd() % 4];
        const int edits = 1 + rnd() % 4;
        for (int e = 0; e < edits && !s.empty(); e++) {
            const size_t pos = rnd() % s.size();
            switch (rnd() % 4) {
                case 0: s[pos] = static_cast<char>(rnd() & 0xFF); break;
                case 1: s.erase(pos, 1 + rnd() % 3); break;
                case 2: s.insert(pos, 1, inserts[rnd() % 13]); break;
                default: s.resize(pos); break;
            }
        }
        if (!parse_n(s, ALL, req, f)) TEST_ASSERT_TRUE(f.code != BleError::NONE);
    }
}

// ---- reassembly ----
static std::vector<uint8_t> pkt(uint16_t seq, uint16_t total, uint16_t offset, const std::string& payload) {
    std::vector<uint8_t> p(JGBW_FRAME_HEADER_BYTES + payload.size());
    ble_frame_header_write(p.data(), seq, total, offset);
    memcpy(p.data() + JGBW_FRAME_HEADER_BYTES, payload.data(), payload.size());
    return p;
}
static void feed(JgbwRx& rx, const std::vector<uint8_t>& p, uint32_t t) { rx.on_fragment(p.data(), p.size(), t); }

static void test_rx_garbage_between_fragments_drops_the_message() {
    JgbwRx rx;
    const std::string msg(40, 'a');
    feed(rx, pkt(1, 40, 0, msg.substr(0, 20)), 0);
    const std::vector<uint8_t> junk = {0xDE, 0xAD, 0xBE, 0xEF, 1, 2, 3, 4, 5};
    rx.on_fragment(junk.data(), junk.size(), 10);
    feed(rx, pkt(1, 40, 20, msg.substr(20)), 20);  // the message in progress was dropped: a bad continuation
    TEST_ASSERT_FALSE(rx.has_message());
}

static void test_rx_continuation_faults_drop_the_message() {
    const std::string a(20, 'a');
    struct Case {
        uint16_t seq, total, off;
        const char* what;
    };
    const Case cases[] = {{2, 40, 20, "other sequence"}, {1, 41, 20, "other total"}, {1, 40, 21, "offset gap"},
                          {1, 40, 10, "offset overlap"}, {1, 40, 40, "offset at total"}};
    for (const Case& c : cases) {
        JgbwRx rx;
        feed(rx, pkt(1, 40, 0, a), 0);
        feed(rx, pkt(c.seq, c.total, c.off, a), 5);
        TEST_ASSERT_FALSE_MESSAGE(rx.has_message(), c.what);
        feed(rx, pkt(1, 40, 20, a), 6);  // the original is gone: a right-looking continuation is bad now
        TEST_ASSERT_FALSE_MESSAGE(rx.has_message(), c.what);
    }
}

static void test_rx_header_only_bad_total_and_overrun_payload() {
    JgbwRx rx;
    const std::string x(10, 'x');
    feed(rx, pkt(1, 10, 0, ""), 0);     // 8 bytes: no payload
    feed(rx, pkt(1, 0, 0, x), 1);       // total 0
    feed(rx, pkt(1, 4097, 0, x), 2);    // total above 4096
    feed(rx, pkt(1, 5, 0, x), 3);       // payload runs past total
    feed(rx, pkt(1, 10, 10, x), 4);     // offset >= total
    TEST_ASSERT_FALSE(rx.has_message());
    TEST_ASSERT_FALSE(rx.take_too_large());
    for (uint8_t n = 0; n < JGBW_FRAME_HEADER_BYTES; n++) {  // short packets of every length
        std::vector<uint8_t> p(n, 0xA5);
        rx.on_fragment(p.data(), p.size(), 5 + n);
    }
    rx.on_fragment(nullptr, 0, 99);
    TEST_ASSERT_FALSE(rx.has_message());
}

static void test_rx_four_k_total_is_oversize_not_a_bad_frame() {
    JgbwRx rx;
    feed(rx, pkt(1, 4096, 0, std::string(100, 'x')), 0);
    TEST_ASSERT_TRUE(rx.take_too_large());
    TEST_ASSERT_FALSE(rx.disconnect_requested());
}

static void test_rx_gap_of_exactly_2000ms_is_allowed_2001_is_not() {
    const std::string m(30, 'm');
    JgbwRx ok;
    feed(ok, pkt(1, 30, 0, m.substr(0, 10)), 100);
    feed(ok, pkt(1, 30, 10, m.substr(10)), 2100);
    TEST_ASSERT_TRUE(ok.has_message());
    JgbwRx late;
    feed(late, pkt(1, 30, 0, m.substr(0, 10)), 100);
    feed(late, pkt(1, 30, 10, m.substr(10)), 2101);
    TEST_ASSERT_FALSE(late.has_message());
}

static void test_rx_oversize_discard_state_ends_after_gap_or_new_start() {
    const std::string x(100, 'x');
    JgbwRx gap;
    feed(gap, pkt(5, 600, 0, x), 0);
    TEST_ASSERT_TRUE(gap.take_too_large());
    feed(gap, pkt(5, 600, 100, x), 2000);  // still inside the discard state: silent
    feed(gap, pkt(5, 600, 200, x), 4001);  // more than 2000 ms later: bad fragment, no second answer
    TEST_ASSERT_FALSE(gap.take_too_large());
    JgbwRx fresh;
    feed(fresh, pkt(5, 600, 0, x), 0);
    TEST_ASSERT_TRUE(fresh.take_too_large());
    const std::string ok = "{\"a\":1}";
    feed(fresh, pkt(6, ok.size(), 0, ok), 10);  // offset 0 ends the discard and starts a message
    TEST_ASSERT_TRUE(fresh.has_message());
    TEST_ASSERT_FALSE(fresh.take_too_large());
}

static void test_rx_repeated_first_fragment_and_replayed_tail() {
    JgbwRx rx;
    const std::string m(30, 'm');
    feed(rx, pkt(1, 30, 0, m.substr(0, 10)), 0);
    feed(rx, pkt(1, 30, 0, m.substr(0, 10)), 1);  // a repeated first fragment restarts the message
    feed(rx, pkt(1, 30, 10, m.substr(10)), 2);
    TEST_ASSERT_TRUE(rx.has_message());
    TEST_ASSERT_EQUAL(30, rx.message_length());
    rx.release_message();
    feed(rx, pkt(1, 30, 10, m.substr(10)), 3);  // replayed tail without a message in progress
    TEST_ASSERT_FALSE(rx.has_message());
}

static void test_rx_garbage_stream_disconnects_and_reset_clears() {
    JgbwRx rx;
    uint32_t state = 7;
    for (int i = 0; i < 200 && !rx.disconnect_requested(); i++) {
        std::vector<uint8_t> p(9 + i % 20);
        for (auto& b : p) {
            state = state * 1103515245u + 12345u;
            b = static_cast<uint8_t>(state >> 16);
        }
        p[0] = 0x00;  // never the magic
        rx.on_fragment(p.data(), p.size(), i * 10);
    }
    TEST_ASSERT_TRUE(rx.disconnect_requested());
    rx.reset();
    TEST_ASSERT_FALSE(rx.disconnect_requested());
    TEST_ASSERT_FALSE(rx.has_message());
}

void run_jgbw_hostile_tests() {
    RUN_TEST(test_every_truncation_of_a_valid_request_is_refused);
    RUN_TEST(test_duplicate_keys_at_every_level_are_refused);
    RUN_TEST(test_nesting_beyond_depth_four_is_refused);
    RUN_TEST(test_escapes_control_bytes_and_bad_utf8_are_refused);
    RUN_TEST(test_number_and_literal_grammar_is_strict);
    RUN_TEST(test_key_and_string_length_limits);
    RUN_TEST(test_oversize_and_many_members_never_overflow);
    RUN_TEST(test_envelope_hostile_shapes);
    RUN_TEST(test_closed_gate_caps_refuse_every_capability_operation);
    RUN_TEST(test_mutation_sweep_is_stable);
    RUN_TEST(test_rx_garbage_between_fragments_drops_the_message);
    RUN_TEST(test_rx_continuation_faults_drop_the_message);
    RUN_TEST(test_rx_header_only_bad_total_and_overrun_payload);
    RUN_TEST(test_rx_four_k_total_is_oversize_not_a_bad_frame);
    RUN_TEST(test_rx_gap_of_exactly_2000ms_is_allowed_2001_is_not);
    RUN_TEST(test_rx_oversize_discard_state_ends_after_gap_or_new_start);
    RUN_TEST(test_rx_repeated_first_fragment_and_replayed_tail);
    RUN_TEST(test_rx_garbage_stream_disconnects_and_reset_clears);
}
