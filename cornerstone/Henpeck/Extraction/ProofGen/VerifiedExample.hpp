#pragma once
#include "../../Inductives/Inductive.hpp"

namespace Henpeck::proofgen {
struct CompilerExample { std::string compiler, preservation; };
namespace example_detail {
namespace i=Henpeck::inductive;
namespace dt=i::dt;
struct Model {
    i::Signature signature;
    dt::Expr compiler,compiler_type,proof,law;
};
inline Model model(Firestone::proof::Limits limits){
    using dt::var;using dt::app;using dt::lam;using dt::pi;
    using dt::id;using dt::nat;using dt::succ;using dt::zero;using dt::refl;
    using i::construct;using i::eliminate;
    auto signature=i::Signature::admit({{"PGSource",0},{"PGCode",0}},
        {{"PGZero",0,{},{}},{"PGSucc",0,{i::Field::recursive(0)},{}},
         {"PGHalt",1,{},{}},{"PGAddOne",1,{i::Field::recursive(1)},{}}},limits);
    auto src=i::family(0),code=i::family(1);
    auto halt=construct(2);
    auto compiler=lam(src,eliminate(0,{lam(src,code),lam(code,code)},
        {halt,lam(src,lam(code,construct(3,{var(0)}))),
         halt,lam(code,lam(code,construct(3,{var(0)})))},var(0)));
    auto compiler_type=pi(src,code);
    auto motives=std::vector<dt::Expr>{lam(src,nat()),lam(code,nat())};
    auto methods=std::vector<dt::Expr>{zero(),lam(src,lam(nat(),succ(var(0)))),
                                      zero(),lam(code,lam(nat(),succ(var(0))))};
    auto eval_src=lam(src,eliminate(0,motives,methods,var(0)));
    auto eval_code=lam(code,eliminate(1,motives,methods,var(0)));
    auto P0=lam(src,id(nat(),app(eval_code,app(compiler,var(0))),app(eval_src,var(0))));
    auto P1=lam(code,id(nat(),app(eval_code,var(0)),app(eval_code,var(0))));
    // In the successor method context, var(1) is the source predecessor
    // and var(0) is its induction hypothesis. Based J proves succ congruence.
    auto x=app(eval_code,app(compiler,var(1))),y=app(eval_src,var(1));
    Firestone::proof::Budget b(limits);
    auto x1=dt::lift(x,1,0,b),x2=dt::lift(x,2,0,b);
    auto Q=lam(nat(),lam(id(nat(),x1,var(0)),id(nat(),succ(x2),succ(var(1)))));
    auto congruence=dt::Expr::make(dt::Kind::J,{nat(),x,Q,refl(nat(),succ(x)),y,var(0)});
    auto proof=lam(src,eliminate(0,{P0,P1},
        {refl(nat(),zero()),lam(src,lam(app(P0,var(0)),congruence)),
         refl(nat(),zero()),lam(code,lam(app(P1,var(0)),refl(nat(),succ(app(eval_code,var(1))))))},var(0)));
    auto law=pi(src,id(nat(),app(eval_code,app(compiler,var(0))),app(eval_src,var(0))));
    return {std::move(signature),compiler,compiler_type,proof,law};
}
}
// A tiny verified compiler, not a proof about arbitrary C++ source or the
// entirety of Henpeck: unary increment trees map to distinct target code trees.
inline CompilerExample compiler_example(Firestone::proof::Limits l={}){
    auto m=example_detail::model(l);inductive::Checker checker(m.signature);
    auto compiler=checker.check(m.compiler,m.compiler_type,l);
    if(!compiler)throw Firestone::proof::Error("compiler example: "+compiler.diagnostic.message);
    auto proof=checker.check(m.proof,m.law,l);
    if(!proof)throw Firestone::proof::Error("compiler example preservation: "+proof.diagnostic.message);
    return {inductive::serialize(*compiler.checked),inductive::serialize(*proof.checked)};
}
inline bool replay_compiler_example(const CompilerExample& e,Firestone::proof::Limits l={}){
    try{
        auto m=example_detail::model(l);
        auto compiler=inductive::check_serialized_for(m.signature,e.compiler,l);
        auto proof=inductive::check_serialized_for(m.signature,e.preservation,l);
        return compiler&&proof&&compiler.checked->term()==m.compiler&&compiler.checked->type()==m.compiler_type
            &&proof.checked->type()==m.law;
    }catch(const std::exception&){return false;}
}
}
