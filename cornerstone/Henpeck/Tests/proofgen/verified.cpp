#include "Extraction/ProofGen/VerifiedExample.hpp"
#include "Extraction/ProofGen/Constructive.hpp"
#include "Extraction/ProofGen/Verified.hpp"
#include <iostream>

namespace pg=Henpeck::proofgen;
using pg::Expr;using pg::Op;using pg::Ty;using pg::Integer;using pg::Program;
using pg::RewriteRule;using pg::PassKind;
static std::size_t checks=0;
static void check(bool b,const char* why){++checks;if(!b)throw std::runtime_error(why);}
template<typename Fn> static void rejects(Fn f,const char* why){
    bool bad=false;try{f();}catch(const std::exception&){bad=true;}check(bad,why);
}
static const auto N=pg::nat_type(),I=pg::int_type(),B=pg::bool_type(),W=pg::bv64_type();
static Expr n(long long x){return pg::number(Integer(static_cast<std::int64_t>(x)));}
static Expr v(std::string x){return pg::variable(std::move(x),N);}
static Expr add(Expr a,Expr b){return pg::primitive("add",N,{std::move(a),std::move(b)});}
static Program one(Expr e,std::vector<pg::Param> params={}){
    return {{},{{"main",std::move(params),e.type,std::move(e)}},"main"};
}
static pg::VerifiedArtifact roundtrip(const Program& p,const std::vector<pg::Value>& args={},
                const std::vector<PassKind>& pipeline=pg::default_verified_pipeline()){
    auto a=pg::compile_verified(p,{},pipeline);
    check(pg::replay_verified(p,a),"certificate replay failed");
    auto wire=pg::serialize_verified(a);auto decoded=pg::deserialize_verified(wire);
    check(pg::replay_verified(p,decoded),"decoded certificate replay failed");
    check(pg::serialize_verified(decoded)==wire,"certificate wire not canonical");
    check(pg::show(pg::evaluate(p,args))==pg::show(pg::evaluate(a.output,args)),"rewrite semantics mismatch");
    return a;
}
static void scalar(){
    for(long long x=-4;x<=4;++x)for(long long y=-4;y<=4;++y){
        for(auto op:{"add","sub","mul","eq","lt","le"}){
            auto t=(std::string(op)=="eq"||std::string(op)=="lt"||std::string(op)=="le")?B:I;
            auto a=roundtrip(one(pg::primitive(op,t,{pg::number(Integer(x),I),pg::number(Integer(y),I)})));
            check(pg::entry(a.output).body.op!=Op::Prim,"integer constant not folded");
        }
    }
    for(long long x=0;x<=4;++x)for(long long y=0;y<=4;++y){
        for(auto op:{"add","sub","mul","eq","lt","le"}){
            auto t=(std::string(op)=="eq"||std::string(op)=="lt"||std::string(op)=="le")?B:N;
            auto a=roundtrip(one(pg::primitive(op,t,{n(x),n(y)})));
            check(pg::entry(a.output).body.op!=Op::Prim,"natural constant not folded");
        }
    }
    for(auto x:{"0","1","63","64","18446744073709551615"})for(auto y:{"0","1","63","64","18446744073709551615"}){
        for(auto op:{"add","sub","mul","eq","lt","le","bitand","bitor","xor","shl","shr"}){
            auto t=(std::string(op)=="eq"||std::string(op)=="lt"||std::string(op)=="le")?B:W;
            auto a=roundtrip(one(pg::primitive(op,t,{pg::number(Integer(x),W),pg::number(Integer(y),W)})));
            check(pg::entry(a.output).body.op!=Op::Prim,"word constant not folded");
        }
        for(auto op:{"neg","bitnot"})roundtrip(one(pg::primitive(op,W,{pg::number(Integer(x),W)})));
    }
    for(bool x:{false,true})for(bool y:{false,true})for(auto op:{"and","or","imp","eq"})
        roundtrip(one(pg::primitive(op,B,{pg::boolean(x),pg::boolean(y)})));
    auto x=pg::number(Integer("340282366920938463463374607431768211456"),I);
    roundtrip(one(pg::primitive("mul",I,{x,x})));
    roundtrip(one(pg::primitive("not",B,{pg::boolean(true)})));
    roundtrip(one(pg::primitive("neg",I,{pg::number(Integer(-42),I)})));
    roundtrip(one(pg::primitive("succ",N,{n(42)})));
}
static void transformations(){
    auto unary=pg::function_type({N},N);
    // Outer y must remain free in substituted x, despite a lambda y binder.
    auto lam=Expr{Op::Lambda,unary,"",{add(v("x"),v("y"))},{"y"}};
    auto let=Expr{Op::Let,unary,"x",{v("y"),lam}};
    auto p=one({Op::Apply,N,"",{let,n(3)}},{{"y",N}});
    auto a=roundtrip(p,{pg::numeric_value(Integer(40))});
    check(pg::show(pg::evaluate(a.output,{pg::numeric_value(Integer(40))}))=="43","capture-avoiding beta/let failed");
    auto pair=Expr{Op::Pair,pg::pair_type(N,N),"",{n(7),n(3)}};
    auto projection=Expr{Op::First,N,"",{pair}};
    auto cond=Expr{Op::If,N,"",{pg::boolean(true),projection,n(8)}};
    a=roundtrip(one(cond));check(pg::entry(a.output).body==n(7),"projection/branch reduction");
    auto equal=Expr{Op::If,N,"",{pg::variable("b",B),v("x"),v("x")}};
    a=roundtrip(one(equal,{{"b",B},{"x",N}}),{pg::boolean_value(false),pg::numeric_value(Integer(19))});
    check(pg::entry(a.output).body==v("x"),"equal-branch collapse");
    a=roundtrip(one(add(v("x"),n(0)),{{"x",N}}),{pg::numeric_value(Integer(19))});
    check(pg::entry(a.output).body==v("x"),"identity simplification");
    auto step=Expr{Op::Lambda,pg::function_type({N,N},N),"",{add(v("i"),v("acc"))},{"i","acc"}};
    a=roundtrip(one({Op::NatRec,N,"",{n(5),n(0),step}}));
    check(pg::show(pg::evaluate(a.output))=="10","NatRec reduction");
    check(std::any_of(a.steps.begin(),a.steps.end(),[](auto& s){return s.rule==RewriteRule::NatSuccessor;}),"NatRec step absent");
    auto t=pg::data_type("Tree");pg::Datatype tree{"Tree",{{"Leaf",{N}},{"Node",{t,t}}}};
    auto leaf=[&](Expr x){return Expr{Op::Construct,t,"Leaf",{std::move(x)}};};
    auto node=Expr{Op::Construct,t,"Node",{leaf(v("outer")),leaf(n(3))}};
    auto leaf_branch=Expr{Op::Branch,N,"Leaf",{add(v("a"),v("outer"))},{"a"}};
    // The branch field called outer shadows an outer variable but copied
    // recursive folds still need the old outer value.
    auto node_branch=Expr{Op::Branch,N,"Node",{add(v("lval"),v("rval"))},{"outer","r","lval","rval"}};
    p=one({Op::Fold,N,"",{node,leaf_branch,node_branch}},{{"outer",N}});p.data={tree};
    a=roundtrip(p,{pg::numeric_value(Integer(10))});
    check(pg::show(pg::evaluate(a.output,{pg::numeric_value(Integer(10))}))=="33","fold capture safety");
    p=one({Op::Match,N,"",{leaf(v("outer")),leaf_branch,{Op::Branch,N,"Node",{n(0)},{"l","r"}}}},{{"outer",N}});p.data={tree};
    a=roundtrip(p,{pg::numeric_value(Integer(2))});
    check(pg::show(pg::evaluate(a.output,{pg::numeric_value(Integer(2))}))=="4","match reduction");
    p=one({Op::Call,N,"plus",{v("y")}},{{"y",N}});
    p.functions.push_back({"plus",{{"x",N}},N,add(v("x"),n(4))});
    a=roundtrip(p,{pg::numeric_value(Integer(5))},{PassKind::Inline,PassKind::Scalars});
    check(pg::entry(a.output).body.op==Op::Prim,"call did not inline");
}
static void adversarial(){
    auto p=one(add(n(2),n(3)));auto a=pg::compile_verified(p);
    auto bad=a;bad.output.functions[0].body=n(6);
    check(!pg::replay_verified(p,bad),"forged output accepted");
    bad=a;bad.steps[0].path={100};
    check(!pg::replay_verified(p,bad),"invalid path accepted");
    bad=a;bad.steps[0].rule=RewriteRule::Inline;
    check(!pg::replay_verified(p,bad),"wrong rule accepted");
    bad=a;bad.steps[0].function=100;
    check(!pg::replay_verified(p,bad),"wrong function accepted");
    bad=a;bad.passes[0].parent=1;
    check(!pg::replay_verified(p,bad),"pass parent cycle accepted");
    bad=a;bad.passes[0].end=0;
    check(!pg::replay_verified(p,bad),"pass range tamper accepted");
    bad=a;bad.steps.push_back(bad.steps.front());
    check(!pg::replay_verified(p,bad),"unclaimed proof step accepted");
    bad=a;bad.input=one(n(5));
    check(!pg::replay_verified(p,bad),"wrong source accepted");
    check(!pg::replay_verified(one(n(5)),a),"untrusted embedded source trusted");
    auto wire=pg::serialize_verified(a);
    rejects([&]{(void)pg::deserialize_verified(wire+"x");},"trailing wire data");
    rejects([&]{(void)pg::deserialize_verified("HPV1;01:a");},"noncanonical length");
    rejects([&]{(void)pg::deserialize_verified("HPV1;9999999999999999999999999:a");},"overflow length");
    for(std::size_t k=0;k<wire.size();++k)rejects([&]{(void)pg::deserialize_verified(std::string_view(wire).substr(0,k));},"truncated certificate accepted");
    pg::VerifiedLimits tiny;tiny.max_rewrites=0;
    check(!pg::replay_verified(p,a,tiny),"replay rewrite cap ignored");
    rejects([&]{(void)pg::compile_verified(p,tiny);},"compiler rewrite cap ignored");
    tiny={};tiny.ir.bytes=10;
    rejects([&]{(void)pg::deserialize_verified(wire,tiny);},"wire byte cap ignored");
    tiny={};tiny.ir.steps=1;
    check(!pg::replay_verified(p,a,tiny),"replay work cap ignored");
}
static void branching_pipeline(){
    auto p=one({Op::If,N,"",{pg::boolean(true),add(n(2),n(3)),n(7)}});
    const std::vector<pg::PassPlan> plans{{PassKind::Scalars,0},{PassKind::Control,0},{PassKind::Scalars,2}};
    auto a=pg::compile_verified_dag(p,plans);
    check(pg::entry(a.output).body==n(5),"branching pipeline selected wrong output");
    check(pg::replay_verified(p,a),"branching pipeline replay");
    check(pg::replay_verified(p,pg::deserialize_verified(pg::serialize_verified(a))),"branching wire replay");
    auto bad=a;bad.passes[2].parent=1;
    check(!pg::replay_verified(p,bad),"forged branch parent accepted");
    bad=a;bad.steps[0].path={100};
    check(!pg::replay_verified(p,bad),"unused forged branch accepted");
    pg::VerifiedLimits tiny;tiny.max_snapshot_bytes=0;
    rejects([&]{(void)pg::compile_verified_dag(p,plans,tiny);},"snapshot budget ignored");
    check(!pg::replay_verified(p,a,tiny),"replay snapshot budget ignored");
    rejects([&]{(void)pg::compile_verified_dag(p,{{PassKind::Control,1}});},"cyclic stage accepted");
}
static void compiler_model(){
    auto e=pg::compiler_example();check(pg::replay_compiler_example(e),"FHI1 compiler preservation proof replay");
    auto bad=e;bad.compiler=e.preservation;check(!pg::replay_compiler_example(bad),"wrong compiler proof accepted");
    bad=e;bad.preservation=e.compiler;check(!pg::replay_compiler_example(bad),"compiler substituted for preservation law");
    bad=e;bad.preservation+="x";check(!pg::replay_compiler_example(bad),"trailing theorem certificate accepted");
    auto a=pg::extract_constructive(e.compiler);
    check(pg::replay_constructive(e.compiler,a),"verified compiler extraction failed");
    auto source=pg::data_value(pg::entry(a.program).params[0].type,"PGZero");
    auto target=pg::data_value(pg::entry(a.program).result,"PGHalt");
    for(unsigned i=0;i<8;++i){
        auto compiled=roundtrip(a.program,{source});
        check(pg::show(pg::evaluate(compiled.output,{source}))==pg::show(target),"extracted compiler differs from target constructor tree");
        source=pg::data_value(source.type,"PGSucc",{source});
        target=pg::data_value(target.type,"PGAddOne",{target});
    }
}
int main(){
    try{scalar();transformations();adversarial();branching_pipeline();compiler_model();
        std::cout<<"verified compilation: "<<checks<<" checks\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
