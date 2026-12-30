#include "Extraction/ProofGen/Constructive.hpp"
#include <iostream>

namespace pg=Henpeck::proofgen;
namespace dt=Firestone::proof::dtt;
namespace ind=Henpeck::inductive;

namespace {
using S=dt::Expr;
using K=dt::Kind;
std::size_t checks=0;
void check(bool yes,const char* why){++checks;if(!yes)throw std::runtime_error(why);}
template<class F> void rejects(F run,const char* why){
    bool failed=false;try{run();}catch(const std::exception&){failed=true;}
    check(failed,why);
}
S rec(S motive,S base,S step,S n){return S::make(K::NatRec,{motive,base,step,n});}
S pair(S ty,S x,S y){return S::make(K::Pair,{ty,x,y});}
S project(K k,S x){return S::make(k,{x});}
std::string checked(const S& t,const S& a){
    auto r=dt::Checker().check(t,a);
    check(bool(r),"source dependent checker rejected test");
    return dt::serialize(t,a);
}
std::string checked(const ind::Signature& sig,const S& t,const S& a){
    auto r=ind::Checker(sig).check(t,a);
    check(bool(r),"source inductive checker rejected test");
    return ind::serialize(*r.checked);
}
S numeral(unsigned i){auto t=dt::zero();while(i--)t=dt::succ(t);return t;}
unsigned source_nat(const S& t){unsigned i=0;auto x=t;while(x.kind()==K::Succ){auto next=x.args()[0];x=next;++i;}check(x.kind()==K::Zero,"source normal form is not Nat");return i;}
pg::Value val(unsigned i){return pg::numeric_value(pg::Integer(static_cast<int>(i)));}
void replay(const pg::ConstructiveArtifact& a){
    pg::verify(a.program);check(pg::deserialize(pg::serialize(a.program))==a.program,"IR wire reconstruction mismatch");check(pg::replay_constructive(a),"artifact replay failed");
    check(pg::replay_constructive(a.certificate,a),"pinned replay failed");
    auto wire=pg::serialize_constructive(a);auto decoded=pg::deserialize_constructive(wire);
    check(decoded.certificate==a.certificate&&decoded.program==a.program&&decoded.erasure==a.erasure,"constructive artifact wire reconstruction mismatch");
    check(pg::serialize_constructive(decoded)==wire,"constructive artifact noncanonical encoding");
    rejects([&]{(void)pg::deserialize_constructive(wire+"x");},"trailing artifact data accepted");
    auto bad=a;bad.program.functions[0].body.text+="tamper";
    check(!pg::replay_constructive(bad),"changed program replay accepted");
    bad=a;bad.certificate+="x";
    check(!pg::replay_constructive(bad),"changed proof replay accepted");
    bad=a;bad.erasure.push_back({"forged","evidence"});
    check(!pg::replay_constructive(bad),"changed erasure trace replay accepted");
    rejects([&]{(void)pg::serialize_constructive(bad);},"tampered trace serialized as checked artifact");
    // Make a syntactically valid but forged wire container. Public decoding
    // must independently replay rather than accept that well-formed encoding.
    auto forged=pg::constructive_wire_detail::encode(bad,{});
    rejects([&]{(void)pg::deserialize_constructive(forged);},"forged artifact wire accepted");
    check(!pg::replay_constructive("FSD1;",a),"wrong pinned proof accepted");
}
}

int main(){
    const auto n=dt::nat(),z=dt::zero(),one=dt::succ(z);
    try{
        // A constructive witness and its proof, with a genuine dependent
        // witness type. The proof component disappears; the witness survives.
        const auto witness=dt::sigma(n,dt::id(n,dt::var(0),dt::var(1)));
        auto proof=checked(dt::lam(n,pair(witness,dt::var(0),dt::refl(n,dt::var(0)))),dt::pi(n,witness));
        auto a=pg::extract_constructive(proof);replay(a);
        check(pg::entry(a.program).params.size()==1,"witness parameter missing");
        check(pg::entry(a.program).result==pg::nat_type(),"Sigma evidence did not collapse");
        check(pg::entry(a.program).body.op==pg::Op::Var&&!a.erasure.empty(),"witness lost");
        check(pg::evaluate(a.program,{val(42)}).number==pg::Integer(42),"witness execution changed");

        // A proof-only domain disappears rather than imposing a runtime
        // obligation, because it is never used to transport a value.
        const auto eq=dt::id(n,z,z);
        a=pg::extract_constructive(checked(dt::lam(eq,one),dt::pi(eq,n)));replay(a);
        check(pg::entry(a.program).params.empty(),"equality parameter retained");
        check(pg::entry(a.program).body.op==pg::Op::Prim,"relevant result lost");
        a=pg::extract_constructive(checked(dt::refl(n,z),eq));replay(a);
        check(pg::entry(a.program).body.op==pg::Op::Unit,"equality proof not erased");
        a=pg::extract_constructive(checked(dt::lam(dt::universe(0),one),dt::pi(dt::universe(0),n)));replay(a);
        check(pg::entry(a.program).params.empty(),"type binder retained");

        // A different valid certificate may lower identically. Self-contained
        // replay can accept it; replay for a pinned source must still reject it.
        const auto zero_proof=checked(z,n);
        auto other_zero=pg::extract_constructive(zero_proof);
        other_zero.certificate=checked(z,dt::app(dt::lam(n,n),z));
        check(pg::replay_constructive(other_zero),"convertible valid certificate did not replay");
        check(!pg::replay_constructive(zero_proof,other_zero),"pinned replay accepted an equivalent different certificate");

        // Both components are data: retain a real pair and projection.
        const auto pty=dt::sigma(n,n);
        a=pg::extract_constructive(checked(dt::lam(pty,project(K::Second,dt::var(0))),dt::pi(pty,n)));replay(a);
        check(pg::entry(a.program).params[0].type==pg::pair_type(pg::nat_type(),pg::nat_type()),"data pair erased");
        check(pg::entry(a.program).body.op==pg::Op::Second,"data projection erased");
        check(pg::evaluate(a.program,{pg::pair_value(val(3),val(7))}).number==pg::Integer(7),"pair projection execution mismatch");
        const auto leftproof=dt::sigma(eq,n);
        a=pg::extract_constructive(checked(dt::lam(leftproof,project(K::Second,dt::var(0))),dt::pi(leftproof,n)));replay(a);
        check(pg::entry(a.program).params[0].type==pg::nat_type(),"left-evidence Sigma not collapsed");
        check(pg::entry(a.program).body.op==pg::Op::Var,"collapsed projection should just return its argument");

        // Higher-order functions preserve their curried argument shape.
        const auto fn=dt::pi(n,n);
        a=pg::extract_constructive(checked(dt::lam(fn,dt::lam(n,dt::app(dt::var(1),dt::var(0)))),
                                            dt::pi(fn,fn)));replay(a);
        check(pg::entry(a.program).params.size()==2,"higher-order entry flattening");
        check(pg::entry(a.program).params[0].type==pg::function_type({pg::nat_type()},pg::nat_type()),"function argument type");
        check(pg::entry(a.program).body.op==pg::Op::Apply,"application lost");

        // NatRec is emitted as bounded-by-data structural recursion, not
        // compile-time evaluation. Its step uses a binary runtime telescope.
        const auto motive=dt::lam(n,n),step=dt::lam(n,dt::lam(n,dt::succ(dt::var(0))));
        a=pg::extract_constructive(checked(dt::lam(n,rec(motive,z,step,dt::var(0))),fn));replay(a);
        check(pg::entry(a.program).body.op==pg::Op::NatRec,"NatRec did not lower");
        check(pg::entry(a.program).body.kids[2].names.size()==2,"NatRec step telescope wrong");
        for(unsigned i=0;i<16;++i){
            pg::Budget source;
            auto expected=source_nat(dt::normalize(rec(motive,z,step,numeral(i)),source));
            check(pg::evaluate(a.program,{val(i)}).number==pg::Integer(static_cast<int>(expected)),"NatRec execution differs from source normalization");
        }
        // The induction hypothesis itself can be a closure. The recursor
        // produces a function which the entry then applies to its next input.
        const auto higher_rec=dt::lam(n,rec(dt::lam(n,fn),dt::lam(n,dt::var(0)),
            dt::lam(n,dt::lam(fn,dt::lam(n,dt::succ(dt::app(dt::var(1),dt::var(0)))))),
            dt::var(0)));
        a=pg::extract_constructive(checked(higher_rec,dt::pi(n,fn)));replay(a);
        for(unsigned i=0;i<8;++i){
            pg::Budget source;
            auto applied=dt::app(dt::app(higher_rec,numeral(i)),numeral(7));
            auto expected=source_nat(dt::normalize(applied,source));
            check(pg::evaluate(a.program,{val(i),val(7)}).number==pg::Integer(expected),
                  "function-valued recursion differs from source normalization");
        }
        // A motive whose Nat index selects between Nat and Pair cannot
        // supply a uniform runtime representation to an open recursor.
        const auto typ=dt::universe(0), pairnat=dt::sigma(n,n);
        const auto tm=dt::lam(n,typ), ts=dt::lam(n,dt::lam(typ,pairnat));
        const auto changing=dt::lam(n,rec(tm,n,ts,dt::var(0)));
        const auto changing_step=dt::lam(n,dt::lam(dt::app(changing,dt::var(0)),pair(pairnat,z,z)));
        const auto nonuniform=checked(rec(changing,z,changing_step,z),n);
        rejects([&]{(void)pg::extract_constructive(nonuniform);},"nonuniform motive accepted");

        // A neutral computational J is rejected, whereas a checked Refl
        // reduction is accepted. No pretending that transport is identity.
        const auto jmotive=dt::lam(n,dt::lam(dt::id(n,z,dt::var(0)),n));
        auto j=[&](S p){return S::make(K::J,{n,z,jmotive,one,z,p});};
        a=pg::extract_constructive(checked(j(dt::refl(n,z)),n));replay(a);
        check(pg::entry(a.program).body.op==pg::Op::Prim,"checked J reduction lost");
        auto neutral=checked(dt::lam(eq,j(dt::var(0))),dt::pi(eq,n));
        rejects([&]{(void)pg::extract_constructive(neutral);},"neutral computational J accepted");
        auto applied_j=pg::apply_constructive(neutral,{dt::refl(n,z)});
        replay(applied_j);
        auto applied_term=dt::check_serialized(applied_j.certificate);
        check(applied_term&&applied_term.checked->term()==dt::app(dt::lam(eq,j(dt::var(0))),dt::refl(n,z)),
              "application certificate replaced the exact source argument");
        check(!pg::replay_constructive(neutral,applied_j),"application replay claimed to be the original program");
        check(pg::entry(applied_j.program).params.empty()&&pg::evaluate(applied_j.program).number==pg::Integer(1),
              "source application did not specialize transport");
        rejects([&]{(void)pg::apply_constructive(neutral,{z});},"wrong erased proof argument accepted");
        rejects([&]{(void)pg::apply_constructive(neutral,{dt::var(0)});},"open source argument accepted");
        rejects([&]{(void)pg::apply_constructive(neutral,{dt::refl(n,z),z});},"too many source arguments accepted");
        rejects([&]{(void)pg::apply_constructive(neutral+"x",{dt::refl(n,z)});},"invalid original certificate accepted");

        // A genuine Refl can be hidden behind a local binder. Its reduction
        // must preserve de Bruijn references to surrounding runtime data.
        const auto local_j=S::make(K::J,{n,z,jmotive,dt::var(1),z,dt::var(0)});
        const auto with_proof=dt::lam(n,dt::app(dt::lam(eq,local_j),dt::refl(n,z)));
        a=pg::extract_constructive(checked(with_proof,fn));replay(a);
        for(unsigned i=0;i<8;++i){
            pg::Budget source;
            auto expected=source_nat(dt::normalize(dt::app(with_proof,numeral(i)),source));
            check(pg::evaluate(a.program,{val(i)}).number==pg::Integer(expected),
                  "specialized transport captured a runtime variable");
        }
        const auto let_proof=dt::lam(n,S::make(K::Let,{eq,dt::refl(n,z),local_j}));
        a=pg::extract_constructive(checked(let_proof,fn));replay(a);
        check(pg::evaluate(a.program,{val(17)}).number==pg::Integer(17),"zeta-specialized transport lost its input");

        // Dependent polymorphism has no uniform specialized runtime
        // representation in this profile. Prove that the source is checked
        // before requiring extraction to fail explicitly.
        const auto poly_id=dt::lam(typ,dt::lam(dt::var(0),dt::var(0)));
        auto poly=checked(poly_id,dt::pi(typ,dt::pi(dt::var(0),dt::var(1))));
        rejects([&]{(void)pg::extract_constructive(poly);},"unsupported dependent type accepted");
        auto partial=pg::apply_constructive(poly,{n});
        check(pg::entry(partial.program).params.size()==1&&pg::evaluate(partial.program,{val(2)}).number==pg::Integer(2),
              "partial source application lost the remaining runtime parameter");
        check(pg::evaluate(pg::apply_constructive(poly,{n,one}).program).number==pg::Integer(1),
              "source type argument was not substituted into the next domain");
        auto specialized=dt::lam(n,dt::app(dt::app(poly_id,n),dt::var(0)));
        a=pg::extract_constructive(checked(specialized,fn));replay(a);
        check(pg::evaluate(a.program,{val(3)}).number==pg::Integer(3),"local polymorphism did not specialize");
        const auto packed_type=dt::sigma(typ,dt::var(0));
        const auto unpack=dt::lam(n,project(K::Second,pair(packed_type,n,dt::var(0))));
        a=pg::extract_constructive(checked(unpack,fn));replay(a);
        check(pg::evaluate(a.program,{val(4)}).number==pg::Integer(4),"local dependent projection did not specialize");

        const auto sig=ind::Signature::admit({{"List",0}},
            {{"nil",0,{},{}},{"cons",0,{ind::Field::data(n),ind::Field::recursive(0)}, {}}});
        const auto list=ind::family(0);
        const auto lm=dt::lam(list,n);
        const auto consmethod=dt::lam(n,dt::lam(list,dt::lam(n,dt::succ(dt::var(0)))));
        auto length=dt::lam(list,ind::eliminate(0,{lm},{z,consmethod},dt::var(0)));
        const auto lengthproof=checked(sig,length,dt::pi(list,n));
        a=pg::extract_constructive_for(sig,lengthproof);replay(a);
        check(pg::replay_constructive(sig,a),"pinned FHI signature replay failed");
        auto pinnedwire=pg::serialize_constructive(a);
        check(pg::deserialize_constructive_for(sig,pinnedwire).program==a.program,"pinned FHI wire replay failed");
        const auto other=ind::Signature::admit({{"List",0}},{{"nil",0,{},{} }});
        check(!pg::replay_constructive(other,a),"different signature accepted");
        rejects([&]{(void)pg::extract_constructive_for(other,lengthproof);},"wrong signature extraction accepted");
        rejects([&]{(void)pg::deserialize_constructive_for(other,pinnedwire);},"wrong signature wire accepted");
        check(a.program.data.size()==1&&a.program.data[0].constructors.size()==2,"ADT signature lost");
        check(pg::entry(a.program).body.op==pg::Op::Fold,"recursive elimination did not lower");
        check(pg::entry(a.program).body.kids[2].names.size()==3,"fold branch telescope wrong");
        S listterm=ind::construct(0);auto listvalue=pg::data_value(pg::data_type("List"),"nil");
        for(unsigned i=0;i<9;++i){
            pg::Budget source;auto expected=source_nat(ind::normalize(sig,dt::app(length,listterm),source));
            check(pg::evaluate(a.program,{listvalue}).number==pg::Integer(static_cast<int>(expected)),"Fold execution differs from source normalization");
            listterm=ind::construct(1,{numeral(i),listterm});
            listvalue=pg::data_value(pg::data_type("List"),"cons",{val(i),listvalue});
        }
        const auto two=ind::construct(1,{z,ind::construct(1,{one,ind::construct(0)})});
        a=pg::extract_constructive(checked(sig,two,list));replay(a);
        check(pg::entry(a.program).body.op==pg::Op::Construct,"ADT constructor did not lower");
        check(pg::evaluate(a.program).constructor=="cons","constructor execution mismatch");
        // Source data with equality fields: retain fields other than evidence.
        const auto psig=ind::Signature::admit({{"Tagged",0}},{{"tag",0,{ind::Field::data(eq),ind::Field::data(n)}, {}}});
        a=pg::extract_constructive(checked(psig,ind::construct(0,{dt::refl(n,z),one}),ind::family(0)));replay(a);
        check(a.program.data[0].constructors[0].fields.size()==1,"proof field retained");
        check(pg::entry(a.program).body.kids.size()==1,"constructor erasure inconsistent");

        // Indexed first-order families retain data and a uniform motive.
        const auto vsig=ind::Signature::admit({{"Vec",1}},
            {{"vnil",0,{}, {z}},
             {"vcons",0,{ind::Field::data(n),ind::Field::data(n),ind::Field::recursive(0,{dt::var(1)})},{dt::succ(dt::var(2))}}});
        const auto vm=dt::lam(n,dt::lam(ind::family(0,{dt::var(0)}),n));
        const auto vstep=dt::lam(n,dt::lam(n,dt::lam(ind::family(0,{dt::var(1)}),dt::lam(n,dt::succ(dt::var(0))))));
        const auto vty=dt::pi(n,dt::pi(ind::family(0,{dt::var(0)}),n));
        const auto vlen=dt::lam(n,dt::lam(ind::family(0,{dt::var(0)}),ind::eliminate(0,{vm},{z,vstep},dt::var(0))));
        const auto vlen_proof=checked(vsig,vlen,vty);
        a=pg::extract_constructive(vlen_proof);replay(a);
        check(pg::entry(a.program).params.size()==2,"indexed function parameters");
        check(pg::entry(a.program).body.op==pg::Op::Fold&&pg::entry(a.program).body.kids[2].names.size()==4,
              "indexed fold telescope lost");
        auto vec=pg::data_value(pg::data_type("Vec"),"vnil");
        S vecterm=ind::construct(0);
        for(unsigned i=0;i<6;++i){
            pg::Budget source;
            auto expected=source_nat(ind::normalize(vsig,dt::app(dt::app(vlen,numeral(i)),vecterm),source));
            check(pg::evaluate(a.program,{val(i),vec}).number==pg::Integer(static_cast<int>(expected)),"indexed fold differs from source normalization");
            vecterm=ind::construct(1,{numeral(i),one,vecterm});
            vec=pg::data_value(pg::data_type("Vec"),"vcons",{val(i),val(1),vec});
        }
        // The extracted program has a simple runtime domain. Matching Nat
        // and Vec representations are insufficient to establish Vec(n).
        const auto wrong_index=dt::app(dt::app(vlen,one),ind::construct(0));
        check(!ind::Checker(vsig).check(wrong_index,n),"source accepted Vec(0) as Vec(1)");
        check(pg::evaluate(a.program,{val(1),pg::data_value(pg::data_type("Vec"),"vnil")}).number==pg::Integer(0),
              "plain HPIR input was unexpectedly treated as a checked source argument");
        const auto vec_one=ind::construct(1,{z,one,ind::construct(0)});
        auto vec_application=pg::apply_constructive_for(vsig,vlen_proof,{one,vec_one});
        replay(vec_application);
        check(pg::replay_constructive(vsig,vec_application)&&pg::entry(vec_application.program).params.empty(),
              "pinned Vec application did not replay as a closed program");
        const auto vec_evidence=ind::check_serialized_for(vsig,vec_application.certificate);
        check(vec_evidence&&vec_evidence.checked->term()==dt::app(dt::app(vlen,one),vec_one),
              "Vec application evidence did not retain the exact arguments");
        check(pg::evaluate(vec_application.program).number==pg::Integer(1),"matching indexed application computed the wrong result");
        check(pg::apply_constructive(vlen_proof,{one,vec_one}).certificate==vec_application.certificate,
              "self-contained FHI1 application did not produce the same evidence");
        rejects([&]{(void)pg::apply_constructive_for(vsig,vlen_proof,{one,ind::construct(0)});},
                "Vec(0) source argument passed a Vec(1) domain");
        rejects([&]{(void)pg::apply_constructive_for(vsig,vlen_proof,{z,vec_one});},
                "Vec(1) source argument passed a Vec(0) domain");
        rejects([&]{(void)pg::apply_constructive_for(sig,vlen_proof,{one,vec_one});},
                "Vec application checked in a different signature");
        auto limits=pg::Limits{};
        limits.bytes=vlen_proof.size();
        bool application_limited=false;
        try{(void)pg::apply_constructive_for(vsig,vlen_proof,{one,vec_one},limits);}
        catch(const pg::Error& e){application_limited=e.status()==pg::Status::ResourceLimit;}
        check(application_limited,"source application did not account for aggregate input bytes");
        pg::Budget source_replay_cost;
        check(bool(ind::check_serialized_for_with_budget(vsig,vlen_proof,source_replay_cost)),"cannot measure original replay");
        limits=pg::Limits{};limits.steps=source_replay_cost.used();
        application_limited=false;
        try{(void)pg::apply_constructive_for(vsig,vlen_proof,{one,vec_one},limits);}
        catch(const pg::Error& e){application_limited=e.status()==pg::Status::ResourceLimit;}
        check(application_limited,"source application reset fuel after original proof replay");

        // The motive genuinely depends on the index, but only its proof
        // component varies. The method telescope must instantiate that
        // dependency under each field and the induction hypothesis.
        const auto certified_index=[&](S index){
            // The caller supplies the index in the context of the Sigma body.
            return dt::sigma(n,dt::id(n,dt::var(0),index));
        };
        const auto indexed_result=certified_index(dt::var(2));
        const auto dependent_motive=dt::lam(n,dt::lam(ind::family(0,{dt::var(0)}),indexed_result));
        const auto next_index=dt::succ(dt::var(3));
        const auto dependent_step=dt::lam(n,dt::lam(n,dt::lam(ind::family(0,{dt::var(1)}),
            dt::lam(certified_index(dt::var(3)),
                    pair(certified_index(dt::succ(dt::var(4))),next_index,dt::refl(n,next_index))))));
        const auto empty_index=pair(certified_index(z),z,dt::refl(n,z));
        const auto get_index=dt::lam(n,dt::lam(ind::family(0,{dt::var(0)}),
            ind::eliminate(0,{dependent_motive},{empty_index,dependent_step},dt::var(0))));
        const auto get_index_type=dt::pi(n,dt::pi(ind::family(0,{dt::var(0)}),indexed_result));
        a=pg::extract_constructive_for(vsig,checked(vsig,get_index,get_index_type));replay(a);
        vecterm=ind::construct(0);
        vec=pg::data_value(pg::data_type("Vec"),"vnil");
        for(unsigned i=0;i<6;++i){
            pg::Budget source;
            auto source_pair=dt::app(dt::app(get_index,numeral(i)),vecterm);
            auto expected=source_nat(ind::normalize(vsig,project(K::First,source_pair),source));
            check(pg::evaluate(a.program,{val(i),vec}).number==pg::Integer(expected),
                  "dependent indexed eliminator changed its runtime witness");
            vecterm=ind::construct(1,{numeral(i),one,vecterm});
            vec=pg::data_value(pg::data_type("Vec"),"vcons",{val(i),val(1),vec});
        }
        const auto beta_zero=dt::app(dt::lam(n,dt::var(0)),z);
        const auto zero_eq=dt::id(n,z,beta_zero);
        const auto vec_motive=dt::lam(n,dt::lam(dt::id(n,z,dt::var(0)),ind::family(0,{dt::var(1)})));
        const auto vec_j=S::make(K::J,{n,z,vec_motive,ind::construct(0),beta_zero,dt::var(0)});
        const auto transport_vec=dt::app(dt::lam(zero_eq,vec_j),dt::refl(n,z));
        a=pg::extract_constructive_for(vsig,checked(vsig,transport_vec,ind::family(0,{beta_zero})));replay(a);
        check(pg::evaluate(a.program).constructor=="vnil","indexed FHI1 transport did not reduce by Refl");

        // A checked mutual recursor can specialize when its constructor
        // data is local, even though its open runtime representation cannot
        // be encoded by HPIR1's single-family Fold.
        const auto msig=ind::Signature::admit({{"Even",0},{"Odd",0}},
            {{"evenZero",0,{},{}},{"evenStep",0,{ind::Field::recursive(1)},{}},
             {"oddStep",1,{ind::Field::recursive(0)},{}}});
        const auto even=ind::family(0),odd=ind::family(1);
        const auto mutual=[&](S x){
            return ind::eliminate(0,{dt::lam(even,n),dt::lam(odd,pairnat)},
                {dt::var(0),
                 dt::lam(odd,dt::lam(pairnat,dt::succ(project(K::Second,dt::var(0))))),
                 dt::lam(even,dt::lam(n,pair(pairnat,z,dt::succ(dt::var(0)))))},x);
        };
        const auto mutual_term=dt::lam(n,mutual(ind::construct(1,{ind::construct(2,{ind::construct(0)})})));
        a=pg::extract_constructive_for(msig,checked(msig,mutual_term,fn));replay(a);
        for(unsigned i=0;i<8;++i){
            pg::Budget source;
            auto expected=source_nat(ind::normalize(msig,dt::app(mutual_term,numeral(i)),source));
            check(pg::evaluate(a.program,{val(i)}).number==pg::Integer(expected),"mutual specialization differs from source");
        }
        const auto open_mutual=dt::lam(n,dt::lam(even,ind::eliminate(0,
            {dt::lam(even,n),dt::lam(odd,n)},
            {dt::var(1),dt::lam(odd,dt::lam(n,dt::var(0))),dt::lam(even,dt::lam(n,dt::var(0)))},dt::var(0))));
        const auto open_mutual_proof=checked(msig,open_mutual,dt::pi(n,dt::pi(even,n)));
        a=pg::extract_constructive_for(msig,open_mutual_proof);replay(a);
        auto ev=pg::data_value(pg::data_type("Even"),"evenStep",{pg::data_value(pg::data_type("Odd"),"oddStep",{pg::data_value(pg::data_type("Even"),"evenZero")})});
        check(pg::evaluate(a.program,{val(42),ev}).number==pg::Integer(42),"open mutual fold lost capture");

        const auto bsig=ind::Signature::admit({{"Box",0}},{{"box",0,{ind::Field::data(pairnat)}, {}}});
        const auto box=ind::family(0);
        const auto unbox=[&](S x){
            return ind::eliminate(0,{dt::lam(box,n)},{dt::lam(pairnat,project(K::Second,dt::var(0)))},x);
        };
        const auto local_box=dt::lam(n,unbox(ind::construct(0,{pair(pairnat,z,dt::var(0))})));
        a=pg::extract_constructive_for(bsig,checked(bsig,local_box,fn));replay(a);
        check(pg::evaluate(a.program,{val(23)}).number==pg::Integer(23),"composite local field did not specialize");
        const auto open_box_proof=checked(bsig,dt::lam(box,unbox(dt::var(0))),dt::pi(box,n));
        a=pg::extract_constructive_for(bsig,open_box_proof);replay(a);
        check(pg::evaluate(a.program,{pg::data_value(pg::data_type("Box"),"box",{pg::pair_value(val(3),val(9))})}).number==pg::Integer(9),"open composite field lost");
        rejects([&]{
            (void)ind::Signature::admit({{"Nested",0}},
                {{"nested",0,{ind::Field::data(dt::sigma(n,ind::family(0)))},{}}});
        },"FHI1 admitted a nested recursive field");

        // Tiny budgets and incorrect wire identities must not yield programs.
        pg::Limits tiny;tiny.steps=1;
        rejects([&]{(void)pg::extract_constructive(proof,tiny);},"exhausted extraction budget accepted");
        bool resource_limit=false;
        try{(void)pg::serialize_constructive(a,tiny);}
        catch(const pg::Error& e){resource_limit=e.status()==pg::Status::ResourceLimit;}
        check(resource_limit,"constructive serialization hid the source replay resource limit");
        rejects([&]{(void)pg::extract_constructive("FSP1;garbage");},"HOL accepted as constructive evidence");
        rejects([&]{(void)pg::extract_constructive(dt::serialize(z,eq));},"unchecked certificate accepted");
        std::cout<<"constructive extraction: "<<checks<<" checks\n";
    }catch(const std::exception& e){std::cerr<<"constructive extraction: "<<e.what()<<"\n";return 1;}
}
