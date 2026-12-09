#include "wasm_backend.hpp"
#include "limestone/wasmutils/WASM-Validate.hpp"
#include "limestone/wasmutils/WAT-Print.hpp"

#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace cephyr::detail {
namespace {

namespace core = limestone::wasmutils::core;

bool scalar(const CType &type)
{
    return type.integer() && !type.is_atomic && !type.is_volatile &&
        (type.bits == 1 || type.bits == 8 || type.bits == 16 ||
         type.bits == 32 || type.bits == 64);
}

core::Type wasm_type(const CType &type)
{
    return type.bits == 64 ? core::Type::i64 : core::Type::i32;
}

struct Unsupported : std::runtime_error {
    Node *at;
    Unsupported(Node *node, std::string reason) : std::runtime_error(std::move(reason)), at(node) {}
};

class Operands {
public:
    explicit Operands(const Instruction &inst) : inst_(inst), remaining_(inst.operands) {}
    std::string_view word()
    {
        const auto first = remaining_.find_first_not_of(' ');
        if (first == std::string_view::npos)
            throw Unsupported(inst_.origin, "malformed internal operands for " + inst_.opcode);
        remaining_.remove_prefix(first);
        const auto size = remaining_.find(' ');
        const auto token = remaining_.substr(0, size);
        remaining_.remove_prefix(token.size());
        return token;
    }
    template<class Integer = Id>
    Integer integer()
    {
        const auto token = word();
        Integer value{};
        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
        if (error != std::errc{} || end != token.data() + token.size())
            throw Unsupported(inst_.origin, "invalid internal integer for " + inst_.opcode);
        return value;
    }
    void end() const
    {
        if (remaining_.find_first_not_of(' ') != std::string_view::npos)
            throw Unsupported(inst_.origin, "unexpected internal operands for " + inst_.opcode);
    }
private:
    const Instruction &inst_;
    std::string_view remaining_;
};

struct PendingCall {
    std::size_t instruction;
    std::string name;
    Node *origin;
};

class Emit {
public:
    explicit Emit(const Function &f) : f_(f), slots_(f.locals.size(), no_value),
                                       addresses_(f.values.size(), no_value) {}
    core::FunctionBody body;
    core::FunctionType type;
    std::vector<PendingCall> calls;

    void run()
    {
        const auto &sig = f_.symbol.type;
        if (sig.variadic || !sig.prototype ||
            (sig.element->kind != CType::Kind::void_ && !scalar(*sig.element)) ||
            !std::all_of(sig.params.begin(), sig.params.end(), scalar))
            fail("only prototyped integer parameters and integer or void returns are supported");
        if (sig.element->integer())
            type.results.push_back(wasm_type(*sig.element));
        for (const auto &param : sig.params)
            type.params.push_back(wasm_type(param));
        const auto count = static_cast<Id>(type.params.size());
        const auto value_count = static_cast<Id>(f_.values.size());
        for (const auto &t : f_.values)
            if (!scalar(t) && !t.pointer())
                fail("only integer computations are supported");
        // C lowering already canonicalizes subword values. Retain its i64
        // computational representation, even though the public ABI is i32/i64.
        // Each nonescaping frame slot is a private Wasm local (not an address).
        const auto frame_base = count + value_count;
        const auto pc = frame_base + static_cast<Id>(f_.locals.size());
        if (f_.blocks.empty() || !f_.blocks.front().params.empty())
            fail("invalid entry block");
        body.locals = {{pc - count, core::Type::i64}, {1, core::Type::i32}};
        for (const auto &address : f_.entry_addresses) {
            at_ = address.origin;
            Operands args(address);
            const auto slot = args.integer();
            args.end();
            if (address.opcode != "frame_addr" || slot >= slots_.size() ||
                address.result >= addresses_.size() || slots_[slot] != no_value)
                fail("invalid frame slot");
            const auto &t = f_.values[address.result];
            if (!t.pointer() || !t.element || !scalar(*t.element))
                fail("only nonvolatile, fixed integer locals are supported");
            addresses_[address.result] = slot;
            slots_[slot] = frame_base + slot;
        }
        for (Id i = 0; i < count; ++i) {
            ins("local.get", i);
            from_abi(sig.params[i]);
            set(i);
        }
        ins("loop", core::BlockType{});
        for (Id i = 0; i < f_.blocks.size(); ++i) {
            const auto &block = f_.blocks[i];
            at_ = nullptr;
            ins("local.get", pc);
            ins("i32.const", i);
            ins("i32.eq");
            ins("if", core::BlockType{});
            for (const auto &op : block.instructions)
                operation(op);
            at_ = nullptr;
            const auto &term = block.term;
            switch (term.kind) {
            case Term::Kind::ret:
                if (!type.results.empty()) {
                    get(term.value);
                    to_abi(*sig.element);
                } else if (term.value != no_value) {
                    fail("value returned from void function");
                }
                ins("return");
                break;
            case Term::Kind::jump:
                edge(term.yes, pc);
                ins("br", std::uint32_t{1});
                break;
            case Term::Kind::branch:
                get(term.value);
                ins("i64.eqz");
                ins("i32.eqz");
                ins("if", core::BlockType{});
                edge(term.yes, pc);
                ins("else");
                edge(term.no, pc);
                ins("end");
                ins("br", std::uint32_t{1});
                break;
            case Term::Kind::trap:
                ins("unreachable");
                break;
            default:
                fail("unterminated control-flow block");
            }
            ins("end");
        }
        ins("unreachable"); // An out-of-range dispatcher state cannot fall through.
        ins("end");         // loop
        ins("unreachable"); // No fallthrough into an implicit result.
        ins("end");         // function
    }

private:
    const Function &f_;
    std::vector<Id> slots_, addresses_;
    Node *at_ = nullptr;

    [[noreturn]] void fail(const std::string &why) const { throw Unsupported(at_, why); }

    void ins(std::string_view op, core::Immediate value = {})
    {
        const auto *info = core::lookup(op);
        if (!info)
            fail("unknown wasmutils instruction " + std::string(op));
        body.instructions.push_back({info->opcode, std::move(value), 0});
    }
    Id value_local(Id id) const
    {
        if (id >= f_.values.size() || !scalar(f_.values[id]))
            fail("pointer values and non-integer operations are not supported");
        return static_cast<Id>(type.params.size()) + id;
    }
    void get(Id id) { ins("local.get", value_local(id)); }
    void set(Id id) { ins("local.set", value_local(id)); }

    void extend(unsigned bits, bool signed_)
    {
        if (bits < 1 || bits > 64)
            fail("invalid integer width");
        if (bits == 64)
            return;
        if (signed_) {
            ins("i64.const", std::uint64_t{64} - bits);
            ins("i64.shl");
            ins("i64.const", std::uint64_t{64} - bits);
            ins("i64.shr_s");
        } else {
            ins("i64.const", (std::uint64_t{1} << bits) - 1);
            ins("i64.and");
        }
    }

    void from_abi(const CType &type)
    {
        if (type.bits == 64)
            return;
        ins(type.is_signed ? "i64.extend_i32_s" : "i64.extend_i32_u");
        extend(type.bits, type.is_signed);
    }

    void to_abi(const CType &type)
    {
        if (type.bits != 64)
            ins("i32.wrap_i64");
    }

    Id address(Id id, unsigned bytes) const
    {
        if (id >= addresses_.size() || addresses_[id] == no_value)
            fail("memory access requires a nonescaping local integer");
        const auto slot = addresses_[id];
        if (f_.locals[slot].first != bytes)
            fail("overlapping or partial local accesses are not supported");
        return slots_[slot];
    }

    void edge(const Edge &e, Id pc)
    {
        if (e.target >= f_.blocks.size())
            fail("invalid control-flow edge");
        const auto &params = f_.blocks[e.target].params;
        if (e.args.size() != params.size())
            fail("control-flow edge does not match its destination");
        // Push all inputs before setting any output: parallel phi transfer.
        for (const auto id : e.args)
            get(id);
        for (auto iter = params.rbegin(); iter != params.rend(); ++iter)
            set(*iter);
        ins("i32.const", e.target);
        ins("local.set", pc);
    }

    void operation(const Instruction &op)
    {
        at_ = op.origin;
        Operands args(op);
        const std::string_view name = op.opcode;
        if (name == "const") {
            ins("i64.const", args.integer<std::uint64_t>());
        } else if (name == "sext" || name == "zext") {
            get(args.integer());
            extend(args.integer(), name == "sext");
        } else if (name == "load" || name.starts_with("load_s") || name.starts_with("load_u")) {
            const auto ptr = args.integer();
            unsigned width = 64;
            if (name == "load_s8" || name == "load_u8") width = 8;
            else if (name == "load_s16" || name == "load_u16") width = 16;
            else if (name == "load_s32" || name == "load_u32") width = 32;
            else if (name != "load") fail("unsupported load operation " + op.opcode);
            if (args.integer() != 0)
                fail("nonzero offset from a local address");
            ins("local.get", address(ptr, width / 8));
            extend(width, name.starts_with("load_s"));
        } else if (name == "store" || name == "store8" || name == "store16" || name == "store32") {
            const auto ptr = args.integer();
            get(args.integer());
            if (args.integer() != 0)
                fail("nonzero offset from a local address");
            const unsigned width = name == "store" ? 64 : name == "store32" ? 32 :
                                   name == "store16" ? 16 : 8;
            extend(width, false);
            ins("local.set", address(ptr, width / 8));
        } else if (name == "call") {
            if (op.result == no_value && args.word() != "-")
                fail("invalid void call");
            const std::string callee(args.word());
            const CType *signature = nullptr;
            // Block-scope prototypes refine the linked entity even when the
            // visible file-scope declaration has no prototype.
            if (const auto found = f_.unit.symbols.find(callee);
                found != f_.unit.symbols.end() && found->second.name == callee) {
                signature = &found->second.linkage_type;
            } else {
                // Some C identifiers are escaped by the common lowering.
                for (const auto &entry : f_.unit.symbols)
                    if (entry.second.name == callee) {
                        signature = &entry.second.linkage_type;
                        break;
                    }
            }
            const auto count = args.integer();
            if (!signature || signature->kind != CType::Kind::function || !signature->prototype ||
                signature->variadic || signature->params.size() != count ||
                !std::all_of(signature->params.begin(), signature->params.end(), scalar) ||
                (op.result == no_value ? signature->element->kind != CType::Kind::void_
                                       : !scalar(*signature->element)))
                fail("unsupported direct call to '" + callee + "'");
            for (const auto &param : signature->params) {
                get(args.integer());
                to_abi(param);
            }
            calls.push_back({body.instructions.size(), callee, at_});
            ins("call", std::uint32_t{0}); // patched with the final module's function index
            if (op.result != no_value)
                from_abi(*signature->element);
        } else {
            constexpr std::pair<std::string_view, std::string_view> ops[] = {
                {"add","i64.add"}, {"sub","i64.sub"}, {"mul","i64.mul"},
                {"div_s","i64.div_s"}, {"div_u","i64.div_u"},
                {"rem_s","i64.rem_s"}, {"rem_u","i64.rem_u"},
                {"and","i64.and"}, {"or","i64.or"}, {"xor","i64.xor"},
                {"shl","i64.shl"}, {"lshr","i64.shr_u"}, {"ashr","i64.shr_s"},
                {"eq","i64.eq"}, {"slt","i64.lt_s"}, {"ult","i64.lt_u"}
            };
            const auto it = std::find_if(std::begin(ops), std::end(ops),
                [&](const auto &item) { return item.first == name; });
            if (it == std::end(ops))
                fail("unsupported lowered operation " + op.opcode);
            get(args.integer());
            get(args.integer());
            ins(it->second);
            if (name == "eq" || name == "slt" || name == "ult")
                ins("i64.extend_i32_u");
        }
        args.end();
        if (op.result != no_value)
            set(op.result);
    }
};

} // namespace

bool WasmBackend::add(const Function &f)
{
    try {
        Emit emit(f);
        emit.run();
        constexpr std::size_t instruction_limit = 1000000;
        if (module_.functions.size() == 4096 ||
            emit.body.instructions.size() > instruction_limit - instruction_count_)
            throw Unsupported(f.symbol.declaration, "Wasm module exceeds the emission budget");
        instruction_count_ += emit.body.instructions.size();
        const auto type_index = static_cast<std::uint32_t>(module_.types.size());
        const auto index = static_cast<std::uint32_t>(module_.functions.size());
        module_.types.push_back(std::move(emit.type));
        module_.functions.push_back({type_index, std::move(emit.body)});
        indices_.emplace(f.symbol.name, index);
        if (!f.symbol.internal)
            module_.exports.push_back({f.source_name, core::ExternalKind::function, index});
        for (const auto &call : emit.calls)
            calls_.push_back({index, call.instruction, call.name,
                location(f.unit.source, call.origin ? call.origin : f.symbol.declaration)});
        return true;
    } catch (const Unsupported &error) {
        f.unit.error(error.at ? error.at : f.symbol.declaration, error.what(), "cephyr.wasm.unsupported");
        return false;
    }
}

std::optional<std::string> WasmBackend::finish(Diagnostics &diag, const std::string &file, bool wat)
{
    for (const auto &call : calls_) {
        const auto index = indices_.find(call.name);
        if (index == indices_.end()) {
            diag.error("cephyr.wasm.link", "function '" + call.name + "' is not defined in this translation unit",
                       call.where);
            return std::nullopt;
        }
        module_.functions[call.function].body.instructions[call.instruction].immediate = index->second;
    }
    try {
        if (wat)
            return core::print_module(module_); // Includes structural and type validation.
        core::validate_module(module_);
        const auto bytes = core::encode_module(module_);
        return std::string(bytes.begin(), bytes.end());
    } catch (const limestone::wasmutils::Error &error) {
        diag.error("cephyr.wasm.validate", error.what(), Location{file});
        return std::nullopt;
    }
}

} // namespace cephyr::detail
