#include <edir/model.hpp>

#include <algorithm>
#include <array>
#include <bitset>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace edir {
namespace {
constexpr std::size_t form_limit = 8192;
constexpr std::size_t feature_limit = 1024;
constexpr std::size_t feature_edge_limit = 65536;
constexpr std::size_t mode_limit = 256;
constexpr std::size_t register_limit = 16384;
constexpr std::size_t operands_per_form = 128;
constexpr std::size_t operand_budget = 131072;
constexpr std::size_t domain_budget = 1048576;
constexpr std::size_t overlap_budget = 1000000;
constexpr std::size_t diagnostic_limit = 512;
constexpr std::uint64_t signed_max = (std::uint64_t{1} << 63U) - 1;
constexpr std::uint64_t signed_min_magnitude = std::uint64_t{1} << 63U;

constexpr std::uint64_t low_mask(unsigned width) noexcept {
    if (width >= 64U) return std::numeric_limits<std::uint64_t>::max();
    if (width == 0U) return 0;
    return (std::uint64_t{1} << width) - 1;
}

template<class T, class U>
bool contains(const std::vector<T>& values, const U& value) noexcept {
    return std::find(values.begin(), values.end(), value) != values.end();
}

bool token(std::string_view value) noexcept {
    return !value.empty() && value.size() <= 256 &&
           std::all_of(value.begin(), value.end(), [](unsigned char ch) {
               return ch >= 0x21 && ch <= 0x7e;
           });
}

bool text(std::string_view value, std::size_t limit = 16384) noexcept {
    return value.size() <= limit && value.find('\0') == std::string_view::npos;
}

template<class T>
bool unique(const std::vector<T>& values) {
    return std::set<T>(values.begin(), values.end()).size() == values.size();
}

template<class T>
bool set_equal(const std::vector<T>& a, const std::vector<T>& b) {
    return std::set<T>(a.begin(), a.end()) == std::set<T>(b.begin(), b.end());
}

bool valid_encoding(OperandEncoding encoding) noexcept {
    switch (encoding) {
    case OperandEncoding::bits:
    case OperandEncoding::uleb:
    case OperandEncoding::sleb: return true;
    }
    return false;
}

bool valid_kind(OperandKind kind) noexcept {
    switch (kind) {
    case OperandKind::reg:
    case OperandKind::immediate:
    case OperandKind::relative:
    case OperandKind::memory_component:
    case OperandKind::selector: return true;
    }
    return false;
}

bool valid_availability(Availability availability) noexcept {
    switch (availability) {
    case Availability::codec:
    case Availability::external:
    case Availability::metadata_only: return true;
    }
    return false;
}

bool operand_shape(const Operand& op) noexcept {
    if (!valid_kind(op.kind) || !valid_encoding(op.encoding) ||
        op.width == 0 || op.width > 64 || op.scale == 0) return false;
    if (op.leb_policy!=LebPolicy::canonical && op.leb_policy!=LebPolicy::padded)
        return false;
    if (op.encoding==OperandEncoding::bits && op.leb_policy!=LebPolicy::canonical)
        return false;
    if ((op.encoding == OperandEncoding::uleb && op.is_signed) ||
        (op.encoding == OperandEncoding::sleb && !op.is_signed)) return false;
    if (op.kind == OperandKind::reg && op.register_bank.empty()) return false;
    if (!op.register_bank.empty() && (op.is_signed || op.scale != 1)) return false;
    return true;
}

// Pure unsigned arithmetic handles INT64_MIN and width=64 without
// implementation-defined signed conversion or shifts by the word width.
bool numeric_pack(const Operand& op, std::uint64_t logical,
                  std::uint64_t& result) noexcept {
    if (!operand_shape(op)) return false;
    const auto mask = low_mask(op.width);
    const bool negative = op.is_signed && (logical & signed_min_magnitude) != 0;
    const std::uint64_t magnitude = negative ? std::uint64_t{0} - logical : logical;
    if (magnitude % op.scale != 0) return false;
    const auto quotient = magnitude / op.scale;
    if (!op.is_signed) {
        if (quotient > mask) return false;
    } else {
        const auto limit = std::uint64_t{1} << (op.width - 1U);
        if (quotient > (negative ? limit : limit - 1U)) return false;
    }
    result = (negative ? std::uint64_t{0} - quotient : quotient) & mask;
    return true;
}

bool numeric_unpack(const Operand& op, std::uint64_t raw,
                    std::uint64_t& result) noexcept {
    if (!operand_shape(op)) return false;
    const auto mask = low_mask(op.width);
    if ((raw & ~mask) != 0) return false;
    const bool negative = op.is_signed &&
                          (raw & (std::uint64_t{1} << (op.width - 1U))) != 0;
    const auto magnitude = negative ? (std::uint64_t{0} - raw) & mask : raw;
    const auto limit = op.is_signed
        ? (negative ? signed_min_magnitude : signed_max)
        : std::numeric_limits<std::uint64_t>::max();
    if (magnitude > limit / op.scale) return false;
    const auto scaled = magnitude * op.scale;
    result = negative ? std::uint64_t{0} - scaled : scaled;
    return true;
}

bool bank_contains(const Profile& profile, const Operand& op,
                   std::uint64_t logical) noexcept {
    if (op.register_bank.empty()) return true;
    return std::any_of(profile.registers.begin(), profile.registers.end(),
                       [&](const Register& reg) {
                           return reg.bank == op.register_bank && reg.encoding == logical;
                       });
}

bool admits(const Profile& profile, const Operand& op,
            std::uint64_t logical) noexcept {
    return (!op.constant || logical == *op.constant) &&
           (op.allowed.empty() || contains(op.allowed, logical)) &&
           !contains(op.excluded, logical) &&
           bank_contains(profile, op, logical);
}

struct Closure {
    bool well_formed = true;
    bool feasible = true;
    std::string reason;
    std::vector<std::string_view> names;
};

// A transitive implication matrix keeps feature-closure validation linear
// in the number of declarations, rather than traversing a dense graph for
// every instruction form and every overlapping-form pair.
class FeatureGraph {
    using Bits=std::bitset<feature_limit>;
    std::map<std::string_view,std::size_t,std::less<>> index_;
    std::vector<std::vector<std::size_t>> edges_;
    std::vector<Bits> closure_, conflicts_;
    std::vector<std::string_view> names_;
    bool valid_=false;
    std::string reason_;
public:
    explicit FeatureGraph(const Profile& profile) {
        const auto count=profile.features.size();
        if(count>feature_limit) {
            reason_="feature count exceeds model limits";
            return;
        }
        edges_.resize(count);closure_.resize(count);conflicts_.resize(count);
        names_.resize(count);
        std::size_t edge_count=0;
        for(std::size_t i=0;i<count;++i) {
            const auto& feature=profile.features[i];
            if(!token(feature.name)||feature.implies.size()>feature_limit||
               feature.conflicts.size()>feature_limit||
               !index_.emplace(feature.name,i).second) {
                reason_="invalid or duplicate feature: "+feature.name;
                return;
            }
            if(feature.implies.size()>feature_edge_limit-edge_count) {
                reason_="feature edge budget exceeded";return;
            }
            edge_count+=feature.implies.size();
            if(feature.conflicts.size()>feature_edge_limit-edge_count) {
                reason_="feature edge budget exceeded";return;
            }
            edge_count+=feature.conflicts.size();
            names_[i]=feature.name;
        }
        for(std::size_t i=0;i<count;++i) {
            const auto& feature=profile.features[i];
            for(const auto& name:feature.implies) {
                auto pos=index_.find(name);
                if(pos==index_.end()) {reason_="unknown implied feature: "+name;return;}
                edges_[i].push_back(pos->second);
            }
            for(const auto& name:feature.conflicts) {
                auto pos=index_.find(name);
                if(pos==index_.end()) {reason_="unknown conflicting feature: "+name;return;}
                conflicts_[i].set(pos->second);
                // Interpret conflicts symmetrically regardless of spelling.
                conflicts_[pos->second].set(i);
            }
        }
        std::vector<std::uint8_t> states(count,0);
        std::function<bool(std::size_t)> visit=[&](std::size_t i) {
            if(states[i]==2) return true;
            if(states[i]==1) {
                reason_="feature implication cycle at "+std::string(names_[i]);
                return false;
            }
            states[i]=1;
            closure_[i].set(i);
            for(auto j:edges_[i]) {
                if(!visit(j)) return false;
                closure_[i]|=closure_[j];
            }
            states[i]=2;
            return true;
        };
        for(std::size_t i=0;i<count;++i)
            if(!visit(i)) return;
        valid_=true;
    }

    Closure expand(std::span<const std::string_view> roots) const {
        Closure result;
        if(!valid_ || roots.size()>2*feature_limit) {
            result.well_formed=false;
            result.reason=!valid_?reason_:"feature count exceeds model limits";
            return result;
        }
        Bits selected;
        for(auto root:roots) {
            const auto pos=index_.find(root);
            if(pos==index_.end()) {
                result.well_formed=false;
                result.reason="unknown feature: "+std::string(root);
                return result;
            }
            selected|=closure_[pos->second];
        }
        if(selected.none()) return result;
        for(const auto& [name,i]:index_) {
            if(!selected.test(i)) continue;
            const auto conflict=(conflicts_[i]&selected);
            if(conflict.any()) {
                result.feasible=false;
                auto it=std::find_if(index_.begin(),index_.end(),[&](const auto& entry) {
                    return conflict.test(entry.second);
                });
                result.reason="conflicting features: "+std::string(name)+" and "+std::string(it->first);
                return result;
            }
            result.names.push_back(name);
        }
        return result;
    }
};

Closure closure(const Profile& profile,std::span<const std::string_view> roots) {
    return FeatureGraph(profile).expand(roots);
}

std::vector<std::string_view> feature_roots(const std::vector<std::string>& a,
                                           const std::vector<std::string>& b) {
    std::vector<std::string_view> roots;
    roots.reserve(a.size() + b.size());
    for (const auto& name : a) roots.emplace_back(name);
    for (const auto& name : b) roots.emplace_back(name);
    return roots;
}

bool matching_prefix(const Form& a, const Form& b) noexcept {
    if (a.fixed.size() != a.mask.size() || b.fixed.size() != b.mask.size())
        return true; // malformed input cannot establish disjointness
    if ((a.fixed.empty() && a.availability != Availability::codec) ||
        (b.fixed.empty() && b.availability != Availability::codec)) return false;
    const auto n = std::min(a.fixed.size(), b.fixed.size());
    for (std::size_t i = 0; i < n; ++i) {
        if (((a.fixed[i] ^ b.fixed[i]) & a.mask[i] & b.mask[i]) != 0)
            return false;
    }
    return true;
}

bool masks_disjoint(const Form& a, const Form& b) noexcept {
    return !matching_prefix(a,b);
}

// If one form has a small enumerated operand domain, prove disjointness
// against the other operand with exactly the same raw-bit map. Otherwise
// leave the pair conservatively overlapping.
bool finite_domain_disjoint(const Profile& p, const Operand& a,
                            const Operand& b) noexcept {
    if (a.encoding != OperandEncoding::bits || b.encoding != OperandEncoding::bits ||
        a.width != b.width || a.slices.empty() || a.slices != b.slices ||
        a.allowed.size()>256 || b.allowed.size()>256 ||
        a.excluded.size()>256 || b.excluded.size()>256 ||
        ((!a.register_bank.empty()||!b.register_bank.empty()) && p.registers.size()>1024))
        return false;
    auto same_raw_possible = [&](std::uint64_t v) {
        std::uint64_t raw=0, reconstructed=0;
        return pack_operand(p,a,v,raw) && unpack_operand(p,b,raw,reconstructed);
    };
    if (a.constant) return !same_raw_possible(*a.constant);
    if (!a.allowed.empty() && a.allowed.size() <= 256) {
        return std::none_of(a.allowed.begin(), a.allowed.end(), same_raw_possible);
    }
    if (!a.register_bank.empty() && p.registers.size() <= 1024) {
        bool bank_found=false;
        for (const auto& reg : p.registers) {
            if (reg.bank != a.register_bank) continue;
            bank_found=true;
            if (same_raw_possible(reg.encoding)) return false;
        }
        return bank_found;
    }
    return false;
}

// Project another form's fixed wire bits into this operand's raw value.
// A finite allowed domain (or a fully fixed raw value) can prove that no
// admissible operand matches those bits even when the slice layouts differ.
bool fixed_domain_disjoint(const Profile& p,const Operand& op,const Form& other) noexcept {
    if(op.encoding!=OperandEncoding::bits || op.width==0 || op.width>64 ||
       op.slices.empty() || other.fixed.size()!=other.mask.size())return false;
    std::uint64_t raw_mask=0,raw_fixed=0;
    for(const auto& slice:op.slices){
        if(!slice.width || slice.value_bit+slice.width>op.width)return false;
        for(unsigned bit=0;bit<slice.width;++bit){
            const auto wire=static_cast<unsigned>(slice.wire_bit)+bit;
            if(wire/8>=other.mask.size())continue;
            const auto flag=1u<<(wire%8);
            if(!(other.mask[wire/8]&flag))continue;
            const auto raw_flag=std::uint64_t{1}<<(slice.value_bit+bit);
            raw_mask|=raw_flag;
            if(other.fixed[wire/8]&flag)raw_fixed|=raw_flag;
        }
    }
    if(!raw_mask)return false;
    if(raw_mask==low_mask(op.width)){
        std::uint64_t logical{};
        return !unpack_operand(p,op,raw_fixed,logical);
    }
    auto matches=[&](std::uint64_t logical){
        std::uint64_t raw{};
        return pack_operand(p,op,logical,raw) && (raw&raw_mask)==raw_fixed;
    };
    if(op.constant)return !matches(*op.constant);
    if(!op.allowed.empty() && op.allowed.size()<=256)
        return std::none_of(op.allowed.begin(),op.allowed.end(),matches);
    return false;
}

bool context_disjoint(const Profile& profile,const Form& a,const Form& b,
                      const FeatureGraph* graph=nullptr) {
    if (!a.modes.empty() && !b.modes.empty() &&
        std::none_of(a.modes.begin(),a.modes.end(),
                     [&](const std::string& m){return contains(b.modes,m);}))
        return true;
    if (a.requires_features.empty() && b.requires_features.empty()) return false;
    auto roots = feature_roots(a.requires_features,b.requires_features);
    auto required=graph?graph->expand(roots):closure(profile,roots);
    if (!required.well_formed) return false;
    if (!required.feasible) return true;
    for (auto f : required.names) {
        if (contains(a.excludes_features,f) || contains(b.excludes_features,f))
            return true;
    }
    return false;
}

bool same_predicates(const Profile& p,const Form& a,const Form& b,
                     const FeatureGraph* graph=nullptr) {
    const auto& am = a.modes.empty() ? p.modes : a.modes;
    const auto& bm = b.modes.empty() ? p.modes : b.modes;
    if (!set_equal(am,bm) || !set_equal(a.excludes_features,b.excludes_features))
        return false;
    auto ar=feature_roots(a.requires_features,{});
    auto br=feature_roots(b.requires_features,{});
    const auto ac=graph?graph->expand(ar):closure(p,ar);
    const auto bc=graph?graph->expand(br):closure(p,br);
    return ac.well_formed && ac.feasible && bc.well_formed && bc.feasible &&
           ac.names==bc.names;
}

class Validator {
    Validation output_;
    bool truncated_=false;
public:
    void add(std::string code,std::string subject,std::string message,
             Diagnostic::Severity severity=Diagnostic::Severity::error) {
        if(output_.diagnostics.size() < diagnostic_limit) {
            output_.diagnostics.push_back({severity,std::move(code),std::move(subject),
                                           std::move(message)});
        } else if(!truncated_) {
            output_.diagnostics.push_back({Diagnostic::Severity::error,"model.limit","profile",
                                           "diagnostic budget exceeded"});
            truncated_=true;
        }
    }
    void check(bool condition,std::string_view code,std::string_view subject,std::string_view message) {
        if(!condition) add(std::string(code),std::string(subject),std::string(message));
    }
    bool saturated() const noexcept {return truncated_;}
    Validation finish() {return std::move(output_);}
};

} // namespace

std::string_view status_name(Status status) noexcept {
    switch(status) {
    case Status::ok: return "ok";
    case Status::need_more: return "need_more";
    case Status::invalid: return "invalid";
    case Status::unsupported: return "unsupported";
    case Status::ambiguous: return "ambiguous";
    case Status::reserved: return "reserved";
    case Status::limit: return "limit";
    case Status::bad_profile: return "bad_profile";
    case Status::bad_operands: return "bad_operands";
    case Status::not_found: return "not_found";
    }
    return "invalid";
}

bool Validation::ok() const noexcept {
    return std::none_of(diagnostics.begin(),diagnostics.end(),
                        [](const Diagnostic& d){return d.severity==Diagnostic::Severity::error;});
}

const Form* find_form(const Profile& p,std::string_view id) noexcept {
    auto it=std::find_if(p.forms.begin(),p.forms.end(),[&](const Form& f){return f.id==id;});
    return it==p.forms.end()?nullptr:&*it;
}

const Register* find_register(const Profile& p,std::string_view bank,
                              std::string_view name) noexcept {
    auto it=std::find_if(p.registers.begin(),p.registers.end(),[&](const Register& r) {
        return r.bank==bank && (r.name==name || contains(r.aliases,name));
    });
    return it==p.registers.end()?nullptr:&*it;
}

std::optional<Context> resolve_context(const Profile& profile,const Context& input,
                                       std::string* error) {
    auto fail=[&](std::string reason)->std::optional<Context> {
        if(error) *error=std::move(reason);
        return std::nullopt;
    };
    if(profile.modes.size()>mode_limit || profile.features.size()>feature_limit ||
       input.features.size()>feature_limit || profile.default_features.size()>feature_limit)
        return fail("context count exceeds model limits");
    Context resolved;
    resolved.use_defaults=false;
    resolved.mode=input.mode;
    if(resolved.mode.empty()) {
        resolved.mode=profile.default_mode;
        if(resolved.mode.empty() && profile.modes.size()==1)
            resolved.mode=profile.modes.front();
    }
    if(profile.modes.empty()) {
        if(!resolved.mode.empty()) return fail("profile has no modes");
    } else if(resolved.mode.empty() || !contains(profile.modes,resolved.mode)) {
        return fail("unknown or omitted machine mode: " + resolved.mode);
    }
    const std::vector<std::string> empty;
    auto roots=feature_roots(input.features,input.use_defaults?profile.default_features:empty);
    auto expanded=closure(profile,roots);
    if(!expanded.well_formed || !expanded.feasible) return fail(std::move(expanded.reason));
    for(auto name:expanded.names) resolved.features.emplace_back(name);
    if(error) error->clear();
    return resolved;
}

bool active(const Form& form,const Context& context) noexcept {
    if(!form.modes.empty() && !contains(form.modes,context.mode)) return false;
    return std::all_of(form.requires_features.begin(),form.requires_features.end(),
                       [&](const std::string& f){return contains(context.features,f);}) &&
           std::none_of(form.excludes_features.begin(),form.excludes_features.end(),
                        [&](const std::string& f){return contains(context.features,f);});
}

bool pack_operand(const Profile& p,const Operand& op,std::uint64_t logical,
                  std::uint64_t& raw) noexcept {
    std::uint64_t value=0;
    if(!numeric_pack(op,logical,value) || !admits(p,op,logical)) return false;
    raw=value;
    return true;
}

bool unpack_operand(const Profile& p,const Operand& op,std::uint64_t raw,
                    std::uint64_t& logical) noexcept {
    std::uint64_t value=0;
    if(!numeric_unpack(op,raw,value) || !admits(p,op,value)) return false;
    logical=value;
    return true;
}

std::size_t maximum_length(const Form& form) noexcept {
    auto total=form.fixed.size();
    for(const auto& operand:form.operands) {
        if(operand.encoding==OperandEncoding::bits) continue;
        const auto bytes=(static_cast<std::size_t>(operand.width)+6U)/7U;
        if(bytes>std::numeric_limits<std::size_t>::max()-total)
            return std::numeric_limits<std::size_t>::max();
        total+=bytes;
    }
    return total;
}

namespace {
bool overlap_impl(const Profile& p,const Form& a,const Form& b,
                  const FeatureGraph* graph) noexcept {
    if(masks_disjoint(a,b)) return false;
    try {
        if(context_disjoint(p,a,b,graph)) return false;
        if(a.availability==Availability::codec && b.availability==Availability::codec &&
           a.operands.size()<=operands_per_form && b.operands.size()<=operands_per_form &&
           a.operands.size()*b.operands.size()<=1024) {
            for(const auto& ao:a.operands)if(fixed_domain_disjoint(p,ao,b))return false;
            for(const auto& bo:b.operands)if(fixed_domain_disjoint(p,bo,a))return false;
            for(const auto& ao:a.operands) for(const auto& bo:b.operands) {
                if(finite_domain_disjoint(p,ao,bo) || finite_domain_disjoint(p,bo,ao))
                    return false;
            }
        }
    } catch(...) {
        // Allocation failure or unknown structural information never proves
        // disjointness. A caller must treat the pair as potentially matching.
    }
    return true;
}
} // namespace

bool may_overlap(const Profile& p,const Form& a,const Form& b) noexcept {
    return overlap_impl(p,a,b,nullptr);
}

Validation validate(const Profile& p) {
    Validator v;
    v.check(p.version==schema_version,"profile.version","profile","unsupported EDIR schema version");
    v.check(token(p.name)&&token(p.architecture),"profile.name","profile","invalid profile or architecture name");
    v.check(p.byte_order==ByteOrder::little || p.byte_order==ByteOrder::big,
            "profile.byte_order","profile","invalid byte order");
    v.check(p.max_bytes>0 && p.max_bytes<=max_instruction_bytes,"profile.length","profile",
            "maximum instruction length out of range");
    if(p.modes.size()>mode_limit || p.features.size()>feature_limit ||
       p.registers.size()>register_limit || p.forms.size()>form_limit ||
       p.default_features.size()>feature_limit) {
        v.add("model.limit","profile","profile exceeds model count limits");
        return v.finish();
    }

    // Rules are kept deliberately bounded: validation compares each rule
    // pair and each fixed form against these portable prefix predicates.
    if(p.length_rules.size()>256) {
        v.add("model.limit","profile","too many instruction length classifiers");
        return v.finish();
    }
    const auto rule_width=p.length_rules.empty()?0:p.length_rules.front().fixed.size();
    bool rules_valid=true;
    for(std::size_t i=0;i<p.length_rules.size();++i) {
        const auto& r=p.length_rules[i];
        if(!rule_width || rule_width>p.max_bytes || r.fixed.size()!=rule_width ||
           r.mask.size()!=rule_width || (r.length && r.length<rule_width)) {
            v.add("length.pattern","profile","length classifier has inconsistent prefix or length");
            rules_valid=false;
            continue;
        }
        for(std::size_t k=0;k<rule_width;++k)
            if(r.fixed[k]&~r.mask[k]) {
                v.add("length.pattern","profile","classifier fixed bits outside mask");
                rules_valid=false;
                break;
            }
        for(std::size_t j=0;j<i;++j) {
            const auto& q=p.length_rules[j];
            if(q.fixed.size()!=rule_width || q.mask.size()!=rule_width)continue;
            bool overlaps=true;
            for(std::size_t k=0;k<rule_width;++k)
                if((q.fixed[k]^r.fixed[k])&q.mask[k]&r.mask[k])overlaps=false;
            if(overlaps) {
                v.add("length.overlap","profile","instruction length classifiers overlap");
                rules_valid=false;
            }
        }
    }

    std::set<std::string_view,std::less<>> modes, features;
    for(const auto& m:p.modes)
        v.check(token(m)&&modes.emplace(m).second,"mode.name",m,"invalid or duplicate machine mode");
    v.check(p.default_mode.empty() || modes.contains(p.default_mode),"mode.default","profile",
            "default machine mode must be declared");

    for(const auto& f:p.features)
        v.check(token(f.name)&&features.emplace(f.name).second,"feature.name",f.name,
                "invalid or duplicate ISA feature");
    bool feature_refs_valid=true;
    for(const auto& f:p.features) {
        if(f.implies.size()>feature_limit || f.conflicts.size()>feature_limit) {
            v.add("model.limit",f.name,"feature edge count exceeds model limits");
            feature_refs_valid=false;
            continue;
        }
        if(!unique(f.implies)||!unique(f.conflicts)) {
            v.add("feature.duplicate",f.name,"duplicate feature edge");
            feature_refs_valid=false;
        }
        for(const auto& edge:f.implies) {
            if(!features.contains(edge)) {
                v.add("feature.reference",f.name,"unknown implied feature: "+edge);
                feature_refs_valid=false;
            }
        }
        for(const auto& edge:f.conflicts) {
            if(!features.contains(edge)) {
                v.add("feature.reference",f.name,"unknown conflicting feature: "+edge);
                feature_refs_valid=false;
            }
        }
    }
    v.check(unique(p.default_features),"feature.default","profile","duplicate default feature");
    const FeatureGraph graph(p);
    if(feature_refs_valid) {
        for(const auto& f:p.features) {
            const std::array<std::string_view,1> root{f.name};
            const auto result=graph.expand(root);
            if(!result.well_formed || !result.feasible)
                v.add("feature.closure",f.name,result.reason);
        }
        auto roots=feature_roots(p.default_features,{});
        const auto result=graph.expand(roots);
        if(!result.well_formed || !result.feasible)
            v.add("feature.default","profile",result.reason);
    }

    std::map<std::string_view,std::set<std::string_view,std::less<>>,std::less<>> reg_names;
    std::map<std::string_view,std::set<std::uint64_t>,std::less<>> reg_encodings;
    std::size_t values_seen=0;
    for(const auto& reg:p.registers) {
        auto subj=reg.bank+":"+reg.name;
        v.check(token(reg.bank)&&token(reg.name)&&reg.bits!=0,"register.name",subj,
                "invalid register bank, name, or width");
        v.check(reg_names[reg.bank].emplace(reg.name).second,"register.name",subj,
                "duplicate register name in bank");
        v.check(reg_encodings[reg.bank].emplace(reg.encoding).second,"register.encoding",subj,
                "duplicate register encoding in bank; declare aliases explicitly");
        if(reg.aliases.size()>domain_budget-values_seen) {
            v.add("model.limit",subj,"register alias budget exceeded");
            return v.finish();
        }
        values_seen+=reg.aliases.size();
        for(const auto& alias:reg.aliases)
            v.check(token(alias)&&reg_names[reg.bank].emplace(alias).second,"register.alias",subj,
                    "invalid or duplicate register alias: "+alias);
    }

    std::set<std::string_view,std::less<>> form_ids;
    std::size_t operands_seen=0;
    for(const auto& f:p.forms) {
        v.check(token(f.id)&&form_ids.emplace(f.id).second && token(f.mnemonic),
                "form.name",f.id,"invalid or duplicate form identifier or mnemonic");
        v.check(valid_availability(f.availability),"form.availability",f.id,
                "invalid form availability");
        v.check(text(f.syntax)&&text(f.provenance)&&text(f.unavailable_reason),
                "form.metadata",f.id,"invalid or oversized form text");
        const bool codec=f.availability==Availability::codec;
        if(codec) {
            v.check(!f.fixed.empty() && f.external_codec.empty() && f.unavailable_reason.empty(),
                    "form.codec",f.id,"executable form must have a fixed prefix and no opaque codec");
        } else {
            v.check(!f.unavailable_reason.empty(),"form.opaque",f.id,
                    "unavailable form requires an explicit reason");
            if(f.availability==Availability::external)
                v.check(token(f.external_codec),"form.external",f.id,"external form requires a named codec provider");
            else
                v.check(f.external_codec.empty(),"form.external",f.id,"metadata-only form cannot name an executable provider");
            v.check(f.alias_of.empty(),"form.alias",f.id,"unavailable form cannot alias an executable form");
        }
        const bool shape_ok=f.fixed.size()==f.mask.size() &&
                            f.fixed.size()<=p.max_bytes && f.fixed.size()<=max_instruction_bytes;
        v.check(shape_ok,"form.pattern",f.id,"fixed bytes and mask must have equal, bounded length");
        if(shape_ok) {
            for(std::size_t i=0;i<f.fixed.size();++i)
                v.check((f.fixed[i]&~f.mask[i])==0,"form.pattern",f.id,
                        "fixed bits outside mask");
        }

        if(codec && shape_ok && rules_valid && !p.length_rules.empty()) {
            bool classified=false;
            if(f.fixed.size()>=rule_width && maximum_length(f)==f.fixed.size())
                for(const auto& r:p.length_rules) {
                    if(r.length!=f.fixed.size())continue;
                    bool implies=true;
                    for(std::size_t k=0;k<rule_width;++k)
                        if((f.mask[k]&r.mask[k])!=r.mask[k] ||
                           (f.fixed[k]&r.mask[k])!=r.fixed[k])implies=false;
                    if(implies)classified=true;
                }
            v.check(classified,"form.length_rule",f.id,
                    "executable form must imply a classifier of its exact fixed length");
        }

        if(f.modes.size()>mode_limit || f.requires_features.size()>feature_limit ||
           f.excludes_features.size()>feature_limit || f.effects.size()>domain_budget-values_seen) {
            v.add("model.limit",f.id,"form metadata exceeds model limits");
            return v.finish();
        }
        values_seen+=f.effects.size();
        for(const auto& e:f.effects)
            v.check(token(e),"form.effect",f.id,"invalid effect identifier");
        v.check(unique(f.modes)&&unique(f.requires_features)&&unique(f.excludes_features),
                "form.predicate",f.id,"duplicate mode/feature predicate");
        for(const auto& m:f.modes)
            v.check(modes.contains(m),"form.mode",f.id,"unknown machine mode: "+m);
        for(const auto& req:f.requires_features)
            v.check(features.contains(req),"form.feature",f.id,"unknown required feature: "+req);
        for(const auto& excl:f.excludes_features)
            v.check(features.contains(excl),"form.feature",f.id,"unknown excluded feature: "+excl);
        if(feature_refs_valid) {
            auto roots=feature_roots(f.requires_features,{});
            const auto c=graph.expand(roots);
            if(!c.well_formed || !c.feasible) v.add("form.predicate",f.id,c.reason);
            else for(auto implied:c.names)
                v.check(!contains(f.excludes_features,implied),"form.predicate",f.id,
                        "required feature closure intersects excluded features: "+std::string(implied));
        }

        if(f.operands.size()>operands_per_form ||
           f.operands.size()>operand_budget-operands_seen) {
            v.add("model.limit",f.id,"operand budget exceeded");
            return v.finish();
        }
        operands_seen+=f.operands.size();
        std::set<std::string_view,std::less<>> operand_names;
        // A byte bit is already owned if its bit is fixed by the pattern.
        Bytes owned=shape_ok?f.mask:Bytes{};
        for(const auto& op:f.operands) {
            const auto subject=f.id+":"+op.name;
            const bool valid=operand_shape(op);
            v.check(token(op.name)&&operand_names.emplace(op.name).second,"operand.name",subject,
                    "invalid or duplicate operand name");
            v.check(valid,"operand.domain",subject,"invalid operand type, raw width, sign, register bank, or scale");
            const auto bank=reg_encodings.find(op.register_bank);
            if(!op.register_bank.empty())
                v.check(bank!=reg_encodings.end(),"operand.register_bank",subject,
                        "unknown register bank");
            if(op.slices.size()>64 || op.allowed.size()>domain_budget-values_seen) {
                v.add("model.limit",subject,"operand slice or value budget exceeded");
                return v.finish();
            }
            values_seen+=op.allowed.size();
            if(op.excluded.size()>domain_budget-values_seen) {
                v.add("model.limit",subject,"operand excluded-value budget exceeded");
                return v.finish();
            }
            values_seen+=op.excluded.size();
            const std::set<std::uint64_t> excluded(op.excluded.begin(),op.excluded.end());
            v.check(unique(op.allowed)&&excluded.size()==op.excluded.size(),"operand.domain",subject,
                    "duplicate allowed/excluded value");
            if(valid) {
                auto fits_domain=[&](std::uint64_t value) {
                    std::uint64_t raw=0;
                    return numeric_pack(op,value,raw) &&
                           (op.register_bank.empty() ||
                            (bank!=reg_encodings.end() && bank->second.contains(value)));
                };
                bool allowed_possible=false;
                for(auto value:op.allowed) {
                    const bool fits=fits_domain(value);
                    v.check(fits,
                             "operand.allowed",subject,"allowed value violates the raw field or register domain");
                    allowed_possible|=fits && !excluded.contains(value);
                }
                for(auto value:op.excluded) {
                    std::uint64_t raw=0;
                    v.check(numeric_pack(op,value,raw),"operand.excluded",subject,
                            "excluded value does not fit the raw field domain");
                }
                if(op.constant) {
                    const auto value=*op.constant;
                    v.check(fits_domain(value) && !excluded.contains(value) &&
                            (op.allowed.empty() || contains(op.allowed,value)),
                            "operand.constant",subject,
                             "constant violates the operand domain");
                }
                if(!op.constant && !op.allowed.empty()) {
                    // Excluded values subtract from the allowed set. Their
                    // intersection is valid unless the whole domain is empty.
                    v.check(allowed_possible,"operand.domain",subject,"allowed operand has an empty domain after exclusions");
                }
                if(!op.constant && op.allowed.empty() && !op.register_bank.empty() &&
                   bank!=reg_encodings.end()) {
                    const auto& values=bank->second;
                    const bool possible=std::any_of(values.begin(),values.end(),[&](auto logical) {
                        std::uint64_t raw=0;
                        return numeric_pack(op,logical,raw)&&!excluded.contains(logical);
                    });
                    v.check(possible,"operand.domain",subject,"register operand has an empty domain");
                }
                if(!op.constant && op.allowed.empty() && op.register_bank.empty()) {
                    // Determine the exact cardinality of representable values
                    // after scaling, without adding one to UINT64_MAX.
                    const auto positive=op.is_signed
                        ? std::min(low_mask(op.width-1U),signed_max/op.scale)
                        : std::min(low_mask(op.width),std::numeric_limits<std::uint64_t>::max()/op.scale);
                    const auto negative=op.is_signed
                        ? std::min(std::uint64_t{1}<<(op.width-1U),signed_min_magnitude/op.scale)
                        : std::uint64_t{0};
                    const auto count=static_cast<std::uint64_t>(op.excluded.size());
                    if(positive<count && negative<count &&
                       positive+negative+1U<=count)
                        v.add("operand.domain",subject,"all representable raw field values are excluded");
                }
            }
            if(op.relocation) {
                const auto& reloc=*op.relocation;
                v.check(token(reloc.kind)&&op.encoding==OperandEncoding::bits &&
                        !op.constant && !op.slices.empty() &&
                        (reloc.pc_relative || (!reloc.use_instruction_end && reloc.pc_bias==0)),
                        "operand.relocation",subject,"relocation must occupy fixed nonconstant bits and have a coherent PC base");
            }

            if(op.encoding!=OperandEncoding::bits) {
                v.check(op.slices.empty(),"operand.leb",subject,"LEB operands cannot own fixed-prefix slices");
                continue;
            }
            if(op.slices.empty()) {
                if(codec) v.check(op.constant.has_value(),"operand.slices",subject,
                                  "bit operand without slices must be implicit constant");
                continue;
            }
            std::uint64_t value_owned=0;
            for(const auto& slice:op.slices) {
                const auto width=static_cast<unsigned>(slice.width);
                const auto value_bit=static_cast<unsigned>(slice.value_bit);
                const auto wire_bit=static_cast<unsigned>(slice.wire_bit);
                const bool bounds=valid && shape_ok && width>0 && width<=64 &&
                                  value_bit+width<=op.width &&
                                  wire_bit+width<=owned.size()*8U;
                if(!bounds) {
                    v.add("operand.slice_bounds",subject,"slice is empty or outside its operand/wire bounds");
                    continue;
                }
                const auto mask=low_mask(width)<<value_bit;
                v.check((value_owned&mask)==0,"operand.slice_overlap",subject,
                        "overlap in raw operand value bits");
                value_owned|=mask;
                for(unsigned bit=wire_bit;bit<wire_bit+width;++bit) {
                    const auto flag=static_cast<std::uint8_t>(1U<<(bit%8U));
                    auto& byte=owned[bit/8U];
                    v.check((byte&flag)==0,"form.wire_overlap",subject,
                            "wire operand overlaps a fixed or another operand bit");
                    byte=static_cast<std::uint8_t>(byte|flag);
                }
            }
            if(codec && valid)
                v.check(value_owned==low_mask(op.width),"operand.value_coverage",subject,
                        "operand slices must define every raw value bit exactly once");
        }
        if(codec && shape_ok)
            for(auto byte:owned)
                v.check(byte==0xffU,"form.wire_coverage",f.id,
                        "unmasked fixed-prefix bit has no owner");
        if(codec)
            v.check(maximum_length(f)<=p.max_bytes,"form.length",f.id,
                    "maximum encoded length exceeds profile limit");
    }

    for(const auto& f:p.forms) {
        if(f.alias_of.empty()) continue;
        const auto* canonical=find_form(p,f.alias_of);
        v.check(canonical && canonical!=&f && canonical->alias_of.empty() &&
                canonical->availability==Availability::codec &&
                f.availability==Availability::codec &&
                f.priority<canonical->priority &&
                f.fixed==canonical->fixed && f.mask==canonical->mask &&
                f.operands==canonical->operands && same_predicates(p,f,*canonical,&graph),
                "form.alias",f.id,
                "alias must name a direct canonical codec with identical wire mapping/predicates and strictly greater canonical priority");
    }

    std::size_t comparisons=0;
    for(std::size_t i=0;i<p.forms.size();++i) {
        const auto& a=p.forms[i];
        if(!a.alias_of.empty() || a.fixed.empty() || a.fixed.size()!=a.mask.size() ||
           a.fixed.size()>max_instruction_bytes) continue;
        for(std::size_t j=i+1;j<p.forms.size();++j) {
            const auto& b=p.forms[j];
            if(!b.alias_of.empty() || b.fixed.empty() || b.fixed.size()!=b.mask.size() ||
               b.fixed.size()>max_instruction_bytes ||
               a.priority!=b.priority || masks_disjoint(a,b)) continue;
            if(++comparisons>overlap_budget) {
                v.add("model.limit","profile","potentially overlapping pattern comparison budget exceeded");
                return v.finish();
            }
            if(!overlap_impl(p,a,b,&graph)) continue;
            const bool executable=a.availability==Availability::codec ||
                                  b.availability==Availability::codec;
            // An explicitly prioritized pattern does not reach this branch;
            // equal-priority ambiguity is never silently resolved by source order.
            v.add("form.overlap",a.id,"equal-priority patterns may overlap: "+b.id,
                  executable?Diagnostic::Severity::error:Diagnostic::Severity::warning);
            if(v.saturated()) return v.finish();
        }
    }
    return v.finish();
}

} // namespace edir
