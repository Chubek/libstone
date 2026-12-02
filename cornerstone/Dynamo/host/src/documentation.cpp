#include <dynamo/documentation.hpp>

#include "model.hpp"

#include <map>

namespace dynamo {
namespace {

// Model values appear only in single-line code spans, not prose, HTML, link
// destinations, or table cells. Encode backticks so they cannot close a span;
// encode non-printing bytes (including arbitrary non-ASCII input) visibly.
void append_literal(std::string &out, std::string_view text) {
    constexpr char hex[] = "0123456789ABCDEF";
    for (unsigned char c : text) {
        if (c == '\\') {
            out += "\\\\";
        } else if (c < ' ' || c > '~' || c == '`') {
            out += "\\x";
            out += hex[c >> 4];
            out += hex[c & 0x0f];
        } else {
            out += static_cast<char>(c);
        }
    }
}

void append_code(std::string &out, std::string_view text) {
    out += '`';
    // CommonMark removes one space at each end of a padded code span (unless
    // it contains only spaces). Preserve significant leading/trailing spaces.
    const bool pad = (text.starts_with(' ') || text.ends_with(' ')) &&
                     text.find_first_not_of(' ') != std::string_view::npos;
    if (pad)
        out += ' ';
    append_literal(out, text);
    if (pad)
        out += ' ';
    out += '`';
}

void append_graph_type(std::string &out, std::string_view label,
                       const std::optional<std::string> &type) {
    out += "- ";
    out += label;
    out += ": ";
    if (type)
        append_code(out, *type);
    else
        out += "Not declared.";
    out += '\n';
}

void append_graph_list(std::string &out, std::string_view label,
                       const std::vector<std::string> &items) {
    out += "\n### ";
    out += label;
    out += "\n\n";
    if (items.empty())
        out += "None declared.\n";
    for (const auto &item : items) {
        out += "- ";
        append_code(out, item);
        out += '\n';
    }
}

void append_vm_state(std::string &out,
                     const std::vector<std::pair<std::string, std::string>> &state) {
    out += "\n### Declared state\n\n";
    if (state.empty())
        out += "None declared.\n";
    for (const auto &[name, type] : state) {
        out += "- ";
        append_code(out, name);
        out += ": ";
        append_code(out, type);
        out += '\n';
    }
}

std::string_view basename(std::string_view path) {
    // Interpret both separator styles independently of the host platform.
    const auto slash = path.find_last_of("/\\");
    if (slash != std::string_view::npos)
        return path.substr(slash + 1);
    return path;
}

} // namespace

std::string emit_markdown(const Model &model) {
    const auto &operand_types = model.ir_->operand_types;
    std::map<std::string_view, std::string_view> types;
    for (const auto &operand : operand_types)
        types.emplace(operand.name, operand.type);

    std::string out = "# IR: ";
    append_code(out, model.name());
    out += "\n\nKind: ";
    append_code(out, model.kind());
    out += "\n\nThis reference lists declarations only. It does not execute callbacks "
           "or run facet backends.\n";

    if (const auto *graph = model.graphical_profile()) {
        out += "\n## Graphical profile\n\n"
               "These are declarations, not enforcement. This reference does not "
               "validate graphs against the declared types, kinds, invariants, or effects.\n\n";
        append_graph_type(out, "Node type", graph->node_type);
        append_graph_type(out, "Edge type", graph->edge_type);
        append_graph_list(out, "Declared kinds", graph->kinds);
        append_graph_list(out, "Declared invariants", graph->invariants);
        append_graph_list(out, "Declared effects", graph->effects);
    }

    if (const auto *stack = model.stack_vm_profile()) {
        out += "\n## Stack VM profile\n\nValue type: ";
        append_code(out, stack->value_type);
        out += "\n\nDeclared verification: ";
        append_code(out, stack->verification);
        out += "\n\nNeither stack effects nor encodings are executed by this reference.\n";
        append_vm_state(out, stack->state);
        out += "\n### Instruction declarations\n\n";
        for (const auto &instruction : stack->instructions) {
            out += "- ";
            append_code(out, instruction.name);
            out += ": pop " + std::to_string(instruction.pop) + ", push " +
                   std::to_string(instruction.push) + "; encoding:";
            for (const auto &part : instruction.encoding) {
                out += ' ';
                if (const auto *byte = std::get_if<std::uint8_t>(&part)) {
                    constexpr char hex[] = "0123456789ABCDEF";
                    const char text[] = {'0', 'x', hex[*byte >> 4], hex[*byte & 15]};
                    append_code(out, std::string_view(text, sizeof text));
                } else {
                    append_code(out, std::get<std::string>(part));
                }
            }
            if (instruction.semantics) {
                out += "; semantics: ";
                append_code(out, *instruction.semantics);
            }
            out += '\n';
        }
    }

    if (const auto *tree = model.tree_profile()) {
        out += "\n## Tree profile\n\nExpression type: ";
        append_code(out, tree->expr_type);
        out += "\n\nWidth type: ";
        append_code(out, tree->width_type);
        out += "\n\n### Operator declarations\n\n";
        for (const auto &op : tree->operators) {
            out += "- ";
            append_code(out, op.name);
            out += ": arity " + std::to_string(op.arity) + "; type ";
            append_code(out, op.type);
            if (!op.traits.empty()) {
                out += "; traits:";
                for (const auto &trait : op.traits) {
                    out += ' ';
                    append_code(out, trait);
                }
            }
            out += '\n';
        }
        append_graph_list(out, "Declared invariants", tree->invariants);
    }

    if (const auto *reg = model.register_vm_profile()) {
        out += "\n## Register VM profile\n\nRegister type: ";
        append_code(out, reg->register_type);
        out += "\n\nDeclared register count: " + std::to_string(reg->register_count) + '\n';
        append_vm_state(out, reg->state);
        append_graph_list(out, "Declared operations", reg->operations);
        if (!reg->semantics.empty()) {
            out += "\n### Execution bindings\n\n";
            for (const auto &[name, semantics] : reg->semantics) {
                out += "- ";
                append_code(out, name);
                out += ": ";
                append_code(out, semantics);
                out += '\n';
            }
        }
        out += "\n### Lifting declarations\n\nRegister state: ";
        append_code(out, reg->register_state);
        out += "\n\nMemory state: ";
        append_code(out, reg->memory_state);
        out += "\n\nThese declarations do not run a lifter.\n";
        append_graph_list(out, "Normalisation", reg->normalise);
        append_graph_list(out, "Recovery", reg->recover);
    }

    out += "\n## Operations\n\n";

    if (model.operations().empty())
        out += "No operation signatures in the normalized model.\n";
    for (const auto &operation : model.operations()) {
        std::string signature = operation.name;
        signature += '(';
        bool first = true;
        for (const auto &operand : operation.operands) {
            if (!first)
                signature += ", ";
            first = false;
            signature += operand;
            if (const auto type = types.find(operand); type != types.end()) {
                signature += ": ";
                signature += type->second;
            }
        }
        signature += ')';
        if (operation.result) {
            signature += " -> ";
            signature += *operation.result;
        }
        out += "- ";
        append_code(out, signature);
        out += '\n';
    }

    out += "\n## Operand types\n\n";
    if (operand_types.empty())
        out += "No operand type declarations.\n";
    else
        out += "Signatures show a type where the operand name matches a declaration.\n\n";
    for (const auto &operand : operand_types) {
        out += "- ";
        append_code(out, operand.name);
        out += ": ";
        append_code(out, operand.type);
        if (operand.is_term)
            out += " (CCAMR term)";
        out += '\n';
    }

    out += "\n## Facets\n\n";
    if (model.facets().empty())
        out += "No facet declarations.\n";
    for (const auto &facet : model.facets()) {
        out += "- ";
        append_code(out, facet.kind);
        out += ": ";
        append_code(out, facet.name);
        if (const auto source = basename(facet.source_path); !source.empty()) {
            out += " (source: ";
            append_code(out, source);
            out += ')';
        }
        out += '\n';
    }
    return out;
}

} // namespace dynamo
