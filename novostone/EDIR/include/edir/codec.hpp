#ifndef NOVOSTONE_EDIR_CODEC_HPP
#define NOVOSTONE_EDIR_CODEC_HPP
#include <edir/model.hpp>
#include <variant>
#include <memory>
namespace edir {
struct Symbol {
    std::string name;
    std::int64_t addend=0;
};
using Binding=std::variant<std::uint64_t,Symbol>;
struct Fixup {
    std::string operand, symbol, kind;
    std::int64_t addend=0,pc_bias=0;
    bool pc_relative=false,use_instruction_end=false,is_signed=false;
    std::uint8_t width=0;
    std::uint64_t scale=1;
    std::vector<Slice> slices;
};
struct EncodeResult {
    Status status=Status::invalid;
    Bytes bytes;
    std::string form_id,message;
    std::vector<Fixup> fixups;
    explicit operator bool() const noexcept{return status==Status::ok;}
};
struct DecodeResult {
    Status status=Status::invalid;
    std::string form_id,mnemonic,message;
    std::vector<std::uint64_t> operands;
    Bytes original;
    std::size_t consumed=0;
    std::size_t required=0; // lower bound when need_more
    // Additional bytes actually examined to disambiguate a shorter form
    // from higher/equal-priority competitors. Not consumed instruction bytes.
    Bytes lookahead;
    explicit operator bool() const noexcept{return status==Status::ok;}
};
class Codec {
    struct Impl;
    std::shared_ptr<const Impl> impl_;
public:
    // Throws std::invalid_argument on invalid profiles or invalid context.
    explicit Codec(Profile profile,Context context={});
    const Profile& profile() const noexcept;
    const Context& context() const noexcept;
    EncodeResult encode(std::string_view form_id,std::span<const std::uint64_t>) const;
    EncodeResult encode_symbolic(std::string_view form_id,std::span<const Binding>) const;
    EncodeResult encode_mnemonic(std::string_view mnemonic,std::span<const std::uint64_t>) const;
    DecodeResult decode(std::span<const std::uint8_t>) const;
    // Verify original bytes plus any bounded lookahead still decode to
    // the supplied form and values; return consumed bytes only if all
    // claims match. Some shorter encodings require stream lookahead.
    EncodeResult encode_exact(const DecodeResult&) const;
};
} // namespace edir
#endif
