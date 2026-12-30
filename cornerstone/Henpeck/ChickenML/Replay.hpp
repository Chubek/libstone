#pragma once

// Native certificate adapter for untrusted ChickenML plans. It never accepts a
// theorem value from the ML interpreter, and checks the exact original goal.
#include "../Core/Disjunction.hpp"
#include "../Solvers/SatProof.hpp"
#include <charconv>
#include <string_view>

namespace Henpeck::ChickenML {
namespace proof = ::Firestone::proof;

struct Plan {
    enum class Op { Auto, Intro, IntroForall, Split, Left, Right, Assumption,
                    Refl, Finite, BvDecide, Linarith, Noop, ThenAll, First, Repeat, Cases,
                    Complete, ThenPair };
    Op op;
    std::size_t repetitions = 0;
    std::vector<Plan> children;
};

inline constexpr std::size_t plan_nodes = 4096, plan_depth = 96, plan_bytes = 65536;
inline constexpr std::size_t snapshot_bytes = 262144;
inline constexpr std::string_view goal_magic = "HPG1;";

namespace detail {
inline Plan decode_plan(std::string_view input, proof::Budget& budget) {
    const auto& limits = budget.limits();
    proof::bounded(input.size() <= std::min(plan_bytes, limits.bytes), "ChickenML plan byte limit");
    constexpr std::string_view magic = "CHICKENML-PLAN/1\n";
    proof::require(input.substr(0, magic.size()) == magic, "ChickenML plan version mismatch");
    input.remove_prefix(magic.size());
    std::size_t remaining = std::min(plan_nodes, limits.nodes);
    const auto decode = [&](auto&& recurse, std::size_t depth) -> Plan {
        proof::bounded(remaining > 0 && depth <= plan_depth, "ChickenML plan size/depth limit");
        budget.depth(depth);
        budget.tick();
        --remaining;
        auto newline = input.find('\n');
        proof::require(newline != std::string_view::npos, "truncated ChickenML plan");
        auto name = input.substr(0,newline); input.remove_prefix(newline+1);
        using O = Plan::Op;
        struct Instruction { O op; std::size_t arity = 0; };
        static const std::map<std::string_view, Instruction> names{
            {"auto",{O::Auto}},{"intro",{O::Intro}},{"introForall",{O::IntroForall}},
            {"split",{O::Split}},{"left",{O::Left}},{"right",{O::Right}},
            {"assumption",{O::Assumption}},{"refl",{O::Refl}},{"finite",{O::Finite}},
            {"bvDecide",{O::BvDecide}},{"linarith",{O::Linarith}},{"noop",{O::Noop}},
            {"thenAll",{O::ThenAll,2}},{"first",{O::First,2}},{"cases",{O::Cases,2}},
            {"complete",{O::Complete,1}},{"thenPair",{O::ThenPair,3}}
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
        Plan node{i->second.op,0,{}};
        for (std::size_t child = 0; child < i->second.arity; ++child) {
            node.children.push_back(recurse(recurse,depth+1));
        }
        return node;
    };
    auto plan=decode(decode,1);
    proof::require(input.empty(),"trailing ChickenML plan bytes");
    return plan;
}
}

inline Plan decode_plan(std::string_view input, proof::Limits limits = {}) {
    proof::Budget budget(limits);
    return detail::decode_plan(input, budget);
}

inline std::string encode_goal(const proof::Judgment& judgment, proof::Limits limits={}) {
    proof::bounded(judgment.assumptions.size() <= limits.nodes, "ChickenML goal assumption limit");
    std::string out(goal_magic);
    proof::wire::num(out, judgment.assumptions.size());
    const auto emit = [&](const proof::Term& term) {
        proof::bounded(out.size() <= limits.bytes && term.key().size() <= limits.bytes - out.size(),
                       "ChickenML goal byte limit");
        proof::wire::emit_term(out, term);
        proof::wire::check_size(out, limits);
    };
    for (const auto& assumption : judgment.assumptions) emit(assumption);
    emit(judgment.conclusion);
    return out;
}
inline proof::Judgment decode_goal(std::string_view encoded, proof::Limits limits={}) {
    proof::bounded(encoded.size() <= limits.bytes, "ChickenML goal byte limit");
    proof::require(encoded.substr(0, goal_magic.size()) == goal_magic, "unknown ChickenML goal encoding");
    proof::Budget budget(limits);
    proof::wire::Reader reader(encoded.substr(goal_magic.size()),budget);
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
inline GoalSnapshot snapshot(const proof::Judgment& goal, proof::Limits limits = {}) {
    // Avoid a large human-readable representation of untrusted artifacts.
    const auto limit = std::min(snapshot_bytes, limits.bytes);
    std::size_t remaining = limit;
    const auto charge = [&](std::size_t size) {
        proof::bounded(size <= remaining, "ChickenML goal snapshot limit");
        remaining -= size;
    };
    proof::bounded(goal.assumptions.size() <= limits.nodes, "ChickenML goal assumption limit");
    charge(goal.conclusion.key().size());
    for (const auto& term : goal.assumptions) charge(term.key().size());
    auto text = proof::print(goal);
    proof::bounded(text.size() <= limit, "ChickenML goal snapshot limit");
    return {goal_kind(goal), goal.assumptions.size(), std::move(text)};
}

inline std::string encode_snapshot(const GoalSnapshot& snap, std::size_t limit = snapshot_bytes) {
    auto header = "CHICKENML-GOAL/1\n" + snap.kind + "\n" + std::to_string(snap.assumptions) + "\n";
    proof::bounded(header.size() <= limit && snap.text.size() <= limit - header.size(),
                   "ChickenML goal snapshot byte limit");
    return header + snap.text;
}

// A plan is interpreted as a tactic on a single goal. thenAll applies its
// second plan to the subgoals produced by its first. first is transactional
// left bias: it tries the second plan only if the first fails to apply, not
// when a successful first alternative merely leaves open subgoals. complete
// marks such partial results inapplicable. repeat performs exactly n
// iterations and fails if any iteration fails.
class Executor {
    using Goals=std::vector<proof::GoalId>;
    using Op=Plan::Op;
    proof::Budget budget_;
    std::size_t calls_=0;
    proof::Limits limits_;
    proof::Policy policy_;
    const proof::Theory& theory_;

    bool check(const proof::Certificate& cert) {
        auto local = limits_;
        local.steps -= budget_.used();
        const auto result = proof::Kernel().check(theory_, cert, policy_, local);
        budget_.tick(result.steps);
        if (result.diagnostic.status == proof::Status::ResourceLimit)
            throw proof::Error(result.diagnostic.message, proof::Status::ResourceLimit);
        return bool(result);
    }

    std::optional<Goals> close(proof::ProofState& state, proof::GoalId id, proof::Certificate cert) {
        if (!check(cert)) return {};
        proof::require(state.exact(id, std::move(cert)), "ChickenML certificate did not match the open goal");
        return Goals{};
    }

    std::optional<proof::Certificate> solve(const proof::Judgment& goal, const Plan& plan, std::size_t depth) {
        proof::ProofState state(theory_,goal,policy_,limits_);
        auto remaining=execute(state,0,plan,depth);
        if(!remaining || !remaining->empty())return {};
        auto cert=state.finish();
        // All refinements and solutions were already validated. Failure to
        // assemble their closed DAG must not trigger first's fallback.
        proof::bounded(cert.has_value(), "ChickenML proof finalization limit");
        budget_.tick(cert->nodes.size());
        proof::require(cert->claim == goal, "ChickenML proof changed the requested judgment");
        proof::require(check(*cert), "ChickenML completed proof did not replay");
        return cert;
    }

    std::optional<Goals> cases(proof::ProofState& state, proof::GoalId id, const Plan& plan, std::size_t depth) {
        const auto& goal = state.judgment(id);
        const auto source = std::find_if(goal.assumptions.begin(), goal.assumptions.end(), [&](const auto& term){
            budget_.tick();
            return term.op() == proof::Op::Or;
        });
        if(source == goal.assumptions.end())return {};
        henpeck::DisjunctionCases refinement(goal,*source,budget_);
        auto left = solve(refinement.branch(true,budget_),plan.children[0],depth+1);
        if(!left)return {};
        auto right = solve(refinement.branch(false,budget_),plan.children[1],depth+1);
        if(!right)return {};

        auto nodes = std::move(left->nodes);
        const auto offset = nodes.size();
        proof::bounded(right->nodes.size() <= limits_.nodes-offset,"ChickenML cases proof node limit");
        budget_.tick(right->nodes.size());
        for(auto& node:right->nodes){
            for(auto& premise:node.premises)premise+=offset;
            nodes.push_back(std::move(node));
        }
        auto root = refinement.discharge(left->root,offset+right->root,budget_,[&](proof::ProofNode node){
            budget_.tick();
            proof::bounded(nodes.size()<limits_.nodes,"ChickenML cases proof node limit");
            nodes.push_back(std::move(node));
            return nodes.size()-1;
        });
        return close(state,id,proof::certificate(theory_,std::move(nodes),root,goal,limits_));
    }

    std::optional<Goals> execute(proof::ProofState& s, proof::GoalId id, const Plan& p, std::size_t depth) {
        budget_.tick(); budget_.depth(depth);
        proof::bounded(++calls_<=std::min(limits_.nodes,plan_nodes),"ChickenML plan execution limit");
        const auto& goal=s.judgment(id);
        const auto kind=goal.conclusion.op();
        using O=proof::Op;
        switch(p.op) {
        case Op::Intro: if(kind==O::Imp || kind==O::Not)return Goals{s.intro(id)};return {};
        case Op::IntroForall: if(kind==O::Forall)return Goals{s.intro_forall(id)};return {};
        case Op::Split: if(kind==O::And){auto [a,b]=s.split(id);return Goals{a,b};}return {};
        case Op::Left: case Op::Right: if(kind==O::Or)return Goals{s.choose(id,p.op==Op::Left)};return {};
        case Op::Noop:return Goals{id};
        case Op::Cases:return cases(s,id,p,depth);
        case Op::Assumption: case Op::Refl: {
            proof::ProofNode root(proof::Rule::Assume);
            bool weaken = !goal.assumptions.empty();
            if(p.op==Op::Assumption) {
                if(!goal.assumptions.count(goal.conclusion))return {};
                root.terms={goal.conclusion};
                weaken = goal.assumptions.size() > 1;
            } else {
                if (kind != O::Equal) return {};
                const auto& sides = goal.conclusion.args();
                if (sides[0] == sides[1]) {
                    root.rule = proof::Rule::Refl;
                    root.terms = {sides[0]};
                } else {
                    if (!proof::definitionally_equal(theory_, sides[0], sides[1], budget_)) return {};
                    root.rule = proof::Rule::Convert;
                    root.terms = sides;
                }
            }
            std::vector<proof::ProofNode> nodes{std::move(root)};
            if (weaken) {
                nodes.emplace_back(proof::Rule::Weaken, std::vector<proof::ProofId>{0},
                    std::vector<proof::Term>(goal.assumptions.begin(), goal.assumptions.end()));
            }
            return close(s, id, proof::certificate(theory_, std::move(nodes), weaken ? 1 : 0, goal, limits_));
        }
        case Op::Finite: {
            // Charge actual checked enumeration, leaving any unused steps
            // available to the rest of the plan.
            return close(s, id, proof::certificate(theory_, {{proof::Rule::Finite, {}, proof::certificate_terms(goal)}},
                                                   0, goal, limits_));
        }
        case Op::Auto: case Op::BvDecide: case Op::Linarith: {
            auto local = limits_;
            // These producers do not report actual work. Reserve a bounded
            // share per invocation so failed branches cannot reset the budget.
            local.steps = std::max<std::size_t>(1, limits_.steps / plan_nodes);
            budget_.tick(local.steps);
            const auto tactic = p.op == Op::Auto ? proof::auto_tactic()
                : p.op == Op::BvDecide ? henpeck::solvers::sat::bv_decide() : proof::linarith();
            return s.apply(id, proof::restricted(tactic, local)) ? std::optional<Goals>(Goals{}) : std::nullopt;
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
        case Op::Complete: {
            auto remaining = execute(s, id, p.children[0], depth+1);
            if (!remaining || !remaining->empty()) return {};
            return remaining;
        }
        case Op::ThenPair: {
            auto pair = execute(s, id, p.children[0], depth+1);
            if (!pair || pair->size() != 2) return {};
            auto left = execute(s, (*pair)[0], p.children[1], depth+1);
            if (!left) return {};
            auto right = execute(s, (*pair)[1], p.children[2], depth+1);
            if (!right) return {};
            append_goals(*left, *right);
            return left;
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
    void append_goals(Goals& out, const Goals& next) const {
        proof::bounded(out.size() <= limits_.nodes && next.size() <= limits_.nodes-out.size(),
                       "ChickenML goal limit");
        out.insert(out.end(), next.begin(), next.end());
    }
    std::optional<Goals> all(proof::ProofState& s,const Goals& ids,const Plan& plan,std::size_t depth){
        Goals out;
        for(auto id:ids){
            auto next=execute(s,id,plan,depth);
            if(!next)return {};
            append_goals(out, *next);
        }
        return out;
    }
public:
    Executor(const proof::Theory& theory,proof::Policy policy,proof::Limits limits)
        :budget_(limits),limits_(limits),policy_(std::move(policy)),theory_(theory){}
    std::optional<proof::Certificate> run(const proof::Judgment& goal,std::string_view wire){
        budget_ = proof::Budget(limits_);
        calls_ = 0;
        auto plan=detail::decode_plan(wire,budget_);
        return solve(goal,plan,1);
    }
};

inline std::optional<proof::Certificate> replay(const proof::Theory& theory,const proof::Judgment& goal,
                                               std::string_view plan,proof::Policy policy={},proof::Limits limits={}) {
    return Executor(theory,std::move(policy),limits).run(goal,plan);
}
} // namespace Henpeck::ChickenML
