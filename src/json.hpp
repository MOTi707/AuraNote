#pragma once
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace json {

enum class Type { Null, Bool, Number, String, Array, Object };

struct Value {
    Type type = Type::Null;
    bool boolVal = false;
    double numVal = 0.0;
    std::string strVal;
    std::vector<Value> arrVal;
    std::map<std::string, Value> objVal;

    static Value makeNull() { return Value{}; }
    static Value makeBool(bool b) { Value v; v.type = Type::Bool; v.boolVal = b; return v; }
    static Value makeInt(int64_t n) { Value v; v.type = Type::Number; v.numVal = static_cast<double>(n); return v; }
    static Value makeDouble(double d) { Value v; v.type = Type::Number; v.numVal = d; return v; }
    static Value makeString(std::string s) { Value v; v.type = Type::String; v.strVal = std::move(s); return v; }
    static Value makeArray() { Value v; v.type = Type::Array; return v; }
    static Value makeObject() { Value v; v.type = Type::Object; return v; }

    bool isNull() const { return type == Type::Null; }
    bool asBool(bool def = false) const { return type == Type::Bool ? boolVal : def; }
    int64_t asInt(int64_t def = 0) const { return type == Type::Number ? static_cast<int64_t>(numVal) : def; }
    double asDouble(double def = 0.0) const { return type == Type::Number ? numVal : def; }
    std::string asString(const std::string& def = "") const { return type == Type::String ? strVal : def; }

    const Value* get(const std::string& k) const {
        if (type != Type::Object) return nullptr;
        auto it = objVal.find(k);
        return it == objVal.end() ? nullptr : &it->second;
    }
    bool getBool(const std::string& k, bool def = false) const {
        auto p = get(k); return p ? p->asBool(def) : def;
    }
    int64_t getInt(const std::string& k, int64_t def = 0) const {
        auto p = get(k); return p ? p->asInt(def) : def;
    }
    std::string getString(const std::string& k, const std::string& def = "") const {
        auto p = get(k); return p ? p->asString(def) : def;
    }
    void set(const std::string& k, Value val) {
        if (type != Type::Object) *this = makeObject();
        objVal[k] = std::move(val);
    }
    void push(Value val) {
        if (type != Type::Array) *this = makeArray();
        arrVal.push_back(std::move(val));
    }
};

namespace detail {

inline void appendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

struct Parser {
    const std::string& s;
    size_t pos = 0;

    void skipWs() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r'))
            ++pos;
    }
    char peek() {
        skipWs();
        return pos < s.size() ? s[pos] : '\0';
    }
    bool consume(char c) {
        skipWs();
        if (pos < s.size() && s[pos] == c) { ++pos; return true; }
        return false;
    }
    uint32_t parseHex4() {
        if (pos + 4 > s.size()) throw std::runtime_error("hex");
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s[pos++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= (c - '0');
            else if (c >= 'a' && c <= 'f') v |= (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= (c - 'A' + 10);
            else throw std::runtime_error("hex");
        }
        return v;
    }
    std::string parseString() {
        if (!consume('"')) throw std::runtime_error("str");
        std::string out;
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return out;
            if (c == '\\') {
                if (pos >= s.size()) throw std::runtime_error("esc");
                char e = s[pos++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = parseHex4();
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos + 2 <= s.size() && s[pos] == '\\' && s[pos + 1] == 'u') {
                            pos += 2;
                            uint32_t lo = parseHex4();
                            if (lo >= 0xDC00 && lo <= 0xDFFF)
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("unterminated str");
    }
    Value parseValue() {
        char c = peek();
        if (c == '"') return Value::makeString(parseString());
        if (c == '{') {
            consume('{');
            Value obj = Value::makeObject();
            if (consume('}')) return obj;
            while (true) {
                std::string k = parseString();
                if (!consume(':')) throw std::runtime_error(":");
                obj.objVal[std::move(k)] = parseValue();
                if (consume('}')) break;
                if (!consume(',')) throw std::runtime_error(",");
            }
            return obj;
        }
        if (c == '[') {
            consume('[');
            Value arr = Value::makeArray();
            if (consume(']')) return arr;
            while (true) {
                arr.arrVal.push_back(parseValue());
                if (consume(']')) break;
                if (!consume(',')) throw std::runtime_error(",");
            }
            return arr;
        }
        if (s.compare(pos, 4, "true") == 0) { pos += 4; return Value::makeBool(true); }
        if (s.compare(pos, 5, "false") == 0) { pos += 5; return Value::makeBool(false); }
        if (s.compare(pos, 4, "null") == 0) { pos += 4; return Value::makeNull(); }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            size_t start = pos;
            if (s[pos] == '-') ++pos;
            while (pos < s.size() && (std::isdigit(static_cast<unsigned char>(s[pos])) ||
                   s[pos] == '.' || s[pos] == 'e' || s[pos] == 'E' || s[pos] == '+' || s[pos] == '-')) {
                ++pos;
            }
            double d = std::strtod(s.substr(start, pos - start).c_str(), nullptr);
            return Value::makeDouble(d);
        }
        throw std::runtime_error("unexpected");
    }
};

inline void escapeStr(std::string& out, const std::string& str) {
    out.push_back('"');
    for (unsigned char c : str) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

inline void dumpRec(std::string& out, const Value& v, int indent) {
    auto pad = [&](int ind) { out.append(ind * 2, ' '); };
    switch (v.type) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += (v.boolVal ? "true" : "false"); break;
        case Type::Number: {
            char buf[64];
            if (static_cast<double>(static_cast<int64_t>(v.numVal)) == v.numVal)
                std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(v.numVal));
            else
                std::snprintf(buf, sizeof(buf), "%.15g", v.numVal);
            out += buf;
            break;
        }
        case Type::String: escapeStr(out, v.strVal); break;
        case Type::Array: {
            if (v.arrVal.empty()) { out += "[]"; break; }
            out += "[\n";
            for (size_t i = 0; i < v.arrVal.size(); ++i) {
                pad(indent + 1);
                dumpRec(out, v.arrVal[i], indent + 1);
                if (i + 1 < v.arrVal.size()) out.push_back(',');
                out.push_back('\n');
            }
            pad(indent);
            out.push_back(']');
            break;
        }
        case Type::Object: {
            if (v.objVal.empty()) { out += "{}"; break; }
            out += "{\n";
            size_t i = 0;
            for (const auto& kv : v.objVal) {
                pad(indent + 1);
                escapeStr(out, kv.first);
                out += ": ";
                dumpRec(out, kv.second, indent + 1);
                if (++i < v.objVal.size()) out.push_back(',');
                out.push_back('\n');
            }
            pad(indent);
            out.push_back('}');
            break;
        }
    }
}

} // namespace detail

inline bool parse(const std::string& text, Value& out) {
    try {
        size_t pos = 0;
        if (text.size() >= 3 &&
            static_cast<unsigned char>(text[0]) == 0xEF &&
            static_cast<unsigned char>(text[1]) == 0xBB &&
            static_cast<unsigned char>(text[2]) == 0xBF) {
            pos = 3;
        }
        detail::Parser p{text, pos};
        out = p.parseValue();
        return true;
    } catch (...) {
        return false;
    }
}

inline std::string dump(const Value& v) {
    std::string out;
    out.reserve(4096);
    detail::dumpRec(out, v, 0);
    out.push_back('\n');
    return out;
}

} // namespace json
