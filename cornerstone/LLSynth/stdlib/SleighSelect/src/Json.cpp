#include "Json.hpp"

#include <cstdio>
#include <cstdlib>

namespace sleighsel {
namespace {

std::string escape(const std::string &text) {
    std::string out;
    out.reserve(text.size() + 2);
    for (char character : text) {
        const unsigned char code = static_cast<unsigned char>(character);
        switch (character) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        default:
            if (code < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof(buffer), "\\u%04x",
                              static_cast<unsigned>(code));
                out += buffer;
            } else {
                out += character;
            }
            break;
        }
    }
    return out;
}

void indent(std::string &out, int depth) {
    out.append(static_cast<std::size_t>(depth) * 2, ' ');
}

void write(const JsonValue &value, bool pretty, int depth, std::string &out) {
    switch (value.type) {
    case JsonValue::Type::Null:
        out += "null";
        return;
    case JsonValue::Type::Bool:
        out += value.boolean ? "true" : "false";
        return;
    case JsonValue::Type::Int:
        out += std::to_string(value.number);
        return;
    case JsonValue::Type::String:
        out += '"';
        out += escape(value.string);
        out += '"';
        return;
    case JsonValue::Type::Array: {
        if (value.array.empty()) {
            out += "[]";
            return;
        }
        out += '[';
        bool first = true;
        for (const JsonValue &item : value.array) {
            if (!first) {
                out += ',';
            }
            first = false;
            if (pretty) {
                out += '\n';
                indent(out, depth + 1);
            }
            write(item, pretty, depth + 1, out);
        }
        if (pretty) {
            out += '\n';
            indent(out, depth);
        }
        out += ']';
        return;
    }
    case JsonValue::Type::Object: {
        if (value.object.empty()) {
            out += "{}";
            return;
        }
        out += '{';
        bool first = true;
        for (const auto &entry : value.object) {
            if (!first) {
                out += ',';
            }
            first = false;
            if (pretty) {
                out += '\n';
                indent(out, depth + 1);
            }
            out += '"';
            out += escape(entry.first);
            out += "\":";
            if (pretty) {
                out += ' ';
            }
            write(entry.second, pretty, depth + 1, out);
        }
        if (pretty) {
            out += '\n';
            indent(out, depth);
        }
        out += '}';
        return;
    }
    }
}

} // namespace

JsonValue JsonValue::null() { return JsonValue(); }

JsonValue JsonValue::booleanValue(bool value) {
    JsonValue result;
    result.type = Type::Bool;
    result.boolean = value;
    return result;
}

JsonValue JsonValue::numberValue(long long value) {
    JsonValue result;
    result.type = Type::Int;
    result.number = value;
    return result;
}

JsonValue JsonValue::stringValue(std::string value) {
    JsonValue result;
    result.type = Type::String;
    result.string = std::move(value);
    return result;
}

JsonValue JsonValue::arrayValue() {
    JsonValue result;
    result.type = Type::Array;
    return result;
}

JsonValue JsonValue::objectValue() {
    JsonValue result;
    result.type = Type::Object;
    return result;
}

void JsonValue::add(std::string key, JsonValue value) {
    for (auto &entry : object) {
        if (entry.first == key) {
            entry.second = std::move(value);
            return;
        }
    }
    object.emplace_back(std::move(key), std::move(value));
}

void JsonValue::push(JsonValue value) {
    array.push_back(std::move(value));
}


std::string writeJson(const JsonValue &value, bool pretty) {
    std::string out;
    write(value, pretty, 0, out);
    if (pretty) {
        out += '\n';
    }
    return out;
}

} // namespace sleighsel
