#ifndef NOVOSTONE_EDIR_RELOCATION_HPP
#define NOVOSTONE_EDIR_RELOCATION_HPP
#include <edir/codec.hpp>
#include <functional>
#include <map>

namespace edir {
// Absolute byte addresses; nullopt means an unresolved symbol.
using SymbolResolver=std::function<std::optional<std::uint64_t>(std::string_view)>;
using SymbolTable=std::map<std::string,std::uint64_t,std::less<>>;

// Validate and resolve every symbolic binding in one instruction. Failure
// returns no bytes or fixups; the original artifact is never changed.
// This overload validates structural metadata, but cannot authenticate the
// symbol name/addend or other legal operands without an independent source.
EncodeResult resolve_fixups(const Codec&,const EncodeResult& artifact,
                            std::uint64_t instruction_address,const SymbolResolver&);

// Use independent, authoritative original bindings when checking an
// artifact from another producer, to detect legal-but-substituted operands.
EncodeResult resolve_fixups(const Codec&,const EncodeResult& artifact,
                            std::span<const Binding> original_bindings,
                            std::uint64_t instruction_address,const SymbolResolver&);

inline EncodeResult resolve_fixups(const Codec& codec,const EncodeResult& artifact,
                                   std::uint64_t instruction_address,const SymbolTable& symbols) {
    return resolve_fixups(codec,artifact,instruction_address,[&](std::string_view name)
        ->std::optional<std::uint64_t>{
        auto it=symbols.find(name);
        return it==symbols.end()?std::nullopt:std::optional<std::uint64_t>{it->second};
    });
}
inline EncodeResult resolve_fixups(const Codec& codec,const EncodeResult& artifact,
                                   std::span<const Binding> original_bindings,
                                   std::uint64_t instruction_address,const SymbolTable& symbols) {
    return resolve_fixups(codec,artifact,original_bindings,instruction_address,[&](std::string_view name)
        ->std::optional<std::uint64_t>{
        auto it=symbols.find(name);
        return it==symbols.end()?std::nullopt:std::optional<std::uint64_t>{it->second};
    });
}
} // namespace edir
#endif
