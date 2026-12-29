#pragma once
#include "Expression.hpp"
#include "../Core/Disjunction.hpp"
namespace henpeck {
struct ScriptStep {
    Token operation;
    std::string argument;
    std::optional<Expr> expression;
    std::vector<Expr> specializations;
    std::pair<std::string,std::string> case_names{};
};

class ProofScriptParser : protected ExpressionParser {
protected:
    using ExpressionParser::ExpressionParser;

    std::vector<ScriptStep> proof_script() {
        expect("proof");
        expect("{");
        std::vector<ScriptStep> steps;
        while(!eat("}")){
            if(tok_.kind!=TokenKind::Name)fail("expected tactic");
            auto command=take();
            ScriptStep step{command,{},{},{},{}};
            try {
                if(command.text=="intro"){
                    if(tok_.kind==TokenKind::Name)step.argument=name();
                }else if(command.text=="exact"||command.text=="apply"){
                    step.argument=name();
                    if(eat("with")){
                        expect("(");
                        do {
                            lp::bounded(step.specializations.size()<budget_.limits().nodes,
                                        "specialization argument limit");
                            step.specializations.push_back(expression());
                        }while(eat(","));
                        expect(")");
                    }
                }else if(command.text=="axiom")step.argument=name();
                else if(command.text=="witness")step.expression=expression();
                else if(command.text=="cases"){
                    step.argument=name();
                    expect("as");step.case_names.first=name();
                    expect(",");step.case_names.second=name();
                }
                expect(";");
                lp::bounded(steps.size()<budget_.limits().nodes,"tactic count limit");
                steps.push_back(std::move(step));
            }catch(const lp::Error& e){throw SourceError(command.location,e.what(),e.status());}
        }
        eat(";");
        return steps;
    }
};

// Bounded script elaboration constructs a proof DAG with checked fragments.
// Every fragment has exactly its subgoal context; no theorem object is
// constructed here. The whole proof is replayed before Session admission.
class Script {
    const Session& session_;
    const std::vector<ScriptStep>& steps_;
    std::size_t pos_=0;
    lp::Budget budget_;
    Elaborate elaborate_;
    Names aliases_;
    std::vector<lp::ProofNode> nodes_;
    lp::ProofId add(lp::ProofNode n) {
        budget_.tick();lp::bounded(nodes_.size()<session_.limits().nodes,"proof node limit");
        nodes_.push_back(std::move(n));return nodes_.size()-1;
    }
    lp::ProofId embed(const lp::Certificate& cert,const lp::Judgment& expected){
        lp::require(cert.claim==expected,"proof fragment claim mismatch");
        auto checked=lp::Kernel().check(session_.theory(),cert,session_.policy(),session_.limits());
        if(!checked)throw lp::Error(checked.diagnostic.message,checked.diagnostic.status);
        auto offset=nodes_.size();
        for(auto node:cert.nodes){for(auto& x:node.premises)x+=offset;add(std::move(node));}
        return offset+cert.root;
    }
    lp::ProofId weaken(lp::ProofId root,const lp::Judgment& goal){
        return add({lp::Rule::Weaken,{root},std::vector<lp::Term>(goal.assumptions.begin(),goal.assumptions.end())});
    }
    lp::Term term(const Expr& expression,Names names,const lp::Type& type) {
        names.insert(aliases_.begin(),aliases_.end());
        return elaborate_.term(expression,std::move(names),type);
    }
    lp::ProofId solve(const lp::Judgment& goal,Names names,std::size_t depth){
        budget_.tick();budget_.depth(depth);
        if(pos_>=steps_.size())throw lp::Error("incomplete proof: "+lp::print(goal),lp::Status::Incomplete);
        const auto& step=steps_[pos_++];
        const auto& op=step.operation.text;const auto& target=goal.conclusion;
        const auto next=[&](lp::Judgment j,Names n){return solve(j,std::move(n),depth+1);};
        try {
            if(op=="intro"){
                if(target.op()==lp::Op::Forall){
                    std::set<lp::Term> used;
                    lp::collect_free(target,used,budget_);
                    for(const auto& assumption:goal.assumptions)lp::collect_free(assumption,used,budget_);
                    for(const auto& item:names)lp::collect_free(item.second,used,budget_);
                    std::size_t serial=0;
                    auto v=lp::Term::free("$hen_e"+std::to_string(serial),target.binder_type());
                    while(used.count(v)){budget_.tick();v=lp::Term::free("$hen_e"+std::to_string(++serial),target.binder_type());}
                    if(!step.argument.empty())names.insert_or_assign(step.argument,v);
                    auto child=next({goal.assumptions,lp::instantiate(target,v,budget_)},names);
                    return weaken(add({lp::Rule::ForallIntro,{child},{v}}),goal);
                }
                lp::require(target.op()==lp::Op::Imp||target.op()==lp::Op::Not,"intro requires an implication, negation or forall");
                auto gamma=goal.assumptions;auto a=target.args()[0];gamma.insert(a);
                if(!step.argument.empty())names.insert_or_assign(step.argument,a);
                auto child=next({std::move(gamma),target.op()==lp::Op::Imp?target.args()[1]:lp::Term::truth(false)},names);
                return weaken(add({target.op()==lp::Op::Imp?lp::Rule::ImpIntro:lp::Rule::NotIntro,{child},{a}}),goal);
            }
            if(op=="induction"){
                lp::require(target.op()==lp::Op::Forall&&target.binder_type()==lp::Type::natural(),"induction requires a universally quantified Nat goal");
                auto motive=lp::Term::bind(lp::Op::Lambda,lp::Type::natural(),target.args()[0]);
                auto v=lp::fresh_variable(goal,lp::Type::natural(),budget_);
                auto base=lp::instantiate(motive,lp::natural(0),budget_);
                auto step_goal=lp::abstract(lp::Op::Forall,v,lp::implies(lp::instantiate(motive,v,budget_),lp::instantiate(motive,lp::unary(lp::Op::Succ,v),budget_)),budget_);
                auto p0=next({goal.assumptions,base},names);
                auto ps=next({goal.assumptions,step_goal},names);
                return weaken(add({lp::Rule::NatInduction,{p0,ps},{motive,v}}),goal);
            }
            if(op=="split"){
                lp::require(target.op()==lp::Op::And,"split requires conjunction");
                auto a=next({goal.assumptions,target.args()[0]},names);
                auto b=next({goal.assumptions,target.args()[1]},names);
                return weaken(add({lp::Rule::AndIntro,{a,b}}),goal);
            }
            if(op=="cases"){
                auto local=names.find(step.argument);
                lp::require(local!=names.end(),"cases requires a local hypothesis");
                DisjunctionCases cases(goal,local->second,budget_);
                auto left_names=names;
                left_names.insert_or_assign(step.case_names.first,cases.hypothesis(true));
                names.insert_or_assign(step.case_names.second,cases.hypothesis(false));
                auto left=next(cases.branch(true,budget_),std::move(left_names));
                auto right=next(cases.branch(false,budget_),std::move(names));
                return cases.discharge(left,right,budget_,[&](lp::ProofNode node){return add(std::move(node));});
            }
            if(op=="left"||op=="right"){
                lp::require(target.op()==lp::Op::Or,"choice requires disjunction");
                bool left=op=="left";
                auto child=next({goal.assumptions,target.args()[left?0:1]},names);
                return weaken(add({left?lp::Rule::OrLeft:lp::Rule::OrRight,{child},{target.args()[left?1:0]}}),goal);
            }
            if(op=="witness"){
                lp::require(target.op()==lp::Op::Exists&&step.expression.has_value(),"witness requires existential");
                auto value=term(*step.expression,names,target.binder_type());
                auto child=next({goal.assumptions,lp::instantiate(target,value,budget_)},names);
                return weaken(add({lp::Rule::ExistsIntro,{child},{target,value}}),goal);
            }
            if(op=="exact"||op=="apply"){
                std::optional<lp::Term> proposition;
                std::optional<lp::ProofId> root;
                auto local=names.find(step.argument);
                if(local!=names.end()){
                    lp::require(goal.assumptions.count(local->second)!=0,"local name is not a hypothesis");
                    proposition=local->second;root=add({lp::Rule::Assume,{}, {*proposition}});
                }else {
                    auto found=session_.proofs().find(step.argument);
                    lp::require(found!=session_.proofs().end(),"unknown proof or hypothesis");
                    proposition=found->second.certificate.claim.conclusion;
                    lp::Judgment requested{goal.assumptions,*proposition};
                    auto cert=session_.use(step.argument,requested);
                    lp::require(bool(cert),"named proof cannot be replayed for this context");
                    root=embed(*cert,requested);
                }
                for(const auto& specialization:step.specializations){
                    if(proposition->op()!=lp::Op::Forall)
                        throw SourceError(specialization.token.location,"specialization requires a leading forall");
                    auto value=term(specialization,names,proposition->binder_type());
                    proposition=lp::instantiate(*proposition,value,budget_);
                    root=add({lp::Rule::ForallElim,{*root},{value}});
                }
                std::vector<lp::Term> antecedents;
                // Validate the residual conclusion before consuming any commands
                // for the antecedents of an application.
                if(op=="apply"){
                    while(*proposition!=target&&proposition->op()==lp::Op::Imp){
                        budget_.tick();
                        antecedents.push_back(proposition->args()[0]);
                        auto consequent=proposition->args()[1];
                        proposition=consequent;
                    }
                }
                lp::require(*proposition==target,"proof conclusion does not match goal");
                for(const auto& antecedent:antecedents){
                    auto child=next({goal.assumptions,antecedent},names);
                    root=add({lp::Rule::ImpElim,{*root,child}});
                }
                return weaken(*root,goal);
            }
            if(op=="axiom"){
                auto found=session_.theory().axioms().find(step.argument);
                lp::require(found!=session_.theory().axioms().end()&&found->second==target,"axiom conclusion mismatch");
                lp::require(session_.policy().allowed_axioms.count(step.argument)!=0,"axiom denied");
                return weaken(add({lp::Rule::Axiom,{},{},step.argument}),goal);
            }
            if(op=="reflexivity"){
                lp::require(target.op()==lp::Op::Equal,"not a reflexive equality");
                const auto& sides=target.args();
                if(sides[0]==sides[1])return weaken(add({lp::Rule::Refl,{}, {sides[0]}}),goal);
                lp::require(lp::definitionally_equal(session_.theory(),sides[0],sides[1],budget_),
                            "not a reflexive equality");
                return weaken(add({lp::Rule::Convert,{},sides}),goal);
            }
            if(op=="assumption"){
                lp::require(goal.assumptions.count(target)!=0,"goal is not an assumption");
                return weaken(add({lp::Rule::Assume,{}, {target}}),goal);
            }
            auto local=session_.limits();
            local.steps=std::max<std::size_t>(1,local.steps/(steps_.size()+1));
            budget_.tick(local.steps);
            auto proof=lp::run_tactic(session_.tactic(op),session_.theory(),goal,session_.policy(),local);
            if(!proof)throw lp::Error("tactic could not close goal: "+lp::print(goal),lp::Status::Unknown);
            return embed(*proof,goal);
        } catch(const lp::Error& e){throw SourceError(step.operation.location,e.what(),e.status());}
    }
public:
    Script(const Session& s,const std::vector<ScriptStep>& steps,Names aliases={})
        :session_(s),steps_(steps),budget_(s.limits()),elaborate_(s.theory(),s.limits()),
         aliases_(std::move(aliases)){}
    lp::Certificate prove(lp::Judgment goal){
        auto root=solve(goal,{},1);
        if(pos_!=steps_.size())throw SourceError(steps_[pos_].operation.location,"proof already closed; unused command");
        auto cert=lp::compact_certificate(session_.theory(),nodes_,root,goal,session_.limits());
        auto checked=lp::Kernel().check(session_.theory(),cert,session_.policy(),session_.limits());
        if(!checked)throw lp::Error(checked.diagnostic.message,checked.diagnostic.status);
        return cert;
    }
};
}
