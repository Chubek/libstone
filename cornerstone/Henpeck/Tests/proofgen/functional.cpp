#include "../../Extraction/ProofGen/Targets/Functional.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace Henpeck::proofgen;
namespace {
const Type Nat=nat_type(), Int=int_type(), Word=bv64_type(), Bool=bool_type(), Unit=unit_type();
Expr nat(const char* x){return number(Integer(x));}
Expr integer(const char* x){return number(Integer(x),Int);}
Expr word(const char* x){return number(Integer(x),Word);}
Expr var(const std::string& n,Type t=Nat){return variable(n,t);}
Expr bn(std::string s,Expr a,Expr b,Type t=Nat){return primitive(s,t,{a,b});}
Expr un(std::string s,Expr a,Type t){return primitive(s,t,{a});}
Expr pair(Expr a,Expr b){return {Op::Pair,pair_type(a.type,b.type),"",{a,b}};}
Expr let(std::string n,Expr v,Expr body){return {Op::Let,body.type,std::move(n),{v,body}};}
Expr apply(Expr f,std::vector<Expr> args){auto r=f.type.args.back();args.insert(args.begin(),f);return {Op::Apply,r,"",args};}
Expr branch(std::string n,Expr e,std::vector<std::string> xs={}){return {Op::Branch,e.type,n,{e},xs};}
Program fixture(){
    auto List=data_type("List");
    auto cons=[&](Expr h,Expr t){return Expr{Op::Construct,List,"Cons",{h,t}};};
    auto nil=Expr{Op::Construct,List,"Nil"};
    auto lst=cons(nat("10"),cons(var("n"),nil));
    auto sum=Expr{Op::Fold,Nat,"",{var("xs",List),branch("Nil",nat("0")),branch("Cons",bn("add",var("h"),var("acc")),{"h","t","acc"})}};
    auto hd=Expr{Op::Match,Nat,"",{var("xs",List),branch("Nil",nat("0")),branch("Cons",var("h"),{"h","t"})}};
    auto step=Expr{Op::Lambda,function_type({Nat,Nat},Nat),"",{bn("add",var("i"),var("a"))},{"i","a"}};
    auto rec=Expr{Op::NatRec,Nat,"",{var("n"),nat("0"),step}};
    auto thunk=Expr{Op::Lambda,function_type({},Nat),"",{var("n")},{}};
    auto lam=Expr{Op::Lambda,function_type({Nat},Nat),"",{bn("add",var("n"),var("x"))},{"x"}};
    auto fsum=Expr{Op::Call,Nat,"sum",{lst}};
    auto fhd=Expr{Op::Call,Nat,"head",{lst}};
    auto callz=Expr{Op::Call,Nat,"zero",{}};
    auto tuple=pair(fsum,fhd);
    auto fst=Expr{Op::First,Nat,"",{tuple}};
    auto snd=Expr{Op::Second,Nat,"",{tuple}};
    auto check=bn("and",bn("eq",Expr{Op::Unit,Unit},Expr{Op::Unit,Unit},Bool),
        bn("imp",un("not",boolean(false),Bool),bn("or",bn("le",fst,snd,Bool),bn("lt",snd,fst,Bool),Bool),Bool),Bool);
    auto nres=bn("add",bn("add",fst,snd),bn("add",rec,bn("add",apply(lam,{apply(thunk,{})}),callz)));
    auto nclamp=bn("sub",nat("0"),nat("100"));
    auto nvalue=let("n",un("succ",var("n"),Nat),bn("add",nres,nclamp));
    auto out_n=Expr{Op::If,Nat,"",{check,nvalue,nat("999")}};
    auto big=integer("123456789012345678901234567890");
    auto intvalue=bn("sub",un("neg",big,Int),bn("mul",integer("100000000000000000000"),integer("3"),Int),Int);
    auto x=word("18446744073709551615"), y=word("7"), one=word("1");
    auto wrap=bn("add",x,one,Word);
    auto shift=bn("shl",one,word("63"),Word);
    auto shiftr=bn("shr",shift,word("60"),Word);
    auto wordvalue=bn("bitor",bn("bitand",x,bn("xor",y,word("3"),Word),Word),
                bn("bitor",shiftr,bn("bitor",un("bitnot",x,Word),wrap,Word),Word),Word);
    auto tests=bn("and",bn("eq",bn("shl",one,word("64"),Word),word("0"),Bool),
        bn("and",bn("eq",bn("shr",x,x,Word),word("0"),Bool),
          bn("and",bn("eq",un("neg",one,Word),x,Bool),
            bn("and",bn("eq",bn("sub",word("0"),one,Word),x,Bool),
                bn("eq",bn("mul",x,x,Word),one,Bool),Bool),Bool),Bool),Bool);
    auto result=pair(out_n,pair(intvalue,pair(wordvalue,tests)));
    // Forward calls and all datatype/function names are mangled independently of target keywords.
    return {{Datatype{"List",{{"Nil",{}},{"Cons",{Nat,List}}}}},
           {Function{"module",{{"n",Nat}},result.type,result},
            Function{"head",{{"xs",List}},Nat,hd},
            Function{"zero",{},Nat,nat("0")},
            Function{"sum",{{"xs",List}},Nat,sum}},"module"};
}
void need(bool x,const char* msg){if(!x)throw std::runtime_error(msg);}
}
int main(int argc,char** argv){
    try{
        auto p=fixture();
        verify(p);
        const std::pair<const char*,const char*> targets[]={{"ocaml","proofgen.ml"},{"sml","proofgen.sml"},{"scheme","proofgen.scm"},{"haskell","ProofGen.hs"}};
        for(auto t:targets){
            need(is_functional_target(t.first),"missing target");
            auto code=emit_functional(p,t.first);
            need(code==emit_functional(p,t.first),"nondeterministic source");
            need(code.find("proofgen_entry")!=std::string::npos,"missing entry");
            if(argc==2){
                std::filesystem::create_directories(argv[1]);
                std::ofstream out(std::filesystem::path(argv[1])/t.second);
                out<<code;need(bool(out),"write fixture failed");
            }
        }
        auto bad=p;bad.functions[0].result=Nat;
        try{(void)emit_functional(bad,"haskell");throw std::logic_error("accepted invalid program");}catch(const Error&){}
        try{(void)emit_functional(p,"unknown");throw std::logic_error("accepted unknown target");}catch(const Error&){}
        std::cout<<"functional source tests passed\n";
        return 0;
    } catch (const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
