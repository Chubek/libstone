#include "internal.hpp"
#include <DSymspec.h>
namespace edir::adapters {
ImportResult import_dsymspec(const ::dsymspec_target& target,ImportOptions options){
    if(options.overlap_policy!=OverlapPolicy::reject_ambiguous)
        throw std::invalid_argument("DSymspec forward recipes have no source-order decode semantics");
    if(!target.name||!*target.name||(!target.declarations&&target.declaration_count))
        throw std::invalid_argument("invalid generated DSymspec catalog");
    if(target.declaration_count>262144||!options.max_source_bytes||options.max_source_bytes>(64u<<20))
        throw std::invalid_argument("DSymspec catalog limit");
    ImportResult out;
    auto& p=out.profile;p.name=target.name;p.architecture=target.name;
    // The target record can declare endian; do not infer from architecture name.
    std::map<std::string,std::size_t> ids;
    auto str=[](const dsymspec_value* v)->std::string{
        if(!v||v->kind!=DSYMSPEC_VALUE_STRING||!v->string)return {};
        if(v->count>4096)throw std::invalid_argument("DSymspec string limit");
        return std::string(v->string,v->count);
    };
    auto strings=[&](const dsymspec_value* v){
        std::vector<std::string> values;
        if(!v)return values;
        if(v->kind!=DSYMSPEC_VALUE_LIST||v->count>1024)return values;
        for(std::size_t i=0;i<v->count;++i){
            auto item=str(dsymspec_at(v,i));
            if(!item.empty()&&std::find(values.begin(),values.end(),item)==values.end())values.push_back(std::move(item));
        }
        return values;
    };
    auto declare_feature=[&](const std::string& name){
        if(!name.empty()&&std::none_of(p.features.begin(),p.features.end(),[&](const auto& f){return f.name==name;}))
            p.features.push_back({name,{},{}});
    };
    std::map<std::pair<std::string,std::uint64_t>,Register> regs;
    std::set<std::pair<std::string,std::string>> names;
    std::size_t forms=0;
    for(std::size_t i=0;i<target.declaration_count;++i){
        const auto& d=target.declarations[i];
        if(d.kind==DSYMSPEC_DECL_FORM)++forms;
        if(d.kind==DSYMSPEC_DECL_TARGET){
            auto endian=str(dsymspec_get(d.record,"byte_order"));
            if(endian.empty())endian=str(dsymspec_get(d.record,"endian"));
            if(endian=="big")p.byte_order=ByteOrder::big;
            if(auto arch=str(dsymspec_get(d.record,"arch"));!arch.empty())p.architecture=arch;
            p.default_features=strings(dsymspec_get(d.record,"features"));
        }else if(d.kind==DSYMSPEC_DECL_FEATURE&&d.name){
            declare_feature(d.name);
        }else if(d.kind==DSYMSPEC_DECL_REGISTER&&d.name){
            auto bank=str(dsymspec_get(d.record,"class"));
            const auto* code=dsymspec_get(d.record,"enc");
            const auto* width=dsymspec_get(d.record,"width");
            if(bank.empty()||!code||!width||code->kind!=DSYMSPEC_VALUE_INTEGER||
               width->kind!=DSYMSPEC_VALUE_INTEGER||code->integer<0||width->integer<=0||width->integer>UINT16_MAX)continue;
            if(!names.emplace(bank,d.name).second)continue;
            Register r{d.name,bank,static_cast<std::uint64_t>(code->integer),static_cast<std::uint16_t>(width->integer),{}};
            auto [pos,ok]=regs.emplace(std::pair{bank,r.encoding},r);
            if(!ok)pos->second.aliases.push_back(r.name);
        }
    }
    for(auto& [key,reg]:regs)p.registers.push_back(std::move(reg));
    for(const auto& feature:p.default_features)declare_feature(feature);
    for(std::size_t i=0;i<target.declaration_count;++i){
        const auto& d=target.declarations[i];
        if(d.name) {
            out.source_metadata+=std::to_string(static_cast<int>(d.kind))+" "+d.name+"\n";
            if(out.source_metadata.size()>options.max_source_bytes)throw std::invalid_argument("DSymspec metadata limit");
        }
        if(forms?d.kind!=DSYMSPEC_DECL_FORM:d.kind!=DSYMSPEC_DECL_ENCODER)continue;
        detail::ensure_count(p.forms.size()+1,options);
        if(!d.name||!*d.name)throw std::invalid_argument("unnamed DSymspec instruction");
        Form f;
        f.mnemonic=d.name;f.id=f.mnemonic+"."+std::to_string(ids[f.mnemonic]++);
        f.provenance=std::string(target.name)+":declaration:"+std::to_string(i);
        f.syntax=str(dsymspec_get(d.record,"syntax"));
        f.requires_features=strings(dsymspec_get(d.record,"required"));
        for(const auto& feature:f.requires_features)declare_feature(feature);
        if(d.encoder){
            if(d.encoder->binding_count>256)throw std::invalid_argument("DSymspec binding limit");
            if(d.encoder->binding_count&&!d.encoder->binding_names)throw std::invalid_argument("invalid DSymspec bindings");
            for(std::size_t j=0;j<d.encoder->binding_count;++j){
                if(!d.encoder->binding_names[j])continue;
                Operand o;o.name=d.encoder->binding_names[j];o.width=64;o.kind=OperandKind::selector;
                if(std::none_of(f.operands.begin(),f.operands.end(),[&](const auto& x){return x.name==o.name;}))
                    f.operands.push_back(std::move(o));
            }
            auto reason=d.encoder->unsupported_reason?
                std::string(d.encoder->unsupported_reason):"forward-only DSymspec recipe; explicit inverse required";
            detail::unavailable(out,f,std::move(reason),"sandstone.dsymspec",
                d.encoder->unsupported_reason?Availability::metadata_only:Availability::external);
        }else detail::unavailable(out,f,"no standalone DSymspec encoder recipe","",Availability::metadata_only);
        p.forms.push_back(std::move(f));
    }
    detail::finish(out,options,"sandstone.dsymspec",false);
    return out;
}
}
