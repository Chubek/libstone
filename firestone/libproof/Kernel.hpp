#pragma once
#include "Certificate.hpp"
#include "DefinitionalEquality.hpp"
#include "Diagnostics.hpp"
#include "Substitution.hpp"
#include "BitBlast.hpp"

namespace Firestone::proof {
struct Policy {
    // Default is axiom-free. Named permissions are exact, never a wildcard.
    std::set<std::string> allowed_axioms;
    bool allow_classical=true;
};
class Kernel {
    struct Fact { Judgment j; std::set<std::string> axioms; };
    static Judgment infer(const Theory& theory,const ProofNode& n,const std::vector<Fact>& facts,
                          const Policy& policy,Budget& budget){
        const auto shape=[&](std::size_t p,std::size_t t){
            require(n.premises.size()==p&&n.terms.size()==t,"wrong inference arity");
        };
        const auto& terms=n.terms;
        const auto j=[&](std::size_t i)->const Judgment& {return facts.at(n.premises.at(i)).j;};
        const auto c=[&](std::size_t i)->const Term& {return j(i).conclusion;};
        const auto head=[&](const Term& t,Op op){require(t.op()==op,"wrong connective in inference");};
        const auto prop=[&](const Term& t){theory.proposition(t,budget);};
        const auto variable=[&](const Term& t){head(t,Op::Free);};
        const auto classical=[&](){require(policy.allow_classical && theory.logic()==Logic::ClassicalHOL,"classical rule disabled");};
        require(n.rule==Rule::Definition||n.rule==Rule::Axiom||n.name.empty(),"unexpected inference name");
        require(n.rule==Rule::RUP||n.rule==Rule::RAT||n.rule==Rule::BitBlastRUP||n.clauses.empty(),"unexpected SAT payload");
        require(n.rule==Rule::Linear||n.rule==Rule::Divisibility||n.weights.empty(),"unexpected arithmetic payload");
        for(const auto& t:terms){
            require(!t.contains_local(),"elaborator local in proof");
            theory.validate(t,budget);
        }
        switch(n.rule){
        case Rule::Assume: shape(0,1);prop(terms[0]);return {{terms[0]},terms[0]};
        case Rule::Weaken: {
            require(n.premises.size()==1,"weakening premise count");
            auto gamma=j(0).assumptions;for(const auto& t:terms){prop(t);gamma.insert(t);}
            return {std::move(gamma),c(0)};
        }
        case Rule::Truth: shape(0,0);return {{},Term::truth(true)};
        case Rule::FalseElim: shape(1,1);head(c(0),Op::False);prop(terms[0]);return {j(0).assumptions,terms[0]};
        case Rule::ImpIntro: case Rule::NotIntro: {
            shape(1,1);prop(terms[0]);auto gamma=j(0).assumptions;gamma.erase(terms[0]);
            if(n.rule==Rule::NotIntro){head(c(0),Op::False);return {std::move(gamma),negate(terms[0])};}
            return {std::move(gamma),implies(terms[0],c(0))};
        }
        case Rule::ImpElim:
            shape(2,0);head(c(0),Op::Imp);require(c(0).args()[0]==c(1),"implication antecedent mismatch");
            return {merge(j(0).assumptions,j(1).assumptions),c(0).args()[1]};
        case Rule::AndIntro:
            shape(2,0);return {merge(j(0).assumptions,j(1).assumptions),conjunction(c(0),c(1))};
        case Rule::AndLeft: case Rule::AndRight:
            shape(1,0);head(c(0),Op::And);return {j(0).assumptions,c(0).args()[n.rule==Rule::AndLeft?0:1]};
        case Rule::OrLeft: case Rule::OrRight:
            shape(1,1);prop(terms[0]);return {j(0).assumptions,n.rule==Rule::OrLeft?disjunction(c(0),terms[0]):disjunction(terms[0],c(0))};
        case Rule::OrElim: {
            shape(3,0);head(c(0),Op::Or);require(c(1)==c(2),"disjunction branches disagree");
            auto l=j(1).assumptions,r=j(2).assumptions;
            l.erase(c(0).args()[0]);r.erase(c(0).args()[1]);
            return {merge(j(0).assumptions,merge(std::move(l),r)),c(1)};
        }
        case Rule::NotElim:
            shape(2,0);head(c(0),Op::Not);require(c(0).args()[0]==c(1),"negation mismatch");
            return {merge(j(0).assumptions,j(1).assumptions),Term::truth(false)};
        case Rule::ExcludedMiddle: shape(0,1);classical();prop(terms[0]);return {{},disjunction(terms[0],negate(terms[0]))};
        case Rule::Refl: shape(0,1);return {{},equal(terms[0],terms[0])};
        case Rule::Sym:
            shape(1,0);head(c(0),Op::Equal);return {j(0).assumptions,equal(c(0).args()[1],c(0).args()[0])};
        case Rule::Trans:
            shape(2,0);head(c(0),Op::Equal);head(c(1),Op::Equal);require(c(0).args()[1]==c(1).args()[0],"transitivity endpoint mismatch");
            return {merge(j(0).assumptions,j(1).assumptions),equal(c(0).args()[0],c(1).args()[1])};
        case Rule::AppCong:
            shape(2,0);head(c(0),Op::Equal);head(c(1),Op::Equal);
            return {merge(j(0).assumptions,j(1).assumptions),equal(binary(Op::Apply,c(0).args()[0],c(1).args()[0]),binary(Op::Apply,c(0).args()[1],c(1).args()[1]))};
        case Rule::AbsCong: {
            shape(1,1);head(c(0),Op::Equal);variable(terms[0]);
            require(fresh(j(0).assumptions,terms[0],budget),"abstraction eigenvariable in assumptions");
            auto l=abstract(Op::Lambda,terms[0],c(0).args()[0],budget),r=abstract(Op::Lambda,terms[0],c(0).args()[1],budget);
            return {j(0).assumptions,equal(std::move(l),std::move(r))};
        }
        case Rule::EqMp:
            shape(2,0);head(c(0),Op::Equal);require(c(0).args()[0]==c(1),"equality modus ponens mismatch");prop(c(0).args()[1]);
            return {merge(j(0).assumptions,j(1).assumptions),c(0).args()[1]};
        case Rule::EqSubst: {
            shape(2,1);head(c(0),Op::Equal);head(terms[0],Op::Lambda);
            auto left=instantiate(terms[0],c(0).args()[0],budget),right=instantiate(terms[0],c(0).args()[1],budget);
            require(left==c(1),"substitution predicate mismatch");prop(right);
            return {merge(j(0).assumptions,j(1).assumptions),std::move(right)};
        }
        case Rule::Congruence:{
            require(terms.size()==2,"congruence endpoint count");
            const auto& a=terms[0];const auto& b=terms[1];
            require(a.op()==b.op()&&!a.args().empty()&&!is_binder(a.op())&&a.args().size()==b.args().size()&&a.type()==b.type(),"congruence shape mismatch");
            require(n.premises.size()==a.args().size(),"congruence premise count");
            Context gamma;
            for(std::size_t i=0;i<n.premises.size();++i){
                head(c(i),Op::Equal);require(c(i).args()[0]==a.args()[i]&&c(i).args()[1]==b.args()[i],"congruence endpoints mismatch");
                gamma=merge(std::move(gamma),j(i).assumptions);
            }
            return {std::move(gamma),equal(a,b)};
        }
        case Rule::Beta:
            shape(0,1);head(terms[0],Op::Apply);head(terms[0].args()[0],Op::Lambda);
            return {{},equal(terms[0],instantiate(terms[0].args()[0],terms[0].args()[1],budget))};
        case Rule::Eta:{
            shape(0,2);variable(terms[0]);require(!occurs_free(terms[1],terms[0],budget),"eta variable occurs in function");
            auto body=binary(Op::Apply,terms[1],terms[0]);
            return {{},equal(abstract(Op::Lambda,terms[0],body,budget),terms[1])};
        }
        case Rule::Convert:
            shape(0,2);require(definitionally_equal(theory,terms[0],terms[1],budget),"not definitionally equal");
            return {{},equal(terms[0],terms[1])};
        case Rule::ForallIntro:
            shape(1,1);variable(terms[0]);require(fresh(j(0).assumptions,terms[0],budget),"universal eigenvariable in assumptions");
            return {j(0).assumptions,abstract(Op::Forall,terms[0],c(0),budget)};
        case Rule::ForallElim:
            shape(1,1);head(c(0),Op::Forall);return {j(0).assumptions,instantiate(c(0),terms[0],budget)};
        case Rule::ExistsIntro:
            shape(1,2);head(terms[0],Op::Exists);require(instantiate(terms[0],terms[1],budget)==c(0),"existential witness mismatch");
            return {j(0).assumptions,terms[0]};
        case Rule::ExistsElim:{
            shape(2,1);head(c(0),Op::Exists);variable(terms[0]);
            auto instance=instantiate(c(0),terms[0],budget);
            auto gamma=j(1).assumptions;gamma.erase(instance);
            require(fresh(gamma,terms[0],budget)&&fresh(j(0).assumptions,terms[0],budget)&&
                    !occurs_free(c(0),terms[0],budget)&&!occurs_free(c(1),terms[0],budget),"existential eigenvariable escapes");
            return {merge(std::move(gamma),j(0).assumptions),c(1)};
        }
        case Rule::Substitute:{
            require(n.premises.size()==1&&terms.size()%2==0,"substitution arity");Substitution env;
            for(std::size_t i=0;i<terms.size();i+=2){
                variable(terms[i]);require(terms[i].type()==terms[i+1].type(),"substitution type mismatch");
                require(env.emplace(terms[i],terms[i+1]).second,"duplicate substitution key");
            }
            Context gamma;for(const auto& a:j(0).assumptions)gamma.insert(substitute(a,env,budget));
            return {std::move(gamma),substitute(c(0),env,budget)};
        }
        case Rule::Definition:{
            shape(0,0);auto i=theory.definitions().find(n.name);require(i!=theory.definitions().end(),"unknown definition");
            return {{},equal(Term::constant(i->first,i->second.type()),i->second)};
        }
        case Rule::Axiom:{
            shape(0,0);auto i=theory.axioms().find(n.name);require(i!=theory.axioms().end(),"unknown axiom");
            require(policy.allowed_axioms.count(i->first)!=0,"axiom denied by policy");
            return {{},i->second};
        }
        case Rule::NatInduction:{
            shape(2,2);head(terms[0],Op::Lambda);variable(terms[1]);
            require(terms[1].type()==Type::natural()&&terms[0].binder_type()==Type::natural()&&terms[0].args()[0].type()==Type::boolean(),"natural induction type");
            require(!occurs_free(terms[0],terms[1],budget),"induction variable escapes predicate");
            auto zero=Term::number(Integer(0),Type::natural());
            require(instantiate(terms[0],zero,budget)==c(0),"induction base mismatch");
            auto at=instantiate(terms[0],terms[1],budget),next=instantiate(terms[0],unary(Op::Succ,terms[1]),budget);
            auto step=abstract(Op::Forall,terms[1],implies(at,next),budget);
            require(step==c(1),"induction step mismatch");
            return {merge(j(0).assumptions,j(1).assumptions),abstract(Op::Forall,terms[1],at,budget)};
        }
        case Rule::FunExt:{
            shape(1,3);head(c(0),Op::Forall);variable(terms[0]);
            require(!occurs_free(terms[1],terms[0],budget)&&!occurs_free(terms[2],terms[0],budget),"extensionality variable occurs in functions");
            auto left=binary(Op::Apply,terms[1],terms[0]),right=binary(Op::Apply,terms[2],terms[0]);
            require(c(0)==abstract(Op::Forall,terms[0],equal(left,right),budget),"function extensionality premise mismatch");
            return {j(0).assumptions,equal(terms[1],terms[2])};
        }
        case Rule::BoolExt:
            shape(2,0);head(c(0),Op::Imp);head(c(1),Op::Imp);
            require(c(0).args()[0]==c(1).args()[1]&&c(0).args()[1]==c(1).args()[0],"boolean extensionality mismatch");
            return {merge(j(0).assumptions,j(1).assumptions),equal(c(0).args()[0],c(0).args()[1])};
        case Rule::QuantCong:{
            shape(1,3);head(c(0),Op::Equal);variable(terms[0]);
            require(fresh(j(0).assumptions,terms[0],budget),"quantifier congruence eigenvariable escapes");
            require((terms[1].op()==Op::Forall||terms[1].op()==Op::Exists)&&terms[1].op()==terms[2].op(),"quantifier congruence endpoints");
            require(terms[1]==abstract(terms[1].op(),terms[0],c(0).args()[0],budget)&&
                    terms[2]==abstract(terms[2].op(),terms[0],c(0).args()[1],budget),"quantifier congruence mismatch");
            return {j(0).assumptions,equal(terms[1],terms[2])};
        }
        case Rule::Finite: case Rule::RUP: case Rule::RAT: case Rule::BitBlastRUP: case Rule::Linear: case Rule::Divisibility:{
            classical();require(n.premises.empty()&&!terms.empty(),"certificate rule arguments");
            Judgment claim{{},terms[0]};for(std::size_t i=1;i<terms.size();++i)require(claim.assumptions.insert(terms[i]).second,"duplicate certificate assumption");
            theory.validate(claim,budget);
            if(n.rule==Rule::Finite){
                auto r=finite_decide(theory,claim,budget);
                require(r.status==Status::Checked,"finite claim has counterexample");
            }else if(n.rule==Rule::RUP)require(verify_rup(claim,n.clauses,budget),"invalid RUP certificate");
            else if(n.rule==Rule::RAT)require(verify_rat(claim,n.clauses,budget),"invalid RAT certificate");
            else if(n.rule==Rule::BitBlastRUP)require(verify_bitblast(claim,n.clauses,budget),"invalid bitblast RUP certificate");
            else if(n.rule==Rule::Linear)require(verify_linear(claim,n.weights,budget),"invalid linear certificate");
            else require(verify_divisibility(claim,n.weights,budget),"invalid divisibility certificate");
            return claim;
        }
        }
        throw Error("unknown inference");
    }
public:
    CheckResult check(const Theory& theory,const Certificate& cert,const Policy& policy={},Limits limits={})const{
        Budget budget(limits);std::optional<std::size_t> active;
        try{
            require(cert.version==certificate_version,"unsupported certificate version");
            bounded(cert.theory_identity.size()<=limits.bytes,"certificate theory identity limit");
            const auto identity=theory.identity(limits);require(cert.theory_identity==identity,"theory identity mismatch");
            bounded(cert.nodes.size()<=limits.nodes,"proof DAG node limit");
            require(!cert.nodes.empty()&&cert.root<cert.nodes.size(),"invalid proof root");
            require(!cert.claim.conclusion.contains_local(),"elaborator local in claim");
            for(const auto& assumption:cert.claim.assumptions)
                require(!assumption.contains_local(),"elaborator local in claim");
            theory.validate(cert.claim,budget);
            // Reject unreachable nodes as noncanonical. Every admitted node is replayed.
            std::vector<bool> live(cert.nodes.size(),false);live[cert.root]=true;
            for(std::size_t i=cert.nodes.size();i>0;--i){
                active=i-1;const auto& n=cert.nodes[i-1];
                require(live[i-1],"unreachable proof node");
                budget.tick(n.premises.size()+1);
                for(auto p:n.premises){require(p<i-1,"forward or cyclic proof edge");live[p]=true;}
            }
            std::vector<Fact> facts;facts.reserve(cert.nodes.size());
            std::size_t retained=0;
            for(std::size_t i=0;i<cert.nodes.size();++i){
                active=i;const auto& n=cert.nodes[i];
                bounded(n.terms.size()<=limits.nodes&&n.weights.size()<=limits.nodes&&n.clauses.size()<=limits.nodes,"inference payload limit");
                budget.tick(n.terms.size()+1);auto judgment=infer(theory,n,facts,policy,budget);
                theory.validate(judgment,budget);
                std::set<std::string> axioms;
                for(auto p:n.premises){budget.tick(facts[p].axioms.size()+1);axioms.insert(facts[p].axioms.begin(),facts[p].axioms.end());}
                if(n.rule==Rule::Axiom)axioms.insert(n.name);
                const auto size=judgment.assumptions.size()+axioms.size()+1;
                bounded(size<=limits.bytes/sizeof(Term)&&retained<=limits.bytes/sizeof(Term)-size,"retained judgment budget");
                retained+=size;
                facts.push_back({std::move(judgment),std::move(axioms)});
            }
            active=cert.root;
            require(facts[cert.root].j==cert.claim,"claimed judgment mismatch");
            auto result=Theorem(facts[cert.root].j,identity,facts[cert.root].axioms);
            auto status=result.status();
            return {std::move(result),{status,"proof replay succeeded",{}},budget.used()};
        }catch(const Error& e){return {{},{e.status(),e.what(),active},budget.used()};}
        catch(const std::bad_alloc&){return {{},{Status::ResourceLimit,"allocation failure",active},budget.used()};}
        catch(const std::exception& e){return {{},{Status::Error,e.what(),active},budget.used()};}
    }
};
}
