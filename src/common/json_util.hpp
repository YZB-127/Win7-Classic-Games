#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <map>
#include <variant>
#include <optional>
#include <cstdint>
#include <cstdio>

namespace w7::json {

inline std::string escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (unsigned char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

inline void appendUtf8Codepoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

struct Value {
    using Object = std::map<std::string, Value>;
    using Array = std::vector<Value>;

    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data = nullptr;

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool isBool() const { return std::holds_alternative<bool>(data); }
    bool isNumber() const { return std::holds_alternative<double>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isArray() const { return std::holds_alternative<Array>(data); }
    bool isObject() const { return std::holds_alternative<Object>(data); }

    const std::string& asString() const {
        static const std::string empty;
        return isString() ? std::get<std::string>(data) : empty;
    }

    const Array& asArray() const {
        static const Array empty;
        return isArray() ? std::get<Array>(data) : empty;
    }

    const Object& asObject() const {
        static const Object empty;
        return isObject() ? std::get<Object>(data) : empty;
    }

    const Value* get(const std::string& key) const {
        if (!isObject()) return nullptr;
        const auto& obj = std::get<Object>(data);
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

class Parser {
public:
    explicit Parser(std::string_view src) : src_(src) {}

    std::optional<Value> parse() {
        skipWs();
        auto v = parseValue();
        if (!v) return std::nullopt;
        skipWs();
        return v;
    }

private:
    std::string_view src_;
    size_t pos_ = 0;

    void skipWs() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
            else break;
        }
    }

    bool consume(char c) {
        if (pos_ < src_.size() && src_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    std::optional<Value> parseValue() {
        skipWs();
        if (pos_ >= src_.size()) return std::nullopt;
        char c = src_[pos_];
        if (c == '{') return parseObject();
        if (c == '[') return parseArray();
        if (c == '\"') {
            auto s = parseString();
            if (!s) return std::nullopt;
            Value v;
            v.data = std::move(*s);
            return v;
        }
        if (c == 't' && src_.substr(pos_, 4) == "true") {
            pos_ += 4;
            Value v; v.data = true; return v;
        }
        if (c == 'f' && src_.substr(pos_, 5) == "false") {
            pos_ += 5;
            Value v; v.data = false; return v;
        }
        if (c == 'n' && src_.substr(pos_, 4) == "null") {
            pos_ += 4;
            Value v; v.data = nullptr; return v;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parseNumber();
        }
        return std::nullopt;
    }

    std::optional<Value> parseObject() {
        if (!consume('{')) return std::nullopt;
        Value::Object obj;
        skipWs();
        if (consume('}')) {
            Value v; v.data = std::move(obj); return v;
        }
        while (pos_ < src_.size()) {
            skipWs();
            auto key = parseString();
            if (!key) return std::nullopt;
            skipWs();
            if (!consume(':')) return std::nullopt;
            auto val = parseValue();
            if (!val) return std::nullopt;
            obj.emplace(std::move(*key), std::move(*val));
            skipWs();
            if (consume('}')) {
                Value v; v.data = std::move(obj); return v;
            }
            if (!consume(',')) return std::nullopt;
        }
        return std::nullopt;
    }

    std::optional<Value> parseArray() {
        if (!consume('[')) return std::nullopt;
        Value::Array arr;
        skipWs();
        if (consume(']')) {
            Value v; v.data = std::move(arr); return v;
        }
        while (pos_ < src_.size()) {
            auto val = parseValue();
            if (!val) return std::nullopt;
            arr.push_back(std::move(*val));
            skipWs();
            if (consume(']')) {
                Value v; v.data = std::move(arr); return v;
            }
            if (!consume(',')) return std::nullopt;
        }
        return std::nullopt;
    }

    std::optional<uint32_t> parseHex4() {
        if (pos_ + 4 > src_.size()) return std::nullopt;
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(10 + c - 'A');
            else return std::nullopt;
        }
        return val;
    }

    std::optional<std::string> parseString() {
        if (!consume('\"')) return std::nullopt;
        std::string out;
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '\"') return out;
            if (c == '\\') {
                if (pos_ >= src_.size()) return std::nullopt;
                char esc = src_[pos_++];
                switch (esc) {
                    case '\"': out.push_back('\"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        auto cp1 = parseHex4();
                        if (!cp1) return std::nullopt;
                        uint32_t cp = *cp1;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                                pos_ += 2;
                                auto cp2 = parseHex4();
                                if (!cp2) return std::nullopt;
                                if (*cp2 >= 0xDC00 && *cp2 <= 0xDFFF) {
                                    cp = 0x10000 + (((cp - 0xD800) << 10) | (*cp2 - 0xDC00));
                                }
                            }
                        }
                        appendUtf8Codepoint(out, cp);
                        break;
                    }
                    default:
                        out.push_back(esc);
                        break;
                }
            } else {
                out.push_back(c);
            }
        }
        return std::nullopt;
    }

    std::optional<Value> parseNumber() {
        size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        try {
            double d = std::stod(std::string(src_.substr(start, pos_ - start)));
            Value v; v.data = d; return v;
        } catch (...) {
            return std::nullopt;
        }
    }
};

inline std::optional<Value> parse(std::string_view src) {
    return Parser(src).parse();
}

} // namespace w7::json
