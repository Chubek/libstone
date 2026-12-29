#pragma once
#include "../Solvers/Engine.hpp"
namespace henpeck::logics {
namespace fp=Firestone::proof;

// A deterministic pure mathematical state language (no pointer, I/O or C UB
// semantics). Loops are annotated with invariants; results establish partial
// correctness and assertion safety, not termination.
class Command {
public:
    enum class Kind{Skip,Assign,Assert,Sequence,If,While};
private:
    Kind kind_;
    std::vector<fp::Term> terms_;
    std::vector<Command> children_;
    explicit Command(Kind k,std::vector<fp::Term> terms={},std::vector<Command> children={}):kind_(k),terms_(std::move(terms)),children_(std::move(children)){}
public:
    static Command skip(){return Command(Kind::Skip);}
    static Command assign(fp::Term var,fp::Term value){fp::require(var.op()==fp::Op::Free&&!var.contains_local()&&var.type()==value.type(),"invalid assignment");return Command(Kind::Assign,{std::move(var),std::move(value)});}
    static Command check(fp::Term assertion){return Command(Kind::Assert,{std::move(assertion)});}
    static Command sequence(std::vector<Command> commands){return Command(Kind::Sequence,{},std::move(commands));}
    static Command branch(fp::Term guard,Command yes,Command no){return Command(Kind::If,{std::move(guard)},{std::move(yes),std::move(no)});}
    static Command loop(fp::Term guard,fp::Term invariant,Command body){return Command(Kind::While,{std::move(guard),std::move(invariant)},{std::move(body)});}
    Kind kind()const{return kind_;}
    const auto& terms()const{return terms_;}
    const auto& children()const{return children_;}
};
struct VerificationCondition {std::string role;fp::Judgment judgment;};
class VCGenerator {
    fp::Theory theory_;
    fp::Budget budget_;
    std::vector<VerificationCondition> vc_;
    void add(std::string role,fp::Context assumptions,fp::Term conclusion){
        budget_.tick();fp::bounded(vc_.size()<budget_.limits().nodes,"verification-condition limit");
        fp::Judgment j{std::move(assumptions),std::move(conclusion)};theory_.validate(j,budget_);
        vc_.push_back({std::move(role),std::move(j)});
    }
    fp::Term wp(const Command& c,fp::Term q,std::size_t depth){
        budget_.tick();budget_.depth(depth);theory_.proposition(q,budget_);
        const auto& t=c.terms();const auto& ch=c.children();
        switch(c.kind()){
        case Command::Kind::Skip:return q;
        case Command::Kind::Assign:theory_.validate(t[0],budget_);theory_.validate(t[1],budget_);return fp::substitute(q,{{t[0],t[1]}},budget_);
        case Command::Kind::Assert:theory_.proposition(t[0],budget_);return fp::conjunction(t[0],q);
        case Command::Kind::Sequence:
            for(auto i=ch.rbegin();i!=ch.rend();++i)q=wp(*i,std::move(q),depth+1);
            return q;
        case Command::Kind::If:{
            theory_.proposition(t[0],budget_);
            auto l=wp(ch[0],q,depth+1),r=wp(ch[1],q,depth+1);
            return fp::conjunction(fp::implies(t[0],l),fp::implies(fp::negate(t[0]),r));
        }
        case Command::Kind::While:{
            theory_.proposition(t[0],budget_);theory_.proposition(t[1],budget_);
            auto body=wp(ch[0],t[1],depth+1);
            add("loop-preservation",{t[1],t[0]},body);
            add("loop-exit",{t[1],fp::negate(t[0])},std::move(q));return t[1];
        }}throw fp::Error("unknown command");
    }
public:
    explicit VCGenerator(fp::Theory t,fp::Limits l={}):theory_(std::move(t)),budget_(l){}
    std::vector<VerificationCondition> generate(fp::Term pre,const Command& code,fp::Term post){
        budget_=fp::Budget(budget_.limits());vc_.clear();theory_.proposition(pre,budget_);
        auto weakest=wp(code,std::move(post),1);add("entry",{std::move(pre)},std::move(weakest));return vc_;
    }
};
struct VCReport {VerificationCondition goal;solvers::Result result;};
struct HoareReport {
    bool all_obligations_checked=false;
    std::vector<VCReport> conditions;
};
inline HoareReport verify_partial(const fp::Theory& theory,const Command& command,fp::Term pre,fp::Term post,const solvers::Engine& engine=solvers::Engine::standard(),fp::Policy policy={},fp::Limits limits={}) {
    fp::require(theory.logic()==fp::Logic::ClassicalHOL&&policy.allow_classical,"imperative branch semantics require classical foundation");
    HoareReport r;auto vcs=VCGenerator(theory,limits).generate(std::move(pre),command,std::move(post));
    r.all_obligations_checked=true;
    auto each=limits;each.steps=limits.steps/vcs.size();
    for(auto& vc:vcs){auto a=engine.solve(theory,vc.judgment,policy,each);r.all_obligations_checked&=a.theorem.has_value();r.conditions.push_back({std::move(vc),std::move(a)});}
    return r;
}
}
