#pragma once

#include <json/json.h>

#include <memory>
#include <algorithm>
#include <initializer_list>
#include <stdexcept>
#include <string_view>

namespace dynamo::detail {

inline constexpr std::size_t max_vm_instructions = 4096;

inline bool vm_name(const Json::Value &value) {
    if (!value.isString())
        return false;
    const auto name = value.asString();
    return !name.empty() && name.find('\0') == std::string::npos;
}

inline Json::Value read_vm_program(std::string_view json, std::string_view protocol,
                                  std::initializer_list<std::string_view> optional_fields = {}) {
    if (json.empty() || json.find('\0') != std::string_view::npos)
        throw std::invalid_argument("VM program must be nonempty JSON without raw NUL");
    Json::CharReaderBuilder builder;
    Json::CharReaderBuilder::strictMode(&builder.settings_);
    builder["collectComments"] = false;
    builder["skipBom"] = false;
    const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
    Json::Value root;
    std::string errors;
    try {
        if (!reader->parse(json.data(), json.data() + json.size(), &root, &errors))
            throw std::invalid_argument("invalid VM program JSON: " + errors);
    } catch (const Json::Exception &error) {
        throw std::invalid_argument("invalid VM program JSON: " + std::string(error.what()));
    }
    if (!root.isObject() || root["protocol"] != std::string(protocol) ||
        !vm_name(root["ir"]) || !root["instructions"].isArray())
        throw std::invalid_argument("expected protocol, ir and instructions in a " +
                                    std::string(protocol) + " program");
    for (const auto &field : root.getMemberNames())
        if (field != "protocol" && field != "ir" && field != "instructions" &&
            std::find(optional_fields.begin(), optional_fields.end(), field) == optional_fields.end())
            throw std::invalid_argument("unexpected VM program field: " + field);
    if (root["instructions"].size() > max_vm_instructions)
        throw std::invalid_argument("VM program exceeds the limit of 4096 instructions");
    return root;
}

} // namespace dynamo::detail
