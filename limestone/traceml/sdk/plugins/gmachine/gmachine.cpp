#include <traceml/sdk.h>

#include "firestone/liblr/PEG.hpp"
#include "integer_ops.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using firestone::lr::Grammar;
using firestone::lr::PEG;
using X = firestone::lr::PEGExpression;
using firestone::lr::Symbol;
using Sv = std::string_view;

struct Error : std::runtime_error {
    int32_t status;
    Error(int32_t s, const std::string& msg) : std::runtime_error(msg), status(s) {}
};
[[noreturn]] void reject(const std::string& msg) { throw Error(TRACEML_SDK_INVALID_INPUT, msg); }
[[noreturn]] void trap(const std::string& msg) { throw Error(TRACEML_SDK_FAILED, msg); }
[[noreturn]] void limit(const std::string& msg) { throw Error(TRACEML_SDK_LIMIT, msg); }

constexpr Sv assembly = "traceml.gmachine.asm.v1";
constexpr Sv tape = "traceml.gmachine.tape.v1";
enum class Op { integer, global, copy, mkap, eval, add, sub, mul, slide, ret };
enum class Arg { none, integer, name };
struct Opcode { const char* text; Arg arg; };
constexpr std::array ops{
    Opcode{"push-int", Arg::integer}, Opcode{"push-global", Arg::name},
    Opcode{"push", Arg::integer}, Opcode{"mkap", Arg::none}, Opcode{"eval", Arg::none},
    Opcode{"add", Arg::none}, Opcode{"sub", Arg::none}, Opcode{"mul", Arg::none},
    Opcode{"slide", Arg::integer}, Opcode{"return", Arg::none}
};

struct Token { Symbol symbol; Sv text; size_t offset; };
struct Insn { Op op; int64_t value = 0; std::string global; size_t offset = 0; };
struct Function { std::string name; size_t arity; std::vector<Insn> body; size_t peak = 0; };
struct Program { std::vector<Function> defs; std::map<std::string,size_t,std::less<>> ids; };

std::string at(size_t offset) { return "byte " + std::to_string(offset) + ": "; }

constexpr bool letter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}
constexpr bool digit(char c) { return c >= '0' && c <= '9'; }
constexpr bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

struct Syntax {
    Grammar g;
    Symbol name = g.terminal("name"), integer = g.terminal("integer");
    Symbol colon = g.terminal(":"), semi = g.terminal(";"), def = g.terminal("def"), end = g.terminal("end");
    Symbol unit = g.nonterminal("unit"), fn = g.nonterminal("function"), insn = g.nonterminal("instruction");
    std::array<Symbol,ops.size()> opids{};
    PEG parser = build();
    PEG build() {
        g.setStart(unit);
        PEG::Rules rules{
            {unit, X::sequence({X::oneOrMore(X::rule(fn)), X::end()})},
            {fn, X::sequence({X::token(def), X::token(name), X::token(integer), X::token(colon),
                              X::oneOrMore(X::rule(insn)), X::token(end)})}
        };
        for (size_t i = 0; i < ops.size(); ++i) {
            opids[i] = g.terminal(ops[i].text);
            if (ops[i].arg == Arg::integer) g.addProduction(insn, {opids[i], integer, semi});
            else if (ops[i].arg == Arg::name) g.addProduction(insn, {opids[i], name, semi});
            else g.addProduction(insn, {opids[i], semi});
        }
        return PEG(g, std::move(rules), true);
    }
    std::vector<Token> lex(Sv source) const {
        std::vector<Token> tokens;
        for (size_t i = 0; i < source.size();) {
            const size_t start = i;
            const auto c = source[i++];
            if (space(c)) continue;
            if (c == '#') {
                while (i < source.size() && source[i] != '\n') ++i;
                continue;
            }
            Symbol sym{};
            if (c == ':') sym = colon;
            else if (c == ';') sym = semi;
            else if (letter(c)) {
                while (i < source.size() && (letter(source[i]) || digit(source[i]) || source[i] == '-')) ++i;
                sym = g.findTerminal(source.substr(start, i-start)).value_or(name);
            } else if (digit(c) || (c == '-' && i < source.size() && digit(source[i]))) {
                while (i < source.size() && digit(source[i])) ++i;
                sym = integer;
            } else reject(at(start) + "unexpected character");
            if (tokens.size() >= 32768) limit("token limit");
            tokens.push_back({sym, source.substr(start, i-start), start});
        }
        return tokens;
    }
};

int64_t number(const Token& t) {
    int64_t v = 0;
    const auto r = std::from_chars(t.text.data(), t.text.data()+t.text.size(), v);
    if (r.ec != std::errc{} || r.ptr != t.text.data()+t.text.size()) reject(at(t.offset) + "expected signed 64-bit integer");
    return v;
}

Program parse(Sv source, bool canonical) {
    constexpr Sv header = "gmachine-tape 1\n";
    size_t base = 0;
    if (canonical) {
        if (!source.starts_with(header)) reject("expected gmachine-tape 1 header");
        base = header.size();
        source.remove_prefix(base);
    }
    static const Syntax syntax;
    auto tokens = syntax.lex(source);
    std::vector<Symbol> symbols;
    symbols.reserve(tokens.size());
    for (auto& t : tokens) {
        symbols.push_back(t.symbol);
        t.offset += base;
    }
    size_t farthest{}, budget = 1500000;
    const auto ast = syntax.parser.parsePrefix(symbols, 0, &farthest, &budget, 12);
    if (!ast) reject(at(farthest < tokens.size() ? tokens[farthest].offset : source.size()+base)
                     + "expected a function definition or instruction");
    Program p;
    for (const auto& def : ast->children) {
        if (def.symbol != syntax.fn) continue;
        const auto& ident = tokens.at(def.begin + 1);
        const auto arity = number(tokens.at(def.begin + 2));
        if (arity < 0 || arity > 64) reject(at(ident.offset) + "arity must be in [0,64]");
        if (!p.ids.emplace(std::string(ident.text), p.defs.size()).second)
            reject(at(ident.offset) + "duplicate global: " + std::string(ident.text));
        Function f{std::string(ident.text), static_cast<size_t>(arity), {}, 0};
        for (const auto& node : def.children) {
            if (node.symbol != syntax.insn) continue;
            const auto& t = tokens.at(node.begin);
            const auto i = static_cast<size_t>(std::find(syntax.opids.begin(), syntax.opids.end(), t.symbol) - syntax.opids.begin());
            Insn code{static_cast<Op>(i), 0, {}, t.offset};
            if (ops.at(i).arg == Arg::integer) code.value = number(tokens.at(node.begin+1));
            if (ops.at(i).arg == Arg::name) code.global = tokens.at(node.begin+1).text;
            f.body.push_back(std::move(code));
        }
        p.defs.push_back(std::move(f));
    }
    return p;
}

void verify(Program& p, int32_t status) {
    const auto main = p.ids.find("main");
    if (main == p.ids.end() || p.defs[main->second].arity != 0) throw Error(status, "a zero-arity main is required");
    for (auto& f : p.defs) {
        if (f.body.empty() || f.body.back().op != Op::ret) throw Error(status, f.name + ": missing final return");
        size_t depth = f.arity;
        f.peak = depth;
        for (size_t i = 0; i < f.body.size(); ++i) {
            const auto& insn = f.body[i];
            auto require = [&](bool b, const char* what) { if (!b) throw Error(status, at(insn.offset) + what); };
            switch (insn.op) {
            case Op::global:
                require(p.ids.contains(insn.global), "unknown global");
                [[fallthrough]];
            case Op::integer: ++depth; break;
            case Op::copy:
                require(insn.value >= 0 && static_cast<uint64_t>(insn.value) < depth, "bad push index");
                ++depth; break;
            case Op::mkap: case Op::add: case Op::sub: case Op::mul:
                require(depth >= 2, "stack underflow");
                --depth; break;
            case Op::slide:
                require(insn.value >= 0 && static_cast<uint64_t>(insn.value) < depth, "bad slide count");
                depth -= static_cast<size_t>(insn.value); break;
            case Op::eval: require(depth != 0, "eval stack underflow"); break;
            case Op::ret:
                require(depth != 0 && i + 1 == f.body.size(), "return must be final and have a value"); break;
            }
            f.peak = std::max(f.peak, depth);
        }
    }
}

std::string emit(const Program& p, bool eliminate_noops) {
    std::ostringstream s;
    s << "gmachine-tape 1\n";
    for (const auto& f : p.defs) {
        s << "def " << f.name << ' ' << f.arity << ":\n";
        for (const auto& i : f.body) {
            if (eliminate_noops && i.op == Op::slide && i.value == 0) continue;
            const auto& opcode = ops[static_cast<size_t>(i.op)];
            s << "  " << opcode.text;
            if (opcode.arg == Arg::integer) s << ' ' << i.value;
            if (opcode.arg == Arg::name) s << ' ' << i.global;
            s << ";\n";
        }
        s << "end\n";
    }
    return s.str();
}

class Machine {
    using Ref = size_t;
    enum class Kind { integer, global, app, indirection, evaluating };
    struct Node { Kind kind; Ref left = 0, right = 0; int64_t value = 0; };
    const Program& p;
    std::vector<Node> heap;
    std::vector<Ref> globals;
    size_t fuel = 50000;
    std::vector<size_t> reductions;
    void step() { if (fuel == 0) limit("G-machine fuel exhausted"); --fuel; }
    Ref make(Node n) {
        if (heap.size() >= 16384) limit("G-machine heap limit");
        heap.push_back(n);
        return heap.size()-1;
    }
    Ref force(Ref root, size_t depth) {
        if (depth >= 128) limit("G-machine evaluation depth limit");
        for (;;) {
            std::vector<Ref> spine;
            Ref r = root;
            Node node = heap[r];
            for (;;) {
                step();
                node = heap[r];
                if (node.kind == Kind::indirection) r = node.left;
                else if (node.kind == Kind::app) { spine.push_back(r); r = node.left; }
                else break;
            }
            switch (node.kind) {
            case Kind::evaluating: trap("black hole: entered a thunk already being evaluated");
            case Kind::integer:
                if (!spine.empty()) trap("attempt to apply an integer");
                return r;
            case Kind::global: {
                const auto& f = p.defs[node.left];
                if (spine.size() < f.arity) return root; // Partial application is WHNF.
                const Ref redex = f.arity == 0 ? r : spine[spine.size()-f.arity];
                std::vector<Ref> stack;
                stack.reserve(f.peak);
                for (size_t i = f.arity; i != 0; --i) stack.push_back(heap[spine[spine.size()-i]].right);
                heap[redex] = {Kind::evaluating};
                const auto out = body(f, stack, depth);
                if (out == redex) trap("black hole: thunk returned itself");
                heap[redex] = {Kind::indirection, out};
                ++reductions[node.left];
                break; // Unwind again to handle both the result and over-application.
            }
            default: trap("invalid unwind state");
            }
        }
    }
    int64_t unbox(Ref r, size_t depth) {
        const auto n = heap[force(r, depth)];
        if (n.kind != Kind::integer) trap("expected integer, found partial application");
        return n.value;
    }
    Ref body(const Function& f, std::vector<Ref>& stack, size_t depth) {
        auto pop = [&] { const auto v = stack.back(); stack.pop_back(); return v; };
        for (const auto& i : f.body) {
            step();
            switch (i.op) {
            case Op::integer: stack.push_back(make({Kind::integer, 0, 0, i.value})); break;
            case Op::global: stack.push_back(globals[p.ids.at(i.global)]); break;
            case Op::copy: stack.push_back(stack[stack.size()-1-static_cast<size_t>(i.value)]); break;
            case Op::mkap: {
                const auto fun = pop(), arg = pop();
                stack.push_back(make({Kind::app, fun, arg})); break;
            }
            case Op::eval: stack.back() = force(stack.back(), depth+1); break;
            case Op::add: case Op::sub: case Op::mul: {
                const auto right = pop(), left = pop();
                const auto a = unbox(left, depth+1);
                const auto b = unbox(right, depth+1);
                const auto op = i.op == Op::add ? TRACEML_ADD : i.op == Op::sub ? TRACEML_SUB : TRACEML_MUL;
                int64_t value{};
                if (traceml_integer_op(op, a, b, &value) != TRACEML_OK) trap(at(i.offset) + "integer overflow");
                stack.push_back(make({Kind::integer, 0, 0, value})); break;
            }
            case Op::slide: {
                const auto result = pop();
                stack.resize(stack.size()-static_cast<size_t>(i.value));
                stack.push_back(result); break;
            }
            case Op::ret: return stack.back();
            }
        }
        trap("invalid instruction sequence");
    }
public:
    explicit Machine(const Program& program) : p(program), reductions(p.defs.size()) {
        for (size_t i = 0; i < p.defs.size(); ++i) globals.push_back(make({Kind::global,i}));
    }
    int64_t run() { return unbox(globals[p.ids.at("main")], 0); }
    std::string profile() {
        std::ostringstream s;
        const auto result = run();
        s << "result=" << result << '\n';
        for (size_t i = 0; i < p.defs.size(); ++i)
            s << p.defs[i].name << " reductions=" << reductions[i] << '\n';
        return s.str();
    }
};

enum class Task { frontend, machine, profile, analysis, rewrite, validation, verification };

int32_t write(const traceml_sdk_sink_v1* sink, Sv s) {
    if (!sink || !sink->write) return TRACEML_SDK_FAILED;
    return sink->write(sink->ctx, reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

template<Task task>
int32_t run(const uint8_t* input, size_t n, const traceml_sdk_sink_v1* out, const traceml_sdk_sink_v1* diag) {
    try {
        if (n > 512*1024) limit("G-machine source too large");
        if (n != 0 && input == nullptr) reject("null input");
        const auto request = n ? Sv(reinterpret_cast<const char*>(input), n) : Sv{};
        auto p = parse(request, task != Task::frontend);
        verify(p, (task == Task::verification || task == Task::validation)
            ? TRACEML_SDK_REJECTED : TRACEML_SDK_INVALID_INPUT);
        if constexpr (task == Task::frontend) return write(out, emit(p,false));
        if constexpr (task == Task::machine) return write(out, std::to_string(Machine(p).run())+"\n");
        if constexpr (task == Task::profile) return write(out, Machine(p).profile());
        if constexpr (task == Task::rewrite) return write(out, emit(p,true));
        if constexpr (task == Task::analysis) {
            std::ostringstream s;
            for (const auto& f : p.defs)
                s << f.name << " arity=" << f.arity << " peak-stack=" << f.peak << " instructions=" << f.body.size() << '\n';
            return write(out, s.str());
        }
        if constexpr (task == Task::verification)
            return write(out, "verified: operand stack bounds and static global references\n"
                              "not proved: dynamic types, termination, arithmetic safety\n");
        return write(out, request);
    } catch (const Error& e) {
        (void)write(diag, e.what());
        return e.status;
    } catch (const std::length_error&) {
        (void)write(diag, "G-machine parser budget exceeded");
        return TRACEML_SDK_LIMIT;
    } catch (...) {
        (void)write(diag, "internal G-machine failure");
        return TRACEML_SDK_FAILED;
    }
}
constexpr traceml_sdk_capability_v1 capabilities[]{
    {sizeof(traceml_sdk_capability_v1), TRACEML_SDK_FRONTEND, "gmachine.parse", assembly.data(), tape.data(), run<Task::frontend>},
    {sizeof(traceml_sdk_capability_v1), TRACEML_SDK_MACHINE, "gmachine.run", tape.data(), "text.i64.v1", run<Task::machine>},
    {sizeof(traceml_sdk_capability_v1), TRACEML_SDK_ANALYSIS, "gmachine.profile", tape.data(), "text.gmachine.profile.v1", run<Task::profile>},
    {sizeof(traceml_sdk_capability_v1), TRACEML_SDK_ANALYSIS, "gmachine.analyze", tape.data(), "text.gmachine.summary.v1", run<Task::analysis>},
    {sizeof(traceml_sdk_capability_v1), TRACEML_SDK_REWRITE, "gmachine.rewrite", tape.data(), tape.data(), run<Task::rewrite>},
    {sizeof(traceml_sdk_capability_v1), TRACEML_SDK_VALIDATION, "gmachine.validate", tape.data(), tape.data(), run<Task::validation>},
    {sizeof(traceml_sdk_capability_v1), TRACEML_SDK_VERIFICATION, "gmachine.verify-stack", tape.data(), "text.gmachine.proof.v1", run<Task::verification>}
};
constexpr traceml_sdk_plugin_v1 plugin{
    TRACEML_SDK_ABI_V1, sizeof(traceml_sdk_plugin_v1), "gmachine", std::size(capabilities), capabilities
};
} // namespace

extern "C" TRACEML_SDK_EXPORT const traceml_sdk_plugin_v1* traceml_sdk_query_v1(void) { return &plugin; }
