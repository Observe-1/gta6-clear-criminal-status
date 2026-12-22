#pragma once

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ccp::json {

struct Value;
using Object = std::map<std::string, Value>;
using Array = std::vector<Value>;

struct Value {
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
    Storage data = nullptr;

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_number() const { return std::holds_alternative<double>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_array() const { return std::holds_alternative<Array>(data); }
    bool is_object() const { return std::holds_alternative<Object>(data); }

    bool as_bool(bool def = false) const { return is_bool() ? std::get<bool>(data) : def; }
    double as_number(double def = 0.0) const { return is_number() ? std::get<double>(data) : def; }
    int as_int(int def = 0) const { return is_number() ? static_cast<int>(std::get<double>(data)) : def; }
    const std::string& as_string() const {
        static const std::string empty;
        return is_string() ? std::get<std::string>(data) : empty;
    }
    const Object& as_object() const {
        static const Object empty;
        return is_object() ? std::get<Object>(data) : empty;
    }

    const Value* get(const std::string& key) const {
        if (!is_object()) return nullptr;
        const auto& obj = std::get<Object>(data);
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

class Parser {
public:
    explicit Parser(std::string_view src) : src_(src) {}

    bool parse(Value& out, std::string& err) {
        skip_ws();
        if (!parse_value(out, err, 0)) return false;
        skip_ws();
        if (pos_ != src_.size()) {
            err = "trailing characters at offset " + std::to_string(pos_);
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 32;
    std::string_view src_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else if (c == '/' && pos_ + 1 < src_.size() && src_[pos_ + 1] == '/') {
                // Tolerate // line comments if a user annotates settings.json
                pos_ += 2;
                while (pos_ < src_.size() && src_[pos_] != '\n') ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(char ch) {
        if (pos_ < src_.size() && src_[pos_] == ch) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parse_hex4(uint32_t& val) {
        if (pos_ + 4 > src_.size()) return false;
        val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(10 + c - 'A');
            else return false;
        }
        return true;
    }

    bool parse_string(std::string& out, std::string& err) {
        if (!consume('"')) {
            err = "expected '\"'";
            return false;
        }
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    err = "unterminated escape";
                    return false;
                }
                char e = src_[pos_++];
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
                    uint32_t cp = 0;
                    if (!parse_hex4(cp)) {
                        err = "invalid \\u escape";
                        return false;
                    }
                    if (cp < 0x80) {
                        out.push_back(static_cast<char>(cp));
                    } else if (cp < 0x800) {
                        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    } else {
                        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    }
                    break;
                }
                default:
                    err = "unknown escape sequence";
                    return false;
                }
            } else {
                out.push_back(c);
            }
        }
        err = "unterminated string";
        return false;
    }

    bool parse_number(double& out, std::string& err) {
        size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) {
            err = "expected digit";
            return false;
        }
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        } else {
            err = "invalid number";
            return false;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                err = "invalid fractional part";
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                err = "invalid exponent";
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        std::string tmp(src_.substr(start, pos_ - start));
        char* endp = nullptr;
        out = std::strtod(tmp.c_str(), &endp);
        if (endp != tmp.c_str() + tmp.size()) {
            err = "number conversion failed";
            return false;
        }
        return true;
    }

    bool parse_value(Value& out, std::string& err, int depth) {
        if (depth > kMaxDepth) {
            err = "nesting depth exceeded";
            return false;
        }
        skip_ws();
        if (pos_ >= src_.size()) {
            err = "unexpected end of input";
            return false;
        }
        char c = src_[pos_];
        if (c == '{') {
            ++pos_;
            Object obj;
            skip_ws();
            if (consume('}')) {
                out.data = std::move(obj);
                return true;
            }
            while (true) {
                skip_ws();
                std::string k;
                if (!parse_string(k, err)) return false;
                skip_ws();
                if (!consume(':')) {
                    err = "expected ':' after key";
                    return false;
                }
                Value v;
                if (!parse_value(v, err, depth + 1)) return false;
                obj[std::move(k)] = std::move(v);
                skip_ws();
                if (consume('}')) break;
                if (!consume(',')) {
                    err = "expected ',' or '}' in object";
                    return false;
                }
            }
            out.data = std::move(obj);
            return true;
        }
        if (c == '[') {
            ++pos_;
            Array arr;
            skip_ws();
            if (consume(']')) {
                out.data = std::move(arr);
                return true;
            }
            while (true) {
                Value v;
                if (!parse_value(v, err, depth + 1)) return false;
                arr.push_back(std::move(v));
                skip_ws();
                if (consume(']')) break;
                if (!consume(',')) {
                    err = "expected ',' or ']' in array";
                    return false;
                }
            }
            out.data = std::move(arr);
            return true;
        }
        if (c == '"') {
            std::string s;
            if (!parse_string(s, err)) return false;
            out.data = std::move(s);
            return true;
        }
        if (src_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out.data = true;
            return true;
        }
        if (src_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out.data = false;
            return true;
        }
        if (src_.substr(pos_, 4) == "null") {
            pos_ += 4;
            out.data = nullptr;
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            double num = 0.0;
            if (!parse_number(num, err)) return false;
            out.data = num;
            return true;
        }
        err = "unexpected character at offset " + std::to_string(pos_);
        return false;
    }
};

inline bool parse(std::string_view src, Value& out, std::string& err) {
    // Strip UTF-8 BOM if present
    if (src.size() >= 3 &&
        static_cast<uint8_t>(src[0]) == 0xEF &&
        static_cast<uint8_t>(src[1]) == 0xBB &&
        static_cast<uint8_t>(src[2]) == 0xBF) {
        src.remove_prefix(3);
    }
    Parser p(src);
    return p.parse(out, err);
}

} // namespace ccp::json
