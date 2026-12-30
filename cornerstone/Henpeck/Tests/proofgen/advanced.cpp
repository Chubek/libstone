#include "Extraction/ProofGen/Constructive.hpp"
#include "Extraction/ProofGen/Targets.hpp"
#include "Extraction/ProofGen/Verified.hpp"
#include "Frontend/Dependent.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <cstring>
#if defined(__x86_64__) && defined(__unix__)
#include <sys/mman.h>
#include <unistd.h>
#endif
namespace pg=Henpeck::proofgen;
namespace ind=Henpeck::inductive;
namespace dt=Firestone::proof::dtt;
namespace nm=pg::native_memory;
using S=dt::Expr;
using K=dt::Kind;
static unsigned count=0;
static void check(bool ok,const char* why){++count;if(!ok)throw pg::Error(why);}
template<class F>static void reject(F f,const char* why){bool failed=false;try{f();}catch(const std::exception&){failed=true;}check(failed,why);}
static S numeral(unsigned n){auto z=dt::zero();while(n--)z=dt::succ(z);return z;}
static S rec(S motive,S base,S step,S x){return S::make(K::NatRec,{motive,base,step,x});}
static S pair(S t,S x,S y){return S::make(K::Pair,{t,x,y});}
static S j(S type,S x,S motive,S base,S y,S proof){return S::make(K::J,{type,x,motive,base,y,proof});}
static S pred(S x){auto n=dt::nat();return rec(dt::lam(n,n),dt::zero(),dt::lam(n,dt::lam(n,dt::var(1))),x);}
static std::string proof(const ind::Signature& s,const S& term,const S& type){auto c=ind::Checker(s).check(term,type);if(!c)throw pg::Error(c.diagnostic.message);return ind::serialize(*c.checked);}
static void write(const std::filesystem::path& path,std::string_view bytes){std::ofstream f(path,std::ios::binary);f.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));check(bool(f),"write fixture");}
static pg::ConstructiveArtifact positive(){
    const auto n=dt::nat(),z=dt::zero(),t=ind::family(0),product=dt::sigma(t,t),children=dt::pi(n,product),fn=dt::pi(n,n);
    auto s=ind::Signature::admit({{"Tree",0}},{{"tip",0,{ind::Field::data(n)},{}},{"fan",0,{ind::Field::positive(children)},{}}});
    reject([&]{(void)ind::Signature::admit({{"T",0}},{{"Bad",0,{ind::Field::positive(dt::pi(ind::family(0),n))},{}}});},"negative recursive field admitted");
    reject([&]{(void)ind::Signature::admit({{"T",1}},{{"Bad",0,{ind::Field::positive(dt::pi(n,ind::family(0,{dt::var(1)})))},{z}}});},"escaping dependent positive index admitted");
    reject([&]{(void)ind::Signature::admit({{"T",0}},{{"Bad",0,{ind::Field::data(children)},{}}});},"ordinary field bypassed positivity");
    auto tip=dt::lam(n,dt::var(0));
    // fan has two pointwise induction hypotheses over the same function field.
    auto a=dt::app(dt::var(1),numeral(2)),b=dt::app(dt::var(0),numeral(3));
    auto sum=rec(dt::lam(n,n),a,dt::lam(n,dt::lam(n,dt::succ(dt::var(0)))),b);
    auto fan=dt::lam(children,dt::lam(fn,dt::lam(fn,sum)));
    auto subject=ind::construct(1,{dt::lam(n,pair(product,ind::construct(0,{dt::var(1)}),ind::construct(0,{dt::var(0)})))});
    auto term=dt::lam(n,ind::eliminate(0,{dt::lam(t,n)},{tip,fan},subject));
    auto cert=proof(s,term,fn);auto artifact=pg::extract_constructive_for(s,cert);
    check(pg::replay_constructive(cert,artifact),"positive FHI1 replay");
    check(pg::has_group_fold(artifact.program),"positive function fold specialized instead of extracted");
    check(pg::deserialize(pg::serialize(artifact.program))==artifact.program,"group fold wire roundtrip");
    for(unsigned x=0;x<8;++x){pg::Budget budget;
        check(ind::normalize(s,dt::app(term,numeral(x)),budget)==numeral(x+3),"kernel positive fold reduction");
        check(pg::evaluate(artifact.program,{pg::numeric_value(pg::Integer(x))}).number==pg::Integer(x+3),"positive function fold evaluation");}
    auto registry=pg::standard_targets();
    for(const auto* name:{"ocaml","sml","scheme","haskell","python","cpp","prefix"}){
        auto out=registry.emit(artifact.program,name);check(registry.replay(artifact.program,out),"group fold target replay");}
    auto optimized=pg::compile_verified(artifact.program);check(pg::replay_verified(artifact.program,optimized),"group fold rewrite replay");
    check(pg::evaluate(optimized.output,{pg::numeric_value(pg::Integer(7))}).number==pg::Integer(10),"group fold rewrite changed value");
    auto parsed=henpeck::DependentParser(R"HDT(theory Nested:DTT {
        family T(0); constructor L(n:Nat):T(); constructor F(f:pi(x:Nat,sigma(a:T(),T()))):T();
        theorem value:Nat=cases(T,F(lam(x:Nat,pair(sigma(a:T(),T()),L(2),L(3)))),
          motives(T(x)=>Nat),branches(L(n)=>n,F(f,ih1,ih2)=>succ(app(ih2,0))));
    })HDT").parse();
    auto parsed_result=pg::extract_constructive(parsed.artifacts.at("value"));
    check(pg::evaluate(parsed_result.program).number==pg::Integer(4),"named positive frontend branch telescope");
    auto bad=artifact.program;bad.data[0].constructors[1].fields[0]=pg::function_type({pg::data_type("Tree")},pg::nat_type());
    reject([&]{pg::verify(bad);},"negative IR datatype occurrence");
    auto altered=artifact;altered.program.functions[0].body.kids.pop_back();check(!pg::replay_constructive(altered),"tampered group methods accepted");
    return artifact;
}
static void nested_mutual(){
    auto n=dt::nat(),z=dt::zero(),tree=ind::family(0),forest=ind::family(1),fields=dt::sigma(tree,forest);
    auto sig=ind::Signature::admit({{"Rose",0},{"Forest",0}},{{"Node",0,{ind::Field::recursive(1)},{}},
        {"Empty",1,{},{}},{"More",1,{ind::Field::positive(fields)},{}}});
    auto node=dt::lam(forest,dt::lam(n,dt::succ(dt::var(0))));
    auto more=dt::lam(fields,dt::lam(n,dt::lam(n,rec(dt::lam(n,n),dt::var(1),dt::lam(n,dt::lam(n,dt::succ(dt::var(0)))),dt::var(0)))));
    auto term=dt::lam(tree,ind::eliminate(0,{dt::lam(tree,n),dt::lam(forest,n)},{node,z,more},dt::var(0)));
    auto art=pg::extract_constructive_for(sig,proof(sig,term,dt::pi(tree,n)));
    auto t=pg::data_type("Rose"),f=pg::data_type("Forest");auto empty=pg::data_value(f,"Empty");auto leaf=pg::data_value(t,"Node",{empty});
    auto xs=empty;for(unsigned i=0;i<5;++i){auto root=pg::data_value(t,"Node",{xs});
        check(pg::evaluate(art.program,{root}).number==pg::Integer(i+1),"nested mutual fold mismatch");
        xs=pg::data_value(f,"More",{pg::pair_value(leaf,xs)});}
}
static void well_founded(){
    auto n=dt::nat(),z=dt::zero(),u=dt::universe(0);
    auto rel=dt::lam(n,dt::lam(n,dt::id(n,dt::var(0),dt::succ(dt::var(1)))));
    ind::WellFounded wf(rel);auto acc=[&](S x){return wf.accessible(x);};
    // R(m,n) is immediate predecessor. At zero its evidence is impossible.
    // Based J transports a Nat into Acc(m) only in the impossible branch.
    auto discr=rec(dt::lam(n,u),n,dt::lam(n,dt::lam(u,acc(dt::var(5)))),dt::var(1));
    auto impossible=dt::lam(n,dt::lam(dt::id(n,z,dt::var(0)),discr));
    // Under m,p, J's target is successor(m), and its supplied equality is p.
    auto base=wf.intro(z,dt::lam(n,dt::lam(dt::id(n,z,dt::succ(dt::var(0))),
        j(n,z,impossible,z,dt::succ(dt::var(1)),dt::var(0)))));
    // Under k, previous accessibility, m, proof, transport Acc(k) along
    // succ(k)=succ(m), using a motive that takes predecessor of the target.
    auto transport=dt::lam(n,dt::lam(dt::id(n,dt::succ(dt::var(4)),dt::var(0)),acc(pred(dt::var(1)))));
    auto next=dt::lam(n,dt::lam(acc(dt::var(0)),wf.intro(dt::succ(dt::var(1)),
        dt::lam(n,dt::lam(dt::id(n,dt::succ(dt::var(2)),dt::succ(dt::var(0))),
            j(n,dt::succ(dt::var(3)),transport,dt::var(2),dt::succ(dt::var(1)),dt::var(0)))))));
    auto accessibility=dt::lam(n,rec(dt::lam(n,acc(dt::var(0))),base,next,dt::var(0)));
    auto witness=ind::Checker(wf.signature()).check(accessibility,dt::pi(n,acc(dt::var(0))));
    if(!witness)throw pg::Error("accessibility witness: "+witness.diagnostic.message);
    auto ih=[&](S state){pg::Budget b;return dt::pi(n,dt::pi(dt::app(dt::app(rel,dt::var(0)),dt::lift(state,1,0,b)),n));};
    auto fold_type=[&](S state){return dt::pi(ih(std::move(state)),n);};
    auto step_body=dt::lam(n,dt::lam(fold_type(dt::var(0)),dt::lam(ih(dt::succ(dt::var(1))),
        dt::succ(dt::app(dt::app(dt::var(0),dt::var(2)),dt::refl(n,dt::succ(dt::var(2))))))));
    auto step=dt::lam(n,dt::lam(ih(dt::var(0)),dt::app(rec(dt::lam(n,fold_type(dt::var(0))),
        dt::lam(ih(z),z),step_body,dt::var(1)),dt::var(0))));
    auto motive=dt::lam(n,n);
    auto open=wf.recursor(motive,step);auto open_artifact=pg::extract_constructive_for(wf.signature(),ind::serialize(open));
    check(pg::has_group_fold(open_artifact.program)&&pg::replay_constructive(open_artifact),"open well-founded recursor extraction");
    auto def=wf.define(motive,step,accessibility);
    check(bool(ind::check_serialized_for(wf.signature(),ind::serialize(def))),"well-founded source certificate replay");
    reject([&]{(void)wf.define(motive,step,dt::lam(n,z));},"false global well-foundedness accepted");
    reject([&]{(void)wf.recursor(motive,dt::lam(n,n));},"mistyped recursion method accepted");
    for(unsigned x=0;x<4;++x){auto term=dt::app(def.term(),numeral(x));pg::Budget budget;
        check(ind::normalize(wf.signature(),term,budget)==numeral(x),"accessibility computation disagrees with predecessor recursion");
        auto cert=proof(wf.signature(),term,n);auto out=pg::extract_constructive_for(wf.signature(),cert);
        check(pg::evaluate(out.program).number==pg::Integer(x),"closed well-founded extraction");}
}
static nm::Program memory(){
    using O=nm::Op;
    nm::Program p{16,{{O::Load,0,0,3},{O::Load,1,0,12},{O::Add,0,1},{O::Store,0,0,3},{O::Load,2,0,3},
        {O::Immediate,3,0,7},{O::Mul,2,3},{O::Xor,2,1},{O::Shl,2,0,5},{O::Shr,2,0,3},{O::Store,0,2,9}},2};
    auto a=nm::emit(p);check(nm::replay(p,a),"native memory replay");check(nm::replay(nm::deserialize(nm::serialize(p)),a),"memory wire replay");
    auto m=nm::decode_machine(a.code,p.cells);check(m.trace.size()==5&&m.trace[0].cell==3&&m.trace[2].write&&m.trace[3].cell==3,"native trace shape");
    for(std::size_t i=0;i<a.code.size();++i){auto bad=a;bad.code[i]^=1;check(!nm::replay(p,bad),"modified native memory code accepted");}
    auto bad=a;bad.evidence.back()^=1;check(!nm::replay(p,bad),"modified memory proof accepted");
    auto wrong=p;wrong.instructions[0].immediate=4;check(!nm::replay(wrong,a),"un-pinned source accepted");
    wrong=p;wrong.instructions[0].immediate=p.cells;reject([&]{(void)nm::emit(wrong);},"out-of-bounds source load admitted");
    wrong=p;wrong.instructions.erase(wrong.instructions.begin());reject([&]{(void)nm::emit(wrong);},"uninitialized source register admitted");
    reject([&]{auto code=a.code;code[3]=static_cast<char>(0xff);(void)nm::decode_machine(code,p.cells);},"unaligned native address accepted");
#if defined(__x86_64__) && defined(__unix__)
    void* page=mmap(nullptr,a.code.size(),PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    check(page!=MAP_FAILED,"mmap native test");std::memcpy(page,a.code.data(),a.code.size());
    check(mprotect(page,a.code.size(),PROT_READ|PROT_EXEC)==0,"mprotect native test");
    using Fn=std::uint64_t(*)(std::uint64_t*);Fn fn;static_assert(sizeof(fn)==sizeof(page));std::memcpy(&fn,&page,sizeof(fn));
    std::mt19937_64 rng(12345);for(unsigned i=0;i<256;++i){std::array<std::uint64_t,18> cells{};for(auto& x:cells)x=rng();auto expected=cells;
        expected[4]+=expected[13];auto value=(((expected[4]*7)^expected[13])<<5)>>3;expected[10]=value;
        check(fn(cells.data()+1)==value&&cells==expected,"native return, memory or sentinel differs");}
    check(munmap(page,a.code.size())==0,"munmap native test");
#endif
    return p;
}
static pg::Program python_word(){auto w=pg::bv64_type();auto a=pg::variable("a",w),b=pg::variable("b",w);
    auto sum=pg::primitive("add",w,{a,b});auto shifted=pg::primitive("shl",w,{sum,pg::number(pg::Integer(3),w)});
    pg::Program p{{},{{"entry",{{"a",w},{"b",w}},w,pg::primitive("xor",w,{shifted,pg::primitive("bitnot",w,{a})})}},"entry"};
    auto reg=pg::standard_targets();auto out=reg.emit(p,"python-bv64");check(out.assurance==pg::Assurance::CheckedSource&&reg.replay(p,out),"Python BV64 proof replay");
    auto bad=out;bad.files["program.py"]+="print(123)\n";check(!reg.replay(p,bad),"trailing Python source admitted");
    bad=out;auto& src=bad.files["program.py"];src.replace(src.find("18446744073709551615"),20,"0");check(!reg.replay(p,bad),"changed Python mask admitted");return p;
}
int main(int argc,char** argv){try{auto a=positive();nested_mutual();well_founded();auto m=memory();auto p=python_word();
    if(argc==2){std::filesystem::path dir=argv[1];std::filesystem::create_directories(dir);auto r=pg::standard_targets();
        write(dir/"group.py",r.emit(a.program,"python").files.at("program.py"));write(dir/"group.cpp",r.emit(a.program,"cpp").files.at("program.cpp"));
        write(dir/"word.py",r.emit(p,"python-bv64").files.at("program.py"));write(dir/"memory.hpmem",nm::serialize(m));}
    std::cout<<"advanced ProofGen: "<<count<<" checks passed\n";
}catch(const std::exception& e){std::cerr<<"advanced ProofGen: "<<e.what()<<"\n";return 1;}}
