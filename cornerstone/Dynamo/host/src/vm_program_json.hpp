#pragma once

#include "json_integer.hpp"

#include <json/json.h>

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>

namespace dynamo::detail {

inline constexpr std::size_t max_vm_instructions = input_limit::nodes;

inline bool vm_name(const Json::Value &value) {
    if (!value.isString())
        return false;
    const auto name = value.asString();
    return !name.empty() && name.find('\0') == std::string::npos &&
           name.size() <= input_limit::name_bytes;
}

// Parse and shape-check a VM program document. Byte size, container depth,
// duplicate keys, trailing input and a non-object root are refused by
// json_document before any field is read; the protocol, the closed field set
// and the instruction count are refused here.
inline Json::Value read_vm_program(std::string_view json, std::string_view protocol,
                                  std::initializer_list<std::string_view> optional_fields = {}) {
    const auto root = json_document(json, "VM program");
    for (const auto &field : root.getMemberNames())
        if (field != "protocol" && field != "ir" && field != "instructions" &&
            std::find(optional_fields.begin(), optional_fields.end(), field) == optional_fields.end())
            reject_input(input_code::unknown_field, "unexpected VM program field: " + field);
    for (const std::string_view required : {"protocol", "ir", "instructions"})
        if (!root.isMember(required.data(), required.data() + required.size()))
            reject_input(input_code::missing_field,
                         "expected protocol, ir and instructions in a " + std::string(protocol) +
                             " program; missing " + std::string(required));
    if (!root["protocol"].isString() || root["protocol"] != std::string(protocol))
        reject_input(input_code::invalid_protocol,
                     "expected protocol " + std::string(protocol) + " in a VM program");
    if (!vm_name(root["ir"]))
        reject_input(input_code::invalid_name,
                     "expected a nonempty ir name of at most " +
                         describe_limit(input_limit::name_bytes) + " bytes without NUL");
    if (!root["instructions"].isArray())
        reject_input(input_code::invalid_root,
                     "expected protocol, ir and instructions in a " + std::string(protocol) +
                         " program");
    if (root["instructions"].size() > max_vm_instructions)
        reject_input(input_code::too_large,
                     "VM program exceeds the limit of 4096 instructions");
    return root;
}

} // namespace dynamo::detail
