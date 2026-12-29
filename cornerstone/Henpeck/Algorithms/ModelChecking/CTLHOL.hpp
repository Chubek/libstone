#pragma once
#include "CTLReplay.hpp"
#include "../CDCL/CDCL.hpp"

namespace henpeck::algorithms::model_checking {
// A finite CTL formula has a Boolean circuit semantics: unroll each monotone
// least/greatest operator exactly |states| times from bottom/top. All gates
// are fresh, topologically ordered, uniquely determined by the graph. The
// HOL judgment has the circuit equations as explicit assumptions, not axioms.
namespace ctl_hol_detail {
using Terms=std::vector<fp::Term>;
class Circuit {
    const Kripke& g_;
    fp::Budget& b_;
    fp::Context equations_;
    std::size_t next_=0,bytes_=0;
    fp::Term gate(const fp::Term& rhs){
        b_.tick();
        fp::bounded(next_<b_.limits().nodes,"CTL circuit gate limit");
        auto v=fp::Term::free("$ctl"+std::to_string(next_++),fp::Type::boolean());
        auto eq=fp::equal(v,rhs);
        fp::bounded(eq.key().size()<=b_.limits().bytes-bytes_,"CTL circuit byte limit");
        bytes_+=eq.key().size();equations_.insert(std::move(eq));return v;
    }
    fp::Term fold(const Terms& xs,std::size_t a,std::size_t z,bool all){
        b_.tick();
        if(a==z)return fp::Term::truth(all);
        if(z-a==1)return xs[a];
        const auto m=a+(z-a)/2;
        auto left=fold(xs,a,m,all);auto right=fold(xs,m,z,all);
        return gate(fp::binary(all?fp::Op::And:fp::Op::Or,left,right));
    }
    Terms pre(const Terms& src,bool all){
        Terms result;
        for(const auto& row:g_.successors){
            Terms rhs;
            for(auto d:row){b_.tick();rhs.push_back(src[d]);}
            result.push_back(fold(rhs,0,rhs.size(),all));
        }
        return result;
    }
    Terms compile(const CTL& q,std::size_t depth){
        b_.tick();b_.depth(depth);
        using K=CTL::Kind;
        const auto k=q.kind();
        fp::require(q.args().size()==ctl_detail::arity(k),"invalid CTL arity");
        const auto n=g_.successors.size();
        if(k==K::True)return Terms(n,fp::Term::truth(true));
        if(k==K::Atom){
            auto it=g_.labels.find(q.name());fp::require(it!=g_.labels.end(),"undefined CTL atom");
            Terms out;for(State s=0;s<n;++s){b_.tick();out.push_back(fp::Term::truth(it->second.count(s)!=0));}
            return out;
        }
        auto left=compile(q.args()[0],depth+1);
        Terms right;
        if(q.args().size()==2)right=compile(q.args()[1],depth+1);
        if(k==K::EX||k==K::AX)return pre(left,k==K::AX);
        if(k==K::And||k==K::Or||k==K::Not){
            for(State s=0;s<n;++s)
                left[s]=gate(k==K::Not?fp::negate(left[s]):
                    fp::binary(k==K::And?fp::Op::And:fp::Op::Or,left[s],right[s]));
            return left;
        }
        const bool greatest=k==K::AG||k==K::EG;
        const bool all=k==K::AG||k==K::AF||k==K::AU;
        Terms current(n,fp::Term::truth(greatest));
        for(std::size_t i=0;i<n;++i){
            auto previous=pre(current,all);
            for(State s=0;s<n;++s){
                b_.tick();
                if(greatest)current[s]=gate(fp::conjunction(left[s],previous[s]));
                else if(k==K::EF||k==K::AF)current[s]=gate(fp::disjunction(left[s],previous[s]));
                else current[s]=gate(fp::disjunction(right[s],gate(fp::conjunction(left[s],previous[s]))));
            }
        }
        return current;
    }
public:
    Circuit(const Kripke& g,fp::Budget& b):g_(g),b_(b){g.validate(b);}
    fp::Judgment judgment(const CTL& q,const States& satisfying){
        logics::temporal_detail::validate_states(g_,satisfying,b_);
        auto outputs=compile(q,1);
        Terms facts;
        for(State s=0;s<outputs.size();++s){
            b_.tick();
            facts.push_back(satisfying.count(s)?outputs[s]:fp::negate(outputs[s]));
        }
        auto root=fold(facts,0,facts.size(),true);
        return {std::move(equations_),std::move(root)};
    }
};
}
struct CTLHOLResult {
    fp::Status status=fp::Status::Unknown;
    CTLEvidence evidence;
    std::optional<fp::Certificate> proof;
    std::string detail;
};
inline fp::Judgment ctl_hol_judgment(const Kripke& g,const CTL& q,const States& satisfying,fp::Limits limits={}){
    fp::Budget b(limits);return ctl_hol_detail::Circuit(g,b).judgment(q,satisfying);
}
inline fp::Diagnostic check_ctl_hol(const Kripke& g,const CTL& q,const CTLHOLResult& result,fp::Limits limits={}){
    try{
        fp::Budget b(limits);
        fp::require(result.status==fp::Status::Checked&&result.proof.has_value(),"missing CTL HOL proof");
        const auto states=ctl_detail::replay(g,q,result.evidence,b);
        const auto claim=ctl_hol_detail::Circuit(g,b).judgment(q,states);
        fp::require(result.proof->claim==claim,"CTL HOL proof does not match reconstructed circuit");
        fp::Theory theory;
        return fp::Kernel().check(theory,*result.proof,{},safety_detail::remaining(b)).diagnostic;
    }catch(const fp::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,"allocation failure",{}};}
}
inline CTLHOLResult prove_ctl_hol(const Kripke& g,const CTL& q,fp::Limits limits={}){
    CTLHOLResult r;
    try{
        fp::Budget b(limits);
        auto rows=ctl_detail::Walk(g,b).proof(q);
        r.evidence={fp::Status::Checked,std::move(rows),"finite CTL derivation"};
        const auto states=ctl_detail::replay(g,q,r.evidence,b);
        const auto claim=ctl_hol_detail::Circuit(g,b).judgment(q,states);
        auto local=safety_detail::remaining(b);local.steps/=2;
        fp::Theory theory;
        auto proof=cdcl::prove(theory,claim,true,{},local);
        if(!proof){r.detail="no replayable Boolean circuit proof";return r;}
        b.tick(local.steps);
        auto checked=fp::Kernel().check(theory,*proof,{},safety_detail::remaining(b));
        r.status=checked.diagnostic.status;r.detail=checked.diagnostic.message;
        if(checked)r.proof=std::move(proof);
    }catch(const fp::Error& e){r.status=e.status();r.detail=e.what();}
    catch(const std::bad_alloc&){r.status=fp::Status::ResourceLimit;r.detail="allocation failure";}
    return r;
}
}
