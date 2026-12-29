#include "Frontend/Frontend.hpp"
#include "Frontend/Dependent.hpp"
#include "Frontend/Language.hpp"
#include <random>
#include <iostream>

namespace {
bool rejects(henpeck::Workspace& workspace,const std::string& source,henpeck::lp::Status status,
             const std::string& message,const std::string& at={}){
    auto revision=workspace.session().revision();
    auto modules=workspace.modules();
    try {
        workspace.load(source);
    }catch(const henpeck::SourceError& error){
        if(error.status()==status&&std::string(error.what()).find(message)!=std::string::npos&&
           (at.empty()||error.location.offset==source.find(at))&&
           workspace.session().revision()==revision&&workspace.modules()==modules&&
           !workspace.session().theory().sorts().count("Abandoned"))return true;
        std::cerr<<"unexpected diagnostic or workspace change: "<<error.what()<<'\n'<<source<<'\n';
        return false;
    }
    std::cerr<<"unexpected admission: "<<source<<'\n';
    return false;
}
}

int main(){
    using namespace henpeck;
    const std::string base=R"(
theory Base:HOL {
    theorem all: forall n:Nat, n=n proof { intro n; reflexivity; }
    theorem id: forall p:Bool, p->p proof { intro p; intro h; exact h; }
}
)";
    Workspace w;
    w.load(base);
    const auto bad=[](const std::string& declaration){
        return "theory Bad: HOL { import Base; sort Abandoned; "+declaration+" }";
    };
    using lp::Status;
    if(!rejects(w,bad("theorem no:0=0 proof { exact all with (); }"),
                Status::Error,"expected expression",");")||
       !rejects(w,bad("theorem no:0=0 proof { exact all with (0,); }"),
                Status::Error,"expected expression",");")||
       !rejects(w,bad("theorem no:0=0 proof { exact all with (true); }"),
                Status::Error,"type mismatch", "true")||
       !rejects(w,bad("theorem no:0=0 proof { exact all with (missing); }"),
                Status::Error,"unresolved name","missing")||
       !rejects(w,bad("theorem no:0=0 proof { exact all with (0,1); }"),
                 Status::Error,"specialization requires a leading forall","1")||
       !rejects(w,bad("theorem no:0=0 proof { exact all with (0); }"),
                 Status::Error,"proof conclusion does not match goal","exact")||
       !rejects(w,bad("theorem no:forall n:Nat, n=n proof { intro all; exact all with (0); }"),
                Status::Error,"local name is not a hypothesis","exact")||
       !rejects(w,bad("theorem no:false proof { apply id with (true); }"),
                Status::Error,"proof conclusion does not match goal","apply")||
       !rejects(w,bad("theorem no:true proof { apply id with (true); }"),
                 Status::Incomplete,"incomplete proof","apply"))return 1;

    if(!rejects(w,bad("theorem no: true proof { cases id as a, b; }"),
                Status::Error,"cases requires a local hypothesis","cases")||
       !rejects(w,bad("theorem no: true -> true proof { intro h; cases h as a, b; }"),
                Status::Error,"cases requires a disjunction","cases")||
       !rejects(w,bad("theorem no: (true || false) -> true proof { intro h; cases h as a b; }"),
                Status::Error,"expected ','","b;")||
       !rejects(w,bad("theorem no: (true || false) -> true proof { intro h; cases h as a, b; exact a; exact a; }"),
                Status::Error,"unknown proof or hypothesis","exact a; }")||
       !rejects(w,bad("theorem no: (true || false) -> true proof { intro h; cases h as a, b; exact a; }"),
                Status::Incomplete,"incomplete proof","cases")||
       !rejects(w,bad("theorem no: true = false proof { reflexivity; }"),
                Status::Error,"not a reflexive equality","reflexivity"))return 1;

    lp::Limits tight; tight.nodes=5;
    Workspace limited{Session(lp::Logic::ClassicalHOL,{},tight)};
    limited.load("theory Base:HOL { theorem all:forall n:Nat, n=n proof {intro n; reflexivity;} }");
    if(!rejects(limited,bad("theorem no:0=0 proof { exact all with (0,0,0,0,0,0); }"),
                Status::ResourceLimit,"specialization argument limit","exact")||
       !rejects(limited,bad("theorem no:Nat(0)=0 proof { exact all with (0); }"),
                 Status::ResourceLimit,"proof node limit","exact")||
       !rejects(limited,bad("theorem no: (true || true) -> true proof { intro h; cases h as a, b; exact a; exact b; }"),
                Status::ResourceLimit,"proof node limit","cases"))return 1;

    tight.nodes=100;
    tight.bits=4;
    Workspace literal_limited{Session(lp::Logic::ClassicalHOL,{},tight)};
    literal_limited.load("theory Base:HOL { theorem all:forall n:Nat, n=n proof {intro n; reflexivity;} }");
    if(!rejects(literal_limited,bad("theorem no:1=1 proof { exact all with (128); }"),
                Status::ResourceLimit,"literal bit budget","128"))return 1;

    std::mt19937 rng(6278);
    const std::string hol="theory T: HOL { theorem id:forall p:Bool,p->p proof {auto;} "
                          "theorem applied:true proof {apply id with (true); auto;} }";
    const std::string dtt="theory X:DTT { family V(1); constructor N():V(0); theorem n:V(0)=N(); }";
    const std::string lang="language X { root x; sort x:Int; constructor L(v:Int):x=v; }";
    lp::Limits limits;limits.steps=10000;limits.depth=48;limits.nodes=500;
    for(unsigned i=0;i<2000;++i){
        std::string s=i%3==0?hol:i%3==1?dtt:lang;
        for(unsigned j=0;j<1+rng()%5;++j){
            auto pos=rng()%s.size();
            if(rng()%2)s[pos]=static_cast<char>(rng()%256);
            else s.insert(pos,1,static_cast<char>(rng()%128));
        }
        try{
            if(i%3==0){
                Workspace w{Session(lp::Logic::ClassicalHOL,{},limits)};w.load(s);
                for(const auto& item:w.session().proofs())if(!lp::Kernel().check(item.second.theory,item.second.certificate,{},limits))return 1;
            }else if(i%3==1){
                auto m=DependentParser(s,limits).parse();
                for(const auto& item:m.artifacts){
                    bool ok=item.second.compare(0,5,"FHI1;")==0?bool(ind::check_serialized(item.second,limits)):bool(dt::check_serialized(item.second,limits));
                    if(!ok)return 1;
                }
            }else{
                auto m=LanguageParser(s,limits).parse();
                for(const auto& law:m.laws)if(!lp::Kernel().check(m.language.theory(),law.proof,{},limits))return 1;
            }
        }catch(const std::exception&){/* malformed or exhausted candidates */ }
    }
    std::cout<<"2000 mutated source files, all admitted certificates replayed\n";
}
