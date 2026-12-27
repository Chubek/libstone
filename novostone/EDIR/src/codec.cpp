#include <edir/codec.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace edir {
namespace {

constexpr std::uint64_t low_mask(unsigned bits) noexcept {
    return bits >= 64 ? std::numeric_limits<std::uint64_t>::max()
                      : (std::uint64_t{1} << bits) - 1;
}

// Do not rely on implementation-specific unsigned->signed conversion or
// signed shifts. These functions operate solely on unsigned bit patterns.
std::uint64_t sign_extend(std::uint64_t raw,unsigned width) noexcept {
    raw &= low_mask(width);
    if(width < 64 && (raw & (std::uint64_t{1} << (width-1))))
        raw |= ~low_mask(width);
    return raw;
}
std::size_t put_leb(std::array<std::uint8_t,10>& out,
                    const Operand& op,std::uint64_t raw) noexcept {
    std::size_t n=0;
    raw &= low_mask(op.width);
    if(op.encoding==OperandEncoding::uleb) {
        do {
            auto byte=static_cast<std::uint8_t>(raw & 0x7f);
            raw >>= 7;
            if(raw)byte|=0x80;
            out[n++]=byte;
        } while(raw);
    } else {
        raw=sign_extend(raw,op.width);
        bool done;
        do {
            auto byte=static_cast<std::uint8_t>(raw & 0x7f);
            auto next=raw >> 7;
            if(raw & (std::uint64_t{1} << 63))next |= ~low_mask(57);
            done=(next==0 && !(byte&0x40)) ||
                 (next==std::numeric_limits<std::uint64_t>::max() && (byte&0x40));
            if(!done)byte|=0x80;
            out[n++]=byte;
            raw=next;
        } while(!done);
    }
    return n;
}
struct LEB {
    Status status=Status::invalid;
    std::uint64_t raw=0;
    std::size_t end=0;
    std::size_t required=0;
};
LEB get_leb(std::span<const std::uint8_t> in,std::size_t start,
            const Operand& op) noexcept {
    std::uint64_t raw=0;
    const auto bound=(static_cast<unsigned>(op.width)+6)/7;
    for(unsigned i=0;i<bound;++i) {
        const auto pos=start+i;
        if(pos>=in.size())return {Status::need_more,0,pos,pos+1};
        const auto byte=in[pos];
        const unsigned shift=i*7;
        const unsigned take=std::min<unsigned>(7,op.width-shift);
        // At the width-limited final group, unused payload bits must
        // be zero for ULEB or the sign extension of the last value bit
        // for SLEB, even when padded encodings are permitted.
        raw |= (static_cast<std::uint64_t>(byte & 0x7f) & low_mask(take)) << shift;
        if(!(byte & 0x80)) {
            const auto payload=static_cast<unsigned>(byte&0x7f);
            const auto unused=static_cast<unsigned>(0x7f & ~low_mask(take));
            const bool negative=op.encoding==OperandEncoding::sleb &&
                                (payload&(1u<<(take-1)));
            if((payload&unused)!=(negative?unused:0u))
                return {Status::reserved,0,pos+1,0};
            const unsigned total=shift+take;
            if(op.encoding==OperandEncoding::sleb && (byte & 0x40) && total<op.width)
                raw |= low_mask(op.width) ^ low_mask(total);
            std::array<std::uint8_t,10> canonical{};
            const auto count=put_leb(canonical,op,raw);
            if(op.leb_policy==LebPolicy::canonical &&
               (count!=i+1 || !std::equal(canonical.begin(),canonical.begin()+count,in.begin()+start)))
                return {Status::reserved,0,pos+1,0};
            return {Status::ok,raw,pos+1,0};
        }
    }
    // A continuation bit at the width-dependent maximum cannot become
    // valid by reading more input.
    return {Status::reserved,0,start+bound,0};
}
void insert_bits(Bytes& bytes,const Operand& op,std::uint64_t raw) noexcept {
    for(const auto& slice:op.slices)
        for(unsigned j=0;j<slice.width;++j) {
            const unsigned wire=slice.wire_bit+j;
            const auto bit=static_cast<std::uint8_t>(1u << (wire%8));
            if((raw >> (slice.value_bit+j)) & 1)
                bytes[wire/8] |= bit;
            else
                bytes[wire/8] &= static_cast<std::uint8_t>(~bit);
        }
}
std::uint64_t extract_bits(std::span<const std::uint8_t> bytes,
                           const Operand& op) noexcept {
    std::uint64_t raw=0;
    for(const auto& slice:op.slices)
        for(unsigned j=0;j<slice.width;++j) {
            const unsigned wire=slice.wire_bit+j;
            if((bytes[wire/8] >> (wire%8)) & 1)
                raw |= std::uint64_t{1} << (slice.value_bit+j);
        }
    return raw;
}
bool prefix_matches(const Form& form,std::span<const std::uint8_t> bytes,
                    std::size_t& inspected) noexcept {
    const auto count=std::min(form.fixed.size(),bytes.size());
    inspected=0;
    for(std::size_t i=0;i<count;++i) {
        inspected=i+1;
        if((bytes[i] & form.mask[i])!=form.fixed[i])return false;
    }
    return true;
}
bool valid_symbol(std::string_view name) noexcept {
    return !name.empty() && name.size()<=4096 &&
           name.find('\0')==std::string_view::npos;
}
std::string_view canonical_id(const Form& form) noexcept {
    return form.alias_of.empty() ? std::string_view(form.id) : std::string_view(form.alias_of);
}
EncodeResult encode_failure(Status status,std::string_view form,std::string message) {
    EncodeResult out;
    out.status=status;
    out.form_id=form;
    out.message=std::move(message);
    return out;
}
DecodeResult decode_failure(Status status,std::string message,std::size_t required=0) {
    DecodeResult out;
    out.status=status;
    out.message=std::move(message);
    out.required=required;
    return out;
}
DecodeResult decode_form(const Profile& profile,const Form& form,
                         std::span<const std::uint8_t> bytes,std::size_t& inspected) {
    const bool prefix_complete=bytes.size()>=form.fixed.size();
    std::vector<std::uint64_t> values(form.operands.size());
    // Available fields can rule out a form before the rest of its fixed
    // prefix (or any LEB tail) arrives. Read a field only once all its
    // slices are available.
    for(std::size_t i=0;i<form.operands.size();++i) {
        const auto& op=form.operands[i];
        if(op.encoding!=OperandEncoding::bits)continue;
        if(op.slices.empty()) {
            if(!op.constant)return decode_failure(Status::bad_profile,"missing implicit operand");
            values[i]=*op.constant;
            continue;
        }
        if(!prefix_complete && std::any_of(op.slices.begin(),op.slices.end(),[&](const Slice& slice) {
            return (slice.wire_bit+slice.width+7U)/8U>bytes.size();
        }))continue;
        if(!unpack_operand(profile,op,extract_bits(bytes,op),values[i]))
            return decode_failure(prefix_complete?Status::reserved:Status::invalid,
                                  "reserved value for operand "+op.name);
    }
    if(!prefix_complete)
        return decode_failure(Status::need_more,"incomplete fixed prefix",bytes.size()+1);
    std::size_t pos=form.fixed.size();
    for(std::size_t i=0;i<form.operands.size();++i) {
        const auto& op=form.operands[i];
        if(op.encoding==OperandEncoding::bits)continue;
        const auto leb=get_leb(bytes,pos,op);
        inspected=std::max(inspected,leb.end);
        if(leb.status==Status::need_more) {
            if(leb.required>profile.max_bytes)
                return decode_failure(Status::reserved,"instruction tail exceeds profile limit");
            return decode_failure(Status::need_more,"incomplete LEB operand "+op.name,leb.required);
        }
        if(leb.status!=Status::ok)
            return decode_failure(Status::reserved,"noncanonical or overflowing LEB operand "+op.name);
        if(!unpack_operand(profile,op,leb.raw,values[i]))
            return decode_failure(Status::reserved,"reserved LEB value for operand "+op.name);
        pos=leb.end;
    }
    if(pos>profile.max_bytes)return decode_failure(Status::limit,"instruction exceeds profile limit");
    DecodeResult out;
    out.status=Status::ok;
    out.form_id=form.id;
    out.mnemonic=form.mnemonic;
    out.operands=std::move(values);
    out.original.assign(bytes.begin(),bytes.begin()+pos);
    out.consumed=pos;
    return out;
}
} // namespace

struct Codec::Impl {
    Profile profile;
    Context context;
    // A mask-keyed first-byte decision index stores each form once. A
    // byte may satisfy several masks; each corresponding leaf is merged
    // by explicit priority, never by declaration order.
    std::vector<std::uint8_t> masks;
    std::map<unsigned,std::vector<std::size_t>> leaves;
    std::map<std::string,std::size_t,std::less<>> identifiers;
    std::map<std::string,std::vector<std::size_t>,std::less<>> mnemonics;
    std::vector<std::size_t> unselected_prefixes;

    explicit Impl(Profile p,Context c) : profile(std::move(p)) {
        auto check=validate(profile);
        if(!check.ok()) {
            std::string message="invalid EDIR profile";
            for(const auto& d:check.diagnostics)
                if(d.severity==Diagnostic::Severity::error) {
                    message+=": "+d.code+" "+d.subject+": "+d.message;
                    break;
                }
            throw std::invalid_argument(message);
        }
        std::string error;
        auto resolved=resolve_context(profile,c,&error);
        if(!resolved)throw std::invalid_argument("invalid EDIR context: "+error);
        context=std::move(*resolved);
        for(std::size_t i=0;i<profile.forms.size();++i) {
            const auto& form=profile.forms[i];
            identifiers.emplace(form.id,i);
            mnemonics[form.mnemonic].push_back(i);
            // Aliases have identical wire interpretation and a direct
            // canonical target; validation establishes this invariant.
            if(!form.alias_of.empty() || form.fixed.empty())continue;
            const auto mask=form.mask.front();
            masks.push_back(mask);
            leaves[(unsigned(mask)<<8)|form.fixed.front()].push_back(i);
            unselected_prefixes.push_back(i);
        }
        std::sort(masks.begin(),masks.end());
        masks.erase(std::unique(masks.begin(),masks.end()),masks.end());
        for(auto& [key,forms]:mnemonics) {
            (void)key;
            std::sort(forms.begin(),forms.end(),[&](std::size_t a,std::size_t b){
                const auto& x=profile.forms[a];
                const auto& y=profile.forms[b];
                if(x.canonical_rank!=y.canonical_rank)return x.canonical_rank<y.canonical_rank;
                return x.id<y.id;
            });
        }
    }
    std::vector<std::size_t> candidates(std::uint8_t byte) const {
        std::vector<std::size_t> result;
        for(auto mask:masks) {
            auto it=leaves.find((unsigned(mask)<<8)|(byte&mask));
            if(it!=leaves.end())result.insert(result.end(),it->second.begin(),it->second.end());
        }
        std::sort(result.begin(),result.end(),[&](std::size_t a,std::size_t b){
            const auto& x=profile.forms[a];
            const auto& y=profile.forms[b];
            if(x.priority!=y.priority)return x.priority>y.priority;
            return x.id<y.id;
        });
        return result;
    }
};

Codec::Codec(Profile profile,Context context)
    : impl_(std::make_shared<const Impl>(std::move(profile),std::move(context))) {}
const Profile& Codec::profile() const noexcept {return impl_->profile;}
const Context& Codec::context() const noexcept {return impl_->context;}

DecodeResult Codec::decode(std::span<const std::uint8_t> bytes) const {
    const auto& p=profile();
    bool classified=false;
    if(!p.length_rules.empty()) {
        const auto prefix=p.length_rules.front().fixed.size();
        const LengthRule* matched=nullptr;
        for(const auto& rule:p.length_rules) {
            bool matches=true;
            for(std::size_t i=0;i<std::min(prefix,bytes.size());++i)
                if((bytes[i]&rule.mask[i])!=rule.fixed[i]){matches=false;break;}
            if(matches){matched=&rule;break;}
        }
        if(!matched)
            return decode_failure(Status::invalid,"unclassified instruction prefix");
        if(bytes.size()<prefix)
            return decode_failure(Status::need_more,"incomplete instruction length prefix",prefix);
        if(!matched->length || matched->length>p.max_bytes)
            return decode_failure(Status::unsupported,"recognized unsupported instruction length");
        if(bytes.size()<matched->length)
            return decode_failure(Status::need_more,"incomplete classified instruction",matched->length);
        bytes=bytes.first(matched->length);
        classified=true;
    }
    if(bytes.empty()) {
        if(!impl_->unselected_prefixes.empty())
            return decode_failure(Status::need_more,"at least one opcode byte required",1);
        return decode_failure(Status::unsupported,"profile has no wire-described forms");
    }
    auto candidates=impl_->candidates(bytes.front());
    std::string reserved_message,unsupported_message;
    std::size_t unsupported_required=0,decision_extent=0;

    // Evaluate complete priority groups. A viable partial match at this
    // priority must block a lower-priority complete form; at the same
    // priority more bytes are needed before uniqueness can be determined.
    for(std::size_t first=0;first<candidates.size();) {
        const auto priority=p.forms[candidates[first]].priority;
        std::size_t last=first;
        while(last<candidates.size() && p.forms[candidates[last]].priority==priority)++last;
        std::optional<DecodeResult> complete;
        std::size_t pending=0;
        bool ambiguity=false;
        std::string opaque_message;
        for(auto i=first;i<last;++i) {
            const auto& form=p.forms[candidates[i]];
            // The profile defines the complete instruction boundary;
            // unrelated longer opaque patterns cannot borrow following bytes.
            if(classified && form.fixed.size()>bytes.size())continue;
            std::size_t inspected=0;
            const bool applicable=active(form,context());
            const bool matching=prefix_matches(form,bytes,inspected);
            if(applicable)decision_extent=std::max(decision_extent,inspected);
            if(!matching)continue;
            if(!applicable) {
                // Inactive modes/features cannot shadow a valid active
                // interpretation, even at a numerically higher priority.
                if(bytes.size()<form.fixed.size()) {
                    const auto n=bytes.size()+1;
                    if(!unsupported_required || n<unsupported_required)unsupported_required=n;
                } else if(unsupported_message.empty()) {
                    unsupported_message="wire prefix belongs to inactive form "+form.id;
                    if(!form.unavailable_reason.empty())unsupported_message+=": "+form.unavailable_reason;
                }
                continue;
            }
            if(form.availability!=Availability::codec) {
                // An explicitly prioritized active opaque form is not
                // permission to guess a lower-priority decoded spelling.
                if(bytes.size()<form.fixed.size()) {
                    const auto n=bytes.size()+1;
                    if(!pending || n<pending)pending=n;
                } else if(opaque_message.empty()) {
                    opaque_message="wire prefix belongs to unavailable form "+form.id;
                    if(!form.unavailable_reason.empty())opaque_message+=": "+form.unavailable_reason;
                }
                continue;
            }
            auto decoded=decode_form(p,form,bytes,inspected);
            decision_extent=std::max(decision_extent,inspected);
            switch(decoded.status) {
            case Status::ok:
                if(complete)ambiguity=true;
                else complete=std::move(decoded);
                break;
            case Status::need_more:
                if(!pending || decoded.required<pending)pending=decoded.required;
                break;
            case Status::reserved:
                if(reserved_message.empty())reserved_message=std::move(decoded.message);
                break;
            case Status::invalid:
                break;
            default:
                return decoded; // invariant or resource failure
            }
        }
        if(pending)
            return decode_failure(Status::need_more,"higher or equal priority form is incomplete",pending);
        if(ambiguity || (complete && !opaque_message.empty()))
            return decode_failure(Status::ambiguous,"multiple active forms at the same decode priority");
        if(!opaque_message.empty())return decode_failure(Status::unsupported,std::move(opaque_message));
        if(complete) {
            if(decision_extent>complete->consumed) {
                if(decision_extent>p.max_bytes || decision_extent>bytes.size())
                    return decode_failure(Status::limit,"decoder lookahead exceeded profile limit");
                complete->lookahead.assign(bytes.begin()+complete->consumed,bytes.begin()+decision_extent);
            }
            return std::move(*complete);
        }
        first=last;
    }
    if(!reserved_message.empty())return decode_failure(Status::reserved,std::move(reserved_message));
    if(!unsupported_message.empty())return decode_failure(Status::unsupported,std::move(unsupported_message));
    if(unsupported_required)
        return decode_failure(Status::need_more,"incomplete unavailable form prefix",unsupported_required);
    if(classified)
        return decode_failure(Status::unsupported,"recognized instruction length but no matching form");
    return decode_failure(Status::invalid,"no matching instruction");
}

EncodeResult Codec::encode(std::string_view form_id,std::span<const std::uint64_t> values) const {
    std::vector<Binding> bindings;
    // Avoid allocating an arbitrary-length array for a malformed request.
    auto it=impl_->identifiers.find(form_id);
    if(it==impl_->identifiers.end())return encode_failure(Status::not_found,form_id,"unknown form ID");
    const auto& form=profile().forms[it->second];
    if(form.availability!=Availability::codec || !active(form,context()))
        return encode_failure(Status::unsupported,form.id,"instruction form unavailable in selected context");
    if(values.size()!=form.operands.size())
        return encode_failure(Status::bad_operands,form_id,"operand count mismatch");
    bindings.reserve(values.size());
    for(auto raw:values)bindings.emplace_back(raw);
    return encode_symbolic(form_id,bindings);
}
EncodeResult Codec::encode_symbolic(std::string_view form_id,std::span<const Binding> bindings) const {
    auto it=impl_->identifiers.find(form_id);
    if(it==impl_->identifiers.end())return encode_failure(Status::not_found,form_id,"unknown form ID");
    const auto& form=profile().forms[it->second];
    if(form.availability!=Availability::codec || !active(form,context()))
        return encode_failure(Status::unsupported,form.id,"instruction form unavailable in selected context");
    if(bindings.size()!=form.operands.size())
        return encode_failure(Status::bad_operands,form.id,"operand count mismatch");

    EncodeResult out;
    out.status=Status::ok;
    out.form_id=form.id;
    out.bytes=form.fixed;
    std::vector<std::uint64_t> expected;
    expected.reserve(bindings.size());
    for(std::size_t i=0;i<bindings.size();++i) {
        const auto& op=form.operands[i];
        std::uint64_t logical=0,raw=0;
        if(const auto* value=std::get_if<std::uint64_t>(&bindings[i])) {
            logical=*value;
        } else if(const auto* symbol=std::get_if<Symbol>(&bindings[i])) {
            if(!valid_symbol(symbol->name) || !op.relocation ||
               op.encoding!=OperandEncoding::bits || op.slices.empty() || op.constant)
                return encode_failure(Status::bad_operands,form.id,"operand "+op.name+" cannot carry a symbolic fixup");
            const auto& r=*op.relocation;
            // Do not write unresolved addends into potentially scaled,
            // signed, or PC-relative slices. The fixup owner applies the
            // complete expression; this stream contains a legal zero.
            out.fixups.push_back({op.name,symbol->name,r.kind,symbol->addend,r.pc_bias,
                                  r.pc_relative,r.use_instruction_end,op.is_signed,op.width,
                                  op.scale,op.slices});
        } else {
            return encode_failure(Status::bad_operands,form.id,"invalid operand binding");
        }
        if(!pack_operand(profile(),op,logical,raw))
            return encode_failure(Status::bad_operands,form.id,"operand "+op.name+" outside encoded domain (or no legal zero placeholder)");
        expected.push_back(logical);
        if(op.encoding==OperandEncoding::bits) {
            insert_bits(out.bytes,op,raw);
        } else {
            std::array<std::uint8_t,10> tail{};
            const auto n=put_leb(tail,op,raw);
            if(out.bytes.size()+n>profile().max_bytes)
                return encode_failure(Status::limit,form.id,"instruction exceeds profile limit");
            out.bytes.insert(out.bytes.end(),tail.begin(),tail.begin()+n);
        }
    }
    if(out.bytes.size()>profile().max_bytes)
        return encode_failure(Status::limit,form.id,"instruction exceeds profile limit");

    // Explicit priorities permit overlapping descriptions. Never emit a
    // shadowed spelling as if it were the requested form: it must decode
    // in the same context to the requested form (or direct canonical
    // alias target), with identical logical operand values and boundaries.
    auto decoded=decode(out.bytes);
    if(!decoded || decoded.form_id!=canonical_id(form) ||
       decoded.consumed!=out.bytes.size() || decoded.operands!=expected)
        return encode_failure(Status::ambiguous,form.id,"encoding is shadowed, incomplete, or not uniquely decodable");
    return out;
}
EncodeResult Codec::encode_mnemonic(std::string_view mnemonic,std::span<const std::uint64_t> values) const {
    auto it=impl_->mnemonics.find(mnemonic);
    if(it==impl_->mnemonics.end())return encode_failure(Status::not_found,{},"unknown mnemonic");
    std::optional<EncodeResult> best;
    std::optional<std::int32_t> rank;
    std::string best_canonical;
    bool any_active=false,shadowed=false,same_rank_ambiguous=false;
    for(auto i:it->second) {
        const auto& form=profile().forms[i];
        if(rank && form.canonical_rank>*rank)break;
        if(form.availability!=Availability::codec || !active(form,context()))continue;
        any_active=true;
        auto candidate=encode(form.id,values);
        if(!candidate) {
            shadowed|=candidate.status==Status::ambiguous;
            if(candidate.status==Status::limit)return candidate;
            continue;
        }
        if(!best) {
            rank=form.canonical_rank;
            best_canonical=canonical_id(form);
            best=std::move(candidate);
        } else if(best_canonical!=canonical_id(form) || best->bytes!=candidate.bytes) {
            same_rank_ambiguous=true;
        } else if(form.alias_of.empty()) {
            // Equivalent canonical and alias spellings: return canonical
            // if it is among equally ranked mnemonic candidates.
            best=std::move(candidate);
        }
    }
    if(same_rank_ambiguous)
        return encode_failure(Status::ambiguous,{},"multiple encodable forms at the same canonical rank");
    if(best)return std::move(*best);
    if(shadowed)
        return encode_failure(Status::ambiguous,{},"matching mnemonic encodings are shadowed or incomplete");
    if(!any_active)
        return encode_failure(Status::unsupported,{},"no active executable form for mnemonic");
    return encode_failure(Status::bad_operands,{},"operands rejected by all active forms for mnemonic");
}
EncodeResult Codec::encode_exact(const DecodeResult& original) const {
    if(!original || original.original.empty() || original.original.size()!=original.consumed ||
       original.consumed>profile().max_bytes || original.required!=0 ||
       original.lookahead.size()>profile().max_bytes-original.consumed)
        return encode_failure(Status::bad_operands,original.form_id,"invalid original decode result");
    auto stream=original.original;
    stream.insert(stream.end(),original.lookahead.begin(),original.lookahead.end());
    auto verified=decode(stream);
    if(!verified || verified.form_id!=original.form_id || verified.mnemonic!=original.mnemonic ||
       verified.operands!=original.operands || verified.consumed!=original.consumed ||
       verified.original!=original.original || verified.lookahead!=original.lookahead)
        return encode_failure(Status::bad_operands,original.form_id,"original bytes and decoded identity do not agree");
    EncodeResult out;
    out.status=Status::ok;
    out.bytes=original.original;
    out.form_id=original.form_id;
    return out;
}
} // namespace edir
