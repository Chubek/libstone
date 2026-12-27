#ifndef NOVOSTONE_EDIR_MODEL_HPP
#define NOVOSTONE_EDIR_MODEL_HPP
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace edir {
inline constexpr std::uint32_t schema_version=1;
using Bytes=std::vector<std::uint8_t>;
inline constexpr std::size_t max_instruction_bytes=256;
enum class ByteOrder { little, big };
enum class OperandKind { reg, immediate, relative, memory_component, selector };
enum class OperandEncoding { bits, uleb, sleb };
enum class LebPolicy { canonical, padded };
enum class Availability { codec, external, metadata_only };
enum class Status { ok, need_more, invalid, unsupported, ambiguous, reserved, limit, bad_profile, bad_operands, not_found };
std::string_view status_name(Status) noexcept;

// Wire coordinates: bit 0 is the least significant bit of the FIRST byte,
// irrespective of target byte order. A slice maps a contiguous raw operand
// value interval to contiguous wire bits. All raw bits must be defined once.
struct Slice {
    std::uint16_t wire_bit=0;
    std::uint8_t width=0, value_bit=0;
    bool operator==(const Slice&) const=default;
};
struct Feature {
    std::string name;
    std::vector<std::string> implies, conflicts;
    bool operator==(const Feature&) const=default;
};
struct Register {
    std::string name, bank;
    std::uint64_t encoding=0;
    std::uint16_t bits=0;
    std::vector<std::string> aliases;
    bool operator==(const Register&) const=default;
};
struct Relocation {
    std::string kind;
    bool pc_relative=false;
    // PC base relative to beginning of instruction, signed bytes; if
    // use_instruction_end is true, add length before this bias.
    bool use_instruction_end=false;
    std::int64_t pc_bias=0;
    bool operator==(const Relocation&) const=default;
};
struct Operand {
    std::string name;
    OperandKind kind=OperandKind::immediate;
    OperandEncoding encoding=OperandEncoding::bits;
    std::uint8_t width=0; // raw encoded value width, 1..64
    bool is_signed=false;
    std::uint64_t scale=1; // logical value = raw value * scale, exact
    std::vector<Slice> slices;
    // Logical values (unsigned or sign-extended two's-complement).
    std::optional<std::uint64_t> constant;
    std::vector<std::uint64_t> allowed, excluded;
    std::string register_bank;
    std::optional<Relocation> relocation;
    // Padded LEB accepts redundant groups within the declared width.
    // Canonical encoding always emits the shortest representation.
    LebPolicy leb_policy=LebPolicy::canonical;
    bool operator==(const Operand&) const=default;
};
struct Form {
    std::string id, mnemonic;
    // Fixed prefix bytes and mask: (wire & mask) == fixed. Unmasked
    // bits must be fully covered by operand slices, not silently ignored.
    Bytes fixed, mask;
    std::vector<Operand> operands;
    // LEB operands have no slices; append after the fixed prefix in the
    // order they appear in operands. Each LEB policy controls decoding.
    std::vector<std::string> modes, requires_features, excludes_features;
    std::int32_t priority=0; // explicit decode precedence, larger first
    std::int32_t canonical_rank=0; // smaller chosen first for mnemonic encode
    std::string alias_of, syntax;
    std::vector<std::string> effects;
    std::string provenance;
    Availability availability=Availability::codec;
    std::string external_codec, unavailable_reason;
    bool operator==(const Form&) const=default;
};
// Optional profile-wide, mutually exclusive wire-prefix classifiers.
// All rules must inspect the same nonzero number of bytes. A zero length
// declares an unsupported encoding family; positive lengths greater than
// the profile's max_bytes are recognized but unsupported.
struct LengthRule {
    Bytes fixed, mask;
    std::uint16_t length=0;
    bool operator==(const LengthRule&) const=default;
};
struct Profile {
    std::uint32_t version=schema_version;
    std::string name, architecture;
    ByteOrder byte_order=ByteOrder::little;
    std::uint16_t max_bytes=16;
    std::vector<std::string> modes;
    std::string default_mode;
    std::vector<Feature> features;
    std::vector<std::string> default_features;
    std::vector<Register> registers;
    std::vector<Form> forms;
    std::vector<LengthRule> length_rules;
    bool operator==(const Profile&) const=default;
};
struct Context {
    std::string mode;
    // Added to profile defaults. To disable defaults, set use_defaults=false.
    std::vector<std::string> features;
    bool use_defaults=true;
    bool operator==(const Context&) const=default;
};
struct Diagnostic {
    enum class Severity { error, warning } severity=Severity::error;
    std::string code, subject, message;
};
struct Validation {
    std::vector<Diagnostic> diagnostics;
    bool ok() const noexcept;
};
Validation validate(const Profile&);
const Form* find_form(const Profile&,std::string_view id) noexcept;
const Register* find_register(const Profile&,std::string_view bank,std::string_view name) noexcept;
// A resolved context contains a known mode and sorted feature closure,
// use_defaults=false. Unknown/incompatible context returns nullopt.
std::optional<Context> resolve_context(const Profile&,const Context&,std::string* error=nullptr);
bool active(const Form&,const Context&) noexcept;
// Check whether a logical value can be packed in an operand's exact
// raw field domain. On success raw gets the modulo-width encoded value.
bool pack_operand(const Profile&,const Operand&,std::uint64_t logical,std::uint64_t& raw) noexcept;
bool unpack_operand(const Profile&,const Operand&,std::uint64_t raw,std::uint64_t& logical) noexcept;
std::size_t maximum_length(const Form&) noexcept;
// Conservative predicate: if true, forms may match a common wire prefix
// in a common mode/feature context. Operand constraints may refine it.
bool may_overlap(const Profile&,const Form&,const Form&) noexcept;
} // namespace edir
#endif
