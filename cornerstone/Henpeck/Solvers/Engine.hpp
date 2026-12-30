#pragma once
#include "Focused.hpp"
#include "DPLL.hpp"
#include "GroundResolution.hpp"
#include "Equality.hpp"
#include "SMT.hpp"
#include "SatProof.hpp"
#include <functional>
namespace henpeck::solvers {
namespace fp=Firestone::proof;
struct Attempt {std::string provider;fp::Status status;std::string detail;};
struct Result {
    fp::Status status=fp::Status::Unknown;
    std::optional<fp::Certificate> certificate;
    std::optional<fp::Theorem> theorem;
    fp::Values counterexample;
    std::vector<Attempt> attempts;
};
// Ordered extensible proof providers. A malformed or mismatched candidate
// never becomes a theorem. Exception handling distinguishes budget exhaustion.
class Engine {
    std::vector<std::pair<std::string,fp::Tactic>> providers_;
public:
    void add(std::string name,fp::Tactic provider){
        fp::check_name(name);fp::require(bool(provider),"empty proof provider");
        for(const auto& p:providers_)fp::require(p.first!=name,"duplicate proof provider");
        providers_.emplace_back(std::move(name),std::move(provider));
    }
    static Engine standard(std::vector<fp::Term> witnesses={}) {
        Engine e;e.add("focused",focused(std::move(witnesses)));e.add("dpll",dpll());e.add("ground-resolution",ground_resolution());e.add("equality",equality());
        e.add("linarith",fp::linarith());e.add("affine-smt",affine_smt());e.add("bitblast",sat::bv_decide());e.add("finite",fp::finite_tactic());
        e.add("auto",fp::auto_tactic());return e;
    }
    Result solve(const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p={},fp::Limits l={}) const {
        Result out;bool limited=false;
        try{fp::Budget b(l);t.validate(j,b);}catch(const fp::Error& e){out.status=e.status();out.attempts.push_back({"validation",e.status(),e.what()});return out;}
        // Divide the search budget across providers and countermodel fallback.
        // The kernel independently checks every candidate under the caller's limits.
        auto each=l;each.steps=l.steps/(providers_.size()+1);
        for(const auto& provider:providers_) {
            try {
                auto c=provider.second(t,j,p,each);
                if(!c){
                    out.attempts.push_back({provider.first,fp::Status::Unknown,"no proof"});
                    continue;
                }
                if(c->claim!=j){
                    out.attempts.push_back({provider.first,fp::Status::Error,"candidate judgment mismatch"});
                    continue;
                }
                auto checked=fp::Kernel().check(t,*c,p,l);
                if(checked){
                    out.status=checked.theorem->status();out.theorem=std::move(checked.theorem);out.certificate=std::move(c);
                    out.attempts.push_back({provider.first,out.status,"independently replayed"});return out;
                }
                limited|=checked.diagnostic.status==fp::Status::ResourceLimit;
                out.attempts.push_back({provider.first,checked.diagnostic.status,checked.diagnostic.message});
            }catch(const fp::Error& e){limited|=e.status()==fp::Status::ResourceLimit;out.attempts.push_back({provider.first,e.status(),e.what()});}
            catch(const std::exception& e){out.attempts.push_back({provider.first,fp::Status::Error,e.what()});}
        }
        if(p.allow_classical&&t.logic()==fp::Logic::ClassicalHOL)try {
            fp::Budget b(each);auto f=fp::finite_decide(t,j,b);
            if(f.status==fp::Status::Counterexample){out.status=f.status;out.counterexample=std::move(f.witness);out.attempts.push_back({"finite-model",out.status,"exact finite-model witness"});return out;}
            out.attempts.push_back({"finite-model",fp::Status::Unknown,"no definitive counterexample"});
        }catch(const fp::Error& e){limited|=e.status()==fp::Status::ResourceLimit;out.attempts.push_back({"finite-model",e.status(),e.what()});}
        out.status=limited?fp::Status::ResourceLimit:fp::Status::Unknown;return out;
    }
};
}
