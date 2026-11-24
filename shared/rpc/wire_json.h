#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace wire_json {

inline std::string EscapeJsonString(std::string_view input) {
    std::string result;
    result.reserve(input.size());
    for (const char character : input) {
        switch (character) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        case '\b': result += "\\b"; break;
        case '\f': result += "\\f"; break;
        default: result += character; break;
        }
    }
    return result;
}

namespace detail {

inline void SkipSpace(std::string_view& json) {
    while (!json.empty() &&
        std::isspace(static_cast<unsigned char>(json.front()))) {
        json.remove_prefix(1);
    }
}

inline bool Consume(std::string_view& json, char expected) {
    SkipSpace(json);
    if (json.empty() || json.front() != expected) {
        return false;
    }
    json.remove_prefix(1);
    return true;
}

inline bool ReadString(std::string_view& json, std::string& value) {
    if (!Consume(json, '"')) {
        return false;
    }
    value.clear();
    while (!json.empty()) {
        const char character = json.front();
        json.remove_prefix(1);
        if (character == '"') {
            return true;
        }
        if (character != '\\') {
            value += character;
            continue;
        }
        if (json.empty()) {
            return false;
        }
        const char escaped = json.front();
        json.remove_prefix(1);
        switch (escaped) {
        case 'n': value += '\n'; break;
        case 'r': value += '\r'; break;
        case 't': value += '\t'; break;
        case 'b': value += '\b'; break;
        case 'f': value += '\f'; break;
        default: value += escaped; break;
        }
    }
    return false;
}

}  // namespace detail

// The RPC wire format is a flat object whose values are JSON strings.
inline bool ExtractJsonStringField(
    std::string_view json,
    std::string_view field,
    std::string& value) {
    if (!detail::Consume(json, '{')) {
        return false;
    }

    std::string key;
    std::string current;
    do {
        if (!detail::ReadString(json, key) ||
            !detail::Consume(json, ':') ||
            !detail::ReadString(json, current)) {
            return false;
        }
        if (key == field) {
            value.swap(current);
            return true;
        }
    } while (detail::Consume(json, ','));
    return false;
}

}  // namespace wire_json
