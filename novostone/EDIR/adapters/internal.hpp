#pragma once
#include <edir/adapters.hpp>
#include <algorithm>
#include <bit>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <map>
#include <set>

namespace edir::adapters::detail {
inline std::string read(const std::filesystem::path& path, const ImportOptions& options) {
    if (!options.max_source_bytes || options.max_source_bytes > (64u<<20))
        throw std::invalid_argument("invalid import source limit");
    std::ifstream in(path,std::ios::binary);
    if(!in) throw std::runtime_error("cannot open "+path.string());
    std::string out;
    char buf[64u<<10];
    while(in.read(buf,sizeof buf)||in.gcount()){
        const auto n=static_cast<std::size_t>(in.gcount());
        if(n > options.max_source_bytes-out.size())
            throw std::runtime_error("import source exceeds limit: "+path.string());
        out.append(buf,n);
    }
    if(in.bad()) throw std::runtime_error("cannot read "+path.string());
    return out;
}
inline void ensure_count(std::size_t n,const ImportOptions& opt) {
    if (!opt.max_forms || opt.max_forms > 16384 || n>opt.max_forms || n>8192)
        throw std::invalid_argument("import form limit");
}
inline std::uint64_t mask(unsigned n) { return n==64?UINT64_MAX:n?((std::uint64_t{1}<<n)-1):0; }
inline std::string mnemonic(std::string_view syntax,std::string_view def){
    const auto at=syntax.find_first_not_of(" \r\n\t");
    if(at==std::string_view::npos)return std::string(def);
    syntax.remove_prefix(at);
    const auto end=syntax.find_first_of(" \r\n\t{");
    auto first=syntax.substr(0,end);
    return first.empty()?std::string(def):std::string(first);
}
inline void add_effect(Form& f,std::string effect){
    if(std::find(f.effects.begin(),f.effects.end(),effect)==f.effects.end())
        f.effects.push_back(std::move(effect));
}
inline void unavailable(ImportResult& out,Form& f,std::string reason,
                        std::string codec,Availability avail=Availability::external) {
    f.availability=avail;
    f.external_codec=avail==Availability::external?std::move(codec):"";
    f.unavailable_reason=reason;
    // Do not register an unsupported prefix as if it were executable.
    f.fixed.clear(); f.mask.clear(); f.alias_of.clear();
    for(auto& operand:f.operands) {operand.slices.clear();operand.relocation.reset();}
    out.notes.push_back({f.id,"unavailable",std::move(reason)});
}
inline void append(Bytes& out,std::uint64_t n,unsigned count,ByteOrder order) {
    for(unsigned i=0;i<count;++i)
        out.push_back(static_cast<std::uint8_t>(n>>((order==ByteOrder::big?count-i-1:i)*8)));
}
inline void bitmaps(Form& form,Operand& op,unsigned wire,unsigned value) {
    if(wire>=form.mask.size()*8 || value>=64)throw std::invalid_argument("import field out of bounds");
    const auto flag=static_cast<std::uint8_t>(1u<<(wire%8));
    if((form.mask[wire/8]&flag)==0 || (form.fixed[wire/8]&flag)!=0)
        throw std::invalid_argument("import field overlaps another field or fixed-one");
    form.mask[wire/8]&=static_cast<std::uint8_t>(~flag);
    if(!op.slices.empty()) {
        auto& s=op.slices.back();
        if(s.wire_bit+s.width==wire && s.value_bit+s.width==value && s.width<64) {
            ++s.width;return;
        }
    }
    op.slices.push_back({static_cast<std::uint16_t>(wire),1,static_cast<std::uint8_t>(value)});
}
inline void finish(ImportResult& out, const ImportOptions& opt,
                   std::string_view external, bool source_order_available) {
    auto& p=out.profile;
    ensure_count(p.forms.size(),opt);
    if(opt.overlap_policy==OverlapPolicy::preserve_source_order && !source_order_available)
        throw std::invalid_argument("source-order compatibility is only supported for ArchML");
    std::vector<bool> conflicts(p.forms.size(),false);
    std::size_t pairs=0;
    // Compare normalized wire predicates, including feature/mode conditions.
    // Demote all potentially conflicting forms in the default strict policy.
    for(std::size_t i=0;i<p.forms.size();++i){
        auto& a=p.forms[i];
        if(a.availability!=Availability::codec||!a.alias_of.empty())continue;
        for(std::size_t j=i+1;j<p.forms.size();++j){
            auto& b=p.forms[j];
            if(b.availability!=Availability::codec||!b.alias_of.empty())continue;
            bool compatible=true;
            for(std::size_t k=0;k<std::min(a.fixed.size(),b.fixed.size());++k)
                if(((a.fixed[k]^b.fixed[k])&a.mask[k]&b.mask[k])!=0){compatible=false;break;}
            if(!compatible)continue;
            if(++pairs>1000000)throw std::invalid_argument("import overlap-pair budget exceeded");
            if(may_overlap(p,a,b)){
                conflicts[i]=conflicts[j]=true;
                if(opt.overlap_policy==OverlapPolicy::preserve_source_order)
                    out.notes.push_back({b.id,"source-order-overlap","ArchML source precedence: "+a.id+" before "+b.id});
                else
                    out.notes.push_back({b.id,"ambiguous-wire","may overlap "+a.id+"; both retained as unavailable"});
            }
        }
    }
    if(opt.overlap_policy==OverlapPolicy::preserve_source_order) {
        for(std::size_t i=0;i<p.forms.size();++i)
            if(conflicts[i])p.forms[i].priority=static_cast<std::int32_t>(p.forms.size()-i);
    } else {
        for(std::size_t i=0;i<p.forms.size();++i)
            if(conflicts[i])unavailable(out,p.forms[i],"potential overlapping wire predicates; explicit disambiguation required",
                                      std::string(external));
    }
    for(auto& f:p.forms)if(!f.alias_of.empty()){
        const auto* canonical=find_form(p,f.alias_of);
        if(!canonical||canonical->availability!=Availability::codec)
            unavailable(out,f,"canonical alias target has ambiguous wire predicates",std::string(external));
    }
    std::size_t max=1;
    for(const auto& f:p.forms)
        if(f.availability==Availability::codec)max=std::max(max,maximum_length(f));
    p.max_bytes=static_cast<std::uint16_t>(max);
    auto diagnostics=validate(p);
    if(!diagnostics.ok()) {
        std::string error="imported EDIR model invalid";
        for(const auto& d:diagnostics.diagnostics)
            if(d.severity==Diagnostic::Severity::error)error+="\n"+d.code+" "+d.subject+": "+d.message;
        throw std::invalid_argument(error);
    }
}
} // namespace edir::adapters::detail
