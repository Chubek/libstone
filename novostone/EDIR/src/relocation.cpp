#include <edir/relocation.hpp>
#include <algorithm>
#include <limits>
#include <utility>

namespace edir {
namespace {
EncodeResult fail(Status status,const EncodeResult& artifact,std::string message) {
    EncodeResult result;
    result.status=status;
    result.form_id=artifact.form_id;
    result.message=std::move(message);
    return result;
}

bool same_fixup(const Fixup& a,const Fixup& b) {
    return a.operand==b.operand && a.symbol==b.symbol && a.kind==b.kind &&
        a.addend==b.addend && a.pc_bias==b.pc_bias &&
        a.pc_relative==b.pc_relative && a.use_instruction_end==b.use_instruction_end &&
        a.is_signed==b.is_signed && a.width==b.width && a.scale==b.scale &&
        a.slices==b.slices;
}

bool same_artifact(const EncodeResult& a,const EncodeResult& b) {
    return a && b && a.form_id==b.form_id && a.bytes==b.bytes &&
        a.fixups.size()==b.fixups.size() &&
        std::equal(a.fixups.begin(),a.fixups.end(),b.fixups.begin(),same_fixup);
}

// Exact two's-complement arithmetic with a signed high limb. The high limb
// can only reach a small integer here (at most five 64-bit summands).
// No compiler extension, signed overflow, or implementation-defined cast.
struct Wide {
    std::uint64_t low=0;
    int high=0;
    void add_unsigned(std::uint64_t value) noexcept {
        const auto old=low;
        low+=value;
        if(low<old)++high;
    }
    void sub_unsigned(std::uint64_t value) noexcept {
        const auto old=low;
        low-=value;
        if(old<value)--high;
    }
    void add_signed(std::int64_t value) noexcept {
        add_unsigned(static_cast<std::uint64_t>(value));
        if(value<0)--high;
    }
    void sub_signed(std::int64_t value) noexcept {
        sub_unsigned(static_cast<std::uint64_t>(value));
        if(value<0)++high;
    }
    bool logical(bool is_signed,std::uint64_t& value) const noexcept {
        constexpr std::uint64_t sign=std::uint64_t{1}<<63;
        if(is_signed) {
            if(!((high==0 && low<sign)||(high==-1 && low>=sign)))return false;
        } else if(high!=0)return false;
        value=low;
        return true;
    }
};

EncodeResult resolve_checked(const Codec& codec,const EncodeResult& artifact,
                             std::span<const Binding> bindings,std::uint64_t address,
                             const SymbolResolver& resolver) {
    // Re-encode under the same profile/context; never apply mutable slice
    // metadata directly to bytes. This also verifies exact instruction length,
    // legal placeholders, fixup ordering and alias/priority semantics.
    if(!artifact)return fail(Status::invalid,artifact,"artifact must be a successful encoding");
    const auto checked=codec.encode_symbolic(artifact.form_id,bindings);
    if(!same_artifact(artifact,checked))
        return fail(Status::invalid,artifact,"symbolic artifact does not match canonical encoding of original bindings");

    const auto* form=find_form(codec.profile(),checked.form_id);
    if(!form)return fail(Status::invalid,artifact,"unknown form ID");

    // A real instruction must occupy consecutive addresses. The exclusive
    // end and biased PC are mathematical coordinates, allowed to extend
    // beyond the address space without wrap when the displacement fits.
    if(checked.bytes.empty() ||
       checked.bytes.size()-1>std::numeric_limits<std::uint64_t>::max()-address)
        return fail(Status::bad_operands,artifact,"instruction address range overflows");
    if(checked.fixups.empty())return checked;
    if(!resolver)return fail(Status::not_found,artifact,"no symbol resolver supplied");

    SymbolTable cache;
    std::vector<std::uint64_t> values;
    values.reserve(bindings.size());
    for(std::size_t i=0;i<bindings.size();++i) {
        if(auto* value=std::get_if<std::uint64_t>(&bindings[i])) {
            values.push_back(*value);
            continue;
        }
        const auto& symbol=std::get<Symbol>(bindings[i]);
        const auto& operand=form->operands[i];
        const auto& relocation=*operand.relocation; // checked by encode_symbolic
        auto found=cache.find(symbol.name);
        if(found==cache.end()) {
            std::optional<std::uint64_t> target;
            try {
                target=resolver(symbol.name);
            } catch(...) {
                return fail(Status::invalid,artifact,"symbol resolver threw for "+symbol.name);
            }
            if(!target)return fail(Status::not_found,artifact,"unresolved symbol: "+symbol.name);
            found=cache.emplace(symbol.name,*target).first;
        }
        Wide result;
        result.add_unsigned(found->second);
        result.add_signed(symbol.addend);
        if(relocation.pc_relative) {
            result.sub_unsigned(address);
            if(relocation.use_instruction_end)
                result.sub_unsigned(static_cast<std::uint64_t>(checked.bytes.size()));
            result.sub_signed(relocation.pc_bias);
        }
        std::uint64_t logical=0,raw=0;
        if(!result.logical(operand.is_signed,logical) ||
           !pack_operand(codec.profile(),operand,logical,raw))
            return fail(Status::bad_operands,artifact,
                        "relocation value out of range, misaligned, or excluded for "+operand.name);
        values.push_back(logical);
    }

    auto output=codec.encode(form->id,values);
    if(!output)return fail(output.status,artifact,"resolved encoding rejected: "+output.message);
    if(output.bytes.size()!=checked.bytes.size() || !output.fixups.empty())
        return fail(Status::invalid,artifact,"resolved instruction changed length or still has fixups");
    return output;
}
} // namespace

EncodeResult resolve_fixups(const Codec& codec,const EncodeResult& artifact,
                            std::span<const Binding> original_bindings,
                            std::uint64_t address,const SymbolResolver& resolver) {
    return resolve_checked(codec,artifact,original_bindings,address,resolver);
}

EncodeResult resolve_fixups(const Codec& codec,const EncodeResult& artifact,
                            std::uint64_t address,const SymbolResolver& resolver) {
    if(!artifact)return fail(Status::invalid,artifact,"artifact must be a successful encoding");
    const auto* form=find_form(codec.profile(),artifact.form_id);
    if(!form)return fail(Status::invalid,artifact,"unknown form ID");
    if(artifact.bytes.size()>codec.profile().max_bytes || artifact.fixups.size()>form->operands.size())
        return fail(Status::invalid,artifact,"artifact exceeds form limits");

    auto decoded=codec.decode(artifact.bytes);
    const auto& canonical=form->alias_of.empty()?form->id:form->alias_of;
    if(!decoded || decoded.form_id!=canonical || decoded.consumed!=artifact.bytes.size() ||
       decoded.operands.size()!=form->operands.size())
        return fail(Status::invalid,artifact,"artifact does not decode to its declared form");

    std::vector<Binding> bindings;
    bindings.reserve(form->operands.size());
    std::size_t next=0;
    for(std::size_t i=0;i<form->operands.size();++i) {
        if(next<artifact.fixups.size() && artifact.fixups[next].operand==form->operands[i].name) {
            const auto& f=artifact.fixups[next++];
            bindings.emplace_back(Symbol{f.symbol,f.addend});
        } else bindings.emplace_back(decoded.operands[i]);
    }
    if(next!=artifact.fixups.size())
        return fail(Status::invalid,artifact,"duplicate, unknown, or out-of-order fixup operands");
    return resolve_checked(codec,artifact,bindings,address,resolver);
}
} // namespace edir
