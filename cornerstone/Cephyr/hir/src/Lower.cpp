#include <cephyr/hir/Lower.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace cephyr::hir {
namespace {

constexpr unsigned no_value = std::numeric_limits<unsigned>::max();

std::string symbol_name(std::string_view name)
{
    if (!name.empty() && name.front() == '@')
        return std::string(name.substr(1));
    return std::string(name);
}

std::string mir_type(const Type &type)
{
    switch (type.kind) {
    case Type::Kind::Ptr:
    case Type::Kind::FuncPtr:
        return "ptr";
    case Type::Kind::F32:
        return "f32";
    case Type::Kind::F64:
        return "f64";
    case Type::Kind::Int:
        return "i64";
    case Type::Kind::Void:
        return "void";
    }
    return "i64";
}

struct FunctionLower {
    const Function &function;
    std::vector<unsigned> map;
    std::vector<std::string> types;
    std::vector<std::vector<std::string>> block_lines;
    std::vector<std::string> entry_prefix;
    std::vector<std::string> errors;
    std::unordered_map<unsigned, std::uint64_t> constants;

    explicit FunctionLower(const Function &function) : function(function)
    {
        map.assign(function.values.size(), no_value);
        unsigned next = 0;
        for (const unsigned parameter : function.params)
            map[parameter] = next++;
        for (unsigned value = 0; value < function.values.size(); ++value) {
            if (map[value] == no_value)
                map[value] = next++;
        }
        types.resize(next);
        for (unsigned value = 0; value < function.values.size(); ++value) {
            if (map[value] != no_value)
                types[map[value]] = mir_type(function.values[value].type);
        }
        block_lines.resize(function.blocks.size());
        for (const auto &block : function.blocks) {
            for (const auto &inst : block.insts) {
                if (inst.op == Op::Const && inst.has_result)
                    constants[inst.result] = normalize_constant(inst.type, inst.imm);
            }
        }
    }

    unsigned temp(const Type &type = Type::integer(64, false))
    {
        const unsigned id = static_cast<unsigned>(types.size());
        types.push_back(mir_type(type));
        return id;
    }

    std::string id(unsigned value) const { return std::to_string(value); }
    std::string mid(unsigned value) const
    {
        return value < map.size() && map[value] != no_value ? std::to_string(map[value])
                                                            : "-";
    }

    void emit(unsigned block, std::string line)
    {
        block_lines[block].push_back(std::move(line));
    }

    void normalize_into(unsigned dst, unsigned source, const Type &type, unsigned block)
    {
        const unsigned bits = type.storage_bits();
        if (bits == 0 || bits >= 64)
            return;
        emit(block, std::string(type.is_signed ? "sext " : "trunc ") + id(dst) + " " +
                        id(source) + " " + std::to_string(bits));
    }

    void emit_arithmetic(Op op, unsigned block, const Inst &inst)
    {
        const unsigned dst = map[inst.result];
        const unsigned left = map[inst.args[0]];
        const unsigned right = map[inst.args[1]];
        const char *name = op_name(op);
        if (op == Op::DivS)
            name = "div_s";
        else if (op == Op::DivU)
            name = "div_u";
        else if (op == Op::RemS)
            name = "rem_s";
        else if (op == Op::RemU)
            name = "rem_u";
        if (inst.type.storage_bits() < 64) {
            const unsigned tmp = temp();
            emit(block, std::string(name) + " " + id(tmp) + " " + id(left) + " " + id(right));
            normalize_into(dst, tmp, inst.type, block);
        } else {
            emit(block, std::string(name) + " " + id(dst) + " " + id(left) + " " + id(right));
        }
    }

    void emit_shift(Op op, unsigned block, const Inst &inst)
    {
        const unsigned dst = map[inst.result];
        const unsigned value = map[inst.args[0]];
        const unsigned count = map[inst.args[1]];
        const unsigned width = inst.type.storage_bits() == 0 ? 64 : inst.type.storage_bits();
        const char *name = op == Op::Shl ? "shl" : op == Op::LShr ? "lshr" : "ashr";
        unsigned shift = no_value;
        const auto known = constants.find(inst.args[1]);
        if (known != constants.end() && known->second < width) {
            // The constant already has a MachineIR value; reuse it instead of
            // materializing another literal. The verifier sees a valid ID.
            shift = count;
        } else {
            const unsigned mask = temp();
            emit(block, "const " + id(mask) + " " + std::to_string(width - 1));
            shift = temp();
            emit(block, "and " + id(shift) + " " + id(count) + " " + id(mask));
        }
        if (width < 64) {
            const unsigned tmp = temp();
            emit(block, std::string(name) + " " + id(tmp) + " " + id(value) + " " + id(shift));
            normalize_into(dst, tmp, inst.type, block);
        } else {
            emit(block, std::string(name) + " " + id(dst) + " " + id(value) + " " + id(shift));
        }
    }

    void emit_compare(Op op, unsigned block, const Inst &inst)
    {
        const unsigned dst = map[inst.result];
        const unsigned left = map[inst.args[0]];
        const unsigned right = map[inst.args[1]];
        if (op == Op::Eq || op == Op::SLt || op == Op::ULt) {
            const char *name = op == Op::Eq ? "eq" : op == Op::SLt ? "slt" : "ult";
            emit(block, std::string(name) + " " + id(dst) + " " + id(left) + " " + id(right));
            return;
        }
        const unsigned one = temp();
        emit(block, "const " + id(one) + " 1");
        const unsigned predicate = temp();
        if (op == Op::Ne) {
            emit(block, "eq " + id(predicate) + " " + id(left) + " " + id(right));
        } else if (op == Op::SLtEq) {
            emit(block, "slt " + id(predicate) + " " + id(right) + " " + id(left));
        } else {
            emit(block, "ult " + id(predicate) + " " + id(right) + " " + id(left));
        }
        emit(block, "xor " + id(dst) + " " + id(predicate) + " " + id(one));
    }

    void emit_select(unsigned block, const Inst &inst)
    {
        const unsigned dst = map[inst.result];
        const unsigned condition = map[inst.args[0]];
        const unsigned yes = map[inst.args[1]];
        const unsigned no = map[inst.args[2]];
        const auto known = constants.find(inst.args[0]);
        if (known != constants.end()) {
            emit(block, "copy " + id(dst) + " " + (known->second != 0 ? id(yes) : id(no)));
            return;
        }
        const unsigned zero = temp();
        emit(block, "const " + id(zero) + " 0");
        const unsigned negated = temp();
        emit(block, "sub " + id(negated) + " " + id(zero) + " " + id(condition));
        const unsigned difference = temp();
        emit(block, "xor " + id(difference) + " " + id(yes) + " " + id(no));
        const unsigned masked = temp();
        emit(block, "and " + id(masked) + " " + id(difference) + " " + id(negated));
        const unsigned result = temp();
        emit(block, "xor " + id(result) + " " + id(no) + " " + id(masked));
        normalize_into(dst, result, inst.type, block);
    }

    void emit_load(unsigned block, const Inst &inst)
    {
        const unsigned dst = map[inst.result];
        const unsigned pointer = map[inst.args[0]];
        const Type &type = inst.type;
        if (type.is_pointer()) {
            emit(block, "load_ptr " + id(dst) + " " + id(pointer) + " 0");
            return;
        }
        if (type.kind == Type::Kind::F32 || type.kind == Type::Kind::F64) {
            emit(block, "fload " + id(dst) + " " + id(pointer) + " 0");
            return;
        }
        if (type.storage_bits() == 64) {
            emit(block, "load " + id(dst) + " " + id(pointer) + " 0");
            return;
        }
        if (type.bits < 8) {
            const unsigned tmp = temp();
            emit(block, "load_u8 " + id(tmp) + " " + id(pointer) + " 0");
            emit(block, "trunc " + id(dst) + " " + id(tmp) + " " +
                            std::to_string(type.bits));
            return;
        }
        const char *name = type.is_signed ? (type.bits == 8 ? "load_s8" : type.bits == 16
                                                                       ? "load_s16"
                                                                       : "load_s32")
                                          : (type.bits == 8 ? "load_u8" : type.bits == 16
                                                                       ? "load_u16"
                                                                       : "load_u32");
        emit(block, std::string(name) + " " + id(dst) + " " + id(pointer) + " 0");
    }

    void emit_store(unsigned block, const Inst &inst)
    {
        const unsigned pointer = map[inst.args[0]];
        const unsigned value = map[inst.args[1]];
        const Type &type = function.values[inst.args[1]].type;
        if (type.is_pointer()) {
            emit(block, "store_ptr " + id(pointer) + " " + id(value) + " 0");
            return;
        }
        if (type.kind == Type::Kind::F32 || type.kind == Type::Kind::F64) {
            emit(block, "fstore " + id(pointer) + " " + id(value) + " 0");
            return;
        }
        if (type.storage_bits() == 64) {
            emit(block, "store " + id(pointer) + " " + id(value) + " 0");
            return;
        }
        const char *name = type.bits == 8 ? "store8" : type.bits == 16 ? "store16" : "store32";
        emit(block, std::string(name) + " " + id(pointer) + " " + id(value) + " 0");
    }

    void lower_inst(unsigned block, const Inst &inst)
    {
        switch (inst.op) {
        case Op::Const: {
            if (inst.type.kind == Type::Kind::F32 || inst.type.kind == Type::Kind::F64) {
                emit(block, "fconst " + id(map[inst.result]) + " " +
                                std::to_string(inst.imm));
            } else {
                const std::uint64_t bits =
                    inst.type.is_signed
                        ? static_cast<std::uint64_t>(constant_as_signed(inst.type, inst.imm))
                        : normalize_constant(inst.type, inst.imm);
                emit(block, "const " + id(map[inst.result]) + " " + std::to_string(bits));
            }
            break;
        }
        case Op::Copy:
            emit(block, "copy " + id(map[inst.result]) + " " + mid(inst.args[0]));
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
            emit_arithmetic(inst.op, block, inst);
            break;
        case Op::Shl:
        case Op::LShr:
        case Op::AShr:
            emit_shift(inst.op, block, inst);
            break;
        case Op::Eq:
        case Op::Ne:
        case Op::SLt:
        case Op::SLtEq:
        case Op::ULt:
        case Op::ULtEq:
            emit_compare(inst.op, block, inst);
            break;
        case Op::Select:
            if (inst.type.is_integer()) {
                emit_select(block, inst);
            } else {
                errors.push_back("select is only lowered for integer types");
            }
            break;
        case Op::ZExt:
            emit(block, "zext " + id(map[inst.result]) + " " + mid(inst.args[0]) + " " +
                            std::to_string(function.values[inst.args[0]].type.storage_bits()));
            break;
        case Op::SExt:
            emit(block, "sext " + id(map[inst.result]) + " " + mid(inst.args[0]) + " " +
                            std::to_string(function.values[inst.args[0]].type.storage_bits()));
            break;
        case Op::Trunc:
            if (inst.type.is_signed)
                emit(block, "sext " + id(map[inst.result]) + " " + mid(inst.args[0]) + " " +
                                std::to_string(inst.type.storage_bits()));
            else
                emit(block, "trunc " + id(map[inst.result]) + " " + mid(inst.args[0]) + " " +
                                std::to_string(inst.type.storage_bits()));
            break;
        case Op::PtrAdd:
            emit(block, "ptr_add " + id(map[inst.result]) + " " + mid(inst.args[0]) + " " +
                            mid(inst.args[1]));
            break;
        case Op::Load:
            emit_load(block, inst);
            break;
        case Op::Store:
            emit_store(block, inst);
            break;
        case Op::Call: {
            std::string line = "call ";
            line += inst.has_result ? id(map[inst.result]) : "-";
            line += ' ';
            line += symbol_name(inst.symbol);
            line += ' ';
            line += std::to_string(inst.args.size());
            for (const unsigned arg : inst.args) {
                line += ' ';
                line += mid(arg);
            }
            emit(block, std::move(line));
            break;
        }
        case Op::Invalid:
            errors.push_back("invalid operation");
            break;
        }
    }

    bool lower_block(unsigned block_index)
    {
        const Block &block = function.blocks[block_index];
        for (const auto &inst : block.insts)
            lower_inst(block_index, inst);
        const auto &term = block.terminator;
        switch (term.kind) {
        case Terminator::Kind::Ret:
            emit(block_index, "ret " + mid(term.value));
            break;
        case Terminator::Kind::RetVoid:
        case Terminator::Kind::Invalid:
            emit(block_index, "ret -");
            break;
        case Terminator::Kind::Br: {
            std::string line = "br " + std::to_string(function.block_of(term.target).value_or(0)) +
                               " " + std::to_string(term.args.size());
            for (const unsigned arg : term.args) {
                line += ' ';
                line += mid(arg);
            }
            emit(block_index, std::move(line));
            break;
        }
        case Terminator::Kind::CBr: {
            std::string line = "cbr " + mid(term.value) + " " +
                               std::to_string(function.block_of(term.target).value_or(0)) + " " +
                               std::to_string(term.args.size());
            for (const unsigned arg : term.args) {
                line += ' ';
                line += mid(arg);
            }
            line += ' ';
            line += std::to_string(function.block_of(term.false_target).value_or(0));
            line += ' ';
            line += std::to_string(term.false_args.size());
            for (const unsigned arg : term.false_args) {
                line += ' ';
                line += mid(arg);
            }
            emit(block_index, std::move(line));
            break;
        }
        case Terminator::Kind::Trap:
            emit(block_index, "trap");
            break;
        }
        return true;
    }

    std::string finish() const
    {
        std::ostringstream out;
        out << "function " << symbol_name(function.name) << ' ' << mir_type(function.result)
            << ' ' << function.params.size() << ' ' << types.size() << ' '
            << function.blocks.size() << " 0\n";
        out << "types";
        for (const auto &type : types)
            out << ' ' << type;
        out << '\n';
        for (unsigned b = 0; b < function.blocks.size(); ++b) {
            const auto &block = function.blocks[b];
            (void)b;
            const std::size_t instruction_count =
                block_lines[b].empty() ? 0 : block_lines[b].size() - 1;
            out << "block " << block.params.size() << ' ' << instruction_count << '\n';
            out << "params";
            for (const unsigned param : block.params)
                out << ' ' << mid(param);
            out << '\n';
            for (const auto &line : block_lines[b])
                out << line << '\n';
        }
        return out.str();
    }
};

} // namespace

bool lower_to_mir(const Module &module, LowerResult &result, cephyr::Diagnostics &diagnostics,
                  const std::string &file)
{
    result = LowerResult{};
    std::ostringstream out;
    unsigned imports = 0;
    for (const auto &declaration : module.declarations) {
        if (module.find_function(declaration.name))
            continue;
        ++imports;
    }
    out << "archon-mir 1\n";
    out << "module " << module.functions.size() << ' ' << imports << " 0\n";

    for (const auto &function : module.functions) {
        FunctionLower lower(function);
        // Narrow ABI parameters are canonicalized once at entry. The original
        // MIR parameter IDs stay untouched; body uses bind to the normalized
        // value.
        for (unsigned i = 0; i < function.params.size(); ++i) {
            const unsigned hid = function.params[i];
            const Type &type = function.values[hid].type;
            if (type.is_integer() && type.storage_bits() > 0 && type.storage_bits() < 64) {
                const unsigned normalized = lower.temp();
                lower.map[hid] = normalized;
                lower.entry_prefix.push_back(std::string(type.is_signed ? "sext " : "trunc ") +
                                             lower.id(normalized) + " " +
                                             std::to_string(i) + " " +
                                             std::to_string(type.storage_bits()));
            }
        }
        for (unsigned b = 0; b < function.blocks.size(); ++b) {
            if (!lower.lower_block(b)) {
                diagnostics.error("hir.lower.block", "failed to lower block '" +
                                      function.blocks[b].name + "'",
                                  Location{file, function.blocks[b].line, 0});
                return false;
            }
        }
        for (const auto &error : lower.errors) {
            diagnostics.error("hir.lower.unsupported", error, Location{file, 0, 0});
        }
        if (!lower.errors.empty())
            return false;
        // Entry normalizations precede the scheduled entry instructions.
        if (!lower.entry_prefix.empty()) {
            auto &lines = lower.block_lines[0];
            lines.insert(lines.begin(), lower.entry_prefix.begin(), lower.entry_prefix.end());
        }
        out << lower.finish();
        result.values += static_cast<unsigned>(lower.types.size());
        result.blocks += static_cast<unsigned>(function.blocks.size());
        result.instructions += 0;
        for (const auto &block : lower.block_lines)
            result.instructions += static_cast<unsigned>(block.size());
    }
    // Archon MIR orders function definitions before imports.
    for (const auto &declaration : module.declarations) {
        if (module.find_function(declaration.name))
            continue;
        out << "import " << symbol_name(declaration.name) << ' ' << mir_type(declaration.result)
            << ' ' << declaration.params.size();
        for (const auto &parameter : declaration.params)
            out << ' ' << mir_type(parameter);
        out << '\n';
    }
    out << "end\n";
    result.mir = out.str();
    result.mir_bytes = static_cast<unsigned>(result.mir.size());
    result.functions = static_cast<unsigned>(module.functions.size());
    result.imports = imports;
    result.ok = true;
    return true;
}

} // namespace cephyr::hir
