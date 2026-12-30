#include "../../Extraction/ProofGen/Targets/Functional.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>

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
Expr choose(Expr test,Expr yes,Expr no){return {Op::If,yes.type,"",{test,yes,no}};}
const Type Tree=data_type("tree"), Result=data_type("result");
Program fixture(){
    auto List=data_type("List");
    auto cons=[&](Expr h,Expr t){return Expr{Op::Construct,List,"Cons",{h,t}};};
    auto nil=Expr{Op::Construct,List,"Nil"};
    auto lst=choose(bn("eq",var("n"),nat("0"),Bool),nil,cons(nat("10"),cons(var("n"),nil)));
    auto sum=Expr{Op::Fold,Nat,"",{var("xs",List),branch("Nil",nat("0")),branch("Cons",bn("add",var("h"),var("acc")),{"h","t","acc"})}};
    auto hd=Expr{Op::Match,Nat,"",{var("xs",List),branch("Nil",nat("0")),branch("Cons",var("h"),{"h","t"})}};
    auto thunk_type=function_type({},Nat);
    auto thunk=Expr{Op::Lambda,thunk_type,"",{var("n")},{}};
    auto base=Expr{Op::Lambda,thunk_type,"",{nat("0")},{}};
    auto next=Expr{Op::Lambda,thunk_type,"",{bn("add",var("i"),apply(var("a",thunk_type),{}))},{}};
    auto step=Expr{Op::Lambda,function_type({Nat,thunk_type},thunk_type),"",{next},{"i","a"}};
    auto rec=apply(Expr{Op::NatRec,thunk_type,"",{var("n"),base,step}},{});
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
    auto weighted=bn("add",var("seed"),bn("add",bn("mul",nat("2"),var("lhs")),bn("mul",nat("3"),var("rhs"))));
    auto fold=Expr{Op::Fold,Nat,"",{var("tree",Tree),branch("Leaf",var("seed"),{"seed"}),
        branch("Node",weighted,{"seed","left","right","lhs","rhs"})}};
    auto nclamp=bn("sub",var("n"),nat("20"));
    auto nvalue=let("n",un("succ",var("n"),Nat),bn("add",bn("add",nres,nclamp),fold));
    auto out_n=choose(check,nvalue,fold);
    auto intvalue=bn("add",un("neg",var("z",Int),Int),bn("mul",integer("-100000000000000000000"),integer("3"),Int),Int);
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
    auto w=var("w",Word), k=var("k",Word);
    auto random_word=un("neg",w,Word);
    const std::string ops[]={"add","sub","mul","shl","shr","bitand","bitor","xor"};
    for(std::size_t i=0;i<std::size(ops);++i)
        random_word=choose(bn("eq",var("mode"),number(Integer(std::to_string(i))),Bool),
                           bn(ops[i],w,k,Word),random_word);
    auto result=Expr{Op::Construct,Result,"Output",{out_n,intvalue,wordvalue,tests,random_word}};
    // Forward calls and all datatype/function names are mangled independently of target keywords.
    return {{Datatype{"List",{{"Nil",{}},{"Cons",{Nat,List}}}},
             Datatype{"tree",{{"Leaf",{Nat}},{"Node",{Nat,Tree,Tree}}}},
             Datatype{"result",{{"Output",{Nat,Int,Word,Bool,Word}}}}},
            {Function{"module",{{"n",Nat},{"z",Int},{"w",Word},{"k",Word},{"mode",Nat},{"tree",Tree}},result.type,result},
            Function{"head",{{"xs",List}},Nat,hd},
            Function{"zero",{},Nat,nat("0")},
             Function{"sum",{{"xs",List}},Nat,sum}},"module"};
}
Program strictness_fixture(){
    auto cb_type=function_type({Nat},Bool);
    auto cb=[&](const char* n){return apply(var("probe",cb_type),{nat(n)});};
    auto truth=boolean(true);
    auto Stack=data_type("stack");
    auto empty=Expr{Op::Construct,Stack,"Empty"};
    auto one=Expr{Op::Construct,Stack,"Push",{truth,empty}};
    auto bad=Expr{Op::Construct,Stack,"Push",{cb("22"),empty}};
    auto step=Expr{Op::Lambda,function_type({Nat,Bool},Bool),"",{truth},{"i","acc"}};
    auto fn=Expr{Op::Lambda,function_type({Bool},Bool),"",{truth},{"x"}};
    auto thunk=Expr{Op::Lambda,function_type({},Bool),"",{cb("21")}};
    auto ignored=Expr{Op::Call,Bool,"ignored",{cb("11"),cb("12")}};
    auto fold=Expr{Op::Fold,Bool,"",{one,branch("Empty",cb("17")),
        branch("Push",truth,{"head","tail","acc"})}};
    auto match=Expr{Op::Match,Bool,"",{bad,branch("Empty",truth),branch("Push",truth,{"head","tail"})}};
    const std::vector<Expr> probes{
        ignored,
        let("unused",cb("13"),truth),
        bn("and",boolean(false),cb("14"),Bool),
        choose(truth,truth,cb("15")),
        Expr{Op::First,Bool,"",{pair(truth,cb("16"))}},
        fold,
        apply(let("unused",cb("18"),fn),{cb("19")}),
        Expr{Op::NatRec,Bool,"",{nat("0"),truth,let("unused",cb("20"),step)}},
        let("deferred",thunk,truth),
        match
    };
    auto dispatch=boolean(false);
    for(std::size_t i=0;i<probes.size();++i)
        dispatch=choose(bn("eq",var("mode"),number(Integer(std::to_string(i))),Bool),probes[i],dispatch);
    return {{Datatype{"stack",{{"Empty",{}},{"Push",{Bool,Stack}}}}},
            {Function{"entry",{{"mode",Nat},{"probe",cb_type}},Bool,dispatch},
             Function{"ignored",{{"x",Bool},{"y",Bool}},Bool,truth}},"entry"};
}
void cases(const Program& p,std::ostream& out){
    std::mt19937_64 random(0xb10c90f4);
    const std::uint64_t boundaries[]={0,1,63,64,65,UINT64_MAX};
    Limits limits;
    limits.depth=320; // For the closure chain produced by the NatRec fixture.
    for(std::size_t i=0;i<=144;++i){
        const auto n=i==0?5:i==1?0:random()%48;
        const auto z=i==0?Integer("123456789012345678901234567890"):
            ((word_integer(random())<<70)+word_integer(random()))*Integer(i%2?-1:1);
        const auto w=i==0?0:random();
        const auto k=i==0?0:(i<109?boundaries[((i-1)/9)%std::size(boundaries)]:random());
        const auto mode=i==0?0:(i-1)%9;
        const auto a=i==0?0:random(), b=i==0?0:random(), c=i==0?0:random();
        const auto left=data_value(Tree,"Leaf",{numeric_value(word_integer(b))});
        const auto right=data_value(Tree,"Leaf",{numeric_value(word_integer(c))});
        const auto tree=data_value(Tree,"Node",{numeric_value(word_integer(a)),left,right});
        const auto result=evaluate(p,{numeric_value(word_integer(n)),numeric_value(z,Int),
                                      numeric_value(word_integer(w),Word),numeric_value(word_integer(k),Word),
                                      numeric_value(word_integer(mode)),tree},limits);
        out<<n<<' '<<z.to_string()<<' '<<w<<' '<<k<<' '<<mode<<' '<<a<<' '<<b<<' '<<c;
        for(const auto& field:result.fields)out<<' '<<show(field);
        out<<'\n';
    }
}
void need(bool x,const char* msg){if(!x)throw std::runtime_error(msg);}
}
int main(int argc,char** argv){
    try{
        auto p=fixture();
        verify(p);
        auto strictness=strictness_fixture();
        verify(strictness);
        const std::pair<const char*,const char*> targets[]={{"ocaml","program.ml"},{"sml","program.sml"},{"scheme","program.scm"},{"haskell","Program.hs"}};
        for(auto t:targets){
            need(is_functional_target(t.first),"missing target");
            auto code=emit_functional(p,t.first);
            need(code==emit_functional(p,t.first),"nondeterministic source");
            need(code.find("proofgen_entry")!=std::string::npos,"missing entry");
            if(argc==2){
                auto root=std::filesystem::path(argv[1]);
                std::filesystem::create_directories(root/"strict");
                std::ofstream out(root/t.second);
                out<<code;need(bool(out),"write fixture failed");
                std::ofstream strict(root/"strict"/t.second);
                strict<<emit_functional(strictness,t.first);need(bool(strict),"write strictness fixture failed");
            }
        }
        if(argc==2){
            std::ofstream out(std::filesystem::path(argv[1])/"cases.txt");
            cases(p,out);need(bool(out),"write differential oracle failed");
        }
        auto bad=p;bad.functions[0].result=Nat;
        try{(void)emit_functional(bad,"haskell");throw std::logic_error("accepted invalid program");}catch(const Error&){}
        try{(void)emit_functional(p,"unknown");throw std::logic_error("accepted unknown target");}catch(const Error&){}
        Limits small;small.bytes=128;
        try{
            (void)emit_functional(p,"scheme",small);
            throw std::logic_error("ignored output byte limit");
        }catch(const Error& e){need(e.status()==Status::ResourceLimit,"wrong byte limit status");}
        std::cout<<"functional source tests passed\n";
        return 0;
    } catch (const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
