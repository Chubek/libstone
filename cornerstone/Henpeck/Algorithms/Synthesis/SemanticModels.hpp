#pragma once
#include "General.hpp"
namespace henpeck::algorithms::synthesis::general::models {
// Typed HOL encodings. These are ordinary lambda/quantifier terms, with no
// new axioms or kernel rules. Each encoding has a fixed elimination type;
// they do not add native polymorphic datatypes or a machine I/O semantics.
inline p::Type arrows(const std::vector<p::Type>& fields,p::Type result){
    for(auto i=fields.rbegin();i!=fields.rend();++i)result=p::Type::arrow(*i,result);
    return result;
}
inline p::Term fresh(const std::string& base,const p::Type& type,const std::vector<p::Term>& terms,p::Budget& b){
    std::set<p::Term> vars;for(const auto& term:terms)p::collect_free(term,vars,b);
    auto name=base;
    while(std::any_of(vars.begin(),vars.end(),[&](const auto& v){return v.symbol()==name;})){
        b.tick();name+="_";
    }
    return p::Term::free(name,type);
}
inline p::Term call(const p::Term& f,const std::vector<p::Term>& args,p::Budget& b){
    auto term=f;for(const auto& arg:args){b.tick();term=p::binary(p::Op::Apply,term,arg);}
    return term;
}
// Heterogeneous Church record/product. Consumer determines the result type.
inline p::Term record(const std::vector<p::Term>& fields,const p::Type& result,p::Budget& b){
    std::vector<p::Type> types;for(const auto& field:fields)types.push_back(field.type());
    auto consumer=fresh("$record.fold",arrows(types,result),fields,b);
    return p::lambda(consumer,call(consumer,fields,b),b);
}
inline p::Term field(const p::Term& encoded,const std::vector<p::Type>& types,std::size_t index,p::Budget& b){
    p::require(index<types.size(),"record field out of range");
    std::vector<p::Term> vars;
    for(std::size_t i=0;i<types.size();++i)vars.push_back(p::Term::free("$record.field."+std::to_string(i),types[i]));
    auto selector=vars[index];
    for(auto i=vars.rbegin();i!=vars.rend();++i)selector=p::lambda(*i,selector,b);
    return call(encoded,{selector},b);
}
// Church sums at fixed result type. Only the selected branch is applied.
inline p::Term variant(const std::vector<p::Type>& alternatives,std::size_t tag,
                       const p::Term& payload,const p::Type& result,p::Budget& b){
    p::require(tag<alternatives.size()&&alternatives[tag]==payload.type(),"variant payload mismatch");
    std::vector<p::Term> handlers;
    for(std::size_t i=0;i<alternatives.size();++i)
        handlers.push_back(fresh("$variant.case."+std::to_string(i),p::Type::arrow(alternatives[i],result),{payload},b));
    auto term=call(handlers[tag],{payload},b);
    for(auto i=handlers.rbegin();i!=handlers.rend();++i)term=p::lambda(*i,term,b);
    return term;
}
// Finite homogeneous sequence with a right-fold elimination.
inline p::Term sequence(const std::vector<p::Term>& items,const p::Type& element,
                        const p::Type& accumulator,p::Budget& b){
    auto step=fresh("$seq.step",arrows({element,accumulator},accumulator),items,b);
    auto zero=fresh("$seq.zero",accumulator,items,b);
    auto term=zero;
    for(auto i=items.rbegin();i!=items.rend();++i){
        p::require(i->type()==element,"sequence element type mismatch");term=call(step,{*i,term},b);
    }
    return p::lambda(step,p::lambda(zero,term,b),b);
}
// Sequential state transformer composition: second(first(s)).
inline p::Term compose(const p::Term& first,const p::Term& second,const p::Type& state,p::Budget& b){
    auto s=fresh("$state.in",state,{first,second},b);
    return p::lambda(s,call(second,{call(first,{s},b)},b),b);
}
// Relational effects, with explicit existential intermediate state. This
// models nondeterminism and partial transitions; effect-specific axioms and
// implementation adequacy are the domain author's responsibility.
inline p::Term compose_relation(const p::Term& first,const p::Term& second,const p::Type& state,p::Budget& b){
    auto x=fresh("$effect.in",state,{first,second},b);
    auto y=fresh("$effect.mid",state,{first,second,x},b);
    auto z=fresh("$effect.out",state,{first,second,x,y},b);
    auto body=p::conjunction(call(first,{x,y},b),call(second,{y,z},b));
    return p::lambda(x,p::lambda(z,p::exists(y,body,b),b),b);
}
}
