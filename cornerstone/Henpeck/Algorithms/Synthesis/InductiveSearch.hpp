#pragma once
#include "../../Inductives/Inductive.hpp"
#include <functional>
namespace henpeck::algorithms::synthesis::inductive {
namespace p=Firestone::proof;
namespace i=Henpeck::inductive;
namespace dt=Firestone::proof::dtt;
// Typed grammar over the genuine FHI1 calculus, independently of HOL.
// A constructor is a closed term or a closed lambda/function consuming
// the declared child categories in order. Recursors can be rule templates.
struct Rule {dt::Expr function;std::vector<std::string> children;};
struct Category {std::string name;dt::Expr type;std::vector<Rule> rules;};
struct Grammar {std::string start;std::vector<Category> categories;};
using Frontier=std::map<std::string,dt::Expr>;
struct Example {
    std::vector<dt::Expr> arguments;
    dt::Expr result_type;
    dt::Expr expected;
};
struct Problem {
    dt::Expr type; // may itself be a dependent Pi/Sigma/identity type
    std::vector<Example> examples;
};
inline void require_checked(const i::Result& result){
    if(!result)throw p::Error(result.diagnostic.message,result.diagnostic.status);
}
inline dt::Expr apply_rule(const Rule& rule,const std::vector<dt::Expr>& children,p::Budget& b){
    auto term=rule.function;
    for(const auto& child:children){
        b.tick();
        if(term.kind()==dt::Kind::Lambda)term=dt::subst(term.args()[1],child,0,b);
        else term=dt::app(term,child);
        b.depth(term.depth());
    }
    return term;
}
class Plan {
    i::Signature signature_;
    Grammar grammar_;
    std::size_t height_;
    Frontier frontier_;
public:
    Plan(i::Signature signature,Grammar grammar,std::size_t height,p::Limits limits={})
        :signature_(std::move(signature)),grammar_(std::move(grammar)),height_(height){
        p::bounded(height>0&&height<=limits.depth,"inductive search height limit");
        p::bounded(grammar_.categories.size()<=limits.nodes,"inductive category count limit");
        p::Budget b(limits);i::Checker checker(signature_);std::map<std::string,std::size_t> ids;
        for(std::size_t j=0;j<grammar_.categories.size();++j){
            b.tick();const auto& cat=grammar_.categories[j];p::check_name(cat.name);
            p::require(ids.emplace(cat.name,j).second,"duplicate inductive category");
            auto sort=i::normalize(signature_,checker.infer_closed_with_budget(cat.type,b),b);
            p::require(sort.kind()==dt::Kind::Universe,"inductive category must name a type");
        }
        p::require(ids.count(grammar_.start)!=0,"unknown inductive start");
        for(const auto& cat:grammar_.categories)for(const auto& rule:cat.rules){
            b.tick();p::bounded(rule.children.size()<=64,"inductive rule arity limit");
            auto type=cat.type;
            for(auto j=rule.children.rbegin();j!=rule.children.rend();++j){
                auto found=ids.find(*j);p::require(found!=ids.end(),"unknown inductive child category");
                type=dt::pi(grammar_.categories[found->second].type,type);
            }
            require_checked(checker.check_with_budget(rule.function,type,b));
        }
        std::vector<Frontier> prior(ids.size());std::size_t prior_count=0;
        for(std::size_t layer=1;layer<=height_;++layer){
            auto next=prior;std::size_t cells=0,bytes=0;
            auto account=[&](const dt::Expr& x){
                p::bounded(cells<limits.nodes&&x.key().size()<=limits.bytes-bytes,"inductive frontier storage limit");++cells;bytes+=x.key().size();
            };
            for(const auto& f:next)for(const auto& entry:f){b.tick();account(entry.second);}
            for(std::size_t j=0;j<grammar_.categories.size();++j){
                const auto& cat=grammar_.categories[j];
                for(const auto& rule:cat.rules){
                    std::vector<dt::Expr> args;
                    auto expand=[&](auto&& self,std::size_t pos)->void{
                        b.tick();b.depth(pos+1);
                        if(pos==rule.children.size()){
                            auto term=apply_rule(rule,args,b);
                            if(!next[j].count(term.key())){
                                require_checked(checker.check_with_budget(term,cat.type,b));
                                account(term);next[j].emplace(term.key(),term);
                            }
                            return;
                        }
                        for(const auto& entry:prior[ids.at(rule.children[pos])]){
                            args.push_back(entry.second);self(self,pos+1);args.pop_back();
                        }
                    };
                    expand(expand,0);
                }
            }
            prior=std::move(next);if(cells==prior_count)break;prior_count=cells;
        }
        frontier_=std::move(prior[ids.at(grammar_.start)]);
    }
    const i::Signature& signature()const{return signature_;}
    const Grammar& grammar()const{return grammar_;}
    std::size_t height()const{return height_;}
    const Frontier& frontier()const{return frontier_;}
};
inline void validate_problem(const Plan& plan,const Problem& problem,p::Budget& b){
    i::Checker checker(plan.signature());
    auto type=i::normalize(plan.signature(),checker.infer_closed_with_budget(problem.type,b),b);
    p::require(type.kind()==dt::Kind::Universe,"inductive synthesis goal must be a type");
    p::bounded(problem.examples.size()<=b.limits().nodes,"inductive example count limit");
    for(const auto& e:problem.examples){
        p::bounded(e.arguments.size()<=64,"inductive example arity limit");
        require_checked(checker.check_with_budget(e.expected,e.result_type,b));
        for(const auto& arg:e.arguments)(void)checker.infer_closed_with_budget(arg,b);
    }
}
inline i::Result check_candidate(const Plan& plan,const Problem& problem,const dt::Expr& term,p::Budget& b){
    p::require(plan.frontier().count(term.key())!=0,"inductive candidate outside bounded grammar");
    i::Checker checker(plan.signature());
    auto checked=checker.check_with_budget(term,problem.type,b);
    if(!checked)return checked;
    p::bounded(problem.examples.size()<=b.limits().nodes,"inductive example count limit");
    for(const auto& e:problem.examples){
        auto call=term;
        for(const auto& arg:e.arguments){b.tick();call=dt::app(call,arg);}
        // FHI1 checks that both sides have the expected type and that their
        // normal forms agree. The refl witness is constructed independently.
        auto goal=dt::id(e.result_type,call,e.expected);
        auto proof=checker.check_with_budget(dt::refl(e.result_type,e.expected),goal,b);
        if(!proof)return proof;
    }
    return checked;
}
struct Evidence {
    // Canonical FHI1 certificate of the candidate's requested dependent type.
    // Examples are independently reconstructed and replayed from the query.
    std::string candidate;
};
struct Outcome {std::optional<Evidence> evidence;p::Diagnostic diagnostic{p::Status::Unknown,"no checked inhabitant within bound",{}};};
inline p::Diagnostic replay(const Plan& plan,const Problem& problem,const Evidence& evidence,p::Limits limits={}){
    try{
        p::Budget b(limits);
        validate_problem(plan,problem,b);
        auto checked=i::check_serialized_for_with_budget(plan.signature(),evidence.candidate,b);
        if(!checked)return checked.diagnostic;
        p::require(checked.checked->type()==problem.type,"inductive evidence type mismatch");
        auto result=check_candidate(plan,problem,checked.checked->term(),b);
        return result.diagnostic;
    }catch(const p::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {p::Status::ResourceLimit,"allocation failure",{}};}
}
inline Outcome solve(const Plan& plan,const Problem& problem,p::Limits limits={}){
    try{
        p::Budget b(limits);
        validate_problem(plan,problem,b);
        for(const auto& entry:plan.frontier()){
            b.tick();auto checked=check_candidate(plan,problem,entry.second,b);
            if(checked){
                Evidence evidence{i::serialize(*checked.checked,limits)};
                auto local=limits;local.steps-=b.used();
                auto diagnostic=replay(plan,problem,evidence,local);
                if(diagnostic.status==p::Status::Checked)return {std::move(evidence),std::move(diagnostic)};
                return {{},std::move(diagnostic)};
            }
            if(checked.diagnostic.status==p::Status::ResourceLimit)return {{},checked.diagnostic};
        }
        return {};
    }catch(const p::Error& e){return {{},{e.status(),e.what(),{}}};}
    catch(const std::bad_alloc&){return {{},{p::Status::ResourceLimit,"allocation failure",{}}};}
}
// Derive the constructor grammar for mutually recursive unindexed
// families. Ordinary nonrecursive field types receive explicit leaf/rule
// categories from the domain author; indexed families use typed rules above.
inline Grammar constructor_grammar(const i::Signature& signature,std::size_t start,
                                   std::vector<Category> ordinary,p::Limits limits={}){
    p::require(start<signature.families().size(),"unknown constructor grammar start");
    p::Budget b(limits);std::map<std::string,std::string> types;
    for(const auto& cat:ordinary)p::require(types.emplace(cat.type.key(),cat.name).second,"duplicate ordinary field category type");
    auto family_name=[&](std::size_t id){return "$family."+signature.families().at(id).name;};
    Grammar grammar{family_name(start),std::move(ordinary)};
    const auto offset=grammar.categories.size();
    for(std::size_t j=0;j<signature.families().size();++j){
        p::require(signature.families()[j].index_count==0,"indexed constructor grammar requires explicit typed rules");
        grammar.categories.push_back({family_name(j),i::family(j),{}});
    }
    for(std::size_t j=0;j<signature.constructors().size();++j){
        b.tick();const auto& ctor=signature.constructors()[j];
        std::vector<dt::Expr> args,field_types;std::vector<std::string> children;
        for(std::size_t k=0;k<ctor.fields.size();++k){
            const auto& field=ctor.fields[k];args.push_back(dt::var(ctor.fields.size()-k-1));
            if(field.ordinary||field.nested){
                auto field_type=i::field_shape(field);
                auto it=types.find(field_type.key());p::require(it!=types.end(),"missing ordinary field category");
                field_types.push_back(field_type);children.push_back(it->second);
            }else{
                field_types.push_back(i::family(field.recursive_family));children.push_back(family_name(field.recursive_family));
            }
        }
        auto term=i::construct(j,args);
        for(auto k=field_types.rbegin();k!=field_types.rend();++k)term=dt::lam(*k,term);
        grammar.categories[offset+ctor.family].rules.push_back({std::move(term),std::move(children)});
    }
    return grammar;
}
// Build a structural-recursion function template from the declared motives
// and candidate branch categories. The supplied lambda body is still checked
// against the inductive recursor's canonical motive/branch telescope.
inline Rule fold_rule(const i::Signature& signature,std::size_t family_id,
                      const dt::Expr& input_type,const std::vector<dt::Expr>& motives,
                      const std::vector<dt::Expr>& branch_types,const std::vector<std::string>& branch_categories,
                      p::Limits limits={}){
    p::require(family_id<signature.families().size()&&motives.size()==signature.families().size()&&
               branch_types.size()==signature.constructors().size()&&branch_categories.size()==branch_types.size(),
               "invalid structural fold signature");
    p::Budget b(limits);
    std::vector<dt::Expr> shifted,methods;
    for(const auto& motive:motives)shifted.push_back(dt::lift(motive,static_cast<std::ptrdiff_t>(branch_types.size()+1),0,b));
    for(std::size_t j=0;j<branch_types.size();++j)methods.push_back(dt::var(branch_types.size()-j));
    auto term=dt::lam(input_type,i::eliminate(family_id,shifted,methods,dt::var(0)));
    for(auto j=branch_types.rbegin();j!=branch_types.rend();++j)term=dt::lam(*j,term);
    return {std::move(term),branch_categories};
}

inline std::vector<dt::Expr> fold_branch_types(const i::Signature& signature,const std::vector<dt::Expr>& motives,p::Limits limits={}){
    p::require(motives.size()==signature.families().size(),"invalid structural fold motives");
    p::Budget b(limits);std::vector<dt::Expr> result;
    for(std::size_t j=0;j<signature.constructors().size();++j)
        result.push_back(i::normalize(signature,i::detail::branch_type(signature,j,motives,b),b));
    return result;
}
inline Rule fold_rule(const i::Signature& signature,std::size_t family_id,
                      const dt::Expr& input_type,const std::vector<dt::Expr>& motives,
                      const std::vector<std::string>& branch_categories,p::Limits limits={}){
    return fold_rule(signature,family_id,input_type,motives,fold_branch_types(signature,motives,limits),branch_categories,limits);
}
}
