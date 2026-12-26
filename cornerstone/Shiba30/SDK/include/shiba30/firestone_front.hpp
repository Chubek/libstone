#pragma once
#include <shiba30/semantic.hpp>
#include <libfront/ASTVerifier.hpp>
#include <libfront/ConstraintSolver.hpp>
#include <libtype/Unification.hpp>
#include <set>

namespace shiba30::firestone_front {
namespace front=::firestone::front;
namespace type=::firestone::type;

// The C AST's offsets are into the prepared translation buffer, NOT offsets
// in the logical include file. Logical origin is additional metadata.
struct snapshot {
    front::Node root;
    std::map<sh_id,front::Span> spans;
    uint64_t revision=0;
    const sh_context* context=nullptr;
};
inline snapshot adapt(translation t, string prepared_name="<prepared>",front::Limits limits={}){
    snapshot out;
    out.context=t.native();
    out.revision=sh_semantic_revision(t.native());
    const auto extent=t.source().size();
    std::set<sh_id> active;
    auto visit=[&](auto&& self,sh_id id,size_t depth)->front::Node{
        if(depth>limits.depth||!limits.nodes)throw std::length_error("Shiba30 AST limit exceeded");
        --limits.nodes;
        if(!active.insert(id).second)throw error("cyclic Shiba30 AST");
        auto n=t.get(id);
        if(n.begin>n.end||n.end>extent)throw error("invalid prepared AST span");
        front::Span span{prepared_name,n.begin,n.end};
        front::Tags tags{{"shiba30.id",std::to_string(id)}};
        const char* file=nullptr;size_t line=0;
        if(sh_location(t.native(),n.begin,&file,&line)&&file){
            tags["shiba30.logical_file"]=file;
            tags["shiba30.logical_line"]=std::to_string(line);
        }
        out.spans.emplace(id,span);
        front::Node result(n.kind,n.text,{},span,std::move(tags));
        result.children.reserve(n.children.size());
        for(auto child:n.children)result.children.push_back(self(self,child,depth+1));
        active.erase(id);return result;
    };
    out.root=visit(visit,t.root(),0);
    return out;
}

// A contract is supplied by the extension author for native Shiba30 node
// kinds. The LibFront toy-language core contract is deliberately not used.
inline front::Diagnostics verify(const snapshot& tree,const front::Contract& contract,front::Limits limits={}){
    return front::verify_ast(tree.root,contract,limits);
}
inline sh_id origin(const snapshot& tree,const front::Span& span){
    sh_id found=SH_NONE;
    for(const auto& [id,s]:tree.spans)if(s==span){
        if(found!=SH_NONE)return SH_NONE; // ambiguous spans must not misattribute
        found=id;
    }
    return found;
}
inline sh_semantic_state emit(translation t,const snapshot& tree,const front::Diagnostics& diagnostics,
                              const char* code="shiba.extension.firestone"){
    if(tree.context!=t.native()||tree.revision!=sh_semantic_revision(t.native()))
        throw error("foreign or stale Firestone frontend snapshot");
    for(const auto& d:diagnostics){
        auto id=origin(tree,d.span);
        string message=d.message;
        if(id==SH_NONE)message+=" (prepared bytes "+std::to_string(d.span.begin)+":"+std::to_string(d.span.end)+")";
        detail::check(t.native(),sh_semantic_emit(t.native(),id,code,message.c_str(),0));
    }
    return diagnostics.empty()?SH_SEMANTIC_CHECKED:SH_SEMANTIC_INVALID;
}
inline sh_semantic_state verify_rule(translation t,const front::Contract& contract,front::Limits limits={}){
    auto tree=adapt(t,"<prepared>",limits);
    return emit(t,tree,verify(tree,contract,limits),"shiba.extension.firestone.contract");
}
// Additional equality constraints from extension-specific semantics only.
struct equation {sh_id id;front::Type left,right;};
inline front::Solution solve(const snapshot& tree,const std::vector<equation>& equations){
    std::vector<front::Constraint> constraints;
    constraints.reserve(equations.size());
    for(const auto& e:equations)constraints.push_back({e.left,e.right,tree.spans.at(e.id)});
    return front::solve(constraints);
}

// Explicit signless scalar shape projection, with C spelling/qualifiers kept
// separate. Native C type compatibility is not structural LibType unification.
struct scalar_shape {
    type::Type shape;
    bool is_unsigned,read_only;
    string spelling;
};
inline std::optional<scalar_shape> project_scalar(translation t,sh_id id){
    sh_semantic_type fact{};
    sh_semantic_target target{};
    if(!sh_semantic_type_at(t.native(),id,&fact)||!fact.spelling||
       !sh_semantic_get_target(t.native(),&target)||fact.pointers||fact.has_extent)return {};
    const string spelling=fact.spelling;
    semantic_type_fact model{spelling,0,fact.is_unsigned!=0,fact.read_only!=0,{}};
    const auto c=model.scalar_projection();
    unsigned bits=0;
    using K=scalar_kind;
    switch(c.base){
    case K::boolean:bits=1;break;
    case K::character:bits=target.char_bits;break;
    case K::short_:bits=target.short_bits;break;
    case K::integer:bits=target.int_bits;break;
    case K::long_:bits=target.long_bits;break;
    case K::long_long:bits=target.long_long_bits;break;
    case K::void_:return scalar_shape{type::Type::atomic(type::Atomic::void_type()),false,c.read_only,spelling};
    default:return {}; // floats/complex/aggregate/extended integer widths not in target profile
    }
    if(!bits)return {};
    // The target default applies to plain char, including qualified spellings,
    // but not to explicitly signed char.
    bool explicit_signed=false;
    std::istringstream words(spelling);
    for(string word;words>>word;)if(word=="signed")explicit_signed=true;
    bool unsign=c.is_unsigned||(c.base==K::character&&!explicit_signed&&!target.char_is_signed);
    auto result=type::Type::atomic(type::Atomic::integer(bits));
    if(!type::valid_atomic(result.scalar))return {};
    return scalar_shape{std::move(result),unsign,c.read_only,spelling};
}
// Extension-owned structural shape equations, not C conversions or promotions.
inline std::optional<type::TypeSubstitution> unify_shape(const type::Type& pattern,const scalar_shape& actual){
    return type::unify(pattern,actual.shape);
}
} // namespace shiba30::firestone_front
