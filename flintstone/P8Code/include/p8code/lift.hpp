#pragma once
#include "verify.hpp"
#include <dynamo/normalize.hpp>
namespace p8code {
// Lift only a total, effect-free, single-result function. There are deliberately
// no rewrites over checked overflow, loan/drop events or scheduler boundaries.
inline ds::SemExpr lift_pure(const Module& m,Id id) {
    verify(m);const auto& f=at(m.functions,id);const auto& sig=at(m.signatures,f.signature);
    require(f.blocks.size()==1&&f.captures.empty()&&f.locals.empty()&&sig.results.size()==1,"not a pure scalar lift candidate");
    for(auto t:sig.params)require(scalar(at(m.types,t)),"non-scalar parameter");
    require(scalar(at(m.types,sig.results[0])),"non-scalar result");
    struct E {ds::SemExpr expr;std::size_t nodes=1;unsigned depth=1;};
    std::vector<E> s;
    auto pop=[&](){auto x=std::move(s.back());s.pop_back();return x;};
    auto push=[&](E x){require(x.nodes<=4096&&x.depth<=64,"Dynamo lift expression budget");s.push_back(std::move(x));};
    for(const auto& i:f.blocks[0].code) {
        using O=Opcode;auto a=[&](){return arg(i,0);};auto b=[&](){return arg(i,1);};
        auto constant=[&](Id type,Word bits) {push({ds::e_const(std::bit_cast<std::int64_t>(bits),m.types[type].arg)});};
        switch(i.op){
        case O::NOP:break;
        case O::LOD:push({ds::e_var("p"+std::to_string(b()),m.types[sig.params[b()]].arg)});break;
        case O::LDC:constant(a(),m.constants[b()].bits);break;
        case O::LDI:constant(a(),static_cast<Word>(i.args[1]));break;
        case O::DUP:push(s.back());break;
        case O::SWAP:{auto y=pop(),x=pop();push(std::move(y));push(std::move(x));break;}
        case O::ROT:{auto z=pop(),y=pop(),x=pop();push(std::move(y));push(std::move(z));push(std::move(x));break;}
        case O::POP:case O::DROP:(void)pop();break;
        case O::ADD:case O::SUB:case O::MUL:require(b()==1,"checked/saturating operation cannot be lifted as modular");[[fallthrough]];
        case O::BAND:case O::BOR:case O::BXOR:case O::CMP:{
            auto y=pop(),x=pop();auto d=numeric_op(i.op,m.types[a()].kind==Kind::sint,i.op==O::CMP?b():0);
            auto ex=i.op==O::CMP?ds::e_cmp(d,std::move(x.expr),std::move(y.expr)):
                ds::e_bin(d,std::move(x.expr),std::move(y.expr));
            push({std::move(ex),x.nodes+y.nodes+1,1+std::max(x.depth,y.depth)});break;}
        case O::NEG:require(b()==1,"checked/saturating negation cannot be lifted");[[fallthrough]];
        case O::BNOT:{auto x=pop();x.expr=ds::e_unary(numeric_op(i.op,m.types[a()].kind==Kind::sint),std::move(x.expr));++x.nodes;++x.depth;push(std::move(x));break;}
        case O::RET:require(s.size()==1,"not single result");return std::move(s.back().expr);
        default:throw Error("operation outside effect-free modular lift profile");
        }
    }
    throw Error("missing return");
}
inline ds::normalize::Certificate normalize_pure(const Module& m,Id f) {
    auto c=ds::normalize::normalization_certificate(lift_pure(m,f));
    require(!c.budget_exceeded&&ds::normalize::replay(c),"Dynamo normalization replay failed");
    return c;
}
} // namespace p8code
