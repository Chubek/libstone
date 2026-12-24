#include "sequentir/calculus_backend.hpp"
#include "calculus_nodes.hpp"

#include <algorithm>
#include <set>
#include <sstream>
#include <string_view>
#include <utility>

namespace sequentir::calculus {
namespace {

using namespace detail;
using Slot = std::size_t;
using Label = std::size_t;
constexpr Slot no_slot = 0;

struct Scalar { std::uint32_t value; };
struct Closure { Label code; };
struct Binary { std::string_view op; Slot left, right; };
using Expression = std::variant<Scalar, Closure, Binary>;

struct Definition {
    Slot slot;
    Expression expression;
};

struct Transfer { Slot target, argument, result = no_slot; };
struct Conditional { Slot test; Label on_true, on_false; };
struct Return { Slot value; };
using Exit = std::variant<Transfer, Conditional, Return>;

// All blocks use the same tail-entry convention. A function takes a value and
// its result continuation; a continuation only takes the delivered value.
struct Block {
    Slot argument, result;
    bool reads_argument = false, reads_result = false;
    std::vector<Slot> captures;
    std::vector<Definition> definitions;
    Exit exit;
};

template<class... Cases>
struct Visit : Cases... { using Cases::operator()...; };
template<class... Cases>
Visit(Cases...) -> Visit<Cases...>;

void check_type(const Type& type) {
    // Some linear connectives reuse the same AST forms as ordinary arrows
    // and products. Check the annotation before dispatching on the form.
    switch (type.kind()) {
    case Type::Kind::scalar:
        if (type.usage() != Usage::unrestricted)
            throw Error("calculus source backend does not support qualified type: " + type.str());
        return;
    case Type::Kind::arrow:
        check_type(type.first());
        check_type(type.second());
        return;
    default:
        throw Error("calculus source backend does not support type: " + type.str());
    }
}

std::string_view binary_operator(std::string_view operation) {
    static constexpr std::pair<std::string_view, std::string_view> operators[] = {
        {"add", "+"}, {"sub", "-"}, {"mul", "*"}, {"and", "&"}, {"or", "|"},
        {"xor", "^"}, {"shl", "<<"}, {"shr", ">>"}, {"eq", "=="}, {"ne", "!="},
        {"lt", "<"}, {"le", "<="}, {"gt", ">"}, {"ge", ">="}
    };
    for (const auto& entry : operators)
        if (entry.first == operation) return entry.second;
    throw Error("calculus source backend does not support primitive: " + std::string(operation));
}

class Lowering {
    using Scope = std::vector<std::pair<std::string_view, Slot>>;
    Scope variables_, continuations_;
    Slot next_slot_ = 1;
    std::vector<Block> blocks_;
    Label halt_;

    template<class Lower>
    void bind(Scope& scope, const Binding& binding, Slot slot, Lower lower) {
        check_type(binding.type);
        scope.emplace_back(binding.name, slot);
        lower();
        scope.pop_back();
    }

    Slot lookup(const Scope& scope, std::string_view name) const {
        for (auto binding = scope.rbegin(); binding != scope.rend(); ++binding)
            if (binding->first == name) return binding->second;
        throw Error("missing verified calculus binding: " + std::string(name));
    }

    Block block(bool function = false) {
        Block result{};
        result.argument = next_slot_++;
        if (function) result.result = next_slot_++;
        return result;
    }

    Slot define(Block& into, Expression expression) {
        const auto slot = next_slot_++;
        into.definitions.push_back({slot, std::move(expression)});
        return slot;
    }

    Label finish(Block block) {
        // Compute free slots backwards. Nested blocks are already closed, so
        // constructing their closures uses precisely their captured slots.
        // Closure construction and scalar definitions are pure, allowing
        // unused definitions to be dropped as part of this walk.
        std::set<Slot> used;
        auto use = [&](Slot slot) { if (slot != no_slot) used.insert(slot); };
        auto use_captures = [&](Label label) {
            const auto& captures = blocks_[label].captures;
            used.insert(captures.begin(), captures.end());
        };
        std::visit(Visit{
            [&](const Transfer& jump) { use(jump.target); use(jump.argument); use(jump.result); },
            [&](const Conditional& branch) {
                use(branch.test);
                use_captures(branch.on_true);
                use_captures(branch.on_false);
            },
            [&](const Return& halt) { use(halt.value); }
        }, block.exit);
        for (auto it = block.definitions.rbegin(); it != block.definitions.rend(); ++it) {
            if (!used.erase(it->slot)) {
                it->slot = no_slot;
                continue;
            }
            std::visit(Visit{
                [](const Scalar&) {},
                [&](const Closure& closure) { use_captures(closure.code); },
                [&](const Binary& binary) { use(binary.left); use(binary.right); }
            }, it->expression);
        }
        block.definitions.erase(std::remove_if(block.definitions.begin(), block.definitions.end(),
            [](const Definition& definition) { return definition.slot == no_slot; }),
            block.definitions.end());
        block.reads_argument = used.erase(block.argument) != 0;
        block.reads_result = used.erase(block.result) != 0;
        block.captures.assign(used.begin(), used.end());
        const auto label = blocks_.size();
        blocks_.push_back(std::move(block));
        return label;
    }

    void command(Block& into, const Command& source) {
        const auto result = close(into, source->consumer);
        produce(into, source->producer, result);
    }

    void produce(Block& into, const Producer& source, Slot result) {
        check_type(source->type);
        std::visit([&](const auto& form) { produce(into, form, result); }, source->form);
    }

    void produce(Block& into, const Variable& source, Slot result) {
        into.exit = Transfer{result, lookup(variables_, source.name)};
    }

    void produce(Block& into, const Literal& source, Slot result) {
        into.exit = Transfer{result, define(into, Scalar{source.number})};
    }

    void produce(Block& into, const Lambda& source, Slot result) {
        auto code = block(true);
        bind(variables_, source.parameter, code.argument, [&] {
            produce(code, source.body, code.result);
        });
        into.exit = Transfer{result, define(into, Closure{finish(std::move(code))})};
    }

    void produce(Block& into, const Mu& source, Slot result) {
        bind(continuations_, source.continuation, result, [&] { command(into, source.body); });
    }

    void produce(Block& into, const Primitive& source, Slot result) {
        if (source.operation == "copy") {
            produce(into, source.operands[0], result);
            return;
        }
        const auto op = binary_operator(source.operation);
        auto left = block(), right = block();
        right.exit = Transfer{result, define(right, Binary{op, left.argument, right.argument})};
        const auto after_right = define(left, Closure{finish(std::move(right))});
        produce(left, source.operands[1], after_right);
        const auto after_left = define(into, Closure{finish(std::move(left))});
        produce(into, source.operands[0], after_left);
    }

    template<class Form>
    void produce(Block&, const Form&, Slot) {
        throw Error("calculus source backend does not support this producer form");
    }

    Slot close(Block& into, const Consumer& source) {
        check_type(source->type);
        return std::visit([&](const auto& form) { return close(into, form); }, source->form);
    }

    Slot close(Block&, const Covariable& source) {
        return lookup(continuations_, source.name);
    }

    Slot close(Block& into, const Halt&) {
        return define(into, Closure{halt_});
    }

    Slot close(Block& into, const Apply& source) {
        auto function = block(), argument = block();
        const auto result = close(function, source.result);
        argument.exit = Transfer{function.argument, argument.argument, result};
        const auto after_argument = define(function, Closure{finish(std::move(argument))});
        produce(function, source.argument, after_argument);
        return define(into, Closure{finish(std::move(function))});
    }

    Slot close(Block& into, const MuTilde& source) {
        auto code = block();
        bind(variables_, source.parameter, code.argument, [&] { command(code, source.body); });
        return define(into, Closure{finish(std::move(code))});
    }

    Slot close(Block& into, const Branch& source) {
        auto code = block(), on_true = block(), on_false = block();
        command(on_true, source.on_true);
        command(on_false, source.on_false);
        code.exit = Conditional{code.argument, finish(std::move(on_true)), finish(std::move(on_false))};
        return define(into, Closure{finish(std::move(code))});
    }

    template<class Form>
    Slot close(Block&, const Form&) {
        throw Error("calculus source backend does not support this consumer form");
    }

public:
    std::vector<Block> run(const Program& program) {
        auto halt = block();
        halt.exit = Return{halt.argument};
        halt_ = finish(std::move(halt));
        auto entry = block();
        command(entry, program.entry);
        finish(std::move(entry));
        return std::move(blocks_);
    }
};

class Emitter {
    const std::vector<Block>& blocks_;
    const bool python_;
    std::ostringstream source_;

    static std::string slot(Slot id) { return "v" + std::to_string(id); }
    static std::string code(Label id) { return "seq_block_" + std::to_string(id); }

    std::string scalar(std::uint32_t value) const {
        return std::to_string(value) + (python_ ? "" : "UL");
    }

    void line(unsigned indent, const std::string& text) {
        source_ << std::string(indent * 4, ' ') << text << '\n';
    }

    void statement(unsigned indent, const std::string& text) {
        line(indent, text + (python_ ? "" : ";"));
    }

    void closure(unsigned indent, const std::string& dest, Label label) {
        const auto& captures = blocks_[label].captures;
        if (python_) {
            std::string expression = "(" + code(label) + ", (";
            for (auto capture : captures) expression += slot(capture) + ", ";
            statement(indent, dest + " = " + expression + "))");
            return;
        }
        statement(indent, dest + ".closure.code = " + code(label));
        if (captures.empty()) {
            statement(indent, dest + ".closure.captures = NULL");
            return;
        }
        statement(indent, "saved = seq_save(state, " + std::to_string(captures.size()) + ")");
        for (std::size_t i = 0; i < captures.size(); ++i)
            statement(indent, "saved[" + std::to_string(i) + "].value = " + slot(captures[i]));
        statement(indent, dest + ".closure.captures = saved");
    }

    void binary(const std::string& dest, const Binary& expression) {
        const std::string member = python_ ? "" : ".scalar";
        const auto left = slot(expression.left) + member;
        auto right = slot(expression.right) + member;
        if (expression.op == "<<" || expression.op == ">>")
            right = "(" + right + " & " + scalar(31) + ")";
        statement(1, dest + member + " = (" + left + " " + std::string(expression.op) +
            " " + right + ") & " + scalar(0xffffffffu));
    }

    void transfer(unsigned indent, const std::string& target, Slot argument, Slot result = no_slot) {
        if (python_) {
            const auto arg = argument == no_slot ? "None" : slot(argument);
            const auto cont = result == no_slot ? "None" : slot(result);
            statement(indent, "return " + target + ", " + arg + ", " + cont);
        } else {
            statement(indent, "state->current = " + target);
            if (argument != no_slot) statement(indent, "state->argument = " + slot(argument));
            if (result != no_slot) statement(indent, "state->result = " + slot(result));
        }
    }

    void conditional(const Conditional& exit) {
        const auto test = slot(exit.test);
        line(1, python_ ? "if " + test + ":" : "if (" + test + ".scalar) {");
        if (!python_) line(2, "seq_value next;");
        closure(2, "next", exit.on_true);
        transfer(2, "next", no_slot);
        line(1, python_ ? "else:" : "} else {");
        if (!python_) line(2, "seq_value next;");
        closure(2, "next", exit.on_false);
        transfer(2, "next", no_slot);
        if (!python_) line(1, "}");
    }

    void block(Label label, bool saves_captures) {
        const auto& block = blocks_[label];
        if (python_) {
            line(0, "def " + code(label) + "(captures, argument, result):");
        } else {
            line(0, "static void " + code(label) + "(struct seq_state *state)");
            line(0, "{");
            auto declare = [&](Slot id) { line(1, "seq_value " + slot(id) + ";"); };
            if (block.reads_argument) declare(block.argument);
            if (block.reads_result) declare(block.result);
            for (auto id : block.captures) declare(id);
            for (const auto& definition : block.definitions) declare(definition.slot);
            if (saves_captures) line(1, "union seq_storage *saved;");
        }
        if (block.reads_argument)
            statement(1, slot(block.argument) + (python_ ? " = argument" : " = state->argument"));
        if (block.reads_result)
            statement(1, slot(block.result) + (python_ ? " = result" : " = state->result"));
        for (std::size_t i = 0; i < block.captures.size(); ++i) {
            const std::string access = "captures[" + std::to_string(i) + "]";
            statement(1, slot(block.captures[i]) + " = " +
                (python_ ? access : "state->current.closure." + access + ".value"));
        }
        for (const auto& definition : block.definitions) {
            const auto dest = slot(definition.slot);
            std::visit(Visit{
                [&](const Scalar& number) {
                    statement(1, dest + (python_ ? " = " : ".scalar = ") + scalar(number.value));
                },
                [&](const Closure& value) { closure(1, dest, value.code); },
                [&](const Binary& value) { binary(dest, value); }
            }, definition.expression);
        }
        std::visit(Visit{
            [&](const Transfer& exit) { transfer(1, slot(exit.target), exit.argument, exit.result); },
            [&](const Conditional& exit) { conditional(exit); },
            [&](const Return& exit) {
                if (python_) statement(1, "return None, " + slot(exit.value) + ", None");
                else {
                    statement(1, "state->argument = " + slot(exit.value));
                    statement(1, "state->current.closure.code = NULL");
                }
            }
        }, block.exit);
        if (!python_) line(0, "}");
        line(0, "");
    }

    void c_prelude(bool saves_captures) {
        source_ << R"(/* SequentIR calculus, call-by-value (ANSI C89). */
#include <stdlib.h>

struct seq_state;
union seq_storage;

typedef union seq_value {
    unsigned long scalar;
    struct {
        void (*code)(struct seq_state *);
        const union seq_storage *captures;
    } closure;
} seq_value;

union seq_storage {
    union seq_storage *next;
    seq_value value;
};

struct seq_state {
    seq_value current, argument, result;
    union seq_storage *allocations;
};

)";
        if (saves_captures) source_ << R"(/* One arena allocation per nonempty capture vector. */
static union seq_storage *seq_save(struct seq_state *state, size_t count)
{
    union seq_storage *allocation;
    if (count > ((size_t)-1 / sizeof *allocation) - 1) abort();
    allocation = malloc((1 + count) * sizeof *allocation);
    if (allocation == NULL) abort();
    allocation[0].next = state->allocations;
    state->allocations = allocation;
    return allocation + 1;
}

)";
    }

    void entry(Label label) {
        if (python_) {
            line(0, "def seq_calculus_run():");
            line(1, "current, argument, result = (" + code(label) + ", ()), None, None");
            line(1, "while current is not None:");
            line(2, "code, captures = current");
            line(2, "current, argument, result = code(captures, argument, result)");
            line(1, "return argument");
            return;
        }
        source_ << "unsigned long seq_calculus_run(void)\n{\n"
            "    struct seq_state state;\n"
            "    union seq_storage *allocation;\n\n"
            "    state.current.closure.code = " << code(label) << ";\n";
        source_ << R"(    state.current.closure.captures = NULL;
    state.argument.scalar = 0UL;
    state.result.scalar = 0UL;
    state.allocations = NULL;
    while (state.current.closure.code != NULL)
        state.current.closure.code(&state);
    while (state.allocations != NULL) {
        allocation = state.allocations;
        state.allocations = allocation[0].next;
        free(allocation);
    }
    return state.argument.scalar;
}
)";
    }

public:
    Emitter(const std::vector<Block>& blocks, bool python) : blocks_(blocks), python_(python) {}

    std::string run() {
        const auto entry_label = blocks_.size() - 1;
        std::vector<bool> reachable(blocks_.size()), saves_captures(blocks_.size());
        reachable[entry_label] = true;
        // A static code reference always targets a previously finished block.
        for (std::size_t i = blocks_.size(); i-- > 0;) {
            if (!reachable[i]) continue;
            auto reach = [&](Label target) {
                reachable[target] = true;
                if (!blocks_[target].captures.empty()) saves_captures[i] = true;
            };
            for (const auto& definition : blocks_[i].definitions)
                if (const auto* closure = std::get_if<Closure>(&definition.expression))
                    reach(closure->code);
            if (const auto* branch = std::get_if<Conditional>(&blocks_[i].exit)) {
                reach(branch->on_true);
                reach(branch->on_false);
            }
        }
        if (python_) line(0, "# SequentIR calculus, call-by-value (Python 3)\n");
        else c_prelude(std::find(saves_captures.begin(), saves_captures.end(), true) != saves_captures.end());
        for (Label label = 0; label < blocks_.size(); ++label)
            if (reachable[label]) block(label, saves_captures[label]);
        entry(entry_label);
        return source_.str();
    }
};

} // namespace

std::string compile_source(const Program& program, Strategy strategy, SourceTarget target, TypeOracle* oracle) {
    if (strategy != Strategy::call_by_value)
        throw Error("calculus source backend supports only call-by-value");
    if (target != SourceTarget::c89 && target != SourceTarget::python3)
        throw Error("unknown calculus source target");
    verify(program, oracle);
    if (program.result.kind() != Type::Kind::scalar)
        throw Error("calculus source backend requires a scalar result");
    check_type(program.result);
    const auto blocks = Lowering().run(program);
    return Emitter(blocks, target == SourceTarget::python3).run();
}

} // namespace sequentir::calculus
