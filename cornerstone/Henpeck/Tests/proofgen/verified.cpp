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
    auto word=[](const char* text){return pg::number(Integer(text),W);};
    auto exact=[&](const char* op,const char* x,const char* y,const char* expected){
        auto a=roundtrip(one(pg::primitive(op,W,{word(x),word(y)})));
        check(pg::entry(a.output).body==word(expected),"word fold disagrees with boundary oracle");
    };
    exact("add","18446744073709551615","1","0");
    exact("sub","0","1","18446744073709551615");
    exact("mul","18446744073709551615","18446744073709551615","1");
    exact("shr","9223372036854775808","63","1");
    exact("shl","1","64","0");
    pg::VerifiedLimits small;
    small.ir.bits=4;
    auto bitnot=one(pg::primitive("bitnot",W,{word("0")}));
    auto a=pg::compile_verified(bitnot,small);
    check(a.steps.empty()&&pg::replay_verified(bitnot,a,small),"bit-limited word folding should decline");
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
    auto product=pg::pair_type(N,B);
    auto value=pg::variable("value",product);
    p=one({Op::Pair,product,"",{{Op::First,N,"",{value}},{Op::Second,B,"",{value}}}},{{"value",product}});
    a=roundtrip(p,{pg::pair_value(pg::numeric_value(Integer(17)),pg::boolean_value(true))});
    check(pg::entry(a.output).body==value&&a.steps.front().rule==RewriteRule::PairEta,"product eta failed");
    auto other=pg::variable("other",product);
    p.functions[0].params.push_back({"other",product});
    p.functions[0].body.kids[1].kids[0]=other;
    a=pg::compile_verified(p);
    check(a.steps.empty(),"product eta equated different expressions");
    auto guard=pg::variable("guard",B);
    p=one({Op::If,B,"",{guard,pg::boolean(true),pg::boolean(false)}},{{"guard",B}});
    a=roundtrip(p,{pg::boolean_value(false)});
    check(pg::entry(a.output).body==guard&&a.steps.front().rule==RewriteRule::BooleanConditional,
          "boolean conditional failed");
    // Both arguments are replaced simultaneously, with no second substitution
    // into the first one's free variable.
    auto subtract=pg::primitive("sub",N,{v("x"),v("y")});
    auto swap=Expr{Op::Lambda,pg::function_type({N,N},N),"",{subtract},{"x","y"}};
    p=one({Op::Apply,N,"",{swap,v("y"),v("x")}},{{"x",N},{"y",N}});
    a=roundtrip(p,{pg::numeric_value(Integer(4)),pg::numeric_value(Integer(12))});
    check(pg::entry(a.output).body==pg::primitive("sub",N,{v("y"),v("x")}),"substitution was sequential");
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
    rejects([&]{(void)pg::serialize_verified(bad);},"serializer accepted malformed ranges");
    bad=a;bad.steps.push_back(bad.steps.front());
    check(!pg::replay_verified(p,bad),"unclaimed proof step accepted");
    bad=a;bad.input=one(n(5));
    check(!pg::replay_verified(p,bad),"wrong source accepted");
    check(!pg::replay_verified(one(n(5)),a),"untrusted embedded source trusted");
    auto wire=pg::serialize_verified(a);
    rejects([&]{(void)pg::deserialize_verified(wire+"x");},"trailing wire data");
    rejects([&]{(void)pg::deserialize_verified("HPV1;01:a");},"noncanonical length");
    rejects([&]{(void)pg::deserialize_verified("HPV1;9999999999999999999999999:a");},"overflow length");
    pg::wire_detail::Writer cyclic("HPV1;");
    cyclic.field(pg::serialize(p));cyclic.field(pg::serialize(p));
    for(auto count:std::vector<std::size_t>{1,0,1,0,0,0})cyclic.count(count);
    auto cyclic_wire=cyclic.take();
    rejects([&]{(void)pg::deserialize_verified(cyclic_wire);},"wire parser admitted a self-parent edge");
    for(std::size_t k=0;k<wire.size();++k)rejects([&]{(void)pg::deserialize_verified(std::string_view(wire).substr(0,k));},"truncated certificate accepted");
    pg::VerifiedLimits tiny;tiny.max_rewrites=0;
    check(!pg::replay_verified(p,a,tiny),"replay rewrite cap ignored");
    rejects([&]{(void)pg::compile_verified(p,tiny);},"compiler rewrite cap ignored");
    tiny={};tiny.ir.bytes=10;
    rejects([&]{(void)pg::deserialize_verified(wire,tiny);},"wire byte cap ignored");
    tiny={};tiny.ir.steps=1;
    check(!pg::replay_verified(p,a,tiny),"replay work cap ignored");
    auto malformed=p;
    malformed.functions[0].body.kids.clear();
    rejects([&]{(void)pg::compile_verified(malformed);},"malformed scalar admitted to rewriting");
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
    auto linear=pg::compile_verified_dag(p,{{PassKind::Control,0},{PassKind::Scalars,1}},tiny);
    check(pg::replay_verified(p,linear,tiny),"linear pass DAG unexpectedly needs saved snapshots");
    auto first=pg::compile_verified_dag(p,{{PassKind::Scalars,0},{PassKind::Control,0}});
    auto second=pg::compile_verified_dag(first.output,{{PassKind::Products,0},{PassKind::Scalars,0}});
    auto composed=pg::compose_verified(p,first,second);
    check(composed.passes[3].parent==2&&composed.output==a.output&&pg::replay_verified(p,composed),
          "branched certificate composition failed");
    auto wrong_middle=pg::compile_verified(one(n(5)));
    rejects([&]{(void)pg::compose_verified(p,first,wrong_middle);},"certificate composition bypassed exact intermediate");
    bad=composed;
    bad.steps.front().path={};
    check(!pg::replay_verified(p,bad),"inapplicable rewrite on unselected stage accepted");
    tiny={};tiny.max_passes=second.passes.size();
    rejects([&]{(void)pg::compose_verified(p,first,second,tiny);},"combined pass limit ignored");
}
static void scalar_ssa(){
    auto b=pg::variable("choose",B);
    auto sub=pg::primitive("sub",N,{v("x"),n(10)});
    auto cond=Expr{Op::If,N,"",{b,n(6),sub}};
    auto p=one(cond,{{"choose",B},{"x",N}});
    // A handwritten graph in different block and register orders exercises
    // the verifier independently of the emitter's numbering/strategy.
    using Exit=pg::SSAExitKind;
    pg::SSAGraph hand{{
        {{{8,Ty::Bool},{2,Ty::Nat}},{},{Exit::Branch,8,{3,2}}},
        {{{12,Ty::Nat}},{},{Exit::Return,12,{}}},
        {{},{{7,Ty::Nat,Op::Number,"10",{}},{11,Ty::Nat,Op::Prim,"sub",{2,7}}},{Exit::Jump,11,{1}}},
        {{},{{10,Ty::Nat,Op::Number,"6",{}}},{Exit::Jump,10,{1}}}
    }};
    check(pg::replay_ssa(p,hand),"independently authored CFG rejected");
    auto wire=pg::serialize_ssa(hand);
    check(pg::serialize_ssa(pg::deserialize_ssa(wire))==wire,"SSA wire is not canonical");
    for(std::size_t k=0;k<wire.size();++k)
        rejects([&]{(void)pg::deserialize_ssa(std::string_view(wire).substr(0,k));},"truncated SSA accepted");
    rejects([&]{(void)pg::deserialize_ssa(wire+"x");},"trailing SSA accepted");
    rejects([&]{(void)pg::deserialize_ssa("HPSSA1;01:4");},"noncanonical SSA accepted");
    auto compiled=pg::lower_verified_ssa(p);
    for(bool choose:{false,true})for(int x=0;x<=20;++x){
        std::vector<pg::Value> args{pg::boolean_value(choose),pg::numeric_value(Integer(x))};
        auto result=std::to_string(choose?6:std::max(0,x-10));
        check(pg::show(pg::evaluate_ssa(p,hand,args))==result,"handwritten SSA disagrees with independent oracle");
        check(pg::show(pg::evaluate_ssa(p,compiled,args))==result,"emitted SSA disagrees with independent oracle");
    }
    auto bad=hand;bad.blocks[0].exit.targets={2,3};
    check(!pg::replay_ssa(p,bad),"swapped branches accepted");
    bad=hand;bad.blocks[0].exit.targets={3,3};
    check(!pg::replay_ssa(p,bad),"aliased branch accepted");
    bad=hand;bad.blocks[2].exit.targets={2};
    check(!pg::replay_ssa(p,bad),"cyclic branch accepted");
    bad=hand;bad.blocks[2].instructions[1].operands[0]=10;
    check(!pg::replay_ssa(p,bad),"cross-branch availability violation accepted");
    bad=hand;bad.blocks[3].instructions[0].result=2;bad.blocks[3].exit.value=2;
    check(!pg::replay_ssa(p,bad),"second definition of entry parameter accepted");
    bad=hand;bad.blocks[1].params[0].type=Ty::Int;
    check(!pg::replay_ssa(p,bad),"wrong join parameter type accepted");
    bad=hand;bad.blocks[1].exit.value=10;
    check(!pg::replay_ssa(p,bad),"branch register escaped join");
    bad=hand;bad.blocks[2].instructions[0].text="9";
    check(!pg::replay_ssa(p,pg::deserialize_ssa(pg::serialize_ssa(bad))),"altered cold branch accepted");
    bad=hand;bad.blocks.push_back(hand.blocks.back());
    check(!pg::replay_ssa(p,bad),"unreachable block accepted");
    bad=hand;bad.blocks[1].instructions.push_back(hand.blocks[3].instructions[0]);
    check(!pg::replay_ssa(p,bad),"unclaimed SSA instruction accepted");
    pg::Limits tiny;tiny.nodes=3;
    check(!pg::replay_ssa(p,hand,tiny),"SSA node limit ignored");
    tiny={};tiny.bytes=wire.size()-1;
    rejects([&]{(void)pg::deserialize_ssa(wire,tiny);},"SSA wire byte cap ignored");
    rejects([&]{(void)pg::evaluate_ssa(p,compiled,{pg::boolean_value(false),pg::numeric_value(Integer(-1))});},
            "SSA evaluated invalid Nat argument");
    rejects([&]{(void)pg::lower_verified_ssa(one({Op::Pair,pg::pair_type(N,N),"",{n(0),n(1)}}));},
            "unsupported pair admitted to scalar SSA");

    // Nested branches produce a join inside an argument; another join is
    // introduced inside the call, where the callee's x shadows the caller's.
    auto inner=Expr{Op::If,N,"",{b,add(v("x"),n(0)),n(4)}};
    auto call=Expr{Op::Call,N,"f",{inner}};
    p=one({Op::Let,N,"x",{add(v("x"),n(2)),call}},{{"choose",B},{"x",N}});
    auto test=pg::primitive("lt",B,{v("x"),n(8)});
    p.functions.push_back({"f",{{"x",N}},N,{Op::If,N,"",{test,add(v("x"),n(3)),n(42)}}});
    auto opt=pg::compile_verified(p);
    compiled=pg::lower_verified_ssa(opt.output);
    check(pg::replay_verified_ssa(p,opt,pg::deserialize_ssa(pg::serialize_ssa(compiled))),
          "composition of certified rewrites with lowering rejected");
    check(!pg::replay_verified_ssa(p,opt,pg::lower_verified_ssa(p)),"lowering accepted at the wrong interface");
    for(bool choose:{false,true})for(int x=0;x<=20;++x){
        std::vector<pg::Value> args{pg::boolean_value(choose),pg::numeric_value(Integer(x))};
        auto local=choose?x+2:4;
        auto result=std::to_string(local<8?local+3:42);
        check(pg::show(pg::evaluate_ssa(opt.output,compiled,args))==result,"composed lowering semantics mismatch");
    }
    p=one(pg::primitive("shr",W,{pg::variable("x",W),pg::variable("count",W)}),{{"x",W},{"count",W}});
    compiled=pg::lower_verified_ssa(p);
    auto high=pg::numeric_value(Integer("9223372036854775808"),W);
    check(pg::show(pg::evaluate_ssa(p,compiled,{high,pg::numeric_value(Integer(63),W)}))=="1"&&
          pg::show(pg::evaluate_ssa(p,compiled,{high,pg::numeric_value(Integer(64),W)}))=="0",
          "SSA interpreter disagrees with logical shift boundaries");
    p=one({Op::Unit,pg::unit_type()});
    check(pg::show(pg::evaluate_ssa(p,pg::lower_verified_ssa(p)))=="()","SSA Unit result failed");
}
static void compiler_model(){
    auto e=pg::compiler_example();check(pg::replay_compiler_example(e),"FHI1 compiler preservation proof replay");
    pg::Limits small_certificate;
    small_certificate.bytes=std::max(e.compiler.size(),e.preservation.size())-1;
    try {
        (void)pg::compiler_example(small_certificate);
        check(false,"compiler example ignored certificate byte limit");
    } catch(const pg::Error& error) {
        check(error.status()==pg::Status::ResourceLimit,"compiler example lost resource diagnostic");
    }
    auto bad=e;bad.compiler=e.preservation;check(!pg::replay_compiler_example(bad),"wrong compiler proof accepted");
    bad=e;bad.preservation=e.compiler;check(!pg::replay_compiler_example(bad),"compiler substituted for preservation law");
    bad=e;bad.preservation+="x";check(!pg::replay_compiler_example(bad),"trailing theorem certificate accepted");
    auto generalized=pg::accumulating_compiler_example();
    check(pg::replay_accumulating_compiler_example(generalized),"universal accumulator proof rejected");
    check(e.compiler==generalized.compiler,"accumulator proof concerns a different compiler");
    check(!pg::replay_accumulating_compiler_example(e)&&!pg::replay_compiler_example(generalized),
          "different preservation laws were interchangeable");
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
    try{scalar();transformations();adversarial();branching_pipeline();scalar_ssa();compiler_model();
        std::cout<<"verified compilation: "<<checks<<" checks\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
