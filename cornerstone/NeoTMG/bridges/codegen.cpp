#include <LibDSL.hpp>
#ifdef NEOTMG_FIRESTONE_NATIVE
#include <libir/SimpleSSAGraph.hpp>
#include <libregalloc/ParallelCopyResolution.hpp>
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

constexpr std::size_t max_input = 256 * 1024;
constexpr std::size_t max_operations = 4096;

const std::vector<dsl::isa::SelectionRule> arithmetic_rules{
    {"(add ?a ?b)", "add", {"?a", "?b"}, 1},
    {"(sub ?a ?b)", "sub", {"?a", "?b"}, 1},
    {"(mul ?a ?b)", "mul", {"?a", "?b"}, 1},
    {"(sdiv ?a ?b)", "sdiv", {"?a", "?b"}, 1},
};

dsl::isa::Catalog amd64_catalog() {
    // LibDSL's full AMD64 catalog has no signed integer division tile.
    // This subset also keeps the bridge independent of runtime catalog paths.
    constexpr char source[] = R"isa(
arch amd64 {
}
op add {
    class = arithmetic;
    qbe_match = Kl;
    operands = rs1: reg(GPR), rs2: reg(GPR), rd: reg(GPR);
    two_address = commutative;
    syntax = "add{suffix} {rs2}, {rd}";
}
op sub {
    class = arithmetic;
    qbe_match = Kl;
    operands = rs1: reg(GPR), rs2: reg(GPR), rd: reg(GPR);
    two_address = ordered;
    syntax = "sub{suffix} {rs2}, {rd}";
}
op mul {
    class = arithmetic;
    qbe_match = Kl;
    operands = rs1: reg(GPR), rs2: reg(GPR), rd: reg(GPR);
    two_address = commutative;
    syntax = "imul{suffix} {rs2}, {rd}";
}
op sdiv {
    class = arithmetic;
    qbe_match = Kl;
    operands = rs1: reg(GPR), rs2: reg(GPR), rd: reg(GPR);
    two_address = ordered;
    syntax = "cqto\n  idiv{suffix} {rs2}";
}
)isa";
    dsl::isa::Catalog catalog;
    dsl::isa::Operation operation;
    std::istringstream lines(source);
    std::string line, section, bank;
    while (std::getline(lines, line))
        dsl::isa::parseLine(catalog, section, bank, operation, line);
    return catalog;
}

// Native SSA is eagerly evaluated: every operation in a dynamically visited
// block executes in source order. A block parameter acts as a phi, and edge
// arguments are copied in parallel. In particular a dead sdiv still traps.
constexpr std::size_t max_blocks = 256;
constexpr std::size_t max_parameters = 128;

struct Operation {
    std::string id, opcode;
    std::int64_t constant{};
    std::vector<std::string> operands;
    std::size_t line{};
};

struct Edge {
    std::string target;
    std::vector<std::string> arguments;
};

struct Terminator {
    std::string opcode, operand;
    std::vector<Edge> edges;
    std::size_t line{};
};

struct Block {
    std::string label;
    std::vector<std::string> parameters;
    std::vector<Operation> operations;
    Terminator terminator;
};

struct Value {
    std::size_t slot{}, block{}, position{};
    bool parameter{};
};

struct Program {
    std::vector<std::string> parameters;
    std::vector<Block> blocks;
    std::unordered_map<std::string, std::size_t> labels;
    std::unordered_map<std::string, Value> values;
    std::size_t outgoing_slots{};
};

template <typename Integer>
Integer decimal(std::string_view text, const char* error) {
    Integer result{};
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
        throw std::runtime_error(error);
    return result;
}

void check_value_id(std::string_view text) {
    if (text.size() < 2 || text.front() != '%' ||
        text.find_first_not_of("0123456789", 1) != std::string_view::npos)
        throw std::runtime_error("expected SSA ID %<unsigned decimal>");
}

void check_label(std::string_view text) {
    constexpr std::string_view head = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_";
    constexpr std::string_view tail = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789.-";
    if (text.empty() || head.find(text.front()) == std::string_view::npos ||
        text.find_first_not_of(tail, 1) != std::string_view::npos)
        throw std::runtime_error("invalid block label");
}

std::size_t arity(std::string_view op) {
    if (op == "const") return 0;
    if (op == "copy" || op == "neg" || op == "not") return 1;
    constexpr std::array binary{"add", "sub", "mul", "sdiv", "udiv", "srem", "urem",
        "and", "or", "xor", "shl", "lshr", "ashr", "eq", "ne", "slt", "sle",
        "sgt", "sge", "ult", "ule", "ugt", "uge"};
    for (const auto* name : binary) if (op == name) return 2;
    throw std::runtime_error("unknown operation " + std::string(op));
}

[[noreturn]] void error_at(std::size_t line, const std::string& msg) {
    throw std::runtime_error("line " + std::to_string(line) + ": " + msg);
}

Program parse(std::istream& input) {
    Program program;
    const auto add_value = [&](const std::string& name, std::size_t block,
                               std::size_t position, bool parameter) {
        check_value_id(name);
        if (program.values.size() == max_operations)
            throw std::runtime_error("SSA value limit exceeded");
        if (!program.values.emplace(name, Value{
                program.values.size(), block, position, parameter}).second)
            throw std::runtime_error("duplicate definition " + name);
    };
    auto add_block = [&](const std::string& label, std::vector<std::string> parameters) {
        check_label(label);
        if (program.blocks.size() == max_blocks)
            throw std::runtime_error("block limit exceeded");
        if (parameters.size() > max_parameters)
            throw std::runtime_error("block parameter limit exceeded");
        if (program.blocks.empty() && !parameters.empty())
            throw std::runtime_error("entry block cannot have block parameters");
        if (!program.labels.emplace(label, program.blocks.size()).second)
            throw std::runtime_error("duplicate block " + label);
        for (const auto& parameter : parameters)
            add_value(parameter, program.blocks.size(), 0, false);
        program.outgoing_slots = std::max(program.outgoing_slots, parameters.size());
        program.blocks.push_back(Block{label, std::move(parameters), {}, {}});
    };

    std::string line;
    std::size_t line_number = 0;
    bool explicit_blocks = false;
    while (std::getline(input, line)) {
        ++line_number;
        try {
            std::istringstream stream(line);
            std::vector<std::string> tokens;
            std::string token;
            while (stream >> token) tokens.push_back(std::move(token));
            if (tokens.empty()) continue;
            const auto& head = tokens.front();
            if (head == "param") {
                if (!program.blocks.empty() || tokens.size() != 2)
                    throw std::runtime_error("function parameters must precede blocks");
                if (program.parameters.size() == max_parameters)
                    throw std::runtime_error("function parameter limit exceeded");
                add_value(tokens[1], 0, 0, true);
                program.parameters.push_back(tokens[1]);
                continue;
            }
            if (head == "block") {
                if (tokens.size() < 2)
                    throw std::runtime_error("expected block label");
                if (!program.blocks.empty() &&
                    (!explicit_blocks || program.blocks.back().terminator.opcode.empty()))
                    throw std::runtime_error("missing block terminator or mixed block forms");
                explicit_blocks = true;
                add_block(tokens[1], {tokens.begin() + 2, tokens.end()});
                continue;
            }
            if (program.blocks.empty()) add_block("entry", {});
            auto& block = program.blocks.back();
            if (!block.terminator.opcode.empty())
                throw std::runtime_error("unexpected input after block terminator");
            if (head == "return" || head == "br" || head == "condbr") {
                Terminator term{head, {}, {}, line_number};
                if (head == "return") {
                    if (tokens.size() != 2) throw std::runtime_error("expected return %id");
                    term.operand = tokens[1];
                } else if (head == "br") {
                    if (tokens.size() < 2) throw std::runtime_error("expected br label");
                    term.edges.push_back(Edge{tokens[1], {tokens.begin() + 2, tokens.end()}});
                } else {
                    if (tokens.size() < 5) throw std::runtime_error("expected condbr %id true | false");
                    const auto split = std::find(tokens.begin() + 3, tokens.end(), "|");
                    if (split == tokens.end() || split + 1 == tokens.end())
                        throw std::runtime_error("conditional branch requires two targets");
                    term.operand = tokens[1];
                    term.edges.push_back(Edge{tokens[2], {tokens.begin() + 3, split}});
                    term.edges.push_back(Edge{*(split + 1), {split + 2, tokens.end()}});
                }
                block.terminator = std::move(term);
                continue;
            }
            if (tokens.size() < 4 || tokens[1] != "=")
                throw std::runtime_error("expected %id = operation operands");
            Operation instruction{head, tokens[2], 0, {}, line_number};
            const auto n = arity(instruction.opcode);
            if (instruction.opcode == "const") {
                if (tokens.size() != 4) throw std::runtime_error("expected one constant");
                instruction.constant = decimal<std::int64_t>(tokens[3], "invalid signed 64-bit constant");
            } else {
                if (tokens.size() != 3 + n)
                    throw std::runtime_error("incorrect operand count");
                if (n == 2) {
                    if (tokens[3].back() != ',')
                        throw std::runtime_error("expected comma between SSA operands");
                    tokens[3].pop_back();
                }
                instruction.operands.assign(tokens.begin() + 3, tokens.end());
            }
            add_value(head, program.blocks.size() - 1, block.operations.size() + 1, false);
            block.operations.push_back(std::move(instruction));
        } catch (const std::runtime_error& error) {
            error_at(line_number, error.what());
        }
    }
    if (program.blocks.empty() || program.blocks.back().terminator.opcode.empty())
        throw std::runtime_error("missing return or block terminator");
    return program;
}

void verify(const Program& program) {
    const auto n = program.blocks.size();
    std::vector<std::vector<std::size_t>> preds(n), successors(n);
    for (std::size_t b = 0; b < n; ++b) {
        const auto& term = program.blocks[b].terminator;
        for (const auto& edge : term.edges) {
            const auto label = program.labels.find(edge.target);
            if (label == program.labels.end()) error_at(term.line, "undefined block " + edge.target);
            const auto to = label->second;
            if (edge.arguments.size() != program.blocks[to].parameters.size())
                error_at(term.line, "edge argument count mismatch for " + edge.target);
            preds[to].push_back(b);
            successors[b].push_back(to);
        }
    }
    // Disallow unreachable blocks; dominance computation therefore has a
    // well-defined entry and never treats dead code as globally dominating.
    std::vector<bool> reached(n, false);
    std::vector<std::size_t> pending{0};
    reached[0] = true;
    while (!pending.empty()) {
        const auto b = pending.back();
        pending.pop_back();
        for (const auto to : successors[b]) {
            if (reached[to]) continue;
            reached[to] = true;
            pending.push_back(to);
        }
    }
    for (std::size_t b = 0; b < n; ++b)
        if (!reached[b]) throw std::runtime_error("unreachable block " + program.blocks[b].label);

    std::vector<std::vector<bool>> dom(n, std::vector<bool>(n, true));
    std::fill(dom[0].begin(), dom[0].end(), false);
    dom[0][0] = true;
    bool changed;
    do {
        changed = false;
        for (std::size_t b = 1; b < n; ++b) {
            std::vector<bool> next(n, true);
            for (const auto p : preds[b])
                for (std::size_t i = 0; i < n; ++i) next[i] = next[i] && dom[p][i];
            next[b] = true;
            if (next != dom[b]) {
                dom[b] = std::move(next);
                changed = true;
            }
        }
    } while (changed);

    const auto reference = [&](const std::string& name, std::size_t block,
                               std::size_t position, std::size_t line) {
        check_value_id(name);
        const auto found = program.values.find(name);
        if (found == program.values.end()) error_at(line, "undefined value " + name);
        const auto& v = found->second;
        if (v.parameter) return;
        if ((block == v.block && v.position >= position) ||
            (block != v.block && !dom[block][v.block]))
            error_at(line, "value " + name + " does not dominate use");
    };

    for (std::size_t b = 0; b < n; ++b) {
        const auto& block = program.blocks[b];
        for (std::size_t i = 0; i < block.operations.size(); ++i)
            for (const auto& value : block.operations[i].operands)
                reference(value, b, i + 1, block.operations[i].line);
        const auto& term = block.terminator;
        const auto end = block.operations.size() + 1;
        if (term.opcode != "br") reference(term.operand, b, end, term.line);
        for (const auto& edge : term.edges)
            for (const auto& value : edge.arguments)
                reference(value, b, end, term.line);
    }
}

#ifdef NEOTMG_FIRESTONE_NATIVE
// Construct a genuine Firestone typed SSA function for an independent
// verifier. Keep native opcodes as annotations: Firestone's generic
// Div/Mod/Shr/Lt etc. do not themselves distinguish signedness and trap
// semantics. This is structural/type verification only, never a rewrite.
void verify_firestone(const Program& program) {
    namespace ir = firestone::ir;
    ir::SimpleSSAGraph graph;
    auto& cfg = graph.cfg();
    const auto i64 = ir::Type::integer(64);
    const auto i1 = ir::Type::boolean();
    const auto n = program.blocks.size();
    std::vector<ir::BlockId> blocks;
    for (const auto& block : program.blocks) blocks.push_back(cfg.create_block(block.label));
    std::vector<std::vector<ir::BlockId>> edges(n);
    struct Incoming {
        ir::BlockId predecessor;
        const Edge* edge;
    };
    std::vector<std::vector<Incoming>> incoming(n);
    // Edge splitting gives each branch arm an unambiguous phi predecessor,
    // even when a conditional uses the same target with different arguments.
    for (std::size_t b = 0; b < n; ++b) {
        for (const auto& edge : program.blocks[b].terminator.edges) {
            const auto to = program.labels.at(edge.target);
            const auto split = cfg.create_block("$edge" + std::to_string(b) + "_" +
                                                std::to_string(edges[b].size()));
            edges[b].push_back(split);
            incoming[to].push_back(Incoming{split, &edge});
            cfg.jump(split, blocks[to]);
        }
    }

    std::vector<bool> parameter(program.values.size(), false);
    for (const auto& arg : program.parameters) parameter[program.values.at(arg).slot] = true;
    std::vector<ir::ValueId> values;
    for (bool p : parameter) values.push_back(p ? graph.parameter(i64) : graph.reserve_value(i64));
    const auto id = [&](const std::string& value) { return values.at(program.values.at(value).slot); };
    const auto ref = [&](const std::string& value) { return ir::Operand::ref(id(value)); };
    const auto constant = [&](std::int64_t value) { return ir::Operand::constant(value, i64); };
    using O = ir::Opcode;
    const std::unordered_map<std::string, O> opcodes{
        {"const",O::Constant},{"copy",O::Copy},{"neg",O::Neg},{"not",O::Not},
        {"add",O::Add},{"sub",O::Sub},{"mul",O::Mul},{"sdiv",O::Div},{"udiv",O::Div},
        {"srem",O::Mod},{"urem",O::Mod},{"and",O::And},{"or",O::Or},{"xor",O::Xor},
        {"shl",O::Shl},{"lshr",O::Shr},{"ashr",O::Shr},{"eq",O::Eq},{"ne",O::Ne},
        {"slt",O::Lt},{"sle",O::Le},{"sgt",O::Gt},{"sge",O::Ge},
        {"ult",O::Lt},{"ule",O::Le},{"ugt",O::Gt},{"uge",O::Ge}
    };
    for (std::size_t b = 0; b < n; ++b) {
        const auto& block = program.blocks[b];
        for (std::size_t p = 0; p < block.parameters.size(); ++p) {
            std::vector<ir::PhiInput> phi;
            for (const auto& from : incoming[b])
                phi.push_back({from.predecessor, ref(from.edge->arguments[p])});
            graph.phi_reserved(blocks[b], id(block.parameters[p]), std::move(phi));
        }
        for (const auto& operation : block.operations) {
            const auto opcode = opcodes.at(operation.opcode);
            std::vector<ir::Operand> operands;
            if (opcode == O::Constant) operands.push_back(constant(operation.constant));
            else for (const auto& value : operation.operands) operands.push_back(ref(value));
            if (ir::is_comparison(opcode)) {
                // Firestone comparison yields i1; represent NeoTMG's
                // numeric 0/1 result explicitly as select i1, i64 1, i64 0.
                const auto flag = graph.define(blocks[b], opcode, i1, std::move(operands),
                                               operation.opcode);
                graph.define_reserved(blocks[b], id(operation.id), O::Select,
                    {ir::Operand::ref(flag), constant(1), constant(0)}, "zero-or-one");
            } else graph.define_reserved(blocks[b], id(operation.id), opcode,
                                         std::move(operands), operation.opcode);
        }
        const auto& term = block.terminator;
        if (term.opcode == "return") cfg.return_value(blocks[b], ref(term.operand));
        else if (term.opcode == "br") cfg.jump(blocks[b], edges[b][0]);
        else {
            const auto flag = graph.define(blocks[b], O::Ne, i1, {ref(term.operand), constant(0)},
                                           "nonzero");
            cfg.branch(blocks[b], ir::Operand::ref(flag), edges[b][0], edges[b][1]);
        }
    }
    const auto diagnostics = graph.verify();
    if (!diagnostics.empty()) {
        const auto& d = diagnostics.front();
        throw std::runtime_error("Firestone typed SSA verification " + d.code + ": " + d.message);
    }
}
#endif

void emit_tile(std::ostream& out, const dsl::isa::Operation& operation) {
    // All LibDSL tiles use RAX for operand 1 and RCX for operand 2.
    out << "  ";
    for (const auto& part : operation.parts) {
        out << part.literal;
        if (part.role == "suffix") out << 'q';
        else if (part.role == "rs2") out << "%rcx";
        else if (part.role == "rd") out << "%rax";
    }
    out << '\n';
}

std::unordered_map<std::string, std::size_t> select_arithmetic(const dsl::isa::Catalog& catalog) {
    // Select each tile independently; a whole-function e-graph could remove
    // unused trapping instructions or merge operations across CFG edges.
    // The effect-aware emission loop keeps the selected tiles in SSA order.
    std::unordered_map<std::string, std::size_t> selected;
    for (const auto* name : {"add", "sub", "mul", "sdiv"}) {
        dsl::EGraph graph;
        const auto a = graph.add("operand_a");
        const auto b = graph.add("operand_b");
        const auto root = graph.add("(" + std::string(name) + " operand_a operand_b)");
        const auto plan = dsl::isa::selectInstructions(
            catalog, graph, root, "l", {a,b}, arithmetic_rules);
        if (plan.instructions.size() != 1 || catalog.operations.at(plan.instructions[0].operation).name != name)
            throw std::runtime_error("LibDSL did not select expected arithmetic tile");
        selected.emplace(name, plan.instructions[0].operation);
    }
    return selected;
}

std::string generate(const Program& program) {
    verify(program);
#ifdef NEOTMG_FIRESTONE_NATIVE
    verify_firestone(program);
#endif
    const auto catalog = amd64_catalog();
    const auto selection = select_arithmetic(catalog);
    const auto slot_index = [](std::size_t i) { return "-" + std::to_string(8 * (i + 1)) + "(%rbp)"; };
    const auto slot = [&](const std::string& value) { return slot_index(program.values.at(value).slot); };
#ifdef NEOTMG_FIRESTONE_NATIVE
    // Resolver uses at most one dedicated nonaliasing scratch stack cell.
    const std::size_t scratch_cells = program.outgoing_slots ? 1 : 0;
#else
    const auto scratch_cells = program.outgoing_slots;
#endif
    const auto frame_size = ((8 * (program.values.size() + scratch_cells) + 15) / 16) * 16;
    constexpr std::array regs{"%rdi", "%rsi", "%rdx", "%rcx", "%r8", "%r9"};
    const auto block_label = [&](const std::string& target) {
        return ".Lneo_b" + std::to_string(program.labels.at(target));
    };
    const std::unordered_map<std::string, std::string> comparisons{
        {"eq","e"}, {"ne","ne"}, {"slt","l"}, {"sle","le"}, {"sgt","g"}, {"sge","ge"},
        {"ult","b"}, {"ule","be"}, {"ugt","a"}, {"uge","ae"}
    };
    const std::unordered_map<std::string, std::string> bitwise{{"and","andq"}, {"or","orq"}, {"xor","xorq"}};
    const std::unordered_map<std::string, std::string> shifts{{"shl","shlq"}, {"lshr","shrq"}, {"ashr","sarq"}};

    std::ostringstream out;
#ifdef NEOTMG_FIRESTONE_NATIVE
    out << "# NeoTMG Firestone typed SSA verified; parallel-copy resolver enabled\n";
#endif
    out << ".text\n"
        << ".globl neotmg_entry\n"
        << ".type neotmg_entry, @function\n"
        << "neotmg_entry:\n"
        << "  pushq %rbp\n"
        << "  movq %rsp, %rbp\n"
        << "  subq $" << frame_size << ", %rsp\n";
    for (std::size_t i = 0; i < program.parameters.size(); ++i) {
        if (i < regs.size())
            out << "  movq " << regs[i] << ", " << slot(program.parameters[i]) << '\n';
        else
            out << "  movq " << 16 + 8 * (i - regs.size()) << "(%rbp), %rax\n"
                << "  movq %rax, " << slot(program.parameters[i]) << '\n';
    }

    const auto emit_edge = [&](const Edge& edge) {
        const auto& parameters = program.blocks[program.labels.at(edge.target)].parameters;
#ifdef NEOTMG_FIRESTONE_NATIVE
        namespace ra = firestone::regalloc;
        std::vector<ra::Copy> copies;
        for (std::size_t i = 0; i < edge.arguments.size(); ++i)
            copies.push_back({ra::Location::stack(program.values.at(edge.arguments[i]).slot),
                              ra::Location::stack(program.values.at(parameters[i]).slot)});
        for (const auto& move : ra::ParallelCopyResolution{}.resolve(
                 std::move(copies), ra::Location::stack(program.values.size())))
            out << "  movq " << slot_index(move.from.index) << ", %rax\n"
                << "  movq %rax, " << slot_index(move.to.index) << '\n';
#else
        for (std::size_t i = 0; i < edge.arguments.size(); ++i)
            out << "  movq " << slot(edge.arguments[i]) << ", %rax\n"
                << "  movq %rax, " << slot_index(program.values.size() + i) << '\n';
        for (std::size_t i = 0; i < parameters.size(); ++i)
            out << "  movq " << slot_index(program.values.size() + i) << ", %rax\n"
                << "  movq %rax, " << slot(parameters[i]) << '\n';
#endif
        out << "  jmp " << block_label(edge.target) << '\n';
    };
    for (std::size_t b = 0; b < program.blocks.size(); ++b) {
        const auto& block = program.blocks[b];
        out << block_label(block.label) << ":\n";
        for (const auto& op : block.operations) {
            if (op.opcode == "const")
                out << "  movabsq $" << op.constant << ", %rax\n";
            else {
                out << "  movq " << slot(op.operands[0]) << ", %rax\n";
                if (op.operands.size() == 2)
                    out << "  movq " << slot(op.operands[1]) << ", %rcx\n";
                const auto& code = op.opcode;
                if (const auto tile = selection.find(code); tile != selection.end())
                    emit_tile(out, catalog.operations.at(tile->second));
                else if (code == "srem")
                    out << "  cqto\n  idivq %rcx\n  movq %rdx, %rax\n";
                else if (code == "udiv" || code == "urem") {
                    out << "  xorq %rdx, %rdx\n  divq %rcx\n";
                    if (code == "urem") out << "  movq %rdx, %rax\n";
                } else if (const auto cmp = comparisons.find(code); cmp != comparisons.end())
                    out << "  cmpq %rcx, %rax\n  set" << cmp->second << " %al\n  movzbq %al, %rax\n";
                else if (const auto bits = bitwise.find(code); bits != bitwise.end())
                    out << "  " << bits->second << " %rcx, %rax\n";
                else if (const auto shift = shifts.find(code); shift != shifts.end())
                    out << "  " << shift->second << " %cl, %rax\n";
                else if (code == "neg" || code == "not") out << "  " << code << "q %rax\n";
                else if (code != "copy") throw std::runtime_error("unsupported operation " + code);
            }
            out << "  movq %rax, " << slot(op.id) << '\n';
        }
        const auto& term = block.terminator;
        if (term.opcode == "return") {
            out << "  movq " << slot(term.operand) << ", %rax\n"
                << "  leave\n"
                << "  ret\n";
        } else if (term.opcode == "br") emit_edge(term.edges[0]);
        else {
            const auto true_label = ".Lneo_true" + std::to_string(b);
            out << "  cmpq $0, " << slot(term.operand) << '\n'
                << "  jne " << true_label << '\n';
            emit_edge(term.edges[1]);
            out << true_label << ":\n";
            emit_edge(term.edges[0]);
        }
    }
    out << ".size neotmg_entry, .-neotmg_entry\n"
        << ".section .note.GNU-stack,\"\",@progbits\n";
    return out.str();
}

} // namespace

int main(int argc, char**) {
    try {
        if (argc != 1)
            throw std::runtime_error("usage: neo-codegen < SSA-listing");
        std::string source(max_input + 1, '\0');
        std::cin.read(source.data(), source.size());
        if (std::cin.bad() || !std::cin.eof())
            throw std::runtime_error("could not read SSA input or input limit exceeded");
        source.resize(static_cast<std::size_t>(std::cin.gcount()));
        std::istringstream input(std::move(source));
        std::cout << generate(parse(input));
        return std::cout ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "NeoTMG codegen: " << error.what() << '\n';
        return 2;
    }
}
