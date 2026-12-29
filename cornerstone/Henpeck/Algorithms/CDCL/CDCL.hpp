#pragma once
#include <libproof/LibProof.hpp>

namespace henpeck::algorithms::cdcl {
namespace fp = Firestone::proof;

// The Boolean search engine has no theorem authority. The proof trace is
// independent of its mutable clause/watch/trail state.
enum class Verdict { Satisfiable, Unsatisfiable, ResourceLimit, Invalid };
struct Statistics {
    std::size_t decisions=0, propagations=0, conflicts=0;
    std::size_t learned=0, backjumps=0, nonchronological=0;
    std::size_t watch_moves=0, steps=0;
};
struct Result {
    Verdict verdict=Verdict::Invalid;
    // Index zero is unused. Every declared variable has a 1/-1 assignment.
    std::vector<std::int8_t> model;
    fp::CNF additions;
    Statistics stats;
    std::string diagnostic;
};
inline void check_payload(const fp::CNF& formula,fp::Budget& b){
    fp::bounded(formula.size()<=b.limits().nodes,"SAT clause count limit");
    auto left=b.limits().bytes/sizeof(fp::Literal);
    for(const auto& row:formula){
        b.tick();fp::bounded(row.size()<=left,"SAT certificate literal limit");
        left-=row.size();
    }
}
inline bool verify_model_with_budget(const fp::CNF& formula,std::size_t variables,
                                     const std::vector<std::int8_t>& model,fp::Budget& b) {
    fp::bounded(variables<=b.limits().nodes&&formula.size()<=b.limits().nodes,"SAT dimensions");
    check_payload(formula,b);
    if(model.empty()||model.size()-1!=variables||model[0]!=0)return false;
    for(std::size_t i=1;i<model.size();++i){b.tick();if(model[i]!=1&&model[i]!=-1)return false;}
    bool valid=true;
    for(const auto& raw:formula){
        auto row=fp::canonical_clause(raw,variables,b);
        bool sat=false;
        for(auto l:row){b.tick();if(model[fp::variable(l)]==(l>0?1:-1))sat=true;}
        if(!sat)valid=false;
    }
    return valid;
}
inline bool verify_model(const fp::CNF& formula,std::size_t variables,
                         const std::vector<std::int8_t>& model,fp::Limits limits={}) {
    try{fp::Budget b(limits);return verify_model_with_budget(formula,variables,model,b);}
    catch(const fp::Error&){return false;}
}
inline bool verify_refutation_with_budget(const fp::CNF& formula,std::size_t variables,
                                          const fp::CNF& additions,fp::Budget& b) {
    fp::bounded(variables<=b.limits().nodes&&formula.size()<=b.limits().nodes,"SAT dimensions");
    check_payload(formula,b);check_payload(additions,b);
    fp::CNF normalized;
    for(const auto& c:formula) normalized.push_back(fp::canonical_clause(c,variables,b));
    return fp::verify_rup_encoding(std::move(normalized),variables,additions,b);
}
inline bool verify_refutation(const fp::CNF& formula,std::size_t variables,
                              const fp::CNF& additions,fp::Limits limits={}) {
    try{fp::Budget b(limits);return verify_refutation_with_budget(formula,variables,additions,b);}
    catch(const fp::Error&){return false;}
}

class Solver {
    static constexpr std::size_t no_clause=std::numeric_limits<std::size_t>::max();
    struct Watched {fp::Clause literals;std::size_t first=0,second=0;};
    struct Assignment {std::int8_t value=0;std::size_t level=0,reason=no_clause;};
    fp::Budget budget_;
    std::size_t variables_;
    fp::CNF original_;
    std::vector<Watched> clauses_;
    std::vector<std::vector<std::size_t>> watches_;
    std::vector<Assignment> assignment_;
    std::vector<fp::Literal> trail_;
    std::vector<std::size_t> starts_;
    std::vector<std::uint64_t> activity_;
    std::vector<std::int8_t> phase_;
    std::size_t qhead_=0,initial_conflict_=no_clause;
    std::size_t stored_literals_=0,original_literals_=0,trace_literals_=0;
    fp::CNF additions_;
    Statistics stats_;
    bool used_=false;
    std::size_t level()const noexcept{return starts_.size();}
    std::size_t watch_index(fp::Literal l)const {
        return 2*(fp::variable(l)-1)+(l<0?1:0);
    }
    int value(fp::Literal l)const{
        auto a=assignment_[fp::variable(l)].value;
        return l>0?a:-a;
    }
    static bool tautology(const fp::Clause& c) {
        for(auto l:c)if(std::binary_search(c.begin(),c.end(),-l))return true;
        return false;
    }
    bool enqueue(fp::Literal l,std::size_t reason) {
        budget_.tick();
        const auto v=fp::variable(l);
        if(assignment_[v].value!=0)return value(l)==1;
        assignment_[v]={static_cast<std::int8_t>(l>0?1:-1),level(),reason};
        phase_[v]=assignment_[v].value;
        trail_.push_back(l);
        if(reason!=no_clause)++stats_.propagations;
        return true;
    }
    std::size_t add_clause(fp::Clause clause,fp::Literal asserting=0){
        budget_.tick(clause.size()+1);
        fp::bounded(clauses_.size()<budget_.limits().nodes,"active clause limit");
        fp::bounded(clause.size()<=budget_.limits().bytes/sizeof(fp::Literal)-stored_literals_,
                    "SAT literal storage limit");
        stored_literals_+=clause.size();
        const auto id=clauses_.size();
        clauses_.push_back({std::move(clause),0,0});
        auto& row=clauses_.back();
        if(row.literals.size()>=2){
            if(asserting){
                auto i=std::find(row.literals.begin(),row.literals.end(),asserting);
                fp::require(i!=row.literals.end(),"asserting literal missing");
                row.first=static_cast<std::size_t>(i-row.literals.begin());
            }
            row.second=row.first==0?1:0;
            // Keep the other highest-level literal watched when learning.
            if(asserting)for(std::size_t i=0;i<row.literals.size();++i){
                budget_.tick();
                if(i!=row.first && assignment_[fp::variable(row.literals[i])].level>
                                  assignment_[fp::variable(row.literals[row.second])].level)row.second=i;
            }
            watches_[watch_index(row.literals[row.first])].push_back(id);
            watches_[watch_index(row.literals[row.second])].push_back(id);
        }else if(row.literals.size()==1)
            watches_[watch_index(row.literals[0])].push_back(id);
        return id;
    }
    std::size_t propagate(){
        while(qhead_<trail_.size()){
            auto falsified=-trail_[qhead_++];
            auto& watching=watches_[watch_index(falsified)];
            std::size_t i=0;
            while(i<watching.size()){
                budget_.tick();
                auto id=watching[i];
                auto& row=clauses_[id];
                if(row.literals.size()==1)return id;
                auto& bad=row.literals[row.first]==falsified?row.first:row.second;
                auto good=row.literals[row.first]==falsified?row.second:row.first;
                fp::require(row.literals[bad]==falsified,"watch invariant");
                if(value(row.literals[good])==1){++i;continue;}
                bool moved=false;
                for(std::size_t k=0;k<row.literals.size();++k){
                    budget_.tick();
                    if(k==bad||k==good||value(row.literals[k])<0)continue;
                    bad=k;
                    const auto destination=watch_index(row.literals[k]);
                    fp::require(destination!=watch_index(falsified),"duplicate watched literal");
                    watches_[destination].push_back(id);
                    watching[i]=watching.back();watching.pop_back();
                    ++stats_.watch_moves;moved=true;break;
                }
                if(moved)continue;
                if(value(row.literals[good])<0)return id;
                if(!enqueue(row.literals[good],id))return id;
                ++i;
            }
        }
        return no_clause;
    }
    // Resolve the current false clause with antecedents of trail assignments
    // in reverse order. Stop at one current-level literal (first UIP).
    // We retain root-level literals rather than relying on implicit trimming.
    struct Learned {fp::Clause clause;fp::Literal asserting;std::size_t jump;};
    Learned analyze(std::size_t conflict){
        auto row=clauses_[conflict].literals;
        auto at_level=[&](){
            std::size_t n=0;
            for(auto l:row){budget_.tick();fp::require(value(l)<0,"non-false conflict resolvent");
                if(assignment_[fp::variable(l)].level==level())++n;}
            return n;
        };
        std::size_t cursor=trail_.size();
        for(std::size_t n=at_level();n>1;n=at_level()){
            fp::Literal pivot=0;
            while(cursor>0){
                budget_.tick();
                const auto t=trail_[--cursor];
                if(assignment_[fp::variable(t)].level==level()&&
                   std::binary_search(row.begin(),row.end(),-t)){pivot=t;break;}
            }
            fp::require(pivot!=0,"conflict trail invariant");
            auto reason=assignment_[fp::variable(pivot)].reason;
            fp::require(reason!=no_clause,"unexplained propagated literal");
            row=fp::resolve(row,clauses_[reason].literals,-pivot,variables_,budget_);
            fp::require(!tautology(row),"tautological conflict resolvent");
        }
        fp::Literal asserting=0;
        std::size_t jump=0;
        for(auto l:row){
            budget_.tick();
            const auto v=fp::variable(l),lev=assignment_[v].level;
            if(lev==level()){fp::require(!asserting,"multiple UIP literals");asserting=l;}
            else jump=std::max(jump,lev);
            if(activity_[v]!=std::numeric_limits<std::uint64_t>::max())++activity_[v];
        }
        fp::require(asserting!=0&&jump<level(),"nonasserting learned clause");
        return {std::move(row),asserting,jump};
    }
    void backtrack(std::size_t target){
        fp::require(target<level(),"invalid backjump");
        ++stats_.backjumps;
        if(level()-target>1)++stats_.nonchronological;
        const auto keep=starts_[target];
        while(trail_.size()>keep){
            budget_.tick();
            assignment_[fp::variable(trail_.back())]={};
            trail_.pop_back();
        }
        starts_.resize(target);qhead_=std::min(qhead_,keep);
    }
    fp::Literal choose(){
        std::size_t best=0;
        for(std::size_t v=1;v<=variables_;++v){
            budget_.tick();
            if(!assignment_[v].value&&(!best||activity_[v]>activity_[best]))best=v;
        }
        return best?static_cast<fp::Literal>(best)*(phase_[best]?phase_[best]:1):0;
    }
    void trace(fp::Clause row) {
        budget_.tick(row.size()+1);
        fp::bounded(additions_.size()<budget_.limits().nodes,"proof trace limit");
        fp::bounded(row.size()<=budget_.limits().bytes/sizeof(fp::Literal)-trace_literals_,"SAT trace storage limit");
        trace_literals_+=row.size();
        additions_.push_back(std::move(row));++stats_.learned;
    }
    Result unsat(){
        // At decision level zero unit propagation derives a contradiction:
        // the final empty addition is independently verified.
        trace({});
        return {Verdict::Unsatisfiable,{},std::move(additions_),stats_,{}};
    }
    Result solve_impl(){
        auto conflict=initial_conflict_;
        for(;;){
            budget_.tick();
            if(conflict==no_clause)conflict=propagate();
            if(conflict!=no_clause){
                ++stats_.conflicts;
                if(level()==0)return unsat();
                auto learned=analyze(conflict);
                auto id=add_clause(learned.clause,learned.asserting);
                trace(std::move(learned.clause));
                backtrack(learned.jump);
                fp::require(enqueue(learned.asserting,id),"learned literal not asserting");
                conflict=no_clause;
                continue;
            }
            auto decision=choose();
            if(!decision){
                std::vector<std::int8_t> model;
                model.reserve(variables_+1);
                for(const auto& a:assignment_)model.push_back(a.value);
                return {Verdict::Satisfiable,std::move(model),{},stats_,{}};
            }
            fp::bounded(level()<budget_.limits().depth,"SAT decision-level limit");
            starts_.push_back(trail_.size());++stats_.decisions;
            fp::require(enqueue(decision,no_clause),"invalid SAT decision");
        }
    }
public:
    Solver(const fp::CNF& formula,std::size_t variables,fp::Limits limits={})
        :budget_(limits),variables_(variables){
        fp::bounded(variables<=limits.nodes&&formula.size()<=limits.nodes&&
            variables<static_cast<std::size_t>(std::numeric_limits<fp::Literal>::max())&&
            variables<=std::numeric_limits<std::size_t>::max()/2&&
            variables<=limits.bytes/(2*sizeof(std::vector<std::size_t>)+sizeof(Assignment)+sizeof(std::uint64_t)+sizeof(std::int8_t)),
            "SAT dimensions");
        assignment_.resize(variables+1);activity_.resize(variables+1);
        phase_.resize(variables+1);watches_.resize(variables*2);
        // Validate ALL original clauses even if one is empty/tautological.
        for(const auto& raw:formula) {
            fp::bounded(raw.size()<=limits.bytes/sizeof(fp::Literal)-original_literals_,"original SAT literal storage limit");
            original_literals_+=raw.size();
            auto row=fp::canonical_clause(raw,variables,budget_);
            original_.push_back(row);
            if(tautology(row))continue;
            for(auto l:row){budget_.tick();++activity_[fp::variable(l)];}
            auto id=add_clause(std::move(row));
            const auto& c=clauses_[id].literals;
            if(c.empty() || (c.size()==1&&!enqueue(c[0],id)))initial_conflict_=id;
        }
    }
    Result solve(){
        fp::require(!used_,"CDCL session already consumed");used_=true;
        try{
            auto result=solve_impl();
            // The producer validates its own result via the independent
            // model/RUP checker, not its watch arrays. Generation and replay
            // consume the same budget.
            bool checked=result.verdict==Verdict::Satisfiable?
                verify_model_with_budget(original_,variables_,result.model,budget_):
                verify_refutation_with_budget(original_,variables_,result.additions,budget_);
            result.stats.steps=budget_.used();
            if(!checked)return {Verdict::Invalid,{},{},result.stats,"independent SAT replay rejected result"};
            return result;
        }catch(const fp::Error& e){
            stats_.steps=budget_.used();
            return {e.status()==fp::Status::ResourceLimit?Verdict::ResourceLimit:Verdict::Invalid,{},{},stats_,e.what()};
        }
    }
};

inline Result solve(const fp::CNF& formula,std::size_t variables,fp::Limits limits={}){
    try{return Solver(formula,variables,limits).solve();}
    catch(const fp::Error& e){return {e.status()==fp::Status::ResourceLimit?Verdict::ResourceLimit:Verdict::Invalid,{},{},{},e.what()};}
    catch(const std::bad_alloc&){return {Verdict::ResourceLimit,{},{},{},"SAT allocation failed"};}
}

// Map an exact LibProof judgment through its deterministic encoders. These
// are ordinary existing RUP and BitBlastRUP certificates, checked by Kernel.
inline std::optional<fp::Certificate> prove(const fp::Theory& theory,const fp::Judgment& goal,
                                            bool bitvectors=false,const fp::Policy& policy={},fp::Limits limits={}){
    if(theory.logic()!=fp::Logic::ClassicalHOL||!policy.allow_classical)return {};
    fp::Budget budget(limits);theory.validate(goal,budget);
    fp::CNF clauses;std::size_t variables;
    if(bitvectors){auto e=fp::BitBlaster(budget).encode(goal);clauses=std::move(e.clauses);variables=e.variables;}
    else{auto e=fp::encode_refutation(goal,budget);clauses=std::move(e.clauses);variables=e.variables.size();}
    auto remaining=limits;remaining.steps-=budget.used();
    auto result=solve(clauses,variables,remaining);
    if(result.verdict!=Verdict::Unsatisfiable)return {};
    auto cert=fp::certificate(theory,{{bitvectors?fp::Rule::BitBlastRUP:fp::Rule::RUP,{},fp::certificate_terms(goal),{},std::move(result.additions)}},0,goal,limits);
    if(!fp::Kernel().check(theory,cert,policy,limits))return {};
    return cert;
}
inline fp::Tactic tactic(bool bitvectors=false){
    return [bitvectors](const fp::Theory& theory,const fp::Judgment& goal,const fp::Policy& policy,fp::Limits limits){
        return prove(theory,goal,bitvectors,policy,limits);
    };
}
} // namespace henpeck::algorithms::cdcl
