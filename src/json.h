// Minimal JSON parser, enough to read readsb/tar1090 aircraft.json.
// Header-only, no dependencies.
#pragma once

#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace json {

struct Value {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<Value> arr;
    std::map<std::string, Value> obj;

    bool isNumber() const { return type == Number; }
    bool isString() const { return type == String; }

    // Returns the member with this key, or nullptr if this isn't an object or the key is missing.
    const Value *get(const std::string &key) const {
        if (type != Object) return nullptr;
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

class Parser {
public:
    explicit Parser(const std::string &text) : s(text) {}

    bool parse(Value &out, std::string &error) {
        if (!parseValue(out, 0)) {
            error = err.empty() ? "invalid JSON" : err;
            return false;
        }
        skipWs();
        if (pos != s.size()) {
            error = "unexpected data after JSON value";
            return false;
        }
        return true;
    }

private:
    const std::string &s;
    size_t pos = 0;
    std::string err;

    void skipWs() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\n' || s[pos] == '\r' || s[pos] == '\t')) ++pos;
    }

    bool fail(const char *msg) {
        if (err.empty()) err = std::string(msg) + " at offset " + std::to_string(pos);
        return false;
    }

    bool literal(const char *word) {
        size_t n = strlen(word);
        if (s.compare(pos, n, word) != 0) return fail("unknown literal");
        pos += n;
        return true;
    }

    bool parseValue(Value &v, int depth) {
        if (depth > 64) return fail("nesting too deep");
        skipWs();
        if (pos >= s.size()) return fail("unexpected end");
        char c = s[pos];
        if (c == '{') return parseObject(v, depth);
        if (c == '[') return parseArray(v, depth);
        if (c == '"') { v.type = Value::String; return parseString(v.str); }
        if (c == 't') { v.type = Value::Bool; v.b = true; return literal("true"); }
        if (c == 'f') { v.type = Value::Bool; v.b = false; return literal("false"); }
        if (c == 'n') { v.type = Value::Null; return literal("null"); }
        return parseNumber(v);
    }

    bool parseNumber(Value &v) {
        const char *start = s.c_str() + pos;
        char *end = nullptr;
        double d = strtod(start, &end);
        if (end == start) return fail("expected a value");
        pos += end - start;
        v.type = Value::Number;
        v.num = d;
        return true;
    }

    static void appendUtf8(std::string &out, unsigned cp) {
        if (cp < 0x80) out += char(cp);
        else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
        else { out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
    }

    bool parseHex4(unsigned &cp) {
        if (pos + 4 > s.size()) return fail("bad \\u escape");
        cp = 0;
        for (int i = 0; i < 4; ++i) {
            char h = s[pos++];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= h - '0';
            else if (h >= 'a' && h <= 'f') cp |= h - 'a' + 10;
            else if (h >= 'A' && h <= 'F') cp |= h - 'A' + 10;
            else return fail("bad \\u escape");
        }
        return true;
    }

    bool parseString(std::string &out) {
        ++pos; // opening quote
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return true;
            if (c != '\\') { out += c; continue; }
            if (pos >= s.size()) break;
            char e = s[pos++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    if (!parseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && s.compare(pos, 2, "\\u") == 0) {
                        pos += 2;
                        unsigned lo = 0;
                        if (!parseHex4(lo)) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }

    bool parseArray(Value &v, int depth) {
        v.type = Value::Array;
        ++pos;
        skipWs();
        if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
        while (true) {
            v.arr.emplace_back();
            if (!parseValue(v.arr.back(), depth + 1)) return false;
            skipWs();
            if (pos >= s.size()) return fail("unterminated array");
            if (s[pos] == ',') { ++pos; continue; }
            if (s[pos] == ']') { ++pos; return true; }
            return fail("expected , or ]");
        }
    }

    bool parseObject(Value &v, int depth) {
        v.type = Value::Object;
        ++pos;
        skipWs();
        if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
        while (true) {
            skipWs();
            if (pos >= s.size() || s[pos] != '"') return fail("expected object key");
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (pos >= s.size() || s[pos] != ':') return fail("expected :");
            ++pos;
            if (!parseValue(v.obj[key], depth + 1)) return false;
            skipWs();
            if (pos >= s.size()) return fail("unterminated object");
            if (s[pos] == ',') { ++pos; continue; }
            if (s[pos] == '}') { ++pos; return true; }
            return fail("expected , or }");
        }
    }
};

inline bool parse(const std::string &text, Value &out, std::string &error) {
    return Parser(text).parse(out, error);
}

} // namespace json
