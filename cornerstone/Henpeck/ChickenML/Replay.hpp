#pragma once

// Native certificate adapter for untrusted ChickenML plans. It never accepts a
// theorem value from the ML interpreter, and checks the exact original goal.
#include <libproof/LibProof.hpp>
#include <charconv>
#include <string_view>

namespace Henpeck::ChickenML {
namespace proof = ::Firestone::proof;

struct Plan {
    enum class Op { Auto, Intro, IntroForall, Split, Left, Right, Assumption,
                    Refl, Finite, BvDecide, Linarith, Noop, ThenAll, First, Repeat };
    Op op;
    std::size_t repetitions = 0;
    std::vector<Plan> children;
};

inline constexpr std::size_t plan_nodes = 4096, plan_depth = 96, plan_bytes = 65536;

inline Plan decode_plan(std::string_view input) {
    proof::bounded(input.size() <= plan_bytes, "ChickenML plan byte limit");
    constexpr std::string_view magic = "CHICKENML-PLAN/1\n";
    proof::require(input.substr(0, magic.size()) == magic, "ChickenML plan version mismatch");
    input.remove_prefix(magic.size());
    std::size_t remaining = plan_nodes;
    const auto decode = [&](auto&& recurse, std::size_t depth) -> Plan {
        proof::bounded(remaining > 0 && depth <= plan_depth, "ChickenML plan size/depth limit");
        --remaining;
        auto newline = input.find('\n');
        proof::require(newline != std::string_view::npos, "truncated ChickenML plan");
        auto name = input.substr(0,newline); input.remove_prefix(newline+1);
        using O = Plan::Op;
        static const std::map<std::string_view, O> names{
            {"auto",O::Auto},{"intro",O::Intro},{"introForall",O::IntroForall},
            {"split",O::Split},{"left",O::Left},{"right",O::Right},{"assumption",O::Assumption},
            {"refl",O::Refl},{"finite",O::Finite},{"bvDecide",O::BvDecide},{"linarith",O::Linarith},
            {"noop",O::Noop},{"thenAll",O::ThenAll},{"first",O::First}
        };
        if(name.substr(0,7)=="repeat ") {
            name.remove_prefix(7); std::size_t n=0;
            const auto result=std::from_chars(name.data(), name.data()+name.size(),n);
            proof::require(!name.empty() && result.ec==std::errc{} && result.ptr==name.data()+name.size()
                           && (name.size()==1 || name.front()!='0') && n<=256, "invalid ChickenML repeat count");
            return {O::Repeat,n,{recurse(recurse,depth+1)}};
        }
        const auto i=names.find(name);
        proof::require(i!=names.end(),"unknown ChickenML plan instruction");
        Plan node{i->second,0,{}};
        if(node.op==O::ThenAll || node.op==O::First) {
            node.children.push_back(recurse(recurse,depth+1));
            node.children.push_back(recurse(recurse,depth+1));
        }
        return node;
    };
    auto plan=decode(decode,1);
    proof::require(input.empty(),"trailing ChickenML plan bytes");
    return plan;
}

inline std::string encode_goal(const proof::Judgment& judgment, proof::Limits limits={}) {
    std::string out="HPG1;";
    proof::wire::emit_judgment(out,judgment);
    proof::wire::check_size(out,limits);
    return out;
}
inline proof::Judgment decode_goal(std::string_view encoded, proof::Limits limits={}) {
    proof::require(encoded.substr(0,5)=="HPG1;","unknown ChickenML goal encoding");
    proof::Budget budget(limits);
    proof::wire::Reader reader(encoded.substr(5),budget);
    auto judgment=proof::wire::judgment(reader,budget); reader.end(); return judgment;
}

inline const char* goal_kind(const proof::Judgment& goal) {
    using O=proof::Op;
    switch(goal.conclusion.op()) {
        case O::Imp: return "imp"; case O::Not: return "not";
        case O::Forall: return "forall"; case O::And: return "and";
        case O::Or: return "or"; case O::Exists: return "exists";
        case O::Equal: return "equal"; case O::True: return "true";
        case O::False: return "false"; default: return "other";
    }
}

struct GoalSnapshot {
    std::string kind;
    std::size_t assumptions;
    std::string text;
};
inline GoalSnapshot snapshot(const proof::Judgment& goal) {
    // Avoid a large human-readable representation of untrusted artifacts.
    std::size_t size=goal.conclusion.key().size();
    for(const auto& term:goal.assumptions){
        proof::bounded(size<=262144 && term.key().size()<=262144-size,"ChickenML goal snapshot limit");
        size+=term.key().size();
    }
    proof::bounded(size<=262144,"ChickenML goal snapshot limit");
    return {goal_kind(goal),goal.assumptions.size(),proof::print(goal)};
}

// A plan is interpreted as a tactic on a single goal. thenAll applies its
// second plan to the subgoals produced by its first. first is transactional
// left bias: it tries the second plan only if the first fails to apply, not
// when a successful first alternative merely leaves open subgoals. repeat
// performs exactly n iterations and fails if any iteration fails.
class Executor {
    using Goals=std::vector<proof::GoalId>;
    using Op=Plan::Op;
    proof::Budget budget_;
    std::size_t calls_=0;
    proof::Limits limits_;
    proof::Policy policy_;
    const proof::Theory& theory_;

    std::optional<Goals> execute(proof::ProofState& s, proof::GoalId id, const Plan& p, std::size_t depth) {
        budget_.tick(); budget_.depth(depth);
        proof::bounded(++calls_<=std::min<std::size_t>(limits_.nodes,4096),"ChickenML plan execution limit");
        const auto goal=s.judgment(id);
        const auto kind=goal.conclusion.op();
        using O=proof::Op;
        switch(p.op) {
        case Op::Intro: if(kind==O::Imp || kind==O::Not)return Goals{s.intro(id)};return {};
        case Op::IntroForall: if(kind==O::Forall)return Goals{s.intro_forall(id)};return {};
        case Op::Split: if(kind==O::And){auto [a,b]=s.split(id);return Goals{a,b};}return {};
        case Op::Left: case Op::Right: if(kind==O::Or)return Goals{s.choose(id,p.op==Op::Left)};return {};
        case Op::Noop:return Goals{id};
        case Op::Assumption: case Op::Refl: {
            proof::ProofNode root(proof::Rule::Assume);
            if(p.op==Op::Assumption) {
                if(!goal.assumptions.count(goal.conclusion))return {};
                root.terms={goal.conclusion};
            } else {
                if(kind!=O::Equal || goal.conclusion.args()[0]!=goal.conclusion.args()[1])return {};
                root.rule=proof::Rule::Refl; root.terms={goal.conclusion.args()[0]};
            }
            std::vector<proof::ProofNode> nodes{std::move(root),
                {proof::Rule::Weaken,{0},std::vector<proof::Term>(goal.assumptions.begin(),goal.assumptions.end())}};
            if(!s.exact(id,proof::certificate(theory_,std::move(nodes),1,goal,limits_)))return {};
            return Goals{};
        }
        case Op::Auto: case Op::Finite: case Op::BvDecide: case Op::Linarith: {
            // Subsearch limits bound aggregate work rather than allowing every
            // invocation an unrestricted fresh copy of the user's total cap.
            const auto cap=std::max<std::size_t>(1,limits_.steps/4096);
            budget_.tick(cap);
            auto local=limits_;local.steps=cap;
            proof::Tactic t=p.op==Op::Auto?proof::auto_tactic():p.op==Op::Finite?proof::finite_tactic():p.op==Op::BvDecide?proof::bv_decide():proof::linarith();
            return s.apply(id,proof::restricted(std::move(t),local))?std::optional<Goals>(Goals{}):std::nullopt;
        }
        case Op::First: {
            auto trial=s;
            if(auto result=execute(trial,id,p.children[0],depth+1)){s=std::move(trial);return result;}
            return execute(s,id,p.children[1],depth+1);
        }
        case Op::ThenAll: {
            auto left=execute(s,id,p.children[0],depth+1);
            if(!left)return {};
            return all(s,*left,p.children[1],depth+1);
        }
        case Op::Repeat: {
            Goals goals{id};
            for(std::size_t i=0;i<p.repetitions&&!goals.empty();++i){
                auto next=all(s,goals,p.children[0],depth+1);if(!next)return {};goals=std::move(*next);
            }
            return goals;
        }
        }
        throw proof::Error("invalid ChickenML instruction");
    }
    std::optional<Goals> all(proof::ProofState& s,const Goals& ids,const Plan& plan,std::size_t depth){
        Goals out;
        for(auto id:ids){
            auto next=execute(s,id,plan,depth);
            if(!next)return {};
            proof::bounded(next->size()<=limits_.nodes-out.size(),"ChickenML goal limit");
            out.insert(out.end(),next->begin(),next->end());
        }
        return out;
    }
public:
    Executor(const proof::Theory& theory,proof::Policy policy,proof::Limits limits)
        :budget_(limits),limits_(limits),policy_(std::move(policy)),theory_(theory){}
    std::optional<proof::Certificate> run(const proof::Judgment& goal,std::string_view wire){
        auto plan=decode_plan(wire);
        proof::ProofState state(theory_,goal,policy_,limits_);
        auto remaining=execute(state,0,plan,1);
        if(!remaining || !remaining->empty())return {};
        auto cert=state.finish();
        if(!cert || cert->claim!=goal || !proof::Kernel().check(theory_,*cert,policy_,limits_))return {};
        return cert;
    }
};

inline std::optional<proof::Certificate> replay(const proof::Theory& theory,const proof::Judgment& goal,
                                               std::string_view plan,proof::Policy policy={},proof::Limits limits={}) {
    return Executor(theory,std::move(policy),limits).run(goal,plan);
}
} // namespace Henpeck::ChickenML
