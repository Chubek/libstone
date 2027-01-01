#include <archcompute/compute.hpp>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>

namespace {
using namespace archcompute;

template<class T>
std::optional<T> parse_if_valid(T (*parse)(std::string_view), std::string_view input) {
    try {
        return parse(input);
    } catch (const std::invalid_argument&) {
        return std::nullopt;
    }
}

// ComputeIR has no public text formatter. Render a parsed DAG in topological
// order, retaining the original output order.
std::string format_program(const Program& program) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << "computeir 1";
    for (const auto& node : program.nodes) {
        if (node.op == AC_INPUT) {
            text << "\ninput " << node.name << ' ' << type_name(node.type) << ' ' << node.count;
        } else {
            text << "\nlet " << node.name << ' ' << op_name(node.op)
                 << ' ' << program.nodes.at(node.left).name;
            if (node.op != AC_SUM) {
                text << ' ' << program.nodes.at(node.right).name;
            }
        }
    }
    for (auto output : program.outputs) {
        text << "\noutput " << program.nodes.at(output).name;
    }
    return text.str();
}

bool same_node(const Node& first, const Node& second) {
    return std::tie(first.name, first.type, first.op, first.count, first.left, first.right)
        == std::tie(second.name, second.type, second.op, second.count, second.left, second.right);
}
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if (size > (1u << 20) + 1) return 0;
    const std::string_view input(reinterpret_cast<const char*>(data), size);
    // Only rejection of the original input is expected. Failures after a
    // successful parse, including rejection of formatted output, must surface.
    if (const auto program = parse_if_valid(parse_program, input)) {
        const auto roundtrip = parse_program(format_program(*program));
        if (roundtrip.outputs != program->outputs ||
            !std::equal(program->nodes.begin(), program->nodes.end(),
                        roundtrip.nodes.begin(), roundtrip.nodes.end(), same_node)) {
            throw std::runtime_error("program round-trip changed");
        }
    }
    if (const auto resource = parse_if_valid(parse_resource, input)) {
        const auto canonical = describe_resource(*resource);
        if (describe_resource(parse_resource(canonical)) != canonical) {
            throw std::runtime_error("resource round-trip changed");
        }
    }
    if (const auto device = parse_if_valid(parse_device_description, input)) {
        const auto canonical = describe_device(*device);
        if (describe_device(parse_device_description(canonical)) != canonical) {
            throw std::runtime_error("device round-trip changed");
        }
    }
    return 0;
}
