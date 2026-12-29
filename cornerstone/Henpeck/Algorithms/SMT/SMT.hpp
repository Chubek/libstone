#pragma once
#include "../CDCL/CDCL.hpp"

namespace henpeck::algorithms::smt {
namespace fp = Firestone::proof;

// Arrays are HOL functions at one explicit index/element sort pair, plus
// a named store constant. LibProof has no primitive array sort or store rule;
// the read-over-write laws below are closed, named axioms and require the
// caller's exact theory/axiom policy. There is no unchecked array oracle.
struct ArraySignature {
    std::string prefix;
    fp::Type index,element;
    fp::Type array_type()const{return fp::Type::arrow(index,element);}
    fp::Type store_type()const{return fp::Type::arrow(array_type(),fp::Type::arrow(index,fp::Type::arrow(element,array_type())));}
    std::string store_name()const{return prefix+".store";}
    std::string same_name()const{return prefix+".read_same";}
    std::string different_name()const{return prefix+".read_different";}
    fp::Term read(const fp::Term& a,const fp::Term& i)const{
        fp::require(a.type()==array_type()&&i.type()==index,"array read type");
        return fp::apply(a,i);
    }
    fp::Term store(const fp::Term& a,const fp::Term& i,const fp::Term& v)const{
        fp::require(a.type()==array_type()&&i.type()==index&&v.type()==element,"array update type");
        return fp::apply(fp::apply(fp::apply(fp::Term::constant(store_name(),store_type()),a),i),v);
    }
    fp::Term law(bool same,fp::Budget& budget)const{
        auto a=fp::Term::free("$arr",array_type()),i=fp::Term::free("$index",index);
        auto v=fp::Term::free("$element",element),j=fp::Term::free("$query",index);
        auto eq=fp::equal(i,j);
        auto result=fp::implies(same?eq:fp::negate(eq),
            fp::equal(read(store(a,i,v),j),same?v:read(a,j)));
        for(const auto& x:std::vector<fp::Term>{j,v,i,a})result=fp::forall(x,result,budget);
        return result;
    }
    fp::Theory extend(fp::Theory theory,fp::Limits limits={})const{
        fp::check_name(prefix);
        fp::Budget budget(limits);
        return theory.with_constant(store_name(),store_type(),limits)
            .with_axiom(same_name(),law(true,budget),limits)
            .with_axiom(different_name(),law(false,budget),limits);
    }
};

// Optional explicit order laws extend the built-in positive affine rules.
// LibProof's Linear rule supports positive rows and complementing a *goal*;
// these named laws make multiple negative rows and equality exchange
// available without silently changing that trusted rule.
struct IntegerOrderSignature {
    std::string prefix;
    enum class Law { NotLe, NotLt, Antisymmetry };
    std::string name(Law l)const{
        return prefix+(l==Law::NotLe?".not_le":l==Law::NotLt?".not_lt":".antisymmetry");
    }
    fp::Term formula(Law l,fp::Budget& budget)const{
        auto x=fp::Term::free("$order_x",fp::Type::integer());
        auto y=fp::Term::free("$order_y",fp::Type::integer());
        auto le=fp::binary(fp::Op::Le,x,y),rev=fp::binary(fp::Op::Le,y,x);
        auto lt=fp::binary(fp::Op::Lt,x,y),rlt=fp::binary(fp::Op::Lt,y,x);
        auto body=l==Law::NotLe?fp::implies(fp::negate(le),rlt):
            l==Law::NotLt?fp::implies(fp::negate(lt),rev):
            fp::implies(le,fp::implies(rev,fp::equal(x,y)));
        return fp::forall(x,fp::forall(y,body,budget),budget);
    }
    fp::Theory extend(fp::Theory theory,fp::Limits limits={})const{
        fp::check_name(prefix);
        fp::Budget budget(limits);
        for(auto l:{Law::NotLe,Law::NotLt,Law::Antisymmetry})
            theory=theory.with_axiom(name(l),formula(l,budget),limits);
        return theory;
    }
};
struct Options {
    std::size_t rounds=64, atoms=48, theory_steps=250000, exchange_pairs=48;
    std::vector<ArraySignature> arrays;
    std::optional<IntegerOrderSignature> integer_order;
};
struct Statistics {
    std::size_t rounds=0, theory_lemmas=0, sat_conflicts=0;
    std::size_t boolean_steps=0, theory_steps=0;
};
struct Result {
    fp::Status status=fp::Status::Unknown;
    std::optional<fp::Certificate> certificate;
    // A concrete counterexample only when the independent reflective
    // evaluator validated it. Abstract SAT valuations below are diagnostic.
    fp::Values counterexample;
    std::map<fp::Term,bool> abstract_assignment;
    Statistics stats;
    std::string diagnostic;
};
using ConflictProvider=std::function<std::optional<fp::Certificate>(
    const fp::Theory&,const fp::Context&,const fp::Policy&,fp::Limits)>;

inline bool atom(const fp::Term& t){
    switch(t.op()){
    case fp::Op::True:case fp::Op::False:case fp::Op::Not:case fp::Op::And:case fp::Op::Or:case fp::Op::Imp:return false;
    case fp::Op::Equal:return t.args()[0].type()!=fp::Type::boolean();
    default:return true;
    }
}

namespace detail {
class Reasoner {
    const fp::Theory& theory_;
    const fp::Policy& policy_;
    const fp::Context& context_;
    const Options& options_;
    fp::Budget budget_;
    std::vector<fp::ProofNode> nodes_;
    std::map<fp::Term,fp::ProofId> facts_;
    std::set<fp::Term> universe_;
    bool limited_=false;
    std::size_t pairs_=0;

    fp::ProofId add(fp::ProofNode node){
        budget_.tick(node.premises.size()+node.terms.size()+1);
        fp::bounded(nodes_.size()<budget_.limits().nodes,"theory derivation node limit");
        nodes_.push_back(std::move(node));return nodes_.size()-1;
    }
    void collect(const fp::Term& t){
        budget_.tick();
        if(!universe_.insert(t).second)return;
        fp::bounded(universe_.size()<=budget_.limits().nodes,"theory term limit");
        if(!fp::is_binder(t.op()))for(const auto& c:t.args())collect(c);
    }
    void remember(fp::Term t,fp::ProofId id){
        auto r=facts_.emplace(t,id);
        if(r.second)collect(t);
    }
    fp::Context equations()const{
        fp::Context out;
        for(const auto& f:facts_)if(f.first.op()==fp::Op::Equal)out.insert(f.first);
        return out;
    }
    fp::Context affine_facts(){
        fp::Context out;
        for(const auto& f:facts_){
            budget_.tick();
            const auto& original=f.first;
            const auto& t=original.op()==fp::Op::Not&&!options_.integer_order?original.args()[0]:original;
            if((t.op()!=fp::Op::Equal&&t.op()!=fp::Op::Le&&t.op()!=fp::Op::Lt)||
                (original.op()==fp::Op::Not&&t.op()==fp::Op::Equal)||
                t.args()[0].type()!=fp::Type::integer())continue;
            try{
                (void)fp::affine(t.args()[0],budget_);
                (void)fp::affine(t.args()[1],budget_);
                out.insert(original);
            }catch(const fp::Error& e){
                if(e.status()==fp::Status::ResourceLimit)throw;
            }
        }
        return out;
    }
    fp::Limits remaining()const{
        auto l=budget_.limits();l.steps-=budget_.used();return l;
    }
    fp::Limits subcall(std::size_t ceiling=20000){
        auto l=remaining();
        const auto cap=std::min<std::size_t>(l.steps/3,ceiling);
        fp::bounded(cap>=100,"theory subcall budget");
        l.steps=cap;budget_.tick(cap);
        return l;
    }
    // Discharge the local solver's assumptions and reapply only proofs of
    // those propositions already available in the active assignment.
    std::optional<fp::ProofId> import(const fp::Certificate& cert){
        for(const auto& a:cert.claim.assumptions)if(!facts_.count(a))return {};
        auto checked=fp::Kernel().check(theory_,cert,policy_,remaining());
        budget_.tick(checked.steps);
        if(!checked){
            if(checked.diagnostic.status==fp::Status::ResourceLimit)limited_=true;
            return {};
        }
        auto offset=nodes_.size();
        for(auto n:cert.nodes){
            for(auto& p:n.premises)p+=offset;
            add(std::move(n));
        }
        auto root=offset+cert.root;
        for(const auto& a:cert.claim.assumptions)root=add({fp::Rule::ImpIntro,{root},{a}});
        for(auto i=cert.claim.assumptions.rbegin();i!=cert.claim.assumptions.rend();++i)
            root=add({fp::Rule::ImpElim,{root,facts_.at(*i)}});
        return root;
    }
    std::optional<fp::ProofId> congruence(const fp::Term& a,const fp::Term& b){
        if(a.type()!=b.type())return {};
        const auto target=fp::equal(a,b);
        auto old=facts_.find(target);if(old!=facts_.end())return old->second;
        if(a==b)return add({fp::Rule::Refl,{}, {a}});
        auto reversed=facts_.find(fp::equal(b,a));
        if(reversed!=facts_.end())return add({fp::Rule::Sym,{reversed->second}});
        auto eq=equations();if(eq.empty())return {};
        try{
            auto cert=fp::CongruenceClosure(theory_,subcall()).prove({std::move(eq),target},policy_);
            if(cert)return import(*cert);
        }catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)limited_=true;}
        return {};
    }
    std::optional<fp::ProofId> linear(const fp::Context& positive,const fp::Term& target){
        fp::Judgment j{positive,target};
        try{
            auto weights=fp::find_linear_weights(j,budget_);
            if(!weights)return {};
            if(target.op()==fp::Op::Equal){
                auto root=add({fp::Rule::Linear,{},fp::certificate_terms(j),{},{},std::move(*weights)});
                for(const auto& a:positive)root=add({fp::Rule::ImpIntro,{root},{a}});
                for(auto i=positive.rbegin();i!=positive.rend();++i)root=add({fp::Rule::ImpElim,{root,facts_.at(*i)}});
                return root;
            }
            // This local proof is composed from existing positively proved
            // facts. All inference nodes are replayed in the final conflict.
            // Remove unused input rows before building the proof. Equality
            // contributes two rows; preserve both if either weight is used.
            fp::Context core;std::vector<fp::Integer> reduced;
            std::size_t row=0;
            for(const auto& a:positive){
                budget_.tick();
                auto width=a.op()==fp::Op::Equal?2u:1u;
                fp::require(row<=weights->size()&&width<=weights->size()-row,"linear weight dimension");
                bool used=false;
                for(unsigned k=0;k<width;++k)if(!(*weights)[row+k].is_zero())used=true;
                if(used){
                    core.insert(a);
                    for(unsigned k=0;k<width;++k)reduced.push_back((*weights)[row+k]);
                }
                row+=width;
            }
            if(target.op()!=fp::Op::False){
                fp::require(row<weights->size(),"missing complement weight");
                reduced.push_back((*weights)[row++]);
            }
            fp::require(row==weights->size(),"extra linear weights");
            fp::Judgment reduced_j{core,target};
            auto root=add({fp::Rule::Linear,{},fp::certificate_terms(reduced_j),{},{},std::move(reduced)});
            for(const auto& a:core)root=add({fp::Rule::ImpIntro,{root},{a}});
            for(auto i=core.rbegin();i!=core.rend();++i)
                root=add({fp::Rule::ImpElim,{root,facts_.at(*i)}});
            return root;
        }catch(const fp::Error& e){
            if(e.status()==fp::Status::ResourceLimit)throw;
            return {};
        }
    }
    std::optional<fp::ProofId> contradiction(){
        auto no=facts_.find(fp::Term::truth(false));if(no!=facts_.end())return no->second;
        // A matched negative atom and equality/theory consequence.
        std::vector<fp::Term> negatives;
        for(const auto& f:facts_)if(f.first.op()==fp::Op::Not)negatives.push_back(f.first);
        for(const auto& n:negatives){
            budget_.tick();
            const auto& p=n.args()[0];
            auto positive=facts_.find(p);
            if(positive!=facts_.end())return add({fp::Rule::NotElim,{facts_.at(n),positive->second}});
            if(p.op()==fp::Op::Equal){
                if(auto eq=congruence(p.args()[0],p.args()[1]))
                    return add({fp::Rule::NotElim,{facts_.at(n),*eq}});
            }
        }
        auto positive=affine_facts();
        if(!positive.empty())if(auto id=linear(positive,fp::Term::truth(false)))return id;
        for(const auto& n:negatives){
            const auto& p=n.args()[0];
            if(p.op()!=fp::Op::Le&&p.op()!=fp::Op::Lt&&(p.op()!=fp::Op::Equal||options_.integer_order))continue;
            if(p.args()[0].type()!=fp::Type::integer())continue;
            if(auto id=linear(positive,p))return add({fp::Rule::NotElim,{facts_.at(n),*id}});
        }
        // Predicate congruence across distinct syntactic applications.
        if(!equations().empty()){
            for(const auto& n:negatives){
                const auto& p=n.args()[0];
                if(p.op()==fp::Op::Equal)continue;
                for(const auto& f:facts_){
                    budget_.tick();
                    if(f.first.op()!=p.op()||f.first.args().empty()||f.first==n)continue;
                    if(auto eq=congruence(f.first,p)){
                        auto yes=add({fp::Rule::EqMp,{*eq,f.second}});
                        return add({fp::Rule::NotElim,{facts_.at(n),yes}});
                    }
                }
            }
        }
        return {};
    }
    std::optional<fp::ProofId> order_law(IntegerOrderSignature::Law law,const fp::Term& x,const fp::Term& y){
        if(!options_.integer_order)return {};
        const auto& order=*options_.integer_order;
        const auto name=order.name(law);
        auto found=theory_.axioms().find(name);
        if(found==theory_.axioms().end()||!policy_.allowed_axioms.count(name)||
           found->second!=order.formula(law,budget_))return {};
        auto id=add({fp::Rule::Axiom,{},{},name});
        id=add({fp::Rule::ForallElim,{id},{x}});
        return add({fp::Rule::ForallElim,{id},{y}});
    }
    bool normalize_negative_rows(){
        bool changed=false;
        std::vector<fp::Term> negative;
        for(const auto& f:facts_)if(f.first.op()==fp::Op::Not)negative.push_back(f.first);
        for(const auto& f:negative){
            const auto& t=f.args()[0];
            if((t.op()!=fp::Op::Le&&t.op()!=fp::Op::Lt)||t.args()[0].type()!=fp::Type::integer())continue;
            const auto& a=t.args()[0];const auto& b=t.args()[1];
            auto complement=fp::binary(t.op()==fp::Op::Le?fp::Op::Lt:fp::Op::Le,b,a);
            if(facts_.count(complement))continue;
            using L=IntegerOrderSignature::Law;
            if(auto proof=order_law(t.op()==fp::Op::Le?L::NotLe:L::NotLt,a,b)){
                auto id=add({fp::Rule::ImpElim,{*proof,facts_.at(f)}});
                remember(complement,id);changed=true;
            }
        }
        return changed;
    }
    bool arithmetic_equalities(){
        using L=IntegerOrderSignature::Law;
        if(options_.integer_order){
            const auto& order=*options_.integer_order;
            const auto name=order.name(L::Antisymmetry);
            auto found=theory_.axioms().find(name);
            if(found==theory_.axioms().end()||!policy_.allowed_axioms.count(name)||
                found->second!=order.formula(L::Antisymmetry,budget_))return false;
        }
        auto positive=affine_facts();if(positive.empty())return false;
        std::set<fp::Term> terms;
        // Only exchange terms participating in positive affine rows or
        // equality atoms; do not generate arbitrary expression combinations.
        for(const auto& p:positive)for(const auto& side:(p.op()==fp::Op::Not?p.args()[0]:p).args()){
            auto a=fp::affine(side,budget_);
            for(const auto& term:a.coefficients)terms.insert(term.first);
        }
        bool progress=false;
        for(auto a=terms.begin();a!=terms.end();++a)for(auto b=std::next(a);b!=terms.end();++b){
            budget_.tick();
            auto eq=fp::equal(*a,*b);
            if(facts_.count(eq)||facts_.count(fp::equal(*b,*a)))continue;
            if(pairs_>=options_.exchange_pairs){limited_=true;return progress;}
            ++pairs_;
            if(!options_.integer_order){
                if(auto id=linear(positive,eq)){remember(eq,*id);progress=true;}
                continue;
            }
            auto lr=fp::binary(fp::Op::Le,*a,*b),rl=fp::binary(fp::Op::Le,*b,*a);
            auto first=linear(positive,lr);if(!first)continue;
            auto second=linear(positive,rl);if(!second)continue;
            auto rule=order_law(L::Antisymmetry,*a,*b);
            fp::require(rule.has_value(),"integer order law removed");
            auto id=add({fp::Rule::ImpElim,{*rule,*first}});
            id=add({fp::Rule::ImpElim,{id,*second}});
            remember(eq,id);progress=true;
        }
        return progress;
    }
    bool exchange(){
        auto positive=affine_facts();
        std::set<fp::Term> symbols;
        for(const auto& p:positive)for(const auto& side:(p.op()==fp::Op::Not?p.args()[0]:p).args()){
            auto a=fp::affine(side,budget_);
            for(const auto& term:a.coefficients)symbols.insert(term.first);
        }
        // Also include arithmetic terms appearing in negated inequalities.
        for(const auto& f:facts_)if(f.first.op()==fp::Op::Not){
            const auto& p=f.first.args()[0];
            if((p.op()==fp::Op::Le||p.op()==fp::Op::Lt)&&p.args()[0].type()==fp::Type::integer()){
                try{for(const auto& side:p.args()){
                    auto a=fp::affine(side,budget_);for(const auto& term:a.coefficients)symbols.insert(term.first);
                }}catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)throw;}
            }
        }
        bool progress=false;
        for(auto a=symbols.begin();a!=symbols.end();++a)for(auto b=std::next(a);b!=symbols.end();++b){
            budget_.tick();
            auto eq=fp::equal(*a,*b);
            if(facts_.count(eq)||facts_.count(fp::equal(*b,*a)))continue;
            if(pairs_>=options_.exchange_pairs){limited_=true;return progress;}
            ++pairs_;
            if(auto id=congruence(*a,*b)){remember(eq,*id);progress=true;}
        }
        return progress;
    }

    struct ReadUpdate {fp::Term a,i,v,j,read;};
    std::optional<ReadUpdate> match(const ArraySignature& s,const fp::Term& t){
        if(t.op()!=fp::Op::Apply||t.type()!=s.element||t.args()[0].type()!=s.array_type()||t.args()[1].type()!=s.index)return {};
        const auto& u=t.args()[0];
        if(u.op()!=fp::Op::Apply)return {};
        const auto& partial=u.args()[0];
        if(partial.op()!=fp::Op::Apply)return {};
        const auto& first=partial.args()[0];
        if(first.op()!=fp::Op::Apply)return {};
        const auto& head=first.args()[0];
        if(head!=fp::Term::constant(s.store_name(),s.store_type()))return {};
        return ReadUpdate{first.args()[1],partial.args()[1],u.args()[1],t.args()[1],t};
    }
    std::optional<fp::ProofId> disequality(const fp::Term& i,const fp::Term& j){
        auto p=fp::equal(i,j);
        auto it=facts_.find(fp::negate(p));
        if(it!=facts_.end())return it->second;
        auto reversed=facts_.find(fp::negate(fp::equal(j,i)));
        if(reversed!=facts_.end()){
            auto assumed=add({fp::Rule::Assume,{}, {p}});
            auto swapped=add({fp::Rule::Sym,{assumed}});
            auto contradiction=add({fp::Rule::NotElim,{reversed->second,swapped}});
            return add({fp::Rule::NotIntro,{contradiction},{p}});
        }
        // Only a checked closed finite/numeric distinctness proof may stand
        // in for a missing trail disequality; no syntactic-inequality guess.
        if((i.op()==fp::Op::Number&&j.op()==fp::Op::Number)||
            ((i.op()==fp::Op::True||i.op()==fp::Op::False)&&(j.op()==fp::Op::True||j.op()==fp::Op::False))){
            fp::Judgment claim{{},fp::negate(p)};
            auto cert=fp::certificate(theory_,{{fp::Rule::Finite,{},fp::certificate_terms(claim)}},0,claim,budget_.limits());
            return import(cert);
        }
        return {};
    }
    bool array_rules(){
        bool changed=false;
        std::vector<fp::Term> terms(universe_.begin(),universe_.end());
        for(const auto& signature:options_.arrays){
            budget_.tick();
            for(auto same:{true,false}){
                const auto name=same?signature.same_name():signature.different_name();
                auto law=theory_.axioms().find(name);
                if(law==theory_.axioms().end()||!policy_.allowed_axioms.count(name)||
                    law->second!=signature.law(same,budget_))continue;
                for(const auto& t:terms){
                    budget_.tick();
                    auto m=match(signature,t);if(!m)continue;
                    auto eq=fp::equal(m->read,same?m->v:signature.read(m->a,m->j));
                    if(facts_.count(eq))continue;
                    auto guard=same?congruence(m->i,m->j):disequality(m->i,m->j);
                    if(!guard)continue;
                    auto id=add({fp::Rule::Axiom,{},{},name});
                    auto form=law->second;
                    for(const auto& arg:std::vector<fp::Term>{m->a,m->i,m->v,m->j}){
                        id=add({fp::Rule::ForallElim,{id},{arg}});
                        form=fp::instantiate(form,arg,budget_);
                    }
                    fp::require(form==fp::implies(same?fp::equal(m->i,m->j):fp::negate(fp::equal(m->i,m->j)),eq),"array law instantiation mismatch");
                    id=add({fp::Rule::ImpElim,{id,*guard}});
                    remember(eq,id);changed=true;
                }
            }
        }
        return changed;
    }
    std::optional<fp::ProofId> bitvectors(){
        bool has_bv=false;
        for(const auto& t:universe_)if(t.type().kind()==fp::Sort::BitVector){has_bv=true;break;}
        if(!has_bv)return {};
        fp::Context gamma;
        for(const auto& f:facts_)gamma.insert(f.first);
        try{
            auto cert=cdcl::prove(theory_,{std::move(gamma),fp::Term::truth(false)},true,policy_,subcall(200000));
            if(cert)return import(*cert);
        }catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)limited_=true;}
        return {};
    }
public:
    Reasoner(const fp::Theory& t,const fp::Context& context,const fp::Policy& policy,const Options& options,fp::Limits limits)
        :theory_(t),policy_(policy),context_(context),options_(options),budget_(limits){
        for(const auto& f:context_)remember(f,add({fp::Rule::Assume,{}, {f}}));
    }
    std::optional<fp::Certificate> run(){
        auto conflict=contradiction();
        if(!conflict&&normalize_negative_rows())conflict=contradiction();
        // Alternate array read-over-write, EUF -> LIA, and (when the
        // antisymmetry schema is allowed) LIA -> EUF until no new facts.
        while(!conflict){
            bool progress=array_rules();
            progress=exchange()||progress;
            progress=arithmetic_equalities()||progress;
            if(!progress)break;
            conflict=contradiction();
        }
        if(!conflict)conflict=bitvectors();
        if(!conflict){
            if(limited_)throw fp::Error("theory subcall or exchange limit",fp::Status::ResourceLimit);
            return {};
        }
        // Minimize the conflict to original assumption leaves reachable
        // from the proof DAG rather than blocking a complete valuation.
        // Intermediate solver assumptions have been explicitly discharged
        // and reapplied via proved facts; final exact replay checks this
        // conservative dependency reconstruction.
        fp::Context core;std::vector<bool> live(nodes_.size());live[*conflict]=true;
        for(std::size_t k=*conflict+1;k>0;--k){
            const auto n=k-1;budget_.tick();
            if(!live[n])continue;
            const auto& node=nodes_[n];
            for(auto p:node.premises){budget_.tick();fp::require(p<n,"theory proof edge");live[p]=true;}
            if(node.rule==fp::Rule::Assume&&node.terms.size()==1&&context_.count(node.terms[0]))core.insert(node.terms[0]);
        }
        auto root=add({fp::Rule::Weaken,{*conflict},std::vector<fp::Term>(core.begin(),core.end())});
        fp::Judgment claim{core,fp::Term::truth(false)};
        auto cert=fp::compact_certificate(theory_,nodes_,root,claim,budget_.limits());
        auto checked=fp::Kernel().check(theory_,cert,policy_,remaining());
        budget_.tick(checked.steps);
        if(!checked)
            throw fp::Error("theory lemma replay: "+checked.diagnostic.message,checked.diagnostic.status);
        return cert;
    }
    std::size_t steps()const noexcept{return budget_.used();}
};
} // namespace detail

class Solver {
    Options options_;
    std::vector<std::pair<std::string,ConflictProvider>> providers_;
public:
    explicit Solver(Options options={}):options_(std::move(options)){}
    void add_provider(std::string name,ConflictProvider provider){
        fp::check_name(name);fp::require(bool(provider),"missing theory provider");
        for(const auto& p:providers_)fp::require(p.first!=name,"duplicate theory provider");
        providers_.emplace_back(std::move(name),std::move(provider));
    }
    Result solve(const fp::Theory& theory,const fp::Judgment& goal,
                 const fp::Policy& policy={},fp::Limits limits={})const {
        Result result;
        fp::Budget budget(limits);
        try{
            theory.validate(goal,budget);
            if(theory.logic()!=fp::Logic::ClassicalHOL||!policy.allow_classical){
                result.diagnostic="classical theory solving disabled";return result;
            }
            fp::bounded(options_.atoms<=limits.nodes&&options_.rounds<=limits.nodes&&
                        options_.theory_steps>0&&options_.arrays.size()<=limits.nodes&&
                        providers_.size()<=limits.nodes,"SMT options limit");
            auto remaining=[&](){auto l=limits;l.steps-=budget.used();return l;};
            auto replay=[&](const fp::Certificate& cert){
                auto r=fp::Kernel().check(theory,cert,policy,remaining());
                budget.tick(r.steps);return r;
            };
            std::vector<fp::ProofNode> nodes;
            auto add=[&](fp::ProofNode n){
                budget.tick(n.terms.size()+n.premises.size()+1);
                fp::bounded(nodes.size()<limits.nodes,"SMT proof node limit");
                nodes.push_back(std::move(n));return nodes.size()-1;
            };
            fp::Judgment expanded=goal;
            std::vector<std::pair<fp::Term,fp::ProofId>> learned;
            auto original=fp::encode_refutation(goal,budget);
            std::set<fp::Term> atoms;
            for(const auto& entry:original.variables)if(atom(entry.first))atoms.insert(entry.first);
            fp::bounded(atoms.size()<=options_.atoms,"SMT atom limit");
            for(std::size_t round=0;round<options_.rounds;++round){
                ++result.stats.rounds;
                budget.tick();
                auto encoding=fp::encode_refutation(expanded,budget);
                auto sat=cdcl::solve(encoding.clauses,encoding.variables.size(),remaining());
                budget.tick(sat.stats.steps);result.stats.boolean_steps+=sat.stats.steps;
                result.stats.sat_conflicts+=sat.stats.conflicts;
                if(sat.verdict==cdcl::Verdict::ResourceLimit)throw fp::Error("CDCL: "+sat.diagnostic,fp::Status::ResourceLimit);
                if(sat.verdict==cdcl::Verdict::Invalid)throw fp::Error("CDCL: "+sat.diagnostic);
                if(sat.verdict==cdcl::Verdict::Unsatisfiable){
                    auto root=add({fp::Rule::RUP,{},fp::certificate_terms(expanded),{},std::move(sat.additions)});
                    for(const auto& l:learned)root=add({fp::Rule::ImpIntro,{root},{l.first}});
                    for(auto i=learned.rbegin();i!=learned.rend();++i)root=add({fp::Rule::ImpElim,{root,i->second}});
                    root=add({fp::Rule::Weaken,{root},std::vector<fp::Term>(goal.assumptions.begin(),goal.assumptions.end())});
                    auto cert=fp::compact_certificate(theory,nodes,root,goal,limits);
                    auto checked=replay(cert);
                    if(!checked)throw fp::Error("SMT final replay: "+checked.diagnostic.message,checked.diagnostic.status);
                    result.status=checked.theorem->status();
                    result.certificate=std::move(cert);result.abstract_assignment.clear();
                    result.diagnostic="theory lemmas discharged, exact combined certificate replayed";
                    return result;
                }
                fp::Context trail;
                result.abstract_assignment.clear();
                for(const auto& a:atoms){
                    budget.tick();
                    bool yes=sat.model.at(fp::variable(encoding.variables.at(a)))>0;
                    result.abstract_assignment.emplace(a,yes);
                    trail.insert(yes?a:fp::negate(a));
                }
                std::optional<fp::Certificate> conflict;
                bool limited=false;
                auto provider_limits=remaining();
                provider_limits.steps=std::min(provider_limits.steps,options_.theory_steps);
                // The built-in provider reports actual search work on success;
                // conservatively charge its whole cap on exceptions.
                try{
                    detail::Reasoner reasoner(theory,trail,policy,options_,provider_limits);
                    conflict=reasoner.run();
                    auto n=reasoner.steps();budget.tick(n);result.stats.theory_steps+=n;
                }catch(const fp::Error& e){
                    budget.tick(provider_limits.steps);result.stats.theory_steps+=provider_limits.steps;
                    if(e.status()==fp::Status::ResourceLimit)limited=true;
                    else throw;
                }
                // Independent plugin proposals never authorize a theory lemma
                // directly. Their exact assumptions must be a subset of this
                // *specific* model's signed atoms and every node must replay.
                auto admissible=[&](const fp::Certificate& c){
                    if(c.claim.conclusion!=fp::Term::truth(false)||
                       !std::includes(trail.begin(),trail.end(),c.claim.assumptions.begin(),c.claim.assumptions.end()))
                        return false;
                    auto checked=replay(c);
                    if(checked.diagnostic.status==fp::Status::ResourceLimit)limited=true;
                    return bool(checked);
                };
                if(conflict&&!admissible(*conflict))conflict.reset();
                for(const auto& provider:providers_){
                    if(conflict)break;
                    auto cap=remaining();cap.steps=std::min(cap.steps,options_.theory_steps);
                    budget.tick(cap.steps);result.stats.theory_steps+=cap.steps;
                    try{
                        auto candidate=provider.second(theory,trail,policy,cap);
                        if(candidate&&admissible(*candidate))conflict=std::move(candidate);
                    }catch(const fp::Error& e){
                        // No provider exception can constitute a proof.
                        if(e.status()==fp::Status::ResourceLimit)limited=true;
                    }
                }
                if(!conflict){
                    // Try only the existing exact finite reflection witness;
                    // a SAT abstraction for arithmetic/UF/arrays is UNKNOWN.
                    try{
                        fp::Budget finite(remaining());
                        auto f=fp::finite_decide(theory,goal,finite);
                        budget.tick(finite.used());
                        if(f.status==fp::Status::Counterexample){
                            result.status=f.status;result.counterexample=std::move(f.witness);
                            result.diagnostic="independent finite counterexample";return result;
                        }
                        if(f.status==fp::Status::Checked){
                            auto cert=fp::certificate(theory,{{fp::Rule::Finite,{},fp::certificate_terms(goal)}},0,goal,limits);
                            auto checked=replay(cert);
                            if(checked){
                                result.status=checked.theorem->status();result.certificate=std::move(cert);
                                result.abstract_assignment.clear();result.diagnostic="finite reflection proof replayed";
                                return result;
                            }
                            if(checked.diagnostic.status==fp::Status::ResourceLimit)limited=true;
                        }
                    }catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)limited=true;}
                    result.status=limited?fp::Status::ResourceLimit:fp::Status::Unknown;
                    result.diagnostic="Boolean model has no checked theory conflict or concrete witness";
                    return result;
                }
                auto offset=nodes.size();
                for(auto n:conflict->nodes){
                    for(auto& p:n.premises)p+=offset;
                    add(std::move(n));
                }
                auto root=offset+conflict->root;
                auto lemma=fp::Term::truth(false);
                for(const auto& a:conflict->claim.assumptions){
                    root=add({fp::Rule::ImpIntro,{root},{a}});lemma=fp::implies(a,lemma);
                }
                fp::require(expanded.assumptions.insert(lemma).second,"duplicate theory lemma did not block model");
                learned.emplace_back(lemma,root);++result.stats.theory_lemmas;
            }
            result.status=fp::Status::ResourceLimit;result.diagnostic="SMT refinement round limit";
            return result;
        }catch(const fp::Error& e){
            result.status=e.status();result.diagnostic=e.what();return result;
        }catch(const std::bad_alloc&){
            result.status=fp::Status::ResourceLimit;result.diagnostic="SMT allocation failed";return result;
        }catch(const std::exception& e){result.status=fp::Status::Error;result.diagnostic=e.what();return result;}
    }
};
inline fp::Tactic tactic(Options options={}){
    return [options=std::move(options)](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l){
        return Solver(options).solve(t,j,p,l).certificate;
    };
}
} // namespace henpeck::algorithms::smt
