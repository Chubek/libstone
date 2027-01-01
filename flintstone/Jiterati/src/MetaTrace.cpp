#include "Jiterati-Trace.hpp"

#include <cctype>
#include <stdexcept>

namespace jiterati::trace {
namespace {

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input) {}

    SExpr run() {
        auto expr = expression(0);
        skip();
        if (pos_ != input_.size()) fail("unexpected trailing input");
        return expr;
    }

private:
    bool space(char c) const { return std::isspace(static_cast<unsigned char>(c)) != 0; }

    void skip() {
        while (pos_ < input_.size()) {
            if (space(input_[pos_])) {
                ++pos_;
            } else if (input_[pos_] == ';') {
                while (pos_ < input_.size() && input_[pos_] != '\n') ++pos_;
            } else {
                break;
            }
        }
    }

    [[noreturn]] void fail(char const* message) const {
        throw std::invalid_argument("S-expression byte " + std::to_string(pos_) + ": " + message);
    }

    SExpr expression(unsigned depth) {
        skip();
        if (depth == 256) fail("nesting limit exceeded");
        if (pos_ == input_.size()) fail("expected expression");
        SExpr expr;
        expr.offset = pos_;
        if (input_[pos_] == ')') fail("unexpected ')'");
        if (input_[pos_] == '(') {
            expr.is_list = true;
            ++pos_;
            skip();
            while (pos_ < input_.size() && input_[pos_] != ')') {
                expr.items.push_back(expression(depth + 1));
                skip();
            }
            if (pos_ == input_.size()) fail("missing ')'");
            ++pos_;
        } else {
            while (pos_ < input_.size() && !space(input_[pos_]) &&
                   input_[pos_] != '(' && input_[pos_] != ')' && input_[pos_] != ';') ++pos_;
            expr.atom = input_.substr(expr.offset, pos_ - expr.offset);
        }
        return expr;
    }

    std::string_view input_;
    std::size_t pos_ = 0;
};

enum class Kind { Constant, Load, Store, Binary, BranchGuard, ValueGuard };

struct Operation {
    Kind kind;
    std::size_t left = 0;
    std::size_t right = 0;
    std::uint64_t immediate = 0;
    BinaryOp binary = BinaryOp::Add;
};

struct BinaryPrimitive {
    Opcode opcode;
    bool comparison;
    std::uint64_t (*evaluate)(std::uint64_t, std::uint64_t);
};

BinaryPrimitive const& primitive(BinaryOp op) {
    using U = std::uint64_t;
    static constexpr BinaryPrimitive operations[] = {
        {Opcode::Add, false, [](U a, U b) -> U { return a + b; }},
        {Opcode::Sub, false, [](U a, U b) -> U { return a - b; }},
        {Opcode::Mul, false, [](U a, U b) -> U { return a * b; }},
        {Opcode::And, false, [](U a, U b) -> U { return a & b; }},
        {Opcode::Or, false, [](U a, U b) -> U { return a | b; }},
        {Opcode::Xor, false, [](U a, U b) -> U { return a ^ b; }},
        {Opcode::ICmpEq, true, [](U a, U b) -> U { return a == b; }},
        {Opcode::ICmpULt, true, [](U a, U b) -> U { return a < b; }},
        {Opcode::ICmpSLt, true, [](U a, U b) -> U {
            constexpr U sign = U{1} << 63;
            return (a ^ sign) < (b ^ sign);
        }},
    };
    auto index = static_cast<std::size_t>(op);
    if (index >= std::size(operations)) throw std::invalid_argument("invalid trace binary operator");
    return operations[index];
}

std::int64_t signed_word(std::uint64_t value) {
    if (value <= INT64_MAX) return static_cast<std::int64_t>(value);
    return -1 - static_cast<std::int64_t>(~value);
}

struct Trace {
    using Entry = std::uint64_t (*)(std::uint64_t*);

    std::vector<Operation> operations;
    std::size_t frame_size = 0;
    std::size_t steps = 0;
    Control exit;
    std::unique_ptr<CompiledFunction> native;
    std::string native_error;

    bool execute(std::vector<std::uint64_t>& frame, std::vector<std::uint64_t>& values) const {
        if (native) return native->as<Entry>()(frame.data()) != 0;
        values.resize(operations.size());
        for (std::size_t i = 0; i < operations.size(); ++i) {
            auto const& op = operations[i];
            switch (op.kind) {
            case Kind::Constant:
                values[i] = op.immediate;
                break;
            case Kind::Load:
                if (values[op.left] >= frame.size()) return false;
                values[i] = frame[values[op.left]];
                break;
            case Kind::Store:
                if (values[op.left] >= frame.size()) return false;
                frame[values[op.left]] = values[op.right];
                break;
            case Kind::Binary:
                values[i] = primitive(op.binary).evaluate(values[op.left], values[op.right]);
                break;
            case Kind::BranchGuard:
                if ((values[op.left] != 0) != (op.immediate != 0)) return false;
                break;
            case Kind::ValueGuard:
                if (values[op.left] != op.immediate) return false;
                break;
            }
        }
        return true;
    }

    Function& lower(Module& module, std::size_t pc) const {
        auto& fn = *module.create_function<std::uint64_t(std::uint64_t*)>(
            "trace_" + std::to_string(pc));
        auto* block = fn.create_block("entry");
        auto base = block->ptrtoint(Type::i64(), block->arg(0));
        auto* bailout = fn.create_block("side_exit");
        bailout->ret(fn.const_i64(0));
        auto guard = [&](Value condition, bool expected) {
            auto* next = fn.create_block("continue_" + std::to_string(fn.blocks().size()));
            block->cond_br(condition, expected ? next : bailout, expected ? bailout : next);
            block = next;
        };
        auto address = [&](Value index) {
            auto in_bounds = block->build_instruction(Opcode::ICmpULt, Type::i1(),
                {index, fn.const_i64(static_cast<std::int64_t>(frame_size))});
            guard(in_bounds, true);
            auto bytes = block->mul(index, fn.const_i64(sizeof(std::uint64_t)));
            return block->inttoptr(block->add(base, bytes));
        };

        std::vector<Value> values(operations.size());
        for (std::size_t i = 0; i < operations.size(); ++i) {
            auto const& op = operations[i];
            switch (op.kind) {
            case Kind::Constant:
                values[i] = fn.const_i64(signed_word(op.immediate));
                break;
            case Kind::Load: {
                auto ptr = address(values[op.left]);
                values[i] = block->load(Type::i64(), ptr);
                break;
            }
            case Kind::Store: {
                auto ptr = address(values[op.left]);
                block->store(ptr, values[op.right]);
                break;
            }
            case Kind::Binary: {
                auto const& implementation = primitive(op.binary);
                auto result = block->build_instruction(implementation.opcode,
                    implementation.comparison ? Type::i1() : Type::i64(),
                    {values[op.left], values[op.right]});
                values[i] = implementation.comparison ? block->zext(Type::i64(), result) : result;
                break;
            }
            case Kind::BranchGuard:
                guard(block->icmp_ne(values[op.left], fn.const_i64(0)), op.immediate != 0);
                break;
            case Kind::ValueGuard:
                guard(block->icmp_eq(values[op.left], fn.const_i64(signed_word(op.immediate))), true);
                break;
            }
        }
        block->ret(fn.const_i64(1));
        return fn;
    }
};

} // namespace

struct Context::Recording {
    std::vector<Operation> operations;

    std::size_t add(Operation op) {
        operations.push_back(op);
        return operations.size() - 1;
    }
};

Word Context::constant(std::uint64_t value) {
    return Word(value, recording_ ? recording_->add({Kind::Constant, 0, 0, value}) : 0);
}

Word Context::load(Word index) {
    if (index.value_ >= state_.size()) throw std::out_of_range("trace machine load outside frame");
    return Word(state_[index.value_], recording_ ? recording_->add({Kind::Load, index.id_}) : 0);
}

void Context::store(Word index, Word value) {
    if (index.value_ >= state_.size()) throw std::out_of_range("trace machine store outside frame");
    state_[index.value_] = value.value_;
    if (recording_) recording_->add({Kind::Store, index.id_, value.id_});
}

Word Context::binary(BinaryOp op, Word left, Word right) {
    auto value = primitive(op).evaluate(left.value_, right.value_);
    return Word(value, recording_ ? recording_->add({Kind::Binary, left.id_, right.id_, 0, op}) : 0);
}

bool Context::test(Word value) {
    bool truth = value.value_ != 0;
    if (recording_) recording_->add({Kind::BranchGuard, value.id_, 0, truth});
    return truth;
}

std::uint64_t Context::specialize(Word value) {
    if (recording_) recording_->add({Kind::ValueGuard, value.id_, 0, value.value_});
    return value.value_;
}

SExpr parse(std::string_view source) { return Parser(source).run(); }

void SDK::register_semantics(std::string name, Factory factory) {
    if (name.empty() || !factory) throw std::invalid_argument("invalid trace semantics registration");
    if (!factories_.emplace(name, std::move(factory)).second) {
        throw std::invalid_argument("duplicate trace semantics: " + name);
    }
}

std::unique_ptr<Machine> SDK::load(std::string_view name, std::string_view source) const {
    auto const entry = factories_.find(std::string(name));
    if (entry == factories_.end()) throw std::invalid_argument("unknown trace semantics: " + std::string(name));
    auto machine = entry->second(parse(source));
    if (!machine) throw std::runtime_error("trace semantics returned no machine: " + std::string(name));
    return machine;
}

struct Session::Impl {
    std::unique_ptr<Machine> machine;
    Options options;
    std::unique_ptr<Backend> backend;
    Stats stats;
    std::unordered_map<std::size_t, std::size_t> heat;
    std::unordered_map<std::size_t, Trace> traces;
};

Session::Session(std::unique_ptr<Machine> machine, Options options,
                 std::unique_ptr<Backend> host_backend) {
    if (!machine || !options.max_trace_steps || !options.max_steps) {
        throw std::invalid_argument("invalid trace session options");
    }
    impl_ = std::make_unique<Impl>();
    impl_->machine = std::move(machine);
    impl_->options = options;
    impl_->backend = std::move(host_backend);
}

Session::~Session() = default;
Session::Session(Session&&) noexcept = default;
Session& Session::operator=(Session&&) noexcept = default;

std::uint64_t Session::run(std::vector<std::uint64_t> const& arguments) {
    auto& session = *impl_;
    auto frame = session.machine->initialize(arguments);
    if (frame.empty()) throw std::invalid_argument("trace machine requires a result slot");
    std::vector<std::uint64_t> scratch, values;
    Control control;
    std::size_t remaining = session.options.max_steps;
    while (!control.halt) {
        if (!remaining) throw std::runtime_error("trace machine step limit exceeded");
        auto pc = control.next;
        auto found = session.traces.find(pc);
        if (found != session.traces.end()) {
            auto const& trace = found->second;
            if (remaining >= trace.steps && frame.size() == trace.frame_size) {
                scratch = frame;
                if (trace.execute(scratch, values)) {
                    if (trace.native) ++session.stats.native_hits;
                    ++session.stats.trace_hits;
                    frame.swap(scratch);
                    remaining -= trace.steps;
                    control = trace.exit;
                    continue;
                }
                ++session.stats.side_exits;
            }
        } else if (session.options.hot_threshold && session.traces.size() < session.options.max_traces &&
                   ++session.heat[pc] >= session.options.hot_threshold) {
            Context::Recording recording;
            Context context(frame, &recording);
            Trace trace;
            trace.frame_size = frame.size();
            do {
                control = session.machine->step(control.next, context);
                ++trace.steps;
                ++session.stats.interpreter_steps;
                --remaining;
            } while (!control.halt && control.next != pc && remaining &&
                     trace.steps < session.options.max_trace_steps);
            trace.exit = control;
            trace.operations = std::move(recording.operations);
            if (session.backend) {
                try {
                    Module module("meta_trace");
                    auto& fn = trace.lower(module, pc);
                    trace.native = JIT::create_default().compile(fn, *session.backend);
                    if (!trace.native || !trace.native->entry()) {
                        trace.native.reset();
                        trace.native_error = "backend produced no executable entry";
                    } else {
                        ++session.stats.native_traces;
                    }
                } catch (std::exception const& error) {
                    trace.native_error = error.what();
                }
            }
            session.traces.emplace(pc, std::move(trace));
            session.heat.erase(pc);
            ++session.stats.recorded;
            continue;
        }
        Context context(frame, nullptr);
        control = session.machine->step(pc, context);
        --remaining;
        ++session.stats.interpreter_steps;
    }
    return frame.front();
}

Stats const& Session::stats() const { return impl_->stats; }

std::string Session::emit_assembly(std::size_t pc, Backend& backend) const {
    auto const& trace = impl_->traces.at(pc);
    Module module("meta_trace");
    return backend.emit_assembly(trace.lower(module, pc));
}

std::string Session::native_diagnostic(std::size_t pc) const {
    return impl_->traces.at(pc).native_error;
}

} // namespace jiterati::trace
