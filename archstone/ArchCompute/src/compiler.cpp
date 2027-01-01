#include <archcompute/compiler.hpp>
#ifdef ARCHCOMPUTE_AMALGAM8
#include <Amalgam8Base.hpp>
#include <algorithm>
#include <locale>
#include <sstream>
#endif
#include <stdexcept>

namespace archcompute {
#ifdef ARCHCOMPUTE_AMALGAM8
namespace {
constexpr std::size_t max_nodes = 256;
constexpr std::size_t max_workspace_words = 16u << 20;

std::string subscript(std::string_view buffer, std::string_view index = "lane") {
    return "(index " + std::string(buffer) + ' ' + std::string(index) + ')';
}

void begin_loop(std::ostream& out, std::size_t count) {
    out << "(block (let uint32_t lane 0)\n"
           "(while (< lane " << count << ") (block\n";
}

void end_loop(std::ostream& out) {
    out << "(set lane (+ lane 1)))))\n";
}

std::string_view binary_operator(Op op) {
    switch (op) {
    case AC_ADD: return "+";
    case AC_SUB: return "-";
    case AC_MUL: return "*";
    case AC_AND: return "&";
    case AC_OR: return "|";
    case AC_XOR: return "^";
    default: throw std::invalid_argument("operation outside the C99 compiler profile");
    }
}

void port_definitions(std::ostream& out, std::string_view direction,
                      const std::vector<C99PortV1>& ports) {
    out << "(def ARCHCOMPUTE_C99_V1_" << direction << "S " << ports.size() << ")\n";
    for (std::size_t i = 0; i < ports.size(); ++i)
        out << "(def ARCHCOMPUTE_C99_V1_" << direction << '_' << i
            << "_WORDS " << ports[i].words << ")\n";
}
} // namespace
#endif

bool c99_compiler_available() noexcept {
#ifdef ARCHCOMPUTE_AMALGAM8
    return true;
#else
    return false;
#endif
}

C99ModuleV1 compile_c99_v1(const Program& program) {
#ifdef ARCHCOMPUTE_AMALGAM8
    program.validate();
    if (program.nodes.size() > max_nodes)
        throw std::invalid_argument("C99 compiler node limit (256)");

    C99ModuleV1 result{};
    std::vector<std::string> buffers;
    buffers.reserve(program.nodes.size());
    for (const auto& node : program.nodes) {
        if (node.type != AC_U32)
            throw std::invalid_argument("C99 compiler supports only u32: " + node.name);
        if (node.op == AC_INPUT) {
            buffers.push_back(subscript("(ptr-field buffers inputs)", std::to_string(result.inputs.size())));
            result.inputs.push_back({node.name, node.count});
            continue;
        }
        if (node.count > max_workspace_words - result.workspace_words)
            throw std::invalid_argument("C99 compiler workspace limit (16777216 words)");
        buffers.push_back("(+ (ptr-field buffers workspace) " +
                          std::to_string(result.workspace_words) + ')');
        result.workspace_words += node.count;
    }
    for (auto id : program.outputs)
        result.outputs.push_back({program.nodes[id].name, program.nodes[id].count});

    // Build structured Amalgam8 forms using only validated indices, extents and
    // fixed syntax. ComputeIR names stay in the port metadata.
    std::ostringstream dsl;
    dsl.imbue(std::locale::classic());
    dsl << "(library archcompute_u32_c99_v1\n";
    port_definitions(dsl, "INPUT", result.inputs);
    port_definitions(dsl, "OUTPUT", result.outputs);
    dsl << "(def ARCHCOMPUTE_C99_V1_WORKSPACE_WORDS " << result.workspace_words << ")\n"
           "(record archcompute_u32_c99_buffers_v1"
           " (((ptr (const (ptr (const uint32_t)))) inputs)"
           " ((ptr (const (ptr uint32_t))) outputs)"
           " ((ptr uint32_t) workspace)))\n"
           "(fn void archcompute_u32_c99_run_v1"
           " (((ptr (const archcompute_u32_c99_buffers_v1)) buffers)) (block\n";
    for (std::size_t i = 0; i < program.nodes.size(); ++i) {
        const auto& node = program.nodes[i];
        if (node.op == AC_INPUT)
            continue;
        const auto left = subscript(buffers[node.left]);
        if (node.op == AC_SUM) {
            dsl << "(block (let uint64_t total 0)\n";
            begin_loop(dsl, program.nodes[node.left].count);
            dsl << "(set total (+ total " << left << "))\n";
            end_loop(dsl);
            dsl << "(set " << subscript(buffers[i], "0") << " total))\n";
            continue;
        }
        const auto right = subscript(buffers[node.right]);
        const auto destination = subscript(buffers[i]);
        begin_loop(dsl, node.count);
        dsl << "(let uint64_t lhs " << left << ")\n"
            << "(let uint64_t rhs " << right << ")\n";
        if (node.op == AC_MIN || node.op == AC_MAX) {
            dsl << "(if (" << (node.op == AC_MIN ? "<" : ">") << " lhs rhs)"
                << " (set " << destination << " lhs) (set " << destination << " rhs))\n";
        } else {
            dsl << "(set " << destination << " (" << binary_operator(node.op) << " lhs rhs))\n";
        }
        end_loop(dsl);
    }
    for (std::size_t i = 0; i < program.outputs.size(); ++i) {
        const auto id = program.outputs[i];
        begin_loop(dsl, program.nodes[id].count);
        const auto destination = subscript("(ptr-field buffers outputs)", std::to_string(i));
        dsl << "(set " << subscript(destination) << ' ' << subscript(buffers[id]) << ")\n";
        end_loop(dsl);
    }
    dsl << ")))\n";

    auto artifact = am8::compile_source(dsl.str(), "<ComputeIR C99 lowering>");
    const auto standard_header = [](const am8::Dependency& dep) {
        return dep.kind == am8::DependencyKind::system && dep.header == "stdint.h";
    };
    if (!artifact.opaque_fragments.empty() ||
        !std::ranges::all_of(artifact.dependencies, standard_header))
        throw std::logic_error("unexpected escape or dependency in the C99 lowering");
    result.header = std::move(artifact.source);
    return result;
#else
    (void)program;
    throw std::runtime_error("C99 compiler unavailable (build with ARCHCOMPUTE_WITH_AMALGAM8)");
#endif
}
} // namespace archcompute
