#include "../../Extraction/ProofGen/IR.hpp"
#include "../../Extraction/ProofGen/Arguments.hpp"
#include <iostream>
using namespace Henpeck::proofgen;
static std::size_t checks;
static void check(bool yes,const char* why){++checks;if(!yes)throw Error(why);}
template<class F>static void reject(F f,const char* why){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}check(rejected,why);}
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
    std::cout<<"ProofGen IR checks: "<<checks<<"\n";
}
