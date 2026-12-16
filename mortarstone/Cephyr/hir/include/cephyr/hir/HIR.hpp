#pragma once

// Cephyr HIR: a typed, SSA, high-level intermediate representation used for
// target-independent rewrites, analyses and scheduling before the existing
// MachineIR lowering path. The textual form is deliberately line oriented so
// that it can be produced and inspected by the driver, tests and the QSynth
// conformance probe without a serialization dependency.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cephyr::hir {

struct Type {
    enum class Kind : std::uint8_t { Void, Int, Ptr, FuncPtr, F32, F64 };

    Kind kind = Kind::Void;
    std::uint16_t bits = 0;
    bool is_signed = false;

    static Type void_type() { return {}; }
    static Type integer(unsigned bits, bool is_signed);
    static Type pointer() { return {Kind::Ptr, 64, false}; }
    static Type function_pointer() { return {Kind::FuncPtr, 64, false}; }
    static Type f32() { return {Kind::F32, 32, false}; }
    static Type f64() { return {Kind::F64, 64, false}; }

    [[nodiscard]] bool is_void() const { return kind == Kind::Void; }
    [[nodiscard]] bool is_integer() const { return kind == Kind::Int; }
    [[nodiscard]] bool is_pointer() const {
        return kind == Kind::Ptr || kind == Kind::FuncPtr;
    }
    [[nodiscard]] bool is_float() const { return kind == Kind::F32 || kind == Kind::F64; }
    [[nodiscard]] bool is_scalar() const { return !is_void(); }
    [[nodiscard]] unsigned storage_bits() const;
};

bool operator==(const Type &a, const Type &b);
inline bool operator!=(const Type &a, const Type &b) { return !(a == b); }

[[nodiscard]] std::string type_name(const Type &type);
[[nodiscard]] std::optional<Type> parse_type(std::string_view text);

enum class Op : std::uint8_t {
    Invalid,
    Const,
    Copy,
    Add,
    Sub,
    Mul,
    DivS,
    DivU,
    RemS,
    RemU,
    And,
    Or,
    Xor,
    Shl,
    LShr,
    AShr,
    Eq,
    Ne,
    SLt,
    SLtEq,
    ULt,
    ULtEq,
    Select,
    ZExt,
    SExt,
    Trunc,
    PtrAdd,
    Load,
    Store,
    Call,
};

[[nodiscard]] const char *op_name(Op op);
[[nodiscard]] Op parse_op(std::string_view name);
[[nodiscard]] unsigned op_arity(Op op);
[[nodiscard]] bool op_has_result(Op op);
[[nodiscard]] bool op_is_terminator(Op op);
[[nodiscard]] bool op_is_pure(Op op);
[[nodiscard]] bool op_is_commutative(Op op);
[[nodiscard]] bool op_is_associative(Op op);
[[nodiscard]] bool op_is_memory(Op op);

struct Inst {
    Op op = Op::Invalid;
    unsigned result = static_cast<unsigned>(-1); // SSA value ID, or UINT_MAX.
    Type type;                  // Result type, or void for stores.
    std::vector<unsigned> args; // SSA value IDs in operand order.
    std::uint64_t imm = 0;      // Const payload, normalized to `type`.
    std::string symbol;         // Call target.
    std::vector<Type> signature; // Call argument types (informational).
    bool has_result = false;
    unsigned line = 0;
};

struct Terminator {
    enum class Kind : std::uint8_t { Invalid, Ret, RetVoid, Br, CBr, Trap };

    Kind kind = Kind::Invalid;
    unsigned value = 0; // Ret value or CBr condition.
    std::string target;
    std::vector<unsigned> args;
    std::string false_target;
    std::vector<unsigned> false_args;
    unsigned line = 0;
};

struct Block {
    std::string name;
    std::vector<unsigned> params;
    std::vector<Inst> insts;
    Terminator terminator;
    bool terminated = false;
    unsigned line = 0;
};

struct Value {
    Type type;
    std::string name;
    unsigned block = static_cast<unsigned>(-1); // Definition block; params use -1.
    bool is_parameter = false;
};

struct Function {
    std::string name;
    Type result;
    std::vector<unsigned> params;
    std::vector<std::string> param_names;
    std::vector<Value> values;
    std::vector<Block> blocks;
    std::unordered_map<std::string, unsigned> block_index;

    [[nodiscard]] unsigned add_value(Type type, std::string name, unsigned block,
                                     bool is_parameter = false);
    [[nodiscard]] std::optional<unsigned> block_of(std::string_view name) const;
};

struct Declaration {
    std::string name;
    Type result;
    std::vector<Type> params;
};

struct Module {
    std::vector<Declaration> declarations;
    std::vector<Function> functions;

    [[nodiscard]] const Declaration *find_declaration(std::string_view name) const;
    [[nodiscard]] const Function *find_function(std::string_view name) const;
    [[nodiscard]] Function *find_function(std::string_view name);
};

// Parsing ---------------------------------------------------------------

struct ParseError {
    std::string code;
    std::string message;
    unsigned line = 0;
    unsigned column = 0;
};

struct ParseResult {
    bool ok = false;
    Module module;
    std::vector<ParseError> errors;
};

[[nodiscard]] ParseResult parse_module(std::string_view text);
[[nodiscard]] std::string print_module(const Module &module);
[[nodiscard]] std::string print_function(const Function &function);
[[nodiscard]] std::string print_inst(const Function &function, const Inst &inst);
[[nodiscard]] std::string print_type(const Type &type);

// Normalization helpers -------------------------------------------------

[[nodiscard]] std::uint64_t mask_for(const Type &type);
[[nodiscard]] std::uint64_t normalize_constant(const Type &type, std::uint64_t raw);
[[nodiscard]] bool constant_is_negative(const Type &type, std::uint64_t bits);
[[nodiscard]] std::int64_t constant_as_signed(const Type &type, std::uint64_t bits);
[[nodiscard]] std::string format_constant(const Type &type, std::uint64_t bits);
[[nodiscard]] bool is_power_of_two(std::uint64_t value);

// A stable FNV-1a hash of a byte range. It is a cache and memo key only, not a
// cryptographic digest and never an equivalence proof.
[[nodiscard]] std::uint64_t hash_bytes(std::string_view text);
[[nodiscard]] std::uint64_t hash_function(const Function &function);

} // namespace cephyr::hir
