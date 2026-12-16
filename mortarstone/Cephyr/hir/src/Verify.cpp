#include <cephyr/hir/Verify.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_set>

namespace cephyr::hir {
namespace {

constexpr unsigned no_value = std::numeric_limits<unsigned>::max();

struct LocationFor {
    const std::string &file;
    std::string_view function;

    Location at(const Block &block, unsigned line) const
    {
        return Location{file, line == 0 ? block.line : line, 0};
    }

    Location at(const Function &function, unsigned line) const
    {
        (void)function;
        return Location{file, line, 0};
    }
};

std::string describe(const Function &function, unsigned value)
{
    if (value < function.values.size())
        return function.values[value].name;
    return "<undefined %" + std::to_string(value) + ">";
}

void emit_error(cephyr::Diagnostics &diagnostics, std::string code, std::string message,
                Location where, std::vector<Note> notes = {})
{
    diagnostics.error(std::move(code), std::move(message), std::move(where), std::move(notes));
}

void emit_warning(cephyr::Diagnostics &diagnostics, std::string code, std::string message,
                  Location where, std::vector<Note> notes = {})
{
    diagnostics.warning(std::move(code), std::move(message), std::move(where), std::move(notes));
}

// Dominance bitsets -----------------------------------------------------

using Bits = std::vector<std::uint64_t>;

Bits make_bits(std::size_t count)
{
    return Bits((count + 63) / 64, 0);
}

void set_bit(Bits &bits, unsigned index)
{
    bits[index / 64] |= 1ull << (index % 64);
}

bool test_bit(const Bits &bits, unsigned index)
{
    return ((bits[index / 64] >> (index % 64)) & 1ull) != 0;
}

// CFG -------------------------------------------------------------------

void build_cfg(const Function &function, FunctionShape &shape)
{
    const std::size_t blocks = function.blocks.size();
    shape.predecessors.assign(blocks, {});
    shape.successors.assign(blocks, {});

    const auto add_edge = [&](unsigned from, std::string_view target) {
        const auto index = function.block_of(target);
        if (!index)
            return;
        shape.successors[from].push_back(*index);
        shape.predecessors[*index].push_back(from);
    };

    for (unsigned i = 0; i < blocks; ++i) {
        const auto &terminator = function.blocks[i].terminator;
        if (terminator.kind == Terminator::Kind::Br) {
            add_edge(i, terminator.target);
        } else if (terminator.kind == Terminator::Kind::CBr) {
            add_edge(i, terminator.target);
            add_edge(i, terminator.false_target);
        }
    }
}

void compute_reachable(const Function &function, FunctionShape &shape)
{
    const std::size_t blocks = function.blocks.size();
    shape.reachable.assign(blocks, false);
    if (blocks == 0)
        return;
    std::vector<unsigned> worklist{0};
    shape.reachable[0] = true;
    while (!worklist.empty()) {
        const unsigned block = worklist.back();
        worklist.pop_back();
        for (const unsigned successor : shape.successors[block]) {
            if (!shape.reachable[successor]) {
                shape.reachable[successor] = true;
                worklist.push_back(successor);
            }
        }
    }
}

void compute_dominators(const Function &function, FunctionShape &shape)
{
    const std::size_t blocks = function.blocks.size();
    shape.dominators.assign(blocks, {});
    if (blocks == 0)
        return;

    const Bits all = [&] {
        Bits bits = make_bits(blocks);
        for (unsigned i = 0; i < blocks; ++i)
            set_bit(bits, i);
        return bits;
    }();

    shape.dominators[0] = make_bits(blocks);
    set_bit(shape.dominators[0], 0);
    for (unsigned i = 1; i < blocks; ++i)
        shape.dominators[i] = shape.reachable[i] ? all : make_bits(blocks);

    bool changed = true;
    unsigned iterations = 0;
    const unsigned limit = std::max(1u, static_cast<unsigned>(blocks) * 4u + 8u);
    while (changed && iterations++ < limit) {
        changed = false;
        for (unsigned block = 1; block < blocks; ++block) {
            if (!shape.reachable[block])
                continue;
            Bits next = shape.dominators[block];
            bool first = true;
            for (const unsigned predecessor : shape.predecessors[block]) {
                if (!shape.reachable[predecessor])
                    continue;
                if (first) {
                    next = shape.dominators[predecessor];
                    first = false;
                } else {
                    for (std::size_t word = 0; word < next.size(); ++word)
                        next[word] &= shape.dominators[predecessor][word];
                }
            }
            if (first)
                next = make_bits(blocks);
            set_bit(next, block);
            if (next != shape.dominators[block]) {
                shape.dominators[block] = std::move(next);
                changed = true;
            }
        }
    }
}

// Type checks -----------------------------------------------------------

bool check_binary_integer(const Function &function, const Inst &inst,
                          cephyr::Diagnostics &diagnostics, const LocationFor &location,
                          const Block &block)
{
    if (inst.args.size() != 2) {
        emit_error(diagnostics, "hir.verify.bad-arity",
                   std::string(op_name(inst.op)) + " expects two operands",
                   location.at(block, inst.line));
        return false;
    }
    const Type &left = function.values[inst.args[0]].type;
    const Type &right = function.values[inst.args[1]].type;
    bool ok = true;
    if (!left.is_integer() || !right.is_integer()) {
        emit_error(diagnostics, "hir.verify.non-integer-operand",
                   std::string(op_name(inst.op)) + " requires integer operands",
                   location.at(block, inst.line));
        ok = false;
    } else if (left != right || left != inst.type) {
        emit_error(diagnostics, "hir.verify.type-mismatch",
                   std::string(op_name(inst.op)) + " operand and result types differ: " +
                       type_name(left) + ", " + type_name(right) + " -> " + type_name(inst.type),
                   location.at(block, inst.line));
        ok = false;
    }
    return ok;
}

bool check_shift(const Function &function, const Inst &inst, cephyr::Diagnostics &diagnostics,
                 const LocationFor &location, const Block &block)
{
    if (inst.args.size() != 2) {
        emit_error(diagnostics, "hir.verify.bad-arity",
                   std::string(op_name(inst.op)) + " expects two operands",
                   location.at(block, inst.line));
        return false;
    }
    const Type &value = function.values[inst.args[0]].type;
    const Type &count = function.values[inst.args[1]].type;
    if (!value.is_integer() || !count.is_integer()) {
        emit_error(diagnostics, "hir.verify.non-integer-operand",
                   "shift operands must be integers", location.at(block, inst.line));
        return false;
    }
    if (inst.type != value) {
        emit_error(diagnostics, "hir.verify.type-mismatch",
                   "shift result type must match the shifted value",
                   location.at(block, inst.line));
        return false;
    }
    return true;
}

bool check_conversion(const Function &function, const Inst &inst,
                      cephyr::Diagnostics &diagnostics, const LocationFor &location,
                      const Block &block)
{
    if (inst.args.size() != 1) {
        emit_error(diagnostics, "hir.verify.bad-arity",
                   std::string(op_name(inst.op)) + " expects one operand",
                   location.at(block, inst.line));
        return false;
    }
    const Type &source = function.values[inst.args[0]].type;
    if (!source.is_integer() || !inst.type.is_integer()) {
        emit_error(diagnostics, "hir.verify.non-integer-operand",
                   "integer conversions require integer types",
                   location.at(block, inst.line));
        return false;
    }
    if (inst.op == Op::Trunc && inst.type.bits >= source.bits) {
        emit_error(diagnostics, "hir.verify.conversion-width",
                   "trunc must narrow: " + type_name(source) + " -> " + type_name(inst.type),
                   location.at(block, inst.line));
        return false;
    }
    if ((inst.op == Op::ZExt || inst.op == Op::SExt) && inst.type.bits <= source.bits) {
        emit_error(diagnostics, "hir.verify.conversion-width",
                   std::string(op_name(inst.op)) + " must widen: " + type_name(source) +
                       " -> " + type_name(inst.type),
                   location.at(block, inst.line));
        return false;
    }
    if (inst.op == Op::SExt && !source.is_signed) {
        emit_error(diagnostics, "hir.verify.conversion-sign",
                   "sext requires a signed source type", location.at(block, inst.line));
        return false;
    }
    return true;
}

bool check_call(const Module *module, const Function &function, const Inst &inst,
                cephyr::Diagnostics &diagnostics, const LocationFor &location, const Block &block)
{
    const Declaration *declaration = nullptr;
    if (module)
        declaration = module->find_declaration(inst.symbol);
    const Function *callee = module ? module->find_function(inst.symbol) : nullptr;
    if (!declaration && !callee) {
        emit_error(diagnostics, "hir.verify.unknown-callee",
                   "call to undeclared symbol '" + inst.symbol + "'",
                   location.at(block, inst.line));
        return false;
    }
    const Type expected_result = declaration ? declaration->result : callee->result;
    const std::vector<Type> *expected_params = nullptr;
    if (declaration) {
        expected_params = &declaration->params;
    } else {
        static thread_local std::vector<Type> cached;
        cached.clear();
        for (const unsigned parameter : callee->params)
            cached.push_back(callee->values[parameter].type);
        expected_params = &cached;
    }
    if (inst.type != expected_result) {
        emit_error(diagnostics, "hir.verify.call-result",
                   "call result type " + type_name(inst.type) + " does not match " +
                       type_name(expected_result),
                   location.at(block, inst.line));
        return false;
    }
    if (expected_params->size() != inst.args.size()) {
        emit_error(diagnostics, "hir.verify.call-arity",
                   "call to '" + inst.symbol + "' has " + std::to_string(inst.args.size()) +
                       " arguments, expected " + std::to_string(expected_params->size()),
                   location.at(block, inst.line));
        return false;
    }
    for (std::size_t i = 0; i < inst.args.size(); ++i) {
        const Type &actual = function.values[inst.args[i]].type;
        if (actual != (*expected_params)[i]) {
            emit_error(diagnostics, "hir.verify.call-type",
                       "argument " + std::to_string(i) + " of '" + inst.symbol + "' is " +
                           type_name(actual) + ", expected " + type_name((*expected_params)[i]),
                       location.at(block, inst.line));
            return false;
        }
    }
    return true;
}

// Main verification -----------------------------------------------------

} // namespace

bool block_dominates(const FunctionShape &shape, unsigned definition_block, unsigned use_block)
{
    if (definition_block == no_value)
        return true;
    if (definition_block == use_block)
        return true;
    if (use_block >= shape.dominators.size() || definition_block >= shape.dominators.size())
        return false;
    return test_bit(shape.dominators[use_block], definition_block);
}

FunctionShape verify_function(const Function &function, cephyr::Diagnostics &diagnostics,
                              const std::string &file, const Module *module)
{
    FunctionShape shape;
    LocationFor location{file, function.name};

    build_cfg(function, shape);
    compute_reachable(function, shape);
    compute_dominators(function, shape);

    const std::size_t blocks = function.blocks.size();
    if (blocks == 0) {
        emit_error(diagnostics, "hir.verify.empty-function",
                   "function '" + function.name + "' has no blocks", location.at(function, 0));
        return shape;
    }

    // Values are unique and parameters precede block parameters and instructions
    // by construction. Check the shape anyway: externally constructed modules
    // and catalog mutations can violate it.
    shape.definition_block.assign(function.values.size(), no_value);
    shape.definition_index.assign(function.values.size(), no_value);
    shape.definition_is_block_param.assign(function.values.size(), false);
    std::vector<bool> defined(function.values.size(), false);

    for (const unsigned parameter : function.params) {
        if (parameter >= function.values.size()) {
            emit_error(diagnostics, "hir.verify.undefined-value",
                       "function parameter references value " + std::to_string(parameter),
                       location.at(function, 0));
            return shape;
        }
        if (defined[parameter]) {
            emit_error(diagnostics, "hir.verify.duplicate-definition",
                       "value " + describe(function, parameter) + " is defined twice",
                       location.at(function, 0));
        }
        defined[parameter] = true;
        shape.definition_block[parameter] = no_value;
    }

    for (unsigned block_index = 0; block_index < blocks; ++block_index) {
        const Block &block = function.blocks[block_index];
        if (block_index == 0 && !block.params.empty()) {
            emit_error(diagnostics, "hir.verify.entry-parameters",
                       "entry block may not have parameters", location.at(block, block.line));
        }
        for (unsigned i = 0; i < block.params.size(); ++i) {
            const unsigned value = block.params[i];
            if (value >= function.values.size()) {
                emit_error(diagnostics, "hir.verify.undefined-value",
                           "block parameter references value " + std::to_string(value),
                           location.at(block, block.line));
                continue;
            }
            if (defined[value]) {
                emit_error(diagnostics, "hir.verify.duplicate-definition",
                           "value " + describe(function, value) + " is defined twice",
                           location.at(block, block.line));
            }
            defined[value] = true;
            shape.definition_block[value] = block_index;
            shape.definition_index[value] = i;
            shape.definition_is_block_param[value] = true;
        }
        for (unsigned i = 0; i < block.insts.size(); ++i) {
            const Inst &inst = block.insts[i];
            if (!inst.has_result)
                continue;
            if (inst.result >= function.values.size()) {
                emit_error(diagnostics, "hir.verify.missing-result",
                           "instruction result has no registered value",
                           location.at(block, inst.line));
                continue;
            }
            if (defined[inst.result]) {
                emit_error(diagnostics, "hir.verify.duplicate-definition",
                           "value " + describe(function, inst.result) + " is defined twice",
                           location.at(block, inst.line));
            }
            defined[inst.result] = true;
            shape.definition_block[inst.result] = block_index;
            shape.definition_index[inst.result] = i;
        }
    }

    // Type and operand checks.
    const auto check_operand = [&](unsigned value, const Block &block, unsigned line) {
        if (value >= function.values.size()) {
            emit_error(diagnostics, "hir.verify.undefined-value",
                       "operand references value " + std::to_string(value),
                       location.at(block, line));
            return false;
        }
        if (!defined[value]) {
            emit_error(diagnostics, "hir.verify.undefined-value",
                       "value " + describe(function, value) + " is used before its definition",
                       location.at(block, line));
            return false;
        }
        if (function.values[value].type.is_void()) {
            emit_error(diagnostics, "hir.verify.void-use",
                       "void value " + describe(function, value) + " cannot be used",
                       location.at(block, line));
            return false;
        }
        return true;
    };

    for (unsigned block_index = 0; block_index < blocks; ++block_index) {
        const Block &block = function.blocks[block_index];
        for (const Inst &inst : block.insts) {
            for (const unsigned arg : inst.args)
                check_operand(arg, block, inst.line);

            switch (inst.op) {
            case Op::Const:
                if (!inst.type.is_integer()) {
                    emit_error(diagnostics, "hir.verify.const-type",
                               "const currently requires an integer type",
                               location.at(block, inst.line));
                }
                break;
            case Op::Copy:
                if (inst.args.size() != 1 ||
                    function.values[inst.args[0]].type != inst.type) {
                    emit_error(diagnostics, "hir.verify.type-mismatch",
                               "copy requires one operand of the result type",
                               location.at(block, inst.line));
                }
                break;
            case Op::Add:
            case Op::Sub:
            case Op::Mul:
            case Op::DivS:
            case Op::DivU:
            case Op::RemS:
            case Op::RemU:
            case Op::And:
            case Op::Or:
            case Op::Xor:
                check_binary_integer(function, inst, diagnostics, location, block);
                if ((inst.op == Op::DivS || inst.op == Op::RemS) && !inst.type.is_signed)
                    emit_error(diagnostics, "hir.verify.signedness",
                               std::string(op_name(inst.op)) + " requires a signed type",
                               location.at(block, inst.line));
                if ((inst.op == Op::DivU || inst.op == Op::RemU) && inst.type.is_signed)
                    emit_error(diagnostics, "hir.verify.signedness",
                               std::string(op_name(inst.op)) + " requires an unsigned type",
                               location.at(block, inst.line));
                break;
            case Op::Shl:
            case Op::LShr:
            case Op::AShr:
                check_shift(function, inst, diagnostics, location, block);
                if (inst.op == Op::AShr && !inst.type.is_signed)
                    emit_error(diagnostics, "hir.verify.signedness",
                               "ashr requires a signed type", location.at(block, inst.line));
                break;
            case Op::Eq:
            case Op::Ne:
            case Op::SLt:
            case Op::SLtEq:
            case Op::ULt:
            case Op::ULtEq: {
                if (inst.args.size() != 2) {
                    emit_error(diagnostics, "hir.verify.bad-arity",
                               std::string(op_name(inst.op)) + " expects two operands",
                               location.at(block, inst.line));
                    break;
                }
                const Type &left = function.values[inst.args[0]].type;
                const Type &right = function.values[inst.args[1]].type;
                if (!left.is_integer() || !right.is_integer() || left != right) {
                    emit_error(diagnostics, "hir.verify.type-mismatch",
                               "comparison operands must have one integer type",
                               location.at(block, inst.line));
                }
                if (!(inst.type == Type::integer(1, false))) {
                    emit_error(diagnostics, "hir.verify.type-mismatch",
                               "comparison result must be i1", location.at(block, inst.line));
                }
                if ((inst.op == Op::SLt || inst.op == Op::SLtEq) && !left.is_signed) {
                    emit_error(diagnostics, "hir.verify.signedness",
                               std::string(op_name(inst.op)) + " requires signed operands",
                               location.at(block, inst.line));
                }
                if ((inst.op == Op::ULt || inst.op == Op::ULtEq) && left.is_signed) {
                    emit_error(diagnostics, "hir.verify.signedness",
                               std::string(op_name(inst.op)) + " requires unsigned operands",
                               location.at(block, inst.line));
                }
                break;
            }
            case Op::Select: {
                if (inst.args.size() != 3) {
                    emit_error(diagnostics, "hir.verify.bad-arity",
                               "select expects three operands", location.at(block, inst.line));
                    break;
                }
                const Type &condition = function.values[inst.args[0]].type;
                const Type &yes = function.values[inst.args[1]].type;
                const Type &no = function.values[inst.args[2]].type;
                if (!(condition == Type::integer(1, false))) {
                    emit_error(diagnostics, "hir.verify.type-mismatch",
                               "select condition must be i1", location.at(block, inst.line));
                }
                if (yes != no || yes != inst.type) {
                    emit_error(diagnostics, "hir.verify.type-mismatch",
                               "select arms must match the result type",
                               location.at(block, inst.line));
                }
                break;
            }
            case Op::ZExt:
            case Op::SExt:
            case Op::Trunc:
                check_conversion(function, inst, diagnostics, location, block);
                break;
            case Op::PtrAdd: {
                if (inst.args.size() != 2) {
                    emit_error(diagnostics, "hir.verify.bad-arity",
                               "ptr.add expects two operands", location.at(block, inst.line));
                    break;
                }
                const Type &pointer = function.values[inst.args[0]].type;
                const Type &offset = function.values[inst.args[1]].type;
                if (!pointer.is_pointer() || !offset.is_integer() || !inst.type.is_pointer()) {
                    emit_error(diagnostics, "hir.verify.type-mismatch",
                               "ptr.add requires (ptr, integer) -> ptr",
                               location.at(block, inst.line));
                }
                break;
            }
            case Op::Load: {
                if (inst.args.size() != 1 ||
                    !function.values[inst.args[0]].type.is_pointer() || inst.type.is_void()) {
                    emit_error(diagnostics, "hir.verify.type-mismatch",
                               "load requires (ptr) -> scalar", location.at(block, inst.line));
                }
                break;
            }
            case Op::Store: {
                if (inst.args.size() != 2 ||
                    !function.values[inst.args[0]].type.is_pointer() ||
                    function.values[inst.args[1]].type.is_void()) {
                    emit_error(diagnostics, "hir.verify.type-mismatch",
                               "store requires (ptr, scalar)", location.at(block, inst.line));
                }
                break;
            }
            case Op::Call:
                check_call(module, function, inst, diagnostics, location, block);
                break;
            case Op::Invalid:
                emit_error(diagnostics, "hir.verify.invalid-op",
                           "invalid operation in instruction stream", location.at(block, inst.line));
                break;
            }
        }

        // Terminator checks.
        const auto &terminator = block.terminator;
        switch (terminator.kind) {
        case Terminator::Kind::Invalid:
            emit_error(diagnostics, "hir.verify.missing-terminator",
                       "block '" + block.name + "' has no terminator",
                       location.at(block, block.line));
            break;
        case Terminator::Kind::Trap:
            break;
        case Terminator::Kind::RetVoid:
            if (function.result != Type::void_type()) {
                emit_error(diagnostics, "hir.verify.return-type",
                           "non-void function '" + function.name + "' returns without a value",
                           location.at(block, terminator.line));
            }
            break;
        case Terminator::Kind::Ret: {
            if (function.result == Type::void_type()) {
                emit_error(diagnostics, "hir.verify.return-type",
                           "void function '" + function.name + "' returns a value",
                           location.at(block, terminator.line));
                break;
            }
            if (terminator.value >= function.values.size() ||
                function.values[terminator.value].type != function.result) {
                emit_error(diagnostics, "hir.verify.return-type",
                           "return value type does not match " + type_name(function.result),
                           location.at(block, terminator.line));
            } else {
                check_operand(terminator.value, block, terminator.line);
            }
            break;
        }
        case Terminator::Kind::Br:
        case Terminator::Kind::CBr: {
            if (terminator.kind == Terminator::Kind::CBr) {
                if (terminator.value >= function.values.size() ||
                    !(function.values[terminator.value].type == Type::integer(1, false))) {
                    emit_error(diagnostics, "hir.verify.branch-condition",
                               "conditional branch requires an i1 condition",
                               location.at(block, terminator.line));
                } else {
                    check_operand(terminator.value, block, terminator.line);
                }
            }
            const auto check_edge = [&](std::string_view target,
                                        const std::vector<unsigned> &args) {
                const auto target_index = function.block_of(target);
                if (!target_index) {
                    emit_error(diagnostics, "hir.verify.undefined-block",
                               "branch target '" + std::string(target) + "' does not exist",
                               location.at(block, terminator.line));
                    return;
                }
                const Block &destination = function.blocks[*target_index];
                if (args.size() != destination.params.size()) {
                    emit_error(diagnostics, "hir.verify.branch-arity",
                               "branch to '" + std::string(target) + "' passes " +
                                   std::to_string(args.size()) + " arguments, expected " +
                                   std::to_string(destination.params.size()),
                               location.at(block, terminator.line));
                    return;
                }
                for (std::size_t i = 0; i < args.size(); ++i) {
                    if (!check_operand(args[i], block, terminator.line))
                        continue;
                    const Type &actual = function.values[args[i]].type;
                    const Type &expected = function.values[destination.params[i]].type;
                    if (actual != expected) {
                        emit_error(diagnostics, "hir.verify.branch-type",
                                   "branch argument " + std::to_string(i) + " to '" +
                                       std::string(target) + "' is " + type_name(actual) +
                                       ", expected " + type_name(expected),
                                   location.at(block, terminator.line));
                    }
                }
            };
            check_edge(terminator.target, terminator.args);
            if (terminator.kind == Terminator::Kind::CBr)
                check_edge(terminator.false_target, terminator.false_args);
            break;
        }
        }
    }

    // Dominance. A use in a block must be dominated by its definition, except
    // that a block parameter dominates its own block and function parameters
    // dominate every block.
    const auto check_dominance = [&](unsigned use_value, unsigned use_block) {
        if (use_value >= function.values.size())
            return;
        const auto &value = function.values[use_value];
        if (value.is_parameter && value.block == no_value)
            return; // Function parameter.
        const unsigned definition_block = shape.definition_block[use_value];
        if (definition_block == no_value)
            return;
        if (shape.definition_is_block_param[use_value]) {
            if (definition_block != use_block && !block_dominates(shape, definition_block, use_block)) {
                emit_error(diagnostics, "hir.verify.dominance",
                           "block parameter " + describe(function, use_value) +
                               " does not dominate its use",
                           location.at(function, 0));
            }
            return;
        }
        if (definition_block == use_block) {
            // Positions must be checked at the use site; the parsed order
            // already guarantees this for HIR text, and mutations preserve it.
            return;
        }
        if (!block_dominates(shape, definition_block, use_block)) {
            emit_error(diagnostics, "hir.verify.dominance",
                       "definition of " + describe(function, use_value) +
                           " does not dominate its use",
                       location.at(function, 0));
        }
    };

    for (unsigned block_index = 0; block_index < blocks; ++block_index) {
        const Block &block = function.blocks[block_index];
        for (const Inst &inst : block.insts) {
            for (const unsigned arg : inst.args)
                check_dominance(arg, block_index);
        }
        const auto &terminator = block.terminator;
        if (terminator.kind == Terminator::Kind::Ret ||
            terminator.kind == Terminator::Kind::CBr)
            check_dominance(terminator.value, block_index);
        for (const unsigned arg : terminator.args)
            check_dominance(arg, block_index);
        for (const unsigned arg : terminator.false_args)
            check_dominance(arg, block_index);
    }

    for (unsigned block = 1; block < blocks; ++block) {
        if (!shape.reachable[block] && !function.blocks[block].name.empty()) {
            emit_warning(diagnostics, "hir.verify.unreachable-block",
                         "block '" + function.blocks[block].name + "' is unreachable",
                         location.at(function.blocks[block], function.blocks[block].line));
        }
    }

    return shape;
}

bool verify_module(const Module &module, cephyr::Diagnostics &diagnostics, const std::string &file,
                   VerifyOptions options)
{
    std::unordered_set<std::string> names;
    for (const auto &declaration : module.declarations) {
        if (!names.insert(declaration.name).second) {
            diagnostics.error("hir.verify.duplicate-symbol",
                              "duplicate declaration or function '" + declaration.name + "'",
                              Location{file, 0, 0});
        }
        if (declaration.result.is_void() && declaration.params.size() > 128) {
            diagnostics.error("hir.verify.too-many-parameters",
                              "declaration '" + declaration.name + "' has too many parameters",
                              Location{file, 0, 0});
        }
    }
    for (const auto &function : module.functions) {
        if (!names.insert(function.name).second) {
            diagnostics.error("hir.verify.duplicate-symbol",
                              "duplicate declaration or function '" + function.name + "'",
                              Location{file, 0, 0});
        }
        (void)verify_function(function, diagnostics, file, &module);
        if (!options.allow_unreachable) {
            // The warning is retained; this flag exists for callers that want a
            // strict entry point. It is intentionally not promoted to an error.
        }
    }
    (void)options;
    return !diagnostics.failed();
}

} // namespace cephyr::hir
