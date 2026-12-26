#include "Test.hpp"
#include <random>
int main(){
    Theory t;auto p=bvar("p"),q=bvar("q"),r=bvar("r"),x=ivar("x"),y=ivar("y");
    // Apply the byte limit to the complete theory, including its magic header,
    // before attempting to parse even an otherwise malformed snapshot.
    Limits tiny;tiny.bytes=1;
    try { (void)deserialize_theory("Firestone.HOL.classical.1;",tiny);CHECK(false); }
    catch(const Error& e){CHECK(e.status()==Status::ResourceLimit);}
    auto snapshot=serialize_theory(t);
    Limits exact;exact.bytes=snapshot.size();
    CHECK(deserialize_theory(snapshot,exact).identity()==snapshot);
    exact.bytes=snapshot.size()-1;
    try { (void)deserialize_theory(snapshot,exact);CHECK(false); }
    catch(const Error& e){CHECK(e.status()==Status::ResourceLimit);}
    // A forged table size must be rejected before reserving its declared size.
    try { (void)deserialize("FSP1;1;0:1000;0;");CHECK(false); }
    catch(const Error& e){CHECK(std::string(e.what())=="truncated proof table");}
    auto truth=make_cert(t,{{Rule::Truth}},{{},Term::truth(true)});
    auto truth_bytes=serialize(truth);Limits encoded;encoded.bytes=truth_bytes.size();
    CHECK(serialize(truth,encoded)==truth_bytes);
    encoded.bytes=truth_bytes.size()-1;
    try { (void)serialize(truth,encoded);CHECK(false); }
    catch(const Error& e){CHECK(e.status()==Status::ResourceLimit);}
    auto prop=implies(conjunction(p,implies(p,q)),q);Judgment j{{},prop};Budget b;
    auto clauses=generate_rup(j,b);CHECK(clauses&&clauses->back().empty());
    verified(t,{{Rule::RUP,{},certificate_terms(j),{},*clauses}},j);
    rejects(t,{{Rule::RUP,{}, {p}, {},CNF{{}}}},{{},p});
    rejects(t,{{Rule::RUP,{}, {prop}, {},CNF{{999999}, {}}}},j);
    rejects(t,{{Rule::RUP,{}, {prop}, {},CNF{{1}}}},j);
    std::mt19937 rng(7);std::vector<Term> atoms{p,q,r,Term::truth(true),Term::truth(false)};
    for(int count=0;count<200;++count){
        auto gen=[&](auto&& self,int depth)->Term{
            if(depth==0)return atoms[rng()%atoms.size()];
            auto a=self(self,depth-1),c=self(self,depth-1);
            switch(rng()%5){case 0:return implies(a,c);case 1:return conjunction(a,c);case 2:return disjunction(a,c);case 3:return negate(a);default:return equal(a,c);}
        };
        auto formula=gen(gen,3);Judgment goal{{},formula};Budget d;
        bool valid=finite_decide(t,goal,d).status==Status::Checked;Budget sat;
        auto proof=generate_rup(goal,sat);CHECK(bool(proof)==valid);
        if(proof)CHECK(Kernel().check(t,make_cert(t,{{Rule::RUP,{},certificate_terms(goal),{},*proof}},goal)));
    }
    auto le=[](Term a,Term c){return binary(Op::Le,a,c);};
    auto lt=[](Term a,Term c){return binary(Op::Lt,a,c);};
    auto sumterm=[](Term a,Term c){return binary(Op::Add,a,c);};
    auto a=le(x,y),c=le(y,integer(5)),claim=le(x,integer(5));Judgment lin{{a,c},claim};
    auto weights=std::vector<Integer>{Integer(1),Integer(1),Integer(1)};
    verified(t,{{Rule::Linear,{},certificate_terms(lin),{},{},weights}},lin);
    auto generated=run_tactic(linarith(),t,lin);CHECK(generated);
    weights[0]=Integer(-1);rejects(t,{{Rule::Linear,{},certificate_terms(lin),{},{},weights}},lin);
    auto impossible=equal(binary(Op::Mul,integer(2),x),integer(1));Judgment div{{impossible},Term::truth(false)};
    verified(t,{{Rule::Divisibility,{},certificate_terms(div),{},{},{Integer(1)}}},div);
    auto possible=equal(binary(Op::Mul,integer(2),x),integer(2));Judgment good{{possible},Term::truth(false)};
    rejects(t,{{Rule::Divisibility,{},certificate_terms(good),{},{},{Integer(1)}}},good);
    auto impossible2=lt(sumterm(x,integer(1)),x);Judgment strict{{impossible2},Term::truth(false)};
    CHECK(run_tactic(linarith(),t,strict));
    auto huge=Term::number(Integer("1000000000000000000000000000000000000"));
    CHECK(run_tactic(linarith(),t,{{le(x,huge)},le(x,sumterm(huge,integer(1)))}));
    for(std::size_t w=1;w<=6;++w){
        auto type=Type::bits(w);auto a0=Term::free("a",type),b0=Term::free("b",type);
        auto add=binary(Op::Add,a0,b0);Judgment comm{{},equal(add,binary(Op::Add,b0,a0))};
        CHECK(run_tactic(finite_tactic(),t,comm));
        auto zero=bits(0,w);auto mask=(1u<<w)-1;
        CHECK(run_tactic(finite_tactic(),t,{{},equal(binary(Op::BvXor,a0,a0),zero)}));
        std::vector<Op> ops{Op::Add,Op::Sub,Op::Mul,Op::BvAnd,Op::BvOr,Op::BvXor,Op::BvShl,Op::BvLShr,Op::BvUlt,Op::BvUle};
        for(unsigned i=0;i<=mask;++i)for(unsigned k=0;k<=mask;++k){
            Values env{{a0,Integer(i)},{b0,Integer(k)}};
            std::vector<unsigned> results{(i+k)&mask,(i-k)&mask,(i*k)&mask,i&k,i|k,i^k,k>=w?0u:(i<<k)&mask,k>=w?0u:i>>k,unsigned(i<k),unsigned(i<=k)};
            for(std::size_t index=0;index<ops.size();++index){
                Budget budget;CHECK(evaluate(binary(ops[index],a0,b0),env,budget)==Integer(results[index]));
            }
        }
        Budget bad;auto fail=finite_decide(t,{{},equal(a0,zero)},bad);CHECK(fail.status==Status::Counterexample&&!fail.witness.empty());
    }
    // Cross-check the symbolic circuit encoder independently against concrete
    // evaluation for every 1..4-bit assignment and each supported operation.
    for(std::size_t w=1;w<=4;++w){
        auto a=Term::free("a",Type::bits(w)),c=Term::free("b",Type::bits(w));
        auto count=1u<<w;
        std::vector<Op> ops{Op::Add,Op::Sub,Op::Mul,Op::BvAnd,Op::BvOr,Op::BvXor,Op::BvShl,Op::BvLShr,Op::BvUlt,Op::BvUle};
        for(unsigned i=0;i<count;++i)for(unsigned k=0;k<count;++k){
            Values env{{a,Integer(i)},{c,Integer(k)}};Context gamma{equal(a,bits(i,w)),equal(c,bits(k,w))};
            for(auto op:ops){
                auto term=binary(op,a,c);Budget oracle;auto result=evaluate(term,env,oracle);
                auto value=term.type().kind()==Sort::Bool?Term::truth(!result.is_zero()):Term::number(result,term.type());
                auto wrong=term.type().kind()==Sort::Bool?Term::truth(result.is_zero()):Term::number((result+Integer(1))%Integer(count),term.type());
                Budget valid,invalid;CHECK(verify_bitblast({gamma,equal(term,value)},CNF{{}},valid));
                CHECK(!verify_bitblast({gamma,equal(term,wrong)},CNF{{}},invalid));
            }
        }
    }
    auto wide32=Term::free("wide32",Type::bits(32));
    auto zero32=bits(0,32);
    CHECK(run_tactic(bv_decide(),t,{{},equal(binary(Op::Add,wide32,zero32),wide32)}));
    CHECK(run_tactic(bv_decide(),t,{{},equal(binary(Op::BvXor,wide32,wide32),zero32)}));
    CHECK(run_tactic(bv_decide(),t,{{},equal(binary(Op::BvShl,wide32,bits(32,32)),zero32)}));
    // Pure-pivot addition is RAT but not RUP; follow with checked resolution.
    CNF base_rat{{1,2},{1,-2},{-1,2},{-1,-2}},rat{{3},{1},{}};
    Budget rat_budget,rup_budget;CHECK(verify_rat_encoding(base_rat,3,rat,rat_budget));
    CHECK(!verify_rup_encoding(base_rat,3,rat,rup_budget));
    verified(t,{{Rule::RAT,{},certificate_terms(j),{},*clauses}},j);
    rejects(t,{{Rule::BitBlastRUP,{}, {p}, {},CNF{{}}}},{{},p});
    auto wide=Term::free("wide",Type::bits(64));auto goal=Judgment{{},equal(wide,wide)};
    auto exhausted=Kernel().check(t,make_cert(t,{{Rule::Finite,{},certificate_terms(goal)}},goal));
    CHECK(!exhausted&&exhausted.diagnostic.status==Status::ResourceLimit);
    std::cout<<"SAT resolution differential, exact affine/divisibility, exhaustive bitvectors passed\n";
}
