#include <dynamo/ldynamo.hpp>
#include <dynamo/native_x86_64.hpp>

#include <qELF.hpp>

#include <algorithm>
#include <bit>
#include <locale>
#include <map>
#include <sstream>
#include <stdexcept>

namespace dynamo::native_x86_64 {
namespace {

using Ops = std::vector<RegisterVmOperation>;
using Symbols = std::map<std::string, const qbfd::Symbol *>;

constexpr std::size_t max_elf_bytes = 16 * 1024 * 1024;
constexpr std::size_t max_function_bytes = 256 * 1024;
constexpr std::size_t max_instructions = 4096;
constexpr std::size_t max_functions = 32;

enum class Kind { constant, add, sub, eq, jump, branch, ret, call, unsupported };
constexpr std::pair<std::string_view, Kind> bindings[] = {
    {"i64.const", Kind::constant}, {"i64.add.checked", Kind::add},
    {"i64.sub.checked", Kind::sub}, {"eq", Kind::eq}, {"jump", Kind::jump},
    {"branch", Kind::branch}, {"i64.return", Kind::ret}, {"i64.call", Kind::call}
};

Kind kind(const RegisterVmProfile &profile, std::string_view op) {
    for (const auto &[name, role] : profile.semantics)
        if (name == op)
            for (const auto &[semantic, k] : bindings)
                if (semantic == role) return k;
    return Kind::unsupported;
}

bool safe_symbol(std::string_view name) {
    const auto letter = [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
    };
    return !name.empty() && name.size() <= 120 && letter(name.front()) &&
           std::ranges::all_of(name, [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
}

std::string prefix(std::string_view entry) { return std::string(entry) + "__dynamo_"; }

std::size_t frame_size(const RegisterVmProfile &profile) {
    const auto alignment = LinuxSysV::stack_alignment;
    return (profile.register_count * LinuxSysV::slot_bytes + alignment - 1) & ~(alignment - 1);
}

std::string check_source(const Model &model, const RegisterVmProgram &source) {
    const auto checked = check_register_vm_program(model, source);
    if (checked.status != VmProgramStatus::verified) {
        const auto &d = checked.diagnostics.front();
        return d.code + (d.function ? " in " + *d.function : "") +
               (d.instruction ? " at instruction " + std::to_string(*d.instruction) : "") +
               ": " + d.message;
    }
    return {};
}

std::string slot(std::size_t reg) {
    return "-" + std::to_string((reg + 1) * LinuxSysV::slot_bytes) + "(%rbp)";
}

void emit_body(std::ostream &out, const RegisterVmProfile &profile, const Ops &ops,
               std::string_view symbol, const std::map<std::string, std::string> &names) {
    // Explicit rel32 local branch encodings make branch width independent of
    // assembler relaxation. The assembler still resolves labels and calls.
    const auto label = [&](std::size_t i) { return ".L" + std::string(symbol) + "_" + std::to_string(i); };
    const auto rel32 = [&](std::string_view encoding, std::string_view target) {
        out << "  .byte " << encoding << "\n  .long " << target << " - . - 4\n";
    };
    const auto trap = label(ops.size());
    out << ".section .text." << symbol << ",\"ax\",@progbits\n"
        << ".globl " << symbol << "\n.hidden " << symbol << "\n.type " << symbol << ",@function\n"
        << symbol << ":\n  pushq %rbp\n  movq %rsp,%rbp\n  subq $" << frame_size(profile) << ",%rsp\n";
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const auto &op = ops[i];
        const auto k = kind(profile, op.op);
        out << label(i) << ":\n";
        const auto load = [&](std::size_t arg, std::string_view reg) {
            out << "  movq " << slot(op.arguments[arg]) << "," << reg << '\n';
        };
        switch (k) {
            case Kind::constant:
                out << "  movabsq $" << *op.immediate << ",%rax\n";
                break;
            case Kind::add:
            case Kind::sub:
            case Kind::eq:
                load(0, "%rax");
                load(1, "%rcx");
                if (k == Kind::eq) {
                    out << "  cmpq %rcx,%rax\n  sete %al\n  movzbq %al,%rax\n";
                } else {
                    out << (k == Kind::add ? "  addq" : "  subq") << " %rcx,%rax\n";
                    rel32("0x0f,0x80", trap);
                }
                break;
            case Kind::jump:
                rel32("0xe9", label(op.targets[0]));
                break;
            case Kind::branch:
                load(0, "%rax");
                out << "  testq %rax,%rax\n";
                rel32("0x0f,0x85", label(op.targets[0]));
                rel32("0xe9", label(op.targets[1]));
                break;
            case Kind::ret:
                load(0, "%rax");
                out << "  leave\n  ret\n";
                break;
            case Kind::call:
                out << "  call " << names.at(*op.callee) << '\n';
                break;
            case Kind::unsupported:
                throw std::logic_error("unchecked native instruction");
        }
        if (op.destination)
            out << "  movq %rax," << slot(*op.destination) << '\n';
    }
    out << trap << ":\n  ud2\n.size " << symbol << ", .-" << symbol << '\n';
}

// The decoder reads the x86 forms accepted by this profile. It does not use
// assembly text, the original VM, or emitter-generated source maps. For keys
// representing local branches, values are symbol-relative byte offsets.
class BodyDecoder {
public:
    BodyDecoder(std::span<const std::uint8_t> bytes, const RegisterVmProfile &profile,
                const qbfd::ObjectFile &elf, const qbfd::Symbol &symbol,
                const Symbols &symbols, std::string_view entry, std::string_view ir,
                std::vector<qbfd::Relocation> relocs, std::uint64_t section_offset)
        : bytes_(bytes), profile_(profile), elf_(elf), symbol_(symbol), symbols_(symbols),
          entry_(entry), ir_(ir), section_offset_(section_offset) {
        for (const auto &r : relocs) {
            if (r.offset >= section_offset_ && r.offset - section_offset_ < bytes_.size()) {
                if (!relocs_.emplace(r.offset - section_offset_, r).second)
                    fail("ambiguous relocation");
            } else if (r.offset < section_offset_ &&
                       section_offset_ - r.offset < (r.bitSize ? r.bitSize / 8u : 8u)) {
                fail("relocation overlaps function boundary");
            }
        }
    }

    Ops decode() {
        require({0x55, 0x48, 0x89, 0xe5, 0x48});
        std::size_t immediate_width = 1;
        if (!take({0x83, 0xec})) {
            require({0x81, 0xec});
            immediate_width = 4;
        }
        if (!std::cmp_equal(number_signed(immediate_width), frame_size(profile_)))
            fail("wrong frame layout");
        Ops ops;
        std::map<std::size_t, std::size_t> offsets;
        while (bytes_.size() - pc_ > 2) {
            start_ = pc_;
            if (ops.size() == max_instructions) fail("instruction limit exceeded");
            offsets.emplace(pc_, ops.size());
            ops.push_back(instruction());
        }
        const auto trap = pc_;
        require({0x0f, 0x0b});
        if (pc_ != bytes_.size() || !relocs_.empty()) fail("unexpected bytes or relocation");
        for (auto target : overflows_)
            if (target != trap) fail("overflow edge does not target UD2", target);
        for (auto &op : ops) {
            for (auto &target : op.targets) {
                const auto found = offsets.find(target);
                if (found == offsets.end()) fail("edge does not target an instruction boundary", target);
                target = found->second;
            }
        }
        return ops;
    }

private:
    [[noreturn]] void fail(std::string message, std::optional<std::size_t> offset = {}) const {
        throw std::invalid_argument(symbol_.name + "+0x" + hexadecimal(offset.value_or(start_)) + ": " + message);
    }

    static std::string hexadecimal(std::size_t n) {
        std::ostringstream s;
        s << std::hex << n;
        return s.str();
    }

    bool take(std::initializer_list<std::uint8_t> form) {
        if (form.size() > bytes_.size() - pc_ ||
            !std::equal(form.begin(), form.end(), bytes_.begin() + pc_))
            return false;
        pc_ += form.size();
        return true;
    }

    void require(std::initializer_list<std::uint8_t> form) {
        if (!take(form)) fail("unsupported or truncated instruction");
    }

    std::uint64_t number(std::size_t size) {
        if (size > bytes_.size() - pc_) fail("truncated immediate");
        std::uint64_t result = 0;
        for (std::size_t i = 0; i < size; ++i)
            result |= std::uint64_t(bytes_[pc_++]) << (8 * i);
        return result;
    }

    std::int64_t number_signed(std::size_t size) {
        const auto bits = number(size);
        if (size == 1) return std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(bits));
        return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(bits));
    }

    std::size_t relative() {
        const auto disp = number_signed(4);
        const auto target = static_cast<std::int64_t>(pc_) + disp;
        if (target < 0 || !std::cmp_less(target, bytes_.size())) fail("local edge leaves function");
        return static_cast<std::size_t>(target);
    }

    std::optional<std::size_t> frame_operand(std::uint8_t opcode, std::uint8_t reg) {
        const auto base = static_cast<std::uint8_t>(0x45 | (reg << 3));
        std::size_t width = 1;
        if (!take({0x48, opcode, base})) {
            if (!take({0x48, opcode, static_cast<std::uint8_t>(base + 0x40)})) return {};
            width = 4;
        }
        const auto bytes = -number_signed(width);
        if (bytes <= 0 || bytes % LinuxSysV::slot_bytes || std::cmp_greater(bytes, frame_size(profile_)) ||
            std::cmp_greater(bytes / LinuxSysV::slot_bytes, profile_.register_count))
            fail("access outside a VM frame slot");
        return static_cast<std::size_t>(bytes / LinuxSysV::slot_bytes - 1);
    }

    std::size_t need_slot(std::uint8_t opcode, std::uint8_t reg) {
        const auto result = frame_operand(opcode, reg);
        if (!result) fail("expected frame slot operand");
        return *result;
    }

    std::string call_target() {
        const auto relocation = relocs_.find(pc_);
        const auto disp = number_signed(4);
        const qbfd::Symbol *target = nullptr;
        if (elf_.fileType() == qbfd::FileType::Relocatable && relocation != relocs_.end()) {
            const auto &r = relocation->second;
            if (disp != 0 || !r.hasAddend || r.addend != -4 || !r.symbol || r.dynamicSymbol ||
                (r.nativeType != 2 && r.nativeType != 4))
                fail("unsupported call relocation");
            for (const auto &[name, s] : symbols_)
                if (s->index == *r.symbol) target = s;
            relocs_.erase(relocation);
        } else {
            // Same-section calls in ET_REL (including direct recursion) can
            // already be resolved by the assembler.
            const auto delta = static_cast<std::int64_t>(pc_) + disp;
            for (const auto &[name, s] : symbols_) {
                if (elf_.fileType() == qbfd::FileType::Relocatable && s->section != symbol_.section)
                    continue;
                const auto distance = delta < 0 ? static_cast<std::uint64_t>(-delta) :
                                                  static_cast<std::uint64_t>(delta);
                if ((delta < 0 && symbol_.value >= distance && s->value == symbol_.value - distance) ||
                    (delta >= 0 && s->value >= symbol_.value && s->value - symbol_.value == distance)) {
                    if (target) fail("ambiguous call address");
                    target = s;
                }
            }
        }
        if (!target) fail("call does not target a selected function entry");
        if (target->name == entry_) return std::string(ir_);
        return target->name.substr(prefix(entry_).size());
    }

    std::string op_name(Kind k) const {
        for (const auto &[name, role] : profile_.semantics)
            if (kind(profile_, name) == k) return name;
        fail("decoded operation has no binding in the VM model");
    }

    RegisterVmOperation instruction() {
        RegisterVmOperation op;
        Kind k;
        if (take({0x48, 0xb8})) {
            k = Kind::constant;
            op.immediate = std::bit_cast<std::int64_t>(number(8));
        } else if (take({0xe9})) {
            k = Kind::jump;
            op.targets = {relative()};
        } else if (take({0xe8})) {
            k = Kind::call;
            op.callee = call_target();
        } else {
            op.arguments = {need_slot(0x8b, 0)};
            if (take({0xc9, 0xc3})) {
                k = Kind::ret;
            } else if (take({0x48, 0x85, 0xc0, 0x0f, 0x85})) {
                k = Kind::branch;
                op.targets.push_back(relative());
                require({0xe9});
                op.targets.push_back(relative());
            } else {
                op.arguments.push_back(need_slot(0x8b, 1));
                if (take({0x48, 0x39, 0xc8, 0x0f, 0x94, 0xc0, 0x48, 0x0f, 0xb6, 0xc0})) {
                    k = Kind::eq;
                } else {
                    if (take({0x48, 0x01, 0xc8})) k = Kind::add;
                    else if (take({0x48, 0x29, 0xc8})) k = Kind::sub;
                    else fail("unsupported arithmetic encoding");
                    require({0x0f, 0x80});
                    overflows_.push_back(relative());
                }
            }
        }
        if (k != Kind::jump && k != Kind::branch && k != Kind::ret)
            op.destination = need_slot(0x89, 0);
        op.op = op_name(k);
        return op;
    }

    std::span<const std::uint8_t> bytes_;
    const RegisterVmProfile &profile_;
    const qbfd::ObjectFile &elf_;
    const qbfd::Symbol &symbol_;
    const Symbols &symbols_;
    std::string_view entry_, ir_;
    std::uint64_t section_offset_;
    std::map<std::size_t, qbfd::Relocation> relocs_;
    std::vector<std::size_t> overflows_;
    std::size_t pc_ = 0, start_ = 0;
};

bool same_operation(const RegisterVmProfile &profile, const RegisterVmOperation &a,
                    const RegisterVmOperation &b) {
    return kind(profile, a.op) == kind(profile, b.op) && a.destination == b.destination &&
           a.arguments == b.arguments && a.immediate == b.immediate && a.targets == b.targets &&
           a.cell == b.cell && a.callee == b.callee;
}

std::string compare(const RegisterVmProfile &profile, const Ops &a, const Ops &b,
                    std::string_view name) {
    if (a.size() != b.size()) return std::string(name) + ": instruction counts differ";
    for (std::size_t i = 0; i < a.size(); ++i)
        if (!same_operation(profile, a[i], b[i]))
            return std::string(name) + ": decoded operation differs at VM instruction " + std::to_string(i);
    return {};
}

bool executable_mapping(const qbfd::ObjectFile &elf, const qbfd::Symbol &symbol,
                        std::uint64_t file_offset) {
    bool matched = false;
    for (const auto &segment : elf.segments()) {
        if (segment.nativeType != 1 || !segment.memSize) continue; // PT_LOAD
        // Check every load mapping that intersects the function range, even
        // when that mapping covers only a prefix or suffix.
        if (segment.vaddr > symbol.value && segment.vaddr - symbol.value >= symbol.size) continue;
        if (segment.vaddr <= symbol.value && symbol.value - segment.vaddr >= segment.memSize) continue;
        if (matched || segment.vaddr > symbol.value ||
            (segment.flags & (qbfd::seg::Write | qbfd::seg::Exec)) != qbfd::seg::Exec)
            return false;
        const auto delta = symbol.value - segment.vaddr;
        if (delta > segment.fileSize || symbol.size > segment.fileSize - delta ||
            symbol.size > segment.memSize - delta || file_offset < segment.fileOffset ||
            file_offset - segment.fileOffset != delta)
            return false;
        matched = true;
    }
    return matched;
}

} // namespace

Assembly emit_assembly(const Model &model, const RegisterVmProgram &program,
                       std::string_view entry_symbol) {
    if (!safe_symbol(entry_symbol)) return {{}, "invalid entry symbol"};
    if (auto error = check_source(model, program); !error.empty()) return {{}, std::move(error)};
    std::map<std::string, std::string> names{{program.ir, std::string(entry_symbol)}};
    for (const auto &f : program.functions) {
        if (!safe_symbol(f.name)) return {{}, "unsupported native function name: " + f.name};
        names.emplace(f.name, prefix(entry_symbol) + f.name);
    }
    const auto &profile = *model.register_vm_profile();
    const auto supported = [&](const Ops &ops, std::string_view function) -> std::string {
        for (std::size_t i = 0; i < ops.size(); ++i)
            if (kind(profile, ops[i].op) == Kind::unsupported)
                return std::string(function) + ": unsupported native operation at instruction " + std::to_string(i);
        return {};
    };
    if (auto error = supported(program.instructions, program.ir); !error.empty()) return {{}, std::move(error)};
    for (const auto &f : program.functions)
        if (auto error = supported(f.instructions, f.name); !error.empty()) return {{}, std::move(error)};
    if (!program.memory.empty()) return {{}, "native VM memory layout is unsupported"};
    const auto run = check_register_vm_program(model, program, LinuxSysV::step_budget);
    if (run.status != VmProgramStatus::returned) {
        std::string error = "closed VM execution did not return within the target profile";
        if (!run.diagnostics.empty()) {
            const auto &where = run.diagnostics.front();
            if (where.function) error += " in " + *where.function;
            if (where.instruction) error += " at instruction " + std::to_string(*where.instruction);
            error += ": " + where.message;
        }
        return {{}, std::move(error)};
    }
    std::ostringstream out;
    out.imbue(std::locale::classic());
    emit_body(out, profile, program.instructions, entry_symbol, names);
    for (const auto &f : program.functions) emit_body(out, profile, f.instructions, names.at(f.name), names);
    out << ".section .note.GNU-stack,\"\",@progbits\n";
    return {out.str(), {}};
}

Lift lift_elf(const Model &model, std::span<const std::uint8_t> bytes, std::string_view entry_symbol) {
    const auto *profile = model.register_vm_profile();
    if (!profile || profile->register_count == 0 || profile->register_count > 1024 ||
        !safe_symbol(entry_symbol) || bytes.size() > max_elf_bytes)
        return {{}, "unsupported VM profile, entry symbol or ELF size"};
    const auto object = qbfd::elf::ELFFile::open(bytes, {});
    if (!object) return {{}, object.error().message};
    const auto &elf = **object;
    const bool relocatable = elf.fileType() == qbfd::FileType::Relocatable;
    if (!elf.is64Bit() || elf.arch() != qbfd::Arch::X86_64 || elf.endian() != qbfd::Endian::Little ||
        (!relocatable && elf.fileType() != qbfd::FileType::Executable))
        return {{}, "expected ELF64 little-endian x86-64 ET_REL or ET_EXEC"};

    Symbols symbols;
    const auto local_prefix = prefix(entry_symbol);
    for (const auto &s : elf.symbols()) {
        if (s.name != entry_symbol && !std::string_view(s.name).starts_with(local_prefix)) continue;
        if (s.kind != qbfd::SymbolKind::Function || !s.section || !s.size ||
            s.size > max_function_bytes || *s.section >= elf.sections().size() ||
            (relocatable && s.binding != qbfd::SymbolBinding::Local && !(s.flags & qbfd::sym::Hidden)) ||
            !symbols.emplace(s.name, &s).second)
            return {{}, "invalid or ambiguous native function symbol: " + s.name};
    }
    if (!symbols.contains(std::string(entry_symbol)) || symbols.size() > max_functions)
        return {{}, "missing entry symbol or too many native functions"};

    RegisterVmProgram result;
    result.ir = model.name();
    try {
        for (const auto &[name, s] : symbols) {
            const auto &section = elf.sections().at(*s->section);
            const auto contents = elf.sectionContents(section);
            const auto base = relocatable ? 0 : section.vma;
            if (!contents || (section.flags & (qbfd::sec::Exec | qbfd::sec::Alloc | qbfd::sec::Writable)) !=
                                  (qbfd::sec::Exec | qbfd::sec::Alloc) ||
                s->value < base || s->value - base > contents->size() ||
                s->size > contents->size() - (s->value - base))
                return {{}, "invalid function section or range: " + name};
            for (const auto &[other_name, other] : symbols) {
                if (s != other && s->section == other->section && other->value >= s->value &&
                    other->value - s->value < s->size)
                    return {{}, "overlapping function symbols: " + name + " and " + other_name};
            }
            const auto offset = s->value - base;
            if (!relocatable && !executable_mapping(elf, *s, section.fileOffset + offset))
                return {{}, "function lacks a unique executable load mapping: " + name};
            const auto relocations = elf.relocations(section);
            if (!relocations) return {{}, relocations.error().message};
            auto instructions = BodyDecoder(contents->subspan(offset, s->size), *profile, elf,
                                            *s, symbols, entry_symbol, result.ir, *relocations, offset).decode();
            if (name == entry_symbol) result.instructions = std::move(instructions);
            else {
                auto fn = name.substr(local_prefix.size());
                if (!safe_symbol(fn) || fn == result.ir) return {{}, "invalid lifted function name: " + fn};
                result.functions.push_back({std::move(fn), std::move(instructions)});
            }
        }
    } catch (const std::invalid_argument &error) {
        return {{}, error.what()};
    }
    if (auto error = check_source(model, result); !error.empty()) return {{}, std::move(error)};
    return {std::move(result), {}};
}

Validation validate_elf(const Model &model, const RegisterVmProgram &source,
                       std::span<const std::uint8_t> bytes, std::string_view entry_symbol) {
    if (auto error = check_source(model, source); !error.empty()) return {false, {}, std::move(error)};
    const auto lifted = lift_elf(model, bytes, entry_symbol);
    if (!lifted.program) return {false, {}, lifted.error};
    auto candidate = *lifted.program;
    candidate.call_depth = source.call_depth;
    const auto &profile = *model.register_vm_profile();
    if (!source.memory.empty() || source.functions.size() != candidate.functions.size())
        return {false, {}, "function counts or memory layout differ"};
    if (auto error = compare(profile, source.instructions, candidate.instructions, source.ir); !error.empty())
        return {false, {}, std::move(error)};
    for (const auto &f : source.functions) {
        const auto found = std::ranges::find(candidate.functions, f.name, &RegisterVmFunction::name);
        if (found == candidate.functions.end()) return {false, {}, "missing lifted function: " + f.name};
        if (auto error = compare(profile, f.instructions, found->instructions, f.name); !error.empty())
            return {false, {}, std::move(error)};
    }
    const auto a = check_register_vm_program(model, source, LinuxSysV::step_budget);
    const auto b = check_register_vm_program(model, candidate, LinuxSysV::step_budget);
    if (a.status != VmProgramStatus::returned || b.status != VmProgramStatus::returned || a.value != b.value)
        return {false, {}, "source and lifted VM did not return an identical value"};
    return {true, a.value, {}};
}

} // namespace dynamo::native_x86_64
