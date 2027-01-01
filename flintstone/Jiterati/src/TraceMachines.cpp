#include "Jiterati-Trace.hpp"

#include <charconv>
#include <optional>
#include <stdexcept>

namespace jiterati::trace {
namespace {

using U = std::uint64_t;

[[noreturn]] void malformed(SExpr const& expr, std::string const& message) {
    throw std::invalid_argument("S-expression byte " + std::to_string(expr.offset) + ": " + message);
}

std::string const& atom(SExpr const& expr) {
    if (expr.is_list) malformed(expr, "expected atom");
    return expr.atom;
}

std::string const& head(SExpr const& expr) {
    if (!expr.is_list || expr.items.empty()) malformed(expr, "expected nonempty form");
    return atom(expr.items.front());
}

void arity(SExpr const& expr, std::size_t n) {
    if (expr.items.size() != n + 1) malformed(expr, "expected " + std::to_string(n) + " operands");
}

template <typename T>
bool parse_integer(std::string const& text, T& value) {
    auto end = text.data() + text.size();
    auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

template <typename T>
T integer(SExpr const& expr) {
    T value = 0;
    if (!parse_integer(atom(expr), value)) malformed(expr, "invalid integer");
    return value;
}

std::optional<BinaryOp> binary_operator(std::string_view name) {
    if (name == "+") return BinaryOp::Add;
    if (name == "-") return BinaryOp::Sub;
    if (name == "*") return BinaryOp::Mul;
    if (name == "=") return BinaryOp::Equal;
    if (name == "<") return BinaryOp::SignedLess;
    return std::nullopt;
}

// Both interpreters keep operand stacks and bump-allocated stores in a bounded
// word frame. Their control, environments, graph nodes and continuations are
// guest state and are visible to the same tracing primitives as arithmetic.
constexpr std::size_t stack_begin = 8;
constexpr std::size_t heap_begin = 1024;
constexpr std::size_t frame_size = 8192;
enum Slot : std::size_t { Result, SP, Free, Env, Dump, Base, Root };

std::vector<U> empty_frame() {
    std::vector<U> frame(frame_size);
    frame[SP] = stack_begin;
    frame[Free] = heap_begin;
    return frame;
}

class Frame {
public:
    explicit Frame(Context& context) : c(context) {}

    Word add(Word a, U n) { return c.binary(BinaryOp::Add, a, c.constant(n)); }
    Word sub(Word a, U n) { return c.binary(BinaryOp::Sub, a, c.constant(n)); }
    bool eq(Word a, U n) { return c.test(c.binary(BinaryOp::Equal, a, c.constant(n))); }
    bool lt(Word a, U n) { return c.test(c.binary(BinaryOp::UnsignedLess, a, c.constant(n))); }
    Word member(Word pointer, U index) { return c.load(add(pointer, index)); }
    void set(Word pointer, U index, Word value) { c.store(add(pointer, index), value); }

    Word allocate(std::initializer_list<Word> words) {
        auto start = c.load(Free);
        if (!lt(start, frame_size - words.size() + 1)) throw std::runtime_error("machine store exhausted");
        U offset = 0;
        for (auto value : words) set(start, offset++, value);
        c.store(Free, add(start, offset));
        return start;
    }

    void push(Word value) {
        auto top = c.load(SP);
        if (!lt(top, heap_begin)) throw std::runtime_error("machine operand stack exhausted");
        c.store(top, value);
        c.store(SP, add(top, 1));
    }

    Word at(U depth) {
        auto top = c.load(SP);
        if (depth >= heap_begin - stack_begin || lt(top, stack_begin + depth + 1)) {
            throw std::runtime_error("machine operand stack underflow");
        }
        return c.load(sub(top, depth + 1));
    }

    Word pop() {
        auto value = at(0);
        c.store(SP, sub(c.load(SP), 1));
        return value;
    }

    Context& c;
};

enum class COp { Number, Variable, Closure, Call, Return, Bind, Leave, Assign, Discard,
                 Arithmetic, Branch, Jump, Halt, Uninitialized };
enum Tag : U { Uninitialized, Number, Closure };

struct CInstruction {
    COp op;
    U operand = 0;
    BinaryOp binary = BinaryOp::Add;
};

struct Cell {
    Word tag;
    Word payload;
};

class Cesk final : public Machine {
public:
    explicit Cesk(SExpr const& expr) {
        auto const* body = &expr;
        if (expr.is_list && !expr.items.empty() && !expr.items[0].is_list &&
            expr.items[0].atom == "program") {
            arity(expr, 2);
            auto const& parameters = expr.items[1];
            if (!parameters.is_list) malformed(parameters, "expected parameter list");
            for (auto const& parameter : parameters.items) {
                auto const& name = atom(parameter);
                if (std::find(scope_.begin(), scope_.end(), name) != scope_.end()) {
                    malformed(parameter, "duplicate parameter " + name);
                }
                scope_.push_back(name);
            }
            body = &expr.items[2];
        }
        params_ = scope_.size();
        if (params_ > (frame_size - heap_begin) / 3) malformed(expr, "too many parameters");
        compile(*body);
        emit(COp::Halt);
    }

    std::vector<U> initialize(std::vector<U> const& arguments) const override {
        if (arguments.size() != params_) throw std::invalid_argument("incorrect CESK argument count");
        auto frame = empty_frame();
        for (auto value : arguments) {
            auto ptr = frame[Free];
            frame[ptr] = frame[Env];
            frame[ptr + 1] = Number;
            frame[ptr + 2] = value;
            frame[Env] = ptr;
            frame[Free] += 3;
        }
        return frame;
    }

    Control step(std::size_t pc, Context& c) const override {
        auto const& insn = code_.at(pc);
        Frame f(c);
        auto push = [&](Cell value) {
            f.push(value.tag);
            f.push(value.payload);
        };
        auto pop = [&]() {
            auto payload = f.pop();
            return Cell{f.pop(), payload};
        };
        auto number = [&](Cell value) {
            if (!f.eq(value.tag, Number)) throw std::runtime_error("CESK expected an integer");
            return value.payload;
        };
        auto binding = [&]() {
            auto env = c.load(Env);
            for (U i = 0; i < insn.operand; ++i) env = f.member(env, 0);
            return env;
        };
        auto bind = [&](Word parent, Cell value) {
            c.store(Env, f.allocate({parent, value.tag, value.payload}));
        };
        switch (insn.op) {
        case COp::Number:
            push({c.constant(Number), c.constant(insn.operand)});
            break;
        case COp::Uninitialized:
            push({c.constant(Uninitialized), c.constant(0)});
            break;
        case COp::Variable: {
            auto env = binding();
            auto tag = f.member(env, 1);
            if (f.eq(tag, Uninitialized)) throw std::runtime_error("CESK uninitialized recursive binding");
            push({tag, f.member(env, 2)});
            break;
        }
        case COp::Closure:
            push({c.constant(Closure), f.allocate({c.constant(insn.operand), c.load(Env)})});
            break;
        case COp::Call: {
            auto argument = pop();
            auto closure = pop();
            if (!f.eq(closure.tag, Closure)) throw std::runtime_error("CESK expected a closure");
            f.push(c.load(Env));
            f.push(c.constant(pc + 1));
            bind(f.member(closure.payload, 1), argument);
            return {static_cast<std::size_t>(c.specialize(f.member(closure.payload, 0)))};
        }
        case COp::Return: {
            auto value = pop();
            auto resume = c.specialize(f.pop());
            c.store(Env, f.pop());
            push(value);
            return {static_cast<std::size_t>(resume)};
        }
        case COp::Bind:
            bind(c.load(Env), pop());
            break;
        case COp::Leave:
            c.store(Env, f.member(c.load(Env), 0));
            break;
        case COp::Assign: {
            auto value = pop();
            auto env = binding();
            f.set(env, 1, value.tag);
            f.set(env, 2, value.payload);
            push(value);
            break;
        }
        case COp::Discard:
            pop();
            break;
        case COp::Arithmetic: {
            auto right = number(pop());
            auto left = number(pop());
            push({c.constant(Number), c.binary(insn.binary, left, right)});
            break;
        }
        case COp::Branch:
            if (!c.test(number(pop()))) return {static_cast<std::size_t>(insn.operand)};
            break;
        case COp::Jump:
            return {static_cast<std::size_t>(insn.operand)};
        case COp::Halt:
            c.store(Result, number(pop()));
            return {0, true};
        }
        return {pc + 1};
    }

private:
    std::size_t emit(COp op, U operand = 0) {
        code_.push_back({op, operand});
        return code_.size() - 1;
    }

    U depth(SExpr const& expr) const {
        auto const& name = atom(expr);
        auto it = std::find(scope_.rbegin(), scope_.rend(), name);
        if (it == scope_.rend()) malformed(expr, "unbound variable " + name);
        return static_cast<U>(it - scope_.rbegin());
    }

    void compile(SExpr const& expr) {
        if (!expr.is_list) {
            std::int64_t number = 0;
            if (parse_integer(expr.atom, number)) emit(COp::Number, static_cast<U>(number));
            else emit(COp::Variable, depth(expr));
            return;
        }

        if (expr.items.empty()) malformed(expr, "empty CESK form");
        auto const& form = expr.items[0].atom;
        if (form == "if") {
            arity(expr, 3);
            compile(expr.items[1]);
            auto branch = emit(COp::Branch);
            compile(expr.items[2]);
            auto jump = emit(COp::Jump);
            code_[branch].operand = code_.size();
            compile(expr.items[3]);
            code_[jump].operand = code_.size();
        } else if (form == "lambda") {
            arity(expr, 2);
            auto const& args = expr.items[1];
            if (!args.is_list || args.items.size() != 1) malformed(args, "expected one lambda parameter");
            auto closure = emit(COp::Closure);
            auto jump = emit(COp::Jump);
            code_[closure].operand = code_.size();
            scope_.push_back(atom(args.items[0]));
            compile(expr.items[2]);
            scope_.pop_back();
            emit(COp::Return);
            code_[jump].operand = code_.size();
        } else if (form == "let" || form == "letrec") {
            arity(expr, 3);
            auto const& name = atom(expr.items[1]);
            if (form == "letrec") {
                emit(COp::Uninitialized);
                emit(COp::Bind);
                scope_.push_back(name);
                compile(expr.items[2]);
                emit(COp::Assign, 0);
                emit(COp::Discard);
            } else {
                compile(expr.items[2]);
                emit(COp::Bind);
                scope_.push_back(name);
            }
            compile(expr.items[3]);
            scope_.pop_back();
            emit(COp::Leave);
        } else if (form == "set!") {
            arity(expr, 2);
            compile(expr.items[2]);
            emit(COp::Assign, depth(expr.items[1]));
        } else if (form == "begin") {
            if (expr.items.size() == 1) malformed(expr, "empty begin");
            for (std::size_t i = 1; i < expr.items.size(); ++i) {
                compile(expr.items[i]);
                if (i + 1 < expr.items.size()) emit(COp::Discard);
            }
        } else if (auto op = binary_operator(form)) {
            arity(expr, 2);
            compile(expr.items[1]);
            compile(expr.items[2]);
            emit(COp::Arithmetic);
            code_.back().binary = *op;
        } else {
            arity(expr, 1);
            compile(expr.items[0]);
            compile(expr.items[1]);
            emit(COp::Call);
        }
    }

    std::vector<CInstruction> code_;
    std::vector<std::string> scope_;
    std::size_t params_ = 0;
};

enum class GOp { Argument, Integer, Global, Pick, Pop, Apply, Eval, Return, Arithmetic,
                 Jump, JumpIf, Halt, Trap };
enum class Node : U { Integer, Application, Global, Indirection };

struct GInstruction {
    GOp op;
    U operand = 0;
    BinaryOp binary = BinaryOp::Add;
};

struct Global {
    std::size_t pc;
    std::size_t arity;
};

class GMachine final : public Machine {
public:
    explicit GMachine(SExpr const& expr) {
        if (head(expr) != "gmachine") malformed(expr, "expected gmachine program");
        SExpr const* main = nullptr;
        std::vector<SExpr const*> globals;
        std::unordered_map<std::string, std::size_t> names;
        bool have_params = false;
        for (std::size_t i = 1; i < expr.items.size(); ++i) {
            auto const& form = expr.items[i];
            auto const& op = head(form);
            if (op == "params") {
                arity(form, 1);
                if (have_params) malformed(form, "duplicate params");
                params_ = integer<std::size_t>(form.items[1]);
                have_params = true;
            } else if (op == "main") {
                if (main) malformed(form, "duplicate main");
                main = &form;
            } else if (op == "global") {
                if (form.items.size() < 3) malformed(form, "expected global name and arity");
                auto const& name = atom(form.items[1]);
                if (!names.emplace(name, globals.size()).second) malformed(form, "duplicate global " + name);
                globals.push_back(&form);
            } else {
                malformed(form, "unknown G-machine declaration " + op);
            }
        }
        if (!main) malformed(expr, "missing G-machine main");
        if (params_ > node_capacity || globals.size() > node_capacity - params_) {
            malformed(expr, "G-machine store too small for program");
        }
        compile(*main, 1, names);
        for (auto const* global : globals) {
            auto args = integer<std::size_t>(global->items[2]);
            if (args >= heap_begin - stack_begin) malformed(*global, "global arity exceeds stack capacity");
            globals_.push_back({code_.size(), args});
            compile(*global, 3, names);
        }
    }

    std::vector<U> initialize(std::vector<U> const& arguments) const override {
        if (params_ != arguments.size()) throw std::invalid_argument("incorrect G-machine argument count");
        auto frame = empty_frame();
        frame[Base] = stack_begin;
        for (auto value : arguments) {
            auto ptr = frame[Free];
            frame[ptr] = static_cast<U>(Node::Integer);
            frame[ptr + 1] = value;
            frame[Free] += 3;
        }
        for (std::size_t i = 0; i < globals_.size(); ++i) {
            auto ptr = frame[Free];
            frame[ptr] = static_cast<U>(Node::Global);
            frame[ptr + 1] = i;
            frame[Free] += 3;
        }
        return frame;
    }

    Control step(std::size_t pc, Context& c) const override {
        if (pc == code_.size()) return unwind(c);
        auto const& insn = code_.at(pc);
        Frame f(c);
        auto at = [&](U depth) {
            auto size = c.binary(BinaryOp::Sub, c.load(SP), c.load(Base));
            if (f.lt(size, depth + 1)) throw std::runtime_error("G-machine stack underflow");
            return f.at(depth);
        };
        auto pop = [&]() {
            at(0);
            return f.pop();
        };
        auto node = [&](Node tag, Word a, Word b) {
            return f.allocate({c.constant(static_cast<U>(tag)), a, b});
        };
        auto number = [&](Word value) {
            if (!f.eq(f.member(value, 0), static_cast<U>(Node::Integer))) {
                throw std::runtime_error("G-machine expected an evaluated integer");
            }
            return f.member(value, 1);
        };
        switch (insn.op) {
        case GOp::Argument:
            f.push(c.constant(heap_begin + 3 * insn.operand));
            break;
        case GOp::Integer:
            f.push(node(Node::Integer, c.constant(insn.operand), c.constant(0)));
            break;
        case GOp::Global:
            f.push(c.constant(heap_begin + 3 * (params_ + insn.operand)));
            break;
        case GOp::Pick:
            f.push(at(insn.operand));
            break;
        case GOp::Pop:
            pop();
            break;
        case GOp::Apply: {
            auto function = pop();
            auto argument = pop();
            f.push(node(Node::Application, function, argument));
            break;
        }
        case GOp::Eval:
            at(0);
            c.store(Dump, f.allocate({c.load(Dump), c.load(Base), c.load(Root), c.constant(pc + 1)}));
            c.store(Base, f.sub(c.load(SP), 1));
            c.store(Root, c.constant(0));
            return {code_.size()};
        case GOp::Return: {
            auto root = c.load(Root);
            auto stack_top = c.load(SP);
            if (!c.test(root) ||
                !c.test(c.binary(BinaryOp::UnsignedLess, f.add(root, 1), stack_top))) {
                throw std::runtime_error("G-machine return requires a global and a result above its root");
            }
            auto result = pop();
            auto redex = c.load(root);
            if (!c.test(c.binary(BinaryOp::Equal, redex, result))) {
                f.set(redex, 0, c.constant(static_cast<U>(Node::Indirection)));
                f.set(redex, 1, result);
            }
            c.store(root, result);
            c.store(SP, f.add(root, 1));
            return {code_.size()};
        }
        case GOp::Arithmetic: {
            auto right = number(pop());
            auto left = number(pop());
            f.push(node(Node::Integer, c.binary(insn.binary, left, right), c.constant(0)));
            break;
        }
        case GOp::Jump:
            return {static_cast<std::size_t>(insn.operand)};
        case GOp::JumpIf:
            if (c.test(number(pop()))) return {static_cast<std::size_t>(insn.operand)};
            break;
        case GOp::Halt:
            if (c.test(c.load(Dump))) throw std::runtime_error("cannot halt inside a G-machine global");
            c.store(Result, number(pop()));
            return {0, true};
        case GOp::Trap:
            throw std::runtime_error("G-machine fell through an instruction sequence");
        }
        return {pc + 1};
    }

private:
    Control unwind(Context& c) const {
        Frame f(c);
        auto value = f.at(0);
        auto tag = f.member(value, 0);
        if (f.eq(tag, static_cast<U>(Node::Indirection))) {
            f.pop();
            f.push(f.member(value, 1));
            return {code_.size()};
        }
        if (f.eq(tag, static_cast<U>(Node::Application))) {
            f.push(f.member(value, 1));
            return {code_.size()};
        }

        auto base = c.load(Base);
        auto top = f.sub(c.load(SP), 1);
        if (f.eq(tag, static_cast<U>(Node::Global))) {
            auto global = globals_.at(c.specialize(f.member(value, 1)));
            auto apps = c.binary(BinaryOp::Sub, top, base);
            if (!f.lt(apps, global.arity)) {
                auto root = f.sub(top, global.arity);
                std::vector<Word> args;
                for (std::size_t i = 1; i <= global.arity; ++i) {
                    args.push_back(f.member(c.load(f.sub(top, i)), 2));
                }
                for (std::size_t i = 0; i < args.size(); ++i) c.store(f.sub(top, i), args[i]);
                c.store(Root, root);
                return {global.pc};
            }
            value = c.load(base); // Preserve the partial application.
        } else if (!f.eq(tag, static_cast<U>(Node::Integer)) ||
                   !c.test(c.binary(BinaryOp::Equal, top, base))) {
            throw std::runtime_error("G-machine applied a non-function");
        }

        auto dump = c.load(Dump);
        if (!c.test(dump)) throw std::runtime_error("G-machine unwind without eval");
        c.store(base, value);
        c.store(SP, f.add(base, 1));
        c.store(Dump, f.member(dump, 0));
        c.store(Base, f.member(dump, 1));
        c.store(Root, f.member(dump, 2));
        return {static_cast<std::size_t>(c.specialize(f.member(dump, 3)))};
    }

    void compile(SExpr const& form, std::size_t first,
                 std::unordered_map<std::string, std::size_t> const& names) {
        std::unordered_map<std::string, std::size_t> labels;
        std::vector<std::pair<std::size_t, SExpr const*>> jumps;
        for (auto i = first; i < form.items.size(); ++i) {
            auto const& insn = form.items[i];
            auto const& op = head(insn);
            if (op == "label") {
                arity(insn, 1);
                auto const& name = atom(insn.items[1]);
                if (!labels.emplace(name, code_.size()).second) malformed(insn, "duplicate label " + name);
                continue;
            }
            GInstruction decoded{GOp::Trap};
            if (op == "push-int") {
                arity(insn, 1);
                decoded = {GOp::Integer, static_cast<U>(integer<std::int64_t>(insn.items[1]))};
            } else if (op == "push" || op == "push-arg") {
                arity(insn, 1);
                auto index = integer<std::size_t>(insn.items[1]);
                if (op == "push-arg" && index >= params_) malformed(insn, "argument index out of bounds");
                if (op == "push" && index >= heap_begin - stack_begin) malformed(insn, "stack depth too large");
                decoded = {op == "push" ? GOp::Pick : GOp::Argument, index};
            } else if (op == "push-global") {
                arity(insn, 1);
                auto const& name = atom(insn.items[1]);
                auto it = names.find(name);
                if (it == names.end()) malformed(insn, "unknown global " + name);
                decoded = {GOp::Global, it->second};
            } else if (op == "jump" || op == "jump-if") {
                arity(insn, 1);
                jumps.emplace_back(code_.size(), &insn.items[1]);
                decoded.op = op == "jump" ? GOp::Jump : GOp::JumpIf;
            } else if (auto primitive = binary_operator(op)) {
                arity(insn, 0);
                decoded = {GOp::Arithmetic, 0, *primitive};
            } else {
                static const std::unordered_map<std::string, GOp> commands = {
                    {"pop", GOp::Pop}, {"mkap", GOp::Apply}, {"eval", GOp::Eval},
                    {"return", GOp::Return}, {"halt", GOp::Halt},
                };
                auto command = commands.find(op);
                if (command == commands.end()) malformed(insn, "unknown G-machine instruction " + op);
                arity(insn, 0);
                decoded.op = command->second;
            }
            code_.push_back(decoded);
        }
        for (auto const& jump : jumps) {
            auto const& name = atom(*jump.second);
            auto target = labels.find(name);
            if (target == labels.end()) malformed(*jump.second, "unknown label " + name);
            code_[jump.first].operand = target->second;
        }
        code_.push_back({GOp::Trap});
    }

    static constexpr std::size_t node_capacity = (frame_size - heap_begin) / 3;
    std::vector<GInstruction> code_;
    std::vector<Global> globals_;
    std::size_t params_ = 0;
};

} // namespace

SDK::SDK() {
    register_semantics("cesk", [](SExpr const& expr) { return std::make_unique<Cesk>(expr); });
    register_semantics("gmachine", [](SExpr const& expr) { return std::make_unique<GMachine>(expr); });
}

} // namespace jiterati::trace
