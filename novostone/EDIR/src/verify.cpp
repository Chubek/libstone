#include <edir/verify.hpp>
#include <Weighstone/CCINT/BitVector.hpp>
#include <algorithm>
#include <limits>
#include <set>
#include <utility>

namespace edir {
namespace {
using weighstone::ccint::BigInt;
using weighstone::ccint::BitVector;
using weighstone::ccint::power_of_two;
using weighstone::ccint::euclidean_mod;
using weighstone::ccint::floor_div;
constexpr auto u64_max=std::numeric_limits<std::uint64_t>::max();
constexpr std::size_t absolute_cases=1000000, absolute_pairs=100000;

VerificationBudget bounded(VerificationBudget b) {
    b.max_cases_per_form=std::min(b.max_cases_per_form,absolute_cases);
    b.max_total_cases=std::min(b.max_total_cases,absolute_cases);
    b.max_values_per_operand=std::min(b.max_values_per_operand,absolute_cases);
    b.max_operand_checks_per_form=std::min(b.max_operand_checks_per_form,absolute_cases);
    b.max_total_operand_checks=std::min(b.max_total_operand_checks,absolute_cases);
    b.max_pairs=std::min(b.max_pairs,absolute_pairs);
    b.max_overlap_candidates_per_pair=std::min(b.max_overlap_candidates_per_pair,absolute_cases);
    b.max_overlap_candidates=std::min(b.max_overlap_candidates,absolute_cases);
    b.max_context_attempts=std::min(b.max_context_attempts,absolute_cases);
    b.max_contexts=std::min(b.max_contexts,absolute_pairs);
    return b;
}
std::uint64_t random_word(std::uint64_t& state) noexcept {
    std::uint64_t x=(state+=0x9e3779b97f4a7c15ull);
    x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;
    x=(x^(x>>27))*0x94d049bb133111ebull;
    return x^(x>>31);
}
std::uint64_t hash_text(std::string_view s) noexcept {
    std::uint64_t h=14695981039346656037ull;
    for(unsigned char c:s){h^=c;h*=1099511628211ull;}
    return h;
}
std::uint64_t width_mask(unsigned w) noexcept {return w>=64?u64_max:(w==0?0:((std::uint64_t{1}<<w)-1));}
bool allowed_value(const Profile& p,const Operand& o,std::uint64_t v) {
    if(o.constant && v!=*o.constant)return false;
    if(!o.allowed.empty() && std::find(o.allowed.begin(),o.allowed.end(),v)==o.allowed.end())return false;
    if(std::find(o.excluded.begin(),o.excluded.end(),v)!=o.excluded.end())return false;
    if(o.kind==OperandKind::reg && o.register_bank.empty())return false;
    if(!o.register_bank.empty()) {
        return std::any_of(p.registers.begin(),p.registers.end(),[&](const Register& r){
            return r.bank==o.register_bank && r.encoding==v;
        });
    }
    return true;
}
// Oracle arithmetic deliberately does not call pack_operand/unpack_operand.
// CCINT exact integer and bounded bitvector math make signed 64-bit extrema
// and scaled overflow independent of host integer casts or overflow rules.
std::optional<std::uint64_t> logical_of(const Profile& p,const Operand& o,std::uint64_t raw) {
    if(!o.width || o.width>64 || !o.scale || raw>width_mask(o.width))return {};
    const BitVector bits(o.width,BigInt(raw));
    BigInt value=(o.is_signed?bits.signed_value():bits.unsigned_value())*o.scale;
    const BigInt min=o.is_signed?-power_of_two(63):BigInt(0);
    const BigInt max=o.is_signed?power_of_two(63)-1:power_of_two(64)-1;
    if(value<min||value>max)return {};
    auto logical=BitVector(64,value).unsigned_value().convert_to<std::uint64_t>();
    if(!allowed_value(p,o,logical))return {};
    return logical;
}
std::optional<std::uint64_t> raw_of(const Profile& p,const Operand& o,std::uint64_t logical) {
    if(!o.width||o.width>64||!o.scale||!allowed_value(p,o,logical))return {};
    const BitVector bits(64,BigInt(logical));
    const BigInt value=o.is_signed?bits.signed_value():bits.unsigned_value();
    if(value%o.scale!=0)return {};
    const BigInt raw=value/o.scale;
    const BigInt min=o.is_signed?-power_of_two(o.width-1):BigInt(0);
    const BigInt max=o.is_signed?power_of_two(o.width-1)-1:power_of_two(o.width)-1;
    if(raw<min||raw>max)return {};
    const auto packed=BitVector(o.width,raw).unsigned_value().convert_to<std::uint64_t>();
    auto restored=logical_of(p,o,packed);
    if(!restored || *restored!=logical)return {};
    return packed;
}
struct Domain {
    std::vector<std::uint64_t> values;
    bool exhaustive=false;
    std::optional<Counterexample> fail;
    std::size_t checks=0;
};
Domain domain_of(const Profile& p,const Form& f,const Operand& o,const VerificationBudget& b,std::uint64_t seed) {
    Domain d;
    const std::size_t cap=b.max_values_per_operand;
    if(!cap)return d;
    auto add=[&](std::uint64_t v){d.values.push_back(v);};
    auto failure=[&](std::string why,std::uint64_t value) {
        Counterexample c;c.form_id=f.id;c.reason=o.name+": "+std::move(why);c.operands={value};
        d.fail=std::move(c);
    };
    auto check_logical=[&](std::uint64_t v) {
        if(d.fail)return;
        auto expected=raw_of(p,o,v);std::uint64_t got=0;
        bool admitted=pack_operand(p,o,v,got);++d.checks;
        if(admitted!=expected.has_value() || (admitted && got!=*expected)) {
            failure("pack_operand disagrees with exact CCINT logical-domain calculation",v);return;
        }
        if(expected)add(v);
    };
    auto check_raw=[&](std::uint64_t raw,bool collect) {
        if(d.fail)return;
        auto expected=logical_of(p,o,raw);std::uint64_t got=0;
        bool admitted=unpack_operand(p,o,raw,got);++d.checks;
        if(admitted!=expected.has_value() || (admitted && got!=*expected)) {
            failure("unpack_operand disagrees with exact CCINT raw-domain calculation",raw);return;
        }
        if(expected){
            std::uint64_t encoded=0;++d.checks;
            if(!pack_operand(p,o,*expected,encoded)||encoded!=raw){
                failure("pack_operand does not restore admitted raw bits",*expected);return;
            }
            if(collect)add(*expected);
        }
    };
    // An explicit constant, whitelist, or bank is itself a finite *logical*
    // domain. Enumerate these directly, even for width=64, when within budget.
    if(o.constant) {
        d.exhaustive=true;check_logical(*o.constant);
    } else if(!o.allowed.empty()) {
        d.exhaustive=o.allowed.size()<=cap;
        for(std::size_t i=0;i<std::min(o.allowed.size(),cap);++i)check_logical(o.allowed[i]);
    } else if(!o.register_bank.empty()) {
        d.exhaustive=true;
        std::size_t n=0;
        for(const auto& r:p.registers)if(r.bank==o.register_bank) {
            if(n++==cap){d.exhaustive=false;break;}
            check_logical(r.encoding);
        }
    } else {
        const auto count=o.width<64?(std::uint64_t{1}<<o.width):0;
        d.exhaustive=count&&count<=cap;
        if(d.exhaustive){for(std::uint64_t raw=0;raw<count&&!d.fail;++raw)check_raw(raw,true);}
    }
    // Probe raw extrema in every domain, including sparse whitelists. For
    // nonexhaustive unrestricted domains, add deterministic raw samples.
    if(!d.fail){
        const std::uint64_t mask=width_mask(o.width);
        const std::uint64_t sign=o.width?std::uint64_t{1}<<(o.width-1):0;
        const std::uint64_t boundary[]={0,1,2,mask,mask?mask-1:0,sign,sign?sign-1:0,std::min(mask,sign+std::uint64_t{1})};
        std::set<std::uint64_t> seen;
        bool collect=!d.exhaustive;
        for(auto raw:boundary)if(raw<=mask&&seen.size()<cap&&seen.insert(raw).second)
            check_raw(raw,collect&&d.values.size()<cap);
        if(!d.exhaustive) {
            for(std::size_t n=seen.size();n<cap&&!d.fail;++n) {
                auto raw=random_word(seed)&mask;
                if(seen.insert(raw).second)check_raw(raw,d.values.size()<cap);
            }
        }
    }
    std::sort(d.values.begin(),d.values.end());
    d.values.erase(std::unique(d.values.begin(),d.values.end()),d.values.end());
    return d;
}
std::optional<Bytes> reference_bytes(const Profile& p,const Form& f,std::span<const std::uint64_t> operands,std::span<const unsigned> minimum_lengths={}) {
    if(operands.size()!=f.operands.size()||f.fixed.size()!=f.mask.size())return {};
    Bytes out=f.fixed;
    for(std::size_t i=0;i<f.operands.size();++i) {
        const auto& o=f.operands[i];auto raw=raw_of(p,o,operands[i]);if(!raw)return {};
        if(o.encoding==OperandEncoding::bits){
            for(const auto& slice:o.slices)for(unsigned b=0;b<slice.width;++b){
                const auto bit=std::size_t(slice.wire_bit)+b;
                const auto raw_bit=unsigned(slice.value_bit)+b;
                if(bit>=f.fixed.size()*8||raw_bit>=64)return {};
                if(((*raw>>raw_bit)&1u)!=0)out[bit/8]|=std::uint8_t(1u<<(bit%8));
            }
        }else{
            BitVector v(o.width,BigInt(*raw));
            BigInt n=o.encoding==OperandEncoding::sleb?v.signed_value():v.unsigned_value();
            if(o.encoding==OperandEncoding::uleb && n<0)return {};
            unsigned length=0;
            for(;;){
                auto byte=euclidean_mod(n,128).convert_to<std::uint8_t>();
                n=floor_div(n,128);
                bool done=o.encoding==OperandEncoding::uleb?n==0:((n==0&&!(byte&64))||(n==-1&&(byte&64)));
                if(++length< (minimum_lengths.empty()?0:minimum_lengths[i]))done=false;
                if(out.size()>=p.max_bytes||out.size()>=max_instruction_bytes)return {};
                out.push_back(std::uint8_t(byte|(done?0:128)));
                if(done)break;
            }
        }
    }
    return out;
}
std::string canonical_id(const Form& f){return f.alias_of.empty()?f.id:f.alias_of;}
std::optional<Counterexample> check_tuple(const Codec& codec,const Form& f,std::span<const std::uint64_t> values) {
    Counterexample c;c.form_id=f.id;c.context=codec.context();c.operands.assign(values.begin(),values.end());
    auto expected=reference_bytes(codec.profile(),f,values);
    if(!expected){c.reason="reference wire calculation could not encode admitted operands";return c;}
    c.expected=*expected;
    auto encoded=codec.encode(f.id,values);c.observed=encoded.status;c.bytes=encoded.bytes;
    if(!encoded){c.reason="encoding rejected operands admitted by the exact domain: "+encoded.message;return c;}
    if(encoded.bytes!=*expected){c.reason="codec output differs from independently calculated wire encoding";return c;}
    auto decoded=codec.decode(encoded.bytes);c.observed=decoded.status;c.other_form_id=decoded.form_id;c.decoded_operands=decoded.operands;
    if(!decoded){c.reason="encoded bytes could not be decoded: "+decoded.message;return c;}
    const bool matching_form=decoded.form_id==canonical_id(f);
    if(!matching_form||decoded.operands!=c.operands||decoded.consumed!=encoded.bytes.size()||decoded.original!=encoded.bytes) {
        c.reason="decode(encode) does not restore form/operands and exact instruction boundaries";return c;
    }
    auto exact=codec.encode_exact(decoded);c.observed=exact.status;
    if(!exact||exact.bytes!=encoded.bytes){c.reason="encode_exact(decode) failed to restore original wire bytes";return c;}
    return {};
}
FormFinding one_form(const Codec& codec,const Form& f,const VerificationBudget& b,std::size_t remaining,std::size_t remaining_checks) {
    FormFinding r;r.form_id=f.id;r.active=active(f,codec.context());
    if(!r.active){r.reason="inactive in this resolved context";return r;}
    if(f.availability!=Availability::codec){r.reason="active form has no internal bidirectional codec";return r;}
    const auto cap=std::min(b.max_cases_per_form,remaining);
    if(!cap){r.reason="round-trip case budget exhausted";return r;}
    std::vector<Domain> domains;bool all=true;
    std::size_t product=1;bool overflow=false;
    std::uint64_t seed=b.seed^hash_text(f.id);
    for(const auto& op:f.operands){
        auto operand_budget=b;
        const auto available=std::min(b.max_operand_checks_per_form,remaining_checks)-r.operand_checks;
        // At most four check calls per raw-candidate limit (domain plus extrema).
        operand_budget.max_values_per_operand=std::min(b.max_values_per_operand,available/4);
        auto d=domain_of(codec.profile(),f,op,operand_budget,random_word(seed));
        r.operand_checks+=d.checks;
        if(d.fail){r.verdict=Verdict::refuted;r.reason=d.fail->reason;r.counterexample=std::move(d.fail);return r;}
        if(d.values.empty()){
            if(d.exhaustive){
                r.verdict=Verdict::refuted;r.reason="operand has an empty valid domain: "+op.name;
                Counterexample c;c.form_id=f.id;c.reason=r.reason;c.context=codec.context();r.counterexample=std::move(c);
            }else r.reason="no admitted value found within operand sampling budget: "+op.name;
            return r;
        }
        all=all&&d.exhaustive;
        if(product>cap/d.values.size())overflow=true;
        else if(!overflow)product*=d.values.size();
        domains.push_back(std::move(d));
    }
    const bool enumerate_all=all&&!overflow&&product<=cap;
    // If domains are sampled but their product is small, enumerate the
    // sample product; it is still not an exhaustive claim.
    const bool enumerate_product=!overflow&&product<=cap;
    const std::size_t count=enumerate_product?product:cap;
    std::vector<std::uint64_t> values(domains.size());
    for(std::size_t k=0;k<count;++k){
        if(enumerate_product){
            auto index=k;
            for(std::size_t i=0;i<domains.size();++i){auto n=domains[i].values.size();values[i]=domains[i].values[index%n];index/=n;}
        }else {
            for(std::size_t i=0;i<domains.size();++i){
                auto n=domains[i].values.size();
                const auto j=k==0?std::size_t{0}:k==1?n-1:static_cast<std::size_t>(random_word(seed)%n);
                values[i]=domains[i].values[j];
            }
        }
        ++r.cases;
        if(auto fail=check_tuple(codec,f,values)){r.verdict=Verdict::refuted;r.reason=fail->reason;r.counterexample=std::move(fail);return r;}
    }
    r.exhaustive=enumerate_all;
    r.verdict=r.exhaustive?Verdict::verified:Verdict::unknown;
    r.reason=r.exhaustive?"all independently enumerated valid operand tuples satisfy the round-trip contract":"sampled round trips passed; exhaustive domain/product budget not available";
    return r;
}

BigInt wire_word(std::span<const std::uint8_t> bytes) {
    BigInt result=0;
    for(auto i=bytes.rbegin();i!=bytes.rend();++i){result<<=8;result+=*i;}
    return result;
}
bool valid_pattern(const Profile& p,const Form& f) {
    if(f.fixed.size()!=f.mask.size()||f.fixed.size()>p.max_bytes||f.fixed.size()>max_instruction_bytes)return false;
    for(std::size_t i=0;i<f.fixed.size();++i)if((f.fixed[i]&f.mask[i])!=f.fixed[i])return false;
    return true;
}
bool fixed_shape(const Profile& p,const Form& f) {
    if(!valid_pattern(p,f)||f.fixed.empty()||maximum_length(f)>p.max_bytes)return false;
    if(!p.length_rules.empty()){
        // Classified languages admit only fixed-length executable forms;
        // every form must independently imply one exact classifier.
        if(maximum_length(f)!=f.fixed.size())return false;
        std::size_t match_count=0;
        for(const auto& rule:p.length_rules){
            if(rule.fixed.empty()||rule.fixed.size()!=rule.mask.size()||rule.fixed.size()!=p.length_rules.front().fixed.size())return false;
            if(rule.fixed.size()>f.fixed.size()||rule.length!=f.fixed.size())continue;
            bool implies=true;
            for(std::size_t i=0;i<rule.fixed.size();++i)
                if((f.mask[i]&rule.mask[i])!=rule.mask[i]||(f.fixed[i]&rule.mask[i])!=rule.fixed[i]){implies=false;break;}
            if(implies)++match_count;
        }
        if(match_count!=1)return false;
    }
    std::vector<bool> used(f.fixed.size()*8);
    for(std::size_t i=0;i<used.size();++i)used[i]=(f.mask[i/8]&(1u<<(i%8)))!=0;
    for(const auto& o:f.operands){
        if(o.width==0||o.width>64||o.scale==0)return false;
        if(o.encoding!=OperandEncoding::bits){
            if(o.encoding!=OperandEncoding::uleb && o.encoding!=OperandEncoding::sleb)return false;
            if(o.leb_policy!=LebPolicy::canonical && o.leb_policy!=LebPolicy::padded)return false;
            if(!o.slices.empty() || (o.encoding==OperandEncoding::sleb)!=o.is_signed)return false;
            continue;
        }
        if(o.kind==OperandKind::reg && (o.register_bank.empty()||o.is_signed||o.scale!=1))return false;
        if(!o.register_bank.empty() && std::none_of(p.registers.begin(),p.registers.end(),[&](const Register& r){return r.bank==o.register_bank;}))return false;
        if(o.constant && o.slices.empty())continue;
        std::uint64_t raw_used=0;
        for(const auto& s:o.slices){
            if(!s.width||unsigned(s.value_bit)+s.width>o.width||std::size_t(s.wire_bit)+s.width>used.size())return false;
            for(unsigned i=0;i<s.width;++i){
                const auto bit=std::size_t(s.wire_bit)+i;
                const auto raw=std::uint64_t{1}<<(unsigned(s.value_bit)+i);
                if(used[bit]||(raw_used&raw))return false;
                used[bit]=true;raw_used|=raw;
            }
        }
        if(raw_used!=width_mask(o.width))return false;
    }
    return std::all_of(used.begin(),used.end(),[](bool v){return v;});
}
std::optional<std::vector<std::uint64_t>> decode_wire_reference(const Profile& p,const Form& f,std::span<const std::uint8_t> bytes) {
    if(bytes.size()<f.fixed.size())return {};
    for(std::size_t i=0;i<f.fixed.size();++i)if((bytes[i]&f.mask[i])!=f.fixed[i])return {};
    std::vector<std::uint64_t> out;out.reserve(f.operands.size());
    std::size_t pos=f.fixed.size();
    for(const auto& o:f.operands){
        std::uint64_t raw=0;
        if(o.encoding!=OperandEncoding::bits){
            BigInt n=0; bool terminated=false;
            const auto start=pos;
            for(unsigned k=0;k<(unsigned(o.width)+6)/7 && pos<bytes.size() && pos<p.max_bytes;++k){
                const auto byte=bytes[pos++];
                n+=BigInt(byte&127)*power_of_two(7*k);
                if(byte&128)continue;
                if(o.encoding==OperandEncoding::sleb && (byte&64))n-=power_of_two(7*(k+1));
                const BigInt min=o.is_signed?-power_of_two(o.width-1):BigInt(0);
                const BigInt max=o.is_signed?power_of_two(o.width-1)-1:power_of_two(o.width)-1;
                if(n<min||n>max)return {};
                raw=BitVector(o.width,n).unsigned_value().convert_to<std::uint64_t>();
                if(o.leb_policy==LebPolicy::canonical && pos-start>1){
                    const auto prev=bytes[pos-2];
                    // Redundant final sign-extension or zero-extension group.
                    if(o.encoding==OperandEncoding::uleb ? byte==0 :
                        ((byte==0 && !(prev&64)) || (byte==127 && (prev&64))))return {};
                }
                terminated=true;break;
            }
            if(!terminated)return {};
        }else if(o.constant&&o.slices.empty()){
            auto c=raw_of(p,o,*o.constant);if(!c)return {};raw=*c;
        }else for(const auto& s:o.slices)for(unsigned b=0;b<s.width;++b){
            auto wire=std::size_t(s.wire_bit)+b;
            if(bytes[wire/8]&(1u<<(wire%8)))raw|=std::uint64_t{1}<<(unsigned(s.value_bit)+b);
        }
        auto value=logical_of(p,o,raw);if(!value)return {};out.push_back(*value);
    }
    return out;
}
struct ContextWitness {
    bool impossible=false, malformed=false;
    Context context;
    std::string reason;
};
ContextWitness common_context(const Profile& p,const Form& a,const Form& b) {
    ContextWitness r;r.context.use_defaults=false;
    auto known_mode=[&](const std::string& m){return std::find(p.modes.begin(),p.modes.end(),m)!=p.modes.end();};
    for(const auto* f:{&a,&b})for(const auto& mode:f->modes)if(!known_mode(mode)){
        r.malformed=true;r.reason="mode gate references unknown architecture mode";return r;
    }
    auto accepts=[&](const Form& f,const std::string& m){return f.modes.empty()||std::find(f.modes.begin(),f.modes.end(),m)!=f.modes.end();};
    if(!p.modes.empty()){
        bool found=false;for(const auto& m:p.modes)if(accepts(a,m)&&accepts(b,m)){found=true;r.context.mode=m;break;}
        if(!found){r.impossible=true;r.reason="mode predicates are disjoint";return r;}
    }
    std::set<std::string> required,excluded;
    for(const auto* f:{&a,&b}){
        required.insert(f->requires_features.begin(),f->requires_features.end());
        excluded.insert(f->excludes_features.begin(),f->excludes_features.end());
    }
    auto lookup=[&](const std::string& name)->const Feature*{
        auto it=std::find_if(p.features.begin(),p.features.end(),[&](const Feature& f){return f.name==name;});
        return it==p.features.end()?nullptr:&*it;
    };
    // Reject malformed references rather than treating an unknown feature as
    // absent. Compute closure independently over the explicitly required set.
    for(auto& name:excluded)if(!lookup(name)){r.malformed=true;r.reason="unknown excluded feature";return r;}
    std::vector<std::string> queue(required.begin(),required.end());
    for(std::size_t i=0;i<queue.size();++i){
        const auto* feature=lookup(queue[i]);
        if(!feature){r.malformed=true;r.reason="unknown required/implied feature";return r;}
        for(const auto& name:feature->implies)if(required.insert(name).second)queue.push_back(name);
    }
    for(const auto& name:required){
        if(excluded.contains(name)){r.impossible=true;r.reason="required feature closure intersects excluded features";return r;}
        const auto* feature=lookup(name);
        for(const auto& conflict:feature->conflicts){
            if(!lookup(conflict)){r.malformed=true;r.reason="unknown conflicting feature";return r;}
            if(required.contains(conflict)){r.impossible=true;r.reason="required feature closure contains conflicting features";return r;}
        }
    }
    r.context.features.assign(required.begin(),required.end());
    std::string error;
    auto actual=resolve_context(p,r.context,&error);
    if(!actual||!active(a,*actual)||!active(b,*actual)){
        r.malformed=true;r.reason="model did not admit constructed common context: "+error;return r;
    }
    r.context=std::move(*actual);
    return r;
}
// Enumerate independently representable wire streams. For any common
// stream, at least one of the two decodes consumes a longest prefix. That
// prefix must occur in one of these two enumerations, including legal padding.
struct WireDomain {
    std::vector<std::uint64_t> values;
    bool exhaustive=false;
};
WireDomain wire_domain(const Profile& p,const Operand& o,std::size_t cap,std::uint64_t& seed) {
    WireDomain result;
    if(!cap)return result;
    auto logical=[&](std::uint64_t v){if(raw_of(p,o,v))result.values.push_back(v);};
    auto raw=[&](std::uint64_t v){if(auto l=logical_of(p,o,v))result.values.push_back(*l);};
    if(o.constant){logical(*o.constant);result.exhaustive=true;}
    else if(!o.allowed.empty()){
        result.exhaustive=o.allowed.size()<=cap;
        for(std::size_t i=0;i<std::min(cap,o.allowed.size());++i)logical(o.allowed[i]);
    } else if(!o.register_bank.empty()){
        std::size_t seen=0;result.exhaustive=true;
        for(const auto& r:p.registers)if(r.bank==o.register_bank){
            if(seen++==cap){result.exhaustive=false;break;}logical(r.encoding);
        }
    } else if(o.width<64 && (std::uint64_t{1}<<o.width)<=cap){
        result.exhaustive=true;
        for(std::uint64_t i=0;i<(std::uint64_t{1}<<o.width);++i)raw(i);
    } else {
        const auto mask=width_mask(o.width);
        for(std::size_t i=0;i<cap;++i)
            raw(i==0?0:i==1?mask:i==2?1:i==3?(mask>>1):random_word(seed)&mask);
    }
    std::sort(result.values.begin(),result.values.end());
    result.values.erase(std::unique(result.values.begin(),result.values.end()),result.values.end());
    return result;
}
bool variable_candidates(const Profile& p,const Form& source,const Form& other,const Context& context,
                         const VerificationBudget& budget,std::size_t cap,OverlapFinding& result,
                         bool reversed) {
    if(!cap)return false;
    bool exhaustive=true;std::size_t product=1;bool overflow=false;
    std::uint64_t seed=budget.seed^hash_text(source.id);
    std::vector<WireDomain> domains;
    auto domain_cap=std::min({cap,budget.max_values_per_operand,
        budget.max_operand_checks_per_form/std::max<std::size_t>(source.operands.size(),1)});
    for(const auto& operand:source.operands){
        auto d=wire_domain(p,operand,domain_cap,seed);
        if(d.values.empty())return d.exhaustive;
        exhaustive&=d.exhaustive;
        if(product>cap/d.values.size())overflow=true;
        else if(!overflow)product*=d.values.size();
        domains.push_back(std::move(d));
    }
    std::vector<std::uint64_t> values(domains.size());
    const auto count=overflow?cap:product;
    std::vector<unsigned> lengths(domains.size());
    const auto initial=result.candidates;
    for(std::size_t k=0;k<count;++k){
        auto index=k;
        for(std::size_t i=0;i<domains.size();++i){
            const auto n=domains[i].values.size();
            values[i]=domains[i].values[overflow?(k==0?0:k==1?n-1:random_word(seed)%n):index%n];
            index/=n;
            lengths[i]=0;
        }
        bool done=false;
        while(!done){
            if(result.candidates-initial>=cap)return false;
            ++result.candidates;
            auto bytes=reference_bytes(p,source,values,lengths);
            if(!bytes){exhaustive=false;}
            else {
                auto a=decode_wire_reference(p,source,*bytes),b=decode_wire_reference(p,other,*bytes);
                if(a&&b){
                    Counterexample c;c.form_id=result.form_id;c.other_form_id=result.other_form_id;c.bytes=std::move(*bytes);
                    c.operands=reversed?*b:*a;c.decoded_operands=reversed?*a:*b;
                    c.context=context;c.observed=Status::ok;c.reason="two independently legal decodes of one concrete stream prefix";
                    result.counterexample=std::move(c);result.verdict=Verdict::refuted;result.reason=result.counterexample->reason;
                    return false;
                }
            }
            // Enumerate each minimum LEB length up to the field's legal width.
            // Smaller-than-canonical requests simply repeat the canonical value.
            std::size_t i=0;
            while(i<lengths.size()){
                const auto& op=source.operands[i];
                const auto max=op.encoding!=OperandEncoding::bits&&op.leb_policy==LebPolicy::padded?
                    (unsigned(op.width)+6)/7:0;
                if(lengths[i]<max){++lengths[i];break;}
                lengths[i++]=0;
            }
            done=i==lengths.size();
        }
    }
    return exhaustive&&!overflow;
}
OverlapFinding pair(const Profile& p,const Form& a,const Form& b,const VerificationBudget& budget,std::size_t remaining) {
    OverlapFinding r;r.form_id=a.id;r.other_form_id=b.id;
    r.declared_alias=a.id!=b.id&&canonical_id(a)==canonical_id(b);
    r.distinct_priority=a.priority!=b.priority;
    if(a.availability!=Availability::codec||b.availability!=Availability::codec){r.reason="external/metadata-only form has no complete codec contract";return r;}
    if(!valid_pattern(p,a)||!valid_pattern(p,b)){r.reason="malformed fixed pattern";return r;}
    // Common-prefix incompatibility: ((A xor B) & maskA & maskB) != 0.
    // Convert the wire prefix to exact CCINT BitVectors, avoiding any native
    // 32/64-bit width assumptions or target byte-order confusion.
    const auto common=std::min(a.fixed.size(),b.fixed.size());
    if(common){
        auto vec=[&](const Bytes& bytes){return BitVector(unsigned(common*8),wire_word(std::span(bytes).first(common)));};
        auto contradiction=(vec(a.fixed)^vec(b.fixed))&vec(a.mask)&vec(b.mask);
        if(contradiction.unsigned_value()!=0){
            r.verdict=Verdict::verified;r.exhaustive=true;
            r.conflicting_wire_bit=boost::multiprecision::lsb(contradiction.unsigned_value());
            if(!recheck_mask_conflict(a,b,*r.conflicting_wire_bit)){
                r.verdict=Verdict::unknown;r.exhaustive=false;r.conflicting_wire_bit.reset();
                r.reason="mask conflict certificate failed independent bit recheck";return r;
            }
            r.proof=OverlapProof::fixed_bit;
            r.reason="CCINT mask contradiction: one common wire bit is required to be both zero and one";
            return r;
        }
    }
    const auto ctx=common_context(p,a,b);
    if(ctx.impossible){r.verdict=Verdict::verified;r.exhaustive=true;r.proof=OverlapProof::incompatible_context;r.reason=ctx.reason;return r;}
    if(ctx.malformed){r.reason=ctx.reason;return r;}
    if(!fixed_shape(p,a)||!fixed_shape(p,b)){
        r.reason="unsupported or malformed field geometry";return r;
    }
    if(maximum_length(a)!=a.fixed.size()||maximum_length(b)!=b.fixed.size()){
        const auto cap=std::min({budget.max_overlap_candidates_per_pair,budget.max_overlap_candidates,remaining});
        // Reserve half for each direction when possible; reassign unused first-half work.
        const bool first=variable_candidates(p,a,b,ctx.context,budget,(cap+1)/2,r,false);
        if(r.counterexample)return r;
        const bool second=variable_candidates(p,b,a,ctx.context,budget,cap-r.candidates,r,true);
        if(r.counterexample)return r;
        r.exhaustive=first&&second;
        if(r.exhaustive)r.proof=OverlapProof::finite_wires;
        r.verdict=r.exhaustive?Verdict::verified:Verdict::unknown;
        r.reason=r.exhaustive?"both finite wire domains exhausted without common decode":
            "no common decode found within bounded wire-domain samples";
        return r;
    }
    // Solve the remaining finite mask intersection. For each free wire bit
    // enumerate when budget permits; otherwise try deterministic samples.
    const auto length=std::max(a.fixed.size(),b.fixed.size());
    Bytes merged(length,0),mask(length,0);std::vector<std::size_t> free;
    for(const auto* f:{&a,&b})for(std::size_t i=0;i<f->fixed.size();++i){merged[i]|=f->fixed[i];mask[i]|=f->mask[i];}
    for(std::size_t i=0;i<length*8;++i)if(!(mask[i/8]&(1u<<(i%8))))free.push_back(i);
    const auto cap=std::min({budget.max_overlap_candidates_per_pair,budget.max_overlap_candidates,remaining});
    if(!cap){r.reason="compatible prefixes; candidate budget exhausted";return r;}
    const bool exhaustive=free.size()<64&&(std::uint64_t{1}<<free.size())<=cap;
    const std::size_t count=exhaustive?static_cast<std::size_t>(std::uint64_t{1}<<free.size()):cap;
    std::uint64_t seed=budget.seed^hash_text(a.id)^(hash_text(b.id)<<1);
    for(std::size_t k=0;k<count;++k){
        Bytes candidate=merged;
        std::uint64_t word=0;
        for(std::size_t i=0;i<free.size();++i){
            if(!exhaustive&&i%64==0)word=random_word(seed);
            bool set=exhaustive?((std::uint64_t(k)>>i)&1u)!=0:(k==0?false:k==1?true:((word>>(i%64))&1u)!=0);
            if(set)candidate[free[i]/8]|=std::uint8_t(1u<<(free[i]%8));
        }
        ++r.candidates;
        auto va=decode_wire_reference(p,a,candidate),vb=decode_wire_reference(p,b,candidate);
        if(va&&vb){
            Counterexample c;c.form_id=a.id;c.other_form_id=b.id;c.bytes=std::move(candidate);c.operands=std::move(*va);c.decoded_operands=std::move(*vb);
            c.context=ctx.context;c.observed=Status::ok;c.reason="two legal fixed-layout decodes of one concrete stream prefix";
            r.counterexample=std::move(c);r.verdict=Verdict::refuted;r.reason=r.counterexample->reason;return r;
        }
    }
    r.exhaustive=exhaustive;
    if(exhaustive)r.proof=OverlapProof::finite_wires;
    r.verdict=exhaustive?Verdict::verified:Verdict::unknown;
    r.reason=exhaustive?"all streams satisfying both fixed masks were excluded by at least one operand domain":"samples found no common legal decode; fixed-mask overlap remains unresolved";
    return r;
}
Verdict merge_verdict(Verdict a,Verdict b) noexcept {
    if(a==Verdict::refuted||b==Verdict::refuted)return Verdict::refuted;
    if(a==Verdict::unknown||b==Verdict::unknown)return Verdict::unknown;
    return Verdict::verified;
}
} // namespace

std::string_view verdict_name(Verdict v) noexcept {
    switch(v){case Verdict::verified:return "verified";case Verdict::refuted:return "refuted";case Verdict::unknown:return "unknown";}
    return "unknown";
}
FormFinding verify_form(const Codec& codec,std::string_view id,const VerificationBudget& budget) {
    auto b=bounded(budget);
    if(const auto* f=find_form(codec.profile(),id))return one_form(codec,*f,b,b.max_total_cases,b.max_total_operand_checks);
    FormFinding r;r.form_id=std::string(id);r.reason="unknown instruction form";return r;
}
RoundtripReport verify_roundtrip(const Codec& codec,const VerificationBudget& budget) {
    auto b=bounded(budget);RoundtripReport r;r.context=codec.context();bool any=false;r.verdict=Verdict::verified;
    for(const auto& f:codec.profile().forms){
        auto report=one_form(codec,f,b,b.max_total_cases-r.cases,b.max_total_operand_checks-r.operand_checks);
        r.cases+=report.cases;r.operand_checks+=report.operand_checks;
        if(report.active){any=true;r.verdict=merge_verdict(r.verdict,report.verdict);}
        r.forms.push_back(std::move(report));
    }
    if(!any)r.verdict=Verdict::unknown;
    return r;
}
bool recheck_mask_conflict(const Form& a,const Form& b,std::size_t wire_bit) noexcept {
    if(a.fixed.size()!=a.mask.size()||b.fixed.size()!=b.mask.size())return false;
    const auto byte=wire_bit/8;
    if(byte>=a.fixed.size()||byte>=b.fixed.size())return false;
    const auto bit=std::uint8_t(1u<<(wire_bit%8));
    return (a.mask[byte]&bit)&&(b.mask[byte]&bit)&&((a.fixed[byte]^b.fixed[byte])&bit);
}
bool recheck_overlap_witness(const Profile& p,const Form& a,const Form& b,const Counterexample& c) {
    if(c.form_id!=a.id||c.other_form_id!=b.id||!c.context||
       a.availability!=Availability::codec||b.availability!=Availability::codec||
       !fixed_shape(p,a)||!fixed_shape(p,b)||c.bytes.size()>p.max_bytes)return false;
    auto context=resolve_context(p,*c.context);
    if(!context||context->mode!=c.context->mode||context->features!=c.context->features||
       !active(a,*context)||!active(b,*context))return false;
    auto av=decode_wire_reference(p,a,c.bytes),bv=decode_wire_reference(p,b,c.bytes);
    return av&&bv&&*av==c.operands&&*bv==c.decoded_operands;
}
ProfileVerificationReport verify_profile(const Profile& p,const VerificationBudget& budget) {
    ProfileVerificationReport report;
    auto b=bounded(budget);
    if(!validate(p).ok())return report;
    report.verdict=Verdict::verified;
    std::set<std::pair<std::string,std::vector<std::string>>> seen;
    auto modes=p.modes;if(modes.empty())modes.emplace_back();
    // Binary counter without machine-word feature limit.
    std::vector<bool> bits(p.features.size());
    bool complete=false;
    while(!complete){
        for(const auto& mode:modes){
            if(report.attempts>=b.max_context_attempts){
                report.verdict=merge_verdict(report.verdict,Verdict::unknown);return report;
            }
            ++report.attempts;
            Context candidate;candidate.mode=mode;candidate.use_defaults=false;
            for(std::size_t i=0;i<bits.size();++i)if(bits[i])candidate.features.push_back(p.features[i].name);
            auto actual=resolve_context(p,candidate);
            if(!actual)continue;
            if(!seen.emplace(actual->mode,actual->features).second)continue;
            if(report.contexts.size()>=b.max_contexts){
                report.verdict=merge_verdict(report.verdict,Verdict::unknown);return report;
            }
            VerificationBudget limited=b;limited.max_total_cases-=report.cases;limited.max_total_operand_checks-=report.operand_checks;
            auto checked=verify_roundtrip(Codec(p,*actual),limited);
            report.cases+=checked.cases;report.operand_checks+=checked.operand_checks;
            report.verdict=merge_verdict(report.verdict,checked.verdict);
            report.contexts.push_back(std::move(checked));
        }
        std::size_t i=0;while(i<bits.size()&&bits[i]){bits[i]=false;++i;}
        if(i==bits.size())complete=true;else bits[i]=true;
    }
    report.exhaustive=true;
    if(report.contexts.empty())report.verdict=Verdict::unknown;
    return report;
}
OverlapFinding verify_overlap(const Profile& p,const Form& a,const Form& b,const VerificationBudget& budget) {
    auto bounded_budget=bounded(budget);
    auto result=pair(p,a,b,bounded_budget,bounded_budget.max_overlap_candidates);
    if(result.counterexample&&!recheck_overlap_witness(p,a,b,*result.counterexample)){
        result.verdict=Verdict::unknown;result.counterexample.reset();result.reason="common stream evidence failed independent revalidation";
    }
    return result;
}
bool recheck_overlap_proof(const Profile& p,const Form& a,const Form& b,const OverlapFinding& claim,const VerificationBudget& budget) {
    if(claim.verdict!=Verdict::verified||!claim.exhaustive||claim.form_id!=a.id||claim.other_form_id!=b.id||
        a.availability!=Availability::codec||b.availability!=Availability::codec||!valid_pattern(p,a)||!valid_pattern(p,b))return false;
    switch(claim.proof){
        case OverlapProof::fixed_bit:return claim.conflicting_wire_bit&&recheck_mask_conflict(a,b,*claim.conflicting_wire_bit);
        case OverlapProof::incompatible_context:{auto c=common_context(p,a,b);return c.impossible&&!c.malformed;}
        case OverlapProof::finite_wires:{
            // Replay independently of recorded program output and candidate
            // counts, with reversed form order and freshly computed domains.
            auto limit=bounded(budget);auto replay=pair(p,b,a,limit,limit.max_overlap_candidates);
            return replay.verdict==Verdict::verified&&replay.exhaustive&&replay.proof==OverlapProof::finite_wires;
        }
        case OverlapProof::none:return false;
    }
    return false;
}
OverlapReport verify_overlaps(const Profile& p,const VerificationBudget& budget) {
    auto b=bounded(budget);OverlapReport r;r.verdict=Verdict::verified;
    for(std::size_t i=0;i<p.forms.size();++i)for(std::size_t j=i+1;j<p.forms.size();++j){
        if(r.pairs.size()>=b.max_pairs){r.truncated=true;r.verdict=merge_verdict(r.verdict,Verdict::unknown);return r;}
        auto pair_budget=b;pair_budget.max_overlap_candidates-=r.candidates;
        auto report=verify_overlap(p,p.forms[i],p.forms[j],pair_budget);
        r.candidates+=report.candidates;r.verdict=merge_verdict(r.verdict,report.verdict);r.pairs.push_back(std::move(report));
    }
    return r;
}
GoldenReport verify_goldens(const Codec& codec,std::span<const GoldenCase> cases,const VerificationBudget& budget) {
    auto b=bounded(budget);GoldenReport r;r.verdict=cases.empty()?Verdict::unknown:Verdict::verified;
    for(const auto& g:cases){
        if(r.cases.size()>=b.max_total_cases){r.truncated=true;r.verdict=merge_verdict(r.verdict,Verdict::unknown);break;}
        GoldenFinding found;found.name=g.name;
        const auto* f=find_form(codec.profile(),g.form_id);
        Counterexample c;c.form_id=g.form_id;c.expected=g.expected;c.operands=g.operands;c.context=codec.context();
        auto encoded=codec.encode(g.form_id,g.operands);c.bytes=encoded.bytes;c.observed=encoded.status;
        if(!encoded||encoded.bytes!=g.expected)c.reason="encoder does not match independent golden bytes";
        else{
            auto d=codec.decode(g.expected);c.observed=d.status;c.other_form_id=d.form_id;c.decoded_operands=d.operands;
            std::string desired=g.expected_decoded_form.empty()?(f?canonical_id(*f):g.form_id):g.expected_decoded_form;
            if(!d||d.form_id!=desired||d.operands!=g.operands||d.original!=g.expected||d.consumed!=g.expected.size())
                c.reason="decoder does not match independent golden form/operand/length expectation";
            else{
                auto exact=codec.encode_exact(d);c.observed=exact.status;
                if(!exact||exact.bytes!=g.expected)c.reason="exact re-encoding does not match independent golden";
            }
        }
        if(!c.reason.empty()){found.verdict=Verdict::refuted;found.reason=c.reason;found.counterexample=std::move(c);}
        else{found.verdict=Verdict::verified;found.reason="encoder, decoder and exact re-encoding match this golden case";}
        r.verdict=merge_verdict(r.verdict,found.verdict);r.cases.push_back(std::move(found));
    }
    return r;
}
} // namespace edir
