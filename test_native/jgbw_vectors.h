#pragma once
// Loader for the jaapp-gbw conformance vectors (tools/tests/jgbw_vectors.json), used by the test_jgbw_*.cpp suites. A small strict JSON reader (objects, arrays, strings with the
// usual escapes, numbers, true/false/null): the vectors are data, so a parse failure fails the test run.
#include <unity.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <utility>
#include <vector>

struct JJson {
    enum Kind { NUL, BOOL, NUM, STR, ARR, OBJ } kind = NUL;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<JJson> a;
    std::vector<std::pair<std::string, JJson>> o;

    const JJson* find(const char* key) const {
        for (const auto& kv : o) if (kv.first == key) return &kv.second;
        return nullptr;
    }
    const JJson& at(const char* key) const {
        const JJson* v = find(key);
        if (!v) TEST_FAIL_MESSAGE(key);
        return *v;
    }
    bool is_null() const { return kind == NUL; }
};

namespace jgbw_vectors_detail {

struct Reader {
    const std::string& t;
    size_t i = 0;
    explicit Reader(const std::string& text) : t(text) {}

    void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t')) i++; }
    void expect(char c) {
        ws();
        if (i >= t.size() || t[i] != c) TEST_FAIL_MESSAGE("jgbw_vectors.json: parse error");
        i++;
    }
    std::string str() {
        expect('"');
        std::string out;
        while (i < t.size() && t[i] != '"') {
            char c = t[i++];
            if (c != '\\') { out += c; continue; }
            const char e = t[i++];
            switch (e) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    const unsigned code = static_cast<unsigned>(strtoul(t.substr(i, 4).c_str(), nullptr, 16));
                    i += 4;
                    if (code < 0x80) {
                        out += static_cast<char>(code);
                    } else if (code < 0x800) {  // UTF-8, so a vector can carry non-ASCII bytes
                        out += static_cast<char>(0xC0 | (code >> 6));
                        out += static_cast<char>(0x80 | (code & 0x3F));
                    } else {
                        out += static_cast<char>(0xE0 | (code >> 12));
                        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (code & 0x3F));
                    }
                    break;
                }
                default: out += e;  // " \ /
            }
        }
        i++;
        return out;
    }
    JJson value() {
        ws();
        JJson v;
        if (i >= t.size()) TEST_FAIL_MESSAGE("jgbw_vectors.json: unexpected end");
        const char c = t[i];
        if (c == '{') {
            v.kind = JJson::OBJ;
            i++;
            ws();
            if (t[i] == '}') { i++; return v; }
            while (true) {
                std::string k = str();
                expect(':');
                v.o.emplace_back(k, value());
                ws();
                if (t[i] == ',') { i++; continue; }
                expect('}');
                break;
            }
        } else if (c == '[') {
            v.kind = JJson::ARR;
            i++;
            ws();
            if (t[i] == ']') { i++; return v; }
            while (true) {
                v.a.push_back(value());
                ws();
                if (t[i] == ',') { i++; continue; }
                expect(']');
                break;
            }
        } else if (c == '"') {
            v.kind = JJson::STR;
            v.s = str();
        } else if (t.compare(i, 4, "true") == 0) {
            v.kind = JJson::BOOL; v.b = true; i += 4;
        } else if (t.compare(i, 5, "false") == 0) {
            v.kind = JJson::BOOL; v.b = false; i += 5;
        } else if (t.compare(i, 4, "null") == 0) {
            v.kind = JJson::NUL; i += 4;
        } else {
            v.kind = JJson::NUM;
            char* end = nullptr;
            v.n = strtod(t.c_str() + i, &end);
            i = static_cast<size_t>(end - t.c_str());
        }
        return v;
    }
};

}  // namespace jgbw_vectors_detail

// Parses a JSON text (used for the vectors and for checking the encoders' output)
inline JJson jgbw_json_parse_text(const std::string& text) {
    jgbw_vectors_detail::Reader r(text);
    JJson v = r.value();
    r.ws();
    if (r.i != text.size()) TEST_FAIL_MESSAGE("JSON: trailing bytes");
    return v;
}

// The vectors, loaded once. pio test runs from the project root; the other paths cover a test run started elsewhere.
inline const JJson& jgbw_vectors() {
    static JJson doc;
    static bool loaded = false;
    if (loaded) return doc;
    static const char* const kPaths[] = {"tools/tests/jgbw_vectors.json", "../tools/tests/jgbw_vectors.json",
                                         "../../tools/tests/jgbw_vectors.json"};
    for (const char* path : kPaths) {
        FILE* f = fopen(path, "rb");
        if (!f) continue;
        std::string text;
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
        fclose(f);
        doc = jgbw_json_parse_text(text);
        loaded = true;
        return doc;
    }
    TEST_FAIL_MESSAGE("tools/tests/jgbw_vectors.json not found (run pio test from the project root)");
    return doc;
}
