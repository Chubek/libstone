#include "../../Extraction/ProofGen/IR.hpp"
#include "../../Extraction/ProofGen/Arguments.hpp"
#include <iostream>
using namespace Henpeck::proofgen;
static std::size_t checks;
static void check(bool yes,const char* why){++checks;if(!yes)throw Error(why);}
template<class F>static void reject(F f,const char* why){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}check(rejected,why);}
template<class F>static void limited(F f,const char* why){
    bool hit=false;
    try{f();}catch(const Error& e){hit=e.status()==Status::ResourceLimit;}
    check(hit,why);
}
int main(){
    auto nat=nat_type(),word_type=bv64_type();
    auto n=variable("n",nat),i=variable("i",nat),acc=variable("acc",nat);
    auto step=Expr{Op::Lambda,function_type({nat,nat},nat),"",{primitive("add",nat,{i,acc})},{"i","acc"}};
    Program sum{{},{{"sum",{{"n",nat}},nat,{Op::NatRec,nat,"",{n,number(Integer(0)),step}}}},"sum"};
    verify(sum);auto wire=serialize(sum);check(Henpeck::proofgen::deserialize(wire)==sum,"IR exact wire round trip");
    for(std::int64_t x=0;x<100;++x)check(evaluate(sum,{numeric_value(Integer(x))}).number==Integer(x*(x-1)/2),"recursion result");
    for(std::size_t x=0;x<wire.size();++x)reject([&]{(void)deserialize(std::string_view(wire).substr(0,x));},"truncated IR accepted");
    reject([&]{(void)deserialize(wire+"x");},"trailing IR accepted");
    auto bad=sum;bad.functions[0].body.kids[0].text="missing";reject([&]{verify(bad);},"unbound variable");
    bad=sum;bad.functions[0].body={Op::Call,nat,"sum",{n}};reject([&]{verify(bad);},"unguarded recursive call");
    bad=sum;bad.functions[0].body=number(Integer(-1));reject([&]{verify(bad);},"negative natural");
    auto l=Limits{};l.steps=50;
    reject([&]{(void)evaluate(sum,{numeric_value(Integer(500))},l);},"fuel exhaustion not rejected");
    reject([&]{(void)evaluate(sum,{numeric_value(Integer(-1))});},"negative input");
    Program words{{},{{"shift",{{"a",word_type},{"b",word_type}},word_type,
        primitive("shl",word_type,{variable("a",word_type),variable("b",word_type)})}},"shift"};
    for(std::uint64_t x:{0ULL,1ULL,16ULL,64ULL,999ULL}){
        auto v=evaluate(words,{numeric_value(word_integer(0xffffffffffffffffULL),word_type),numeric_value(word_integer(x),word_type)});
        check(word(v.number)==(x>=64?0:0xffffffffffffffffULL<<x),"word shift");
    }
    auto byte_limit=Limits{};byte_limit.bytes=128;
    const auto padded=std::string(80,' ')+"0";
    limited([&]{(void)parse_arguments(words,{padded,padded},byte_limit);},"argument byte limit reset at each parameter");
    auto list=data_type("List");Datatype d{"List",{{"Nil",{}},{"Cons",{nat,list}}}};
    auto list_var=variable("xs",list);
    auto branch_nil=Expr{Op::Branch,nat,"Nil",{number(Integer(0))},{}};
    auto branch_cons=Expr{Op::Branch,nat,"Cons",{primitive("add",nat,{variable("item",nat),variable("folded",nat)})},{"item","tail","folded"}};
    Program add{{d},{{"sum",{{"xs",list}},nat,{Op::Fold,nat,"",{list_var,branch_nil,branch_cons}}}},"sum"};
    check(evaluate(add,parse_arguments(add,{"Cons(7,Cons(8,Nil()))"})).number==Integer(15),"structural recursion");
    reject([&]{(void)parse_arguments(add,{"Cons(7,Unknown())"});},"invalid constructor");
    reject([&]{(void)parse_arguments(add,{"Cons(7,Nil())junk"});},"trailing input");
    auto malformed=data_value(list,"Cons",{numeric_value(Integer(1))});reject([&]{(void)evaluate(add,{malformed});},"malformed runtime datatype");
    bad=add;bad.data[0].constructors.erase(bad.data[0].constructors.begin());reject([&]{verify(bad);},"uninhabited inductive runtime type");
    bad=add;bad.functions[0].body.kids.pop_back();reject([&]{verify(bad);},"nonexhaustive fold");

    // The writer must produce an artifact the reader can consume under
    // the same structural bounds, including annotated Branch nodes.
    bool round_tripped=false;
    for(std::size_t nodes=1;nodes<=128;++nodes){
        auto structural=Limits{};structural.nodes=nodes;
        try{verify(add,structural);}catch(const Error& e){if(e.status()==Status::ResourceLimit)continue;throw;}
        round_tripped=deserialize(serialize(add,structural),structural)==add;
        break;
    }
    check(round_tripped,"writer and reader count different match nodes");
    auto structural=Limits{};structural.depth=0;
    Program constant{{},{{"run",{},nat,number(Integer(0))}},"run"};
    limited([&]{(void)serialize(constant,structural);},"writer emitted a value too deep for its reader");
    ++structural.depth;
    check(deserialize(serialize(constant,structural),structural)==constant,"scalar wire depth boundary");

    // A small verified program can generate an exponentially large tree by
    // duplicating its previous result. Bound materialization, not just loops.
    const auto tree=data_type("Tree");
    const auto leaf=Expr{Op::Construct,tree,"Leaf"};
    const auto prev=variable("prev",tree);
    const auto grow_step=Expr{Op::Lambda,function_type({nat,tree},tree),{},
        {{Op::Construct,tree,"Node",{prev,prev}}},{"i","prev"}};
    Program grow{{{"Tree",{{"Leaf",{}},{"Node",{tree,tree}}}}},
        {{"grow",{{"n",nat}},tree,{Op::NatRec,tree,{}, {n,leaf,grow_step}}}},"grow"};
    auto runtime=Limits{};runtime.nodes=64;
    check(evaluate(grow,{numeric_value(Integer(5))},runtime).constructor=="Node","tree within runtime bound rejected");
    limited([&]{(void)evaluate(grow,{numeric_value(Integer(6))},runtime);},"exponential result exceeded runtime node limit");
    runtime.nodes=20000;runtime.steps=300;
    limited([&]{(void)evaluate(grow,{numeric_value(Integer(9))},runtime);},"deep value copies were not charged to evaluator fuel");

    const auto arrow=function_type({nat},nat);
    const auto captures=Expr{Op::Lambda,arrow,{}, {primitive("add",nat,{n,variable("x",nat)})},{"x"}};
    const auto apply_closure=Expr{Op::Apply,nat,{}, {variable("f",arrow),number(Integer(2))}};
    const auto shadow=Expr{Op::Let,nat,"n",{number(Integer(99)),apply_closure}};
    Program closure{{},{{"run",{{"n",nat}},nat,{Op::Let,nat,"f",{captures,shadow}}}},"run"};
    check(evaluate(closure,{numeric_value(Integer(40))}).number==Integer(42),"closure lost its lexical environment");
    const auto deferred_call=Expr{Op::Lambda,arrow,{},{{Op::Call,nat,"run",{variable("x",nat)}}},{"x"}};
    Program cyclic{{},{{"run",{{"n",nat}},nat,{Op::Apply,nat,{},{{Op::Call,arrow,"defer"},n}}},
                       {"defer",{},arrow,deferred_call}},"run"};
    reject([&]{verify(cyclic);},"recursive named call hidden in a higher-order closure was accepted");
    std::cout<<"ProofGen IR checks: "<<checks<<"\n";
}
