#include "../Replay.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace chicken = Henpeck::ChickenML;
namespace proof = Firestone::proof;

static void rejects(proof::Status expected, const std::function<void()>& test) {
    try { test(); }
    catch (const proof::Error& e) { assert(e.status() == expected); return; }
    assert(false && "input should have been rejected");
}

int main(int argc,char** argv){
    const proof::Theory theory;
    auto p=proof::Term::free("p",proof::Type::boolean());
    auto q=proof::Term::free("q",proof::Type::boolean());
    const proof::Judgment goal{{},proof::implies(p,proof::binary(proof::Op::And,p,p))};
    const proof::Judgment bad{{},q};
    if(argc==2){
        std::filesystem::path dir(argv[1]);
        std::ofstream(dir/"theory.fst",std::ios::binary)<<proof::serialize_theory(theory);
        std::ofstream(dir/"good.fsg",std::ios::binary)<<chicken::encode_goal(goal);
        std::ofstream(dir/"bad.fsg",std::ios::binary)<<chicken::encode_goal(bad);
        return 0;
    }
    if(argc==3){
        // Independent checker for end-to-end CLI output.
        std::ifstream input(argv[1],std::ios::binary);
        auto bytes=std::string(std::istreambuf_iterator<char>(input),{});
        auto check=proof::check_serialized(theory,bytes);
        assert(check && check.theorem->judgment()==goal);
        return 0;
    }
    const std::string prefix="CHICKENML-PLAN/1\n";
    assert(chicken::decode_goal(chicken::encode_goal(goal))==goal);
    assert(chicken::snapshot(goal).kind=="imp");
    auto cert=chicken::replay(theory,goal,prefix+"thenAll\nintro\nthenAll\nsplit\nassumption\n");
    assert(cert&&proof::Kernel().check(theory,*cert));
    assert(!chicken::replay(theory,bad,prefix+"assumption\n"));
    assert(!chicken::replay(theory,goal,prefix+"noop\n"));
    assert(chicken::replay(theory,goal,prefix+"first\nthenAll\nintro\nleft\nauto\n"));
    assert(!chicken::replay(theory,goal,prefix+"first\nnoop\nauto\n"));
    assert(chicken::replay(theory,goal,prefix+"thenAll\nrepeat 1\nintro\nthenAll\nsplit\nassumption\n"));
    const proof::Judgment reflexive{{},proof::equal(p,p)};
    proof::Limits one_node;
    one_node.nodes = 1;
    assert(chicken::replay(theory, reflexive, prefix+"refl\n", {}, one_node));
    assert(chicken::replay(theory, {{p},p}, prefix+"assumption\n", {}, one_node));
    const auto defined = theory.with_definition("yes", proof::Term::truth(true));
    const auto alias = proof::Term::constant("yes", proof::Type::boolean());
    const proof::Judgment converted{{p}, proof::equal(alias, proof::Term::truth(true))};
    auto conversion = chicken::replay(defined, converted, prefix+"refl\n");
    assert(conversion && conversion->nodes.front().rule == proof::Rule::Convert);
    auto checked = proof::Kernel().check(defined, *conversion);
    assert(checked && checked.theorem->judgment() == converted);
    assert(!chicken::replay(theory, {{},proof::equal(p,q)}, prefix+"refl\n"));
    rejects(proof::Status::Error, [&] { chicken::replay(theory, converted, prefix+"refl\n"); });

    assert(!chicken::replay(theory,bad,prefix+"finite\n"));
    proof::Judgment finite{{},proof::Term::truth(true)};
    for (int i = 0; i < 9; ++i) {
        finite.assumptions.insert(proof::Term::free("a"+std::to_string(i), proof::Type::boolean()));
    }
    assert(chicken::replay(theory, finite, prefix+"finite\n"));
    proof::Limits few_assignments;
    few_assignments.assignments = 1;
    rejects(proof::Status::ResourceLimit, [&] {
        chicken::replay(theory, finite, prefix+"first\ncomplete\nfinite\nauto\n", {}, few_assignments);
    });
    const proof::Policy constructive{{},false};
    assert(!chicken::replay(theory, finite, prefix+"finite\n", constructive));
    assert(chicken::replay(theory, finite, prefix+"first\nfinite\nauto\n", constructive));

    const proof::Theory ihol(proof::Logic::IntuitionisticHOL);
    const auto disjunction = proof::disjunction(p,q);
    const auto reverse = proof::disjunction(q,p);
    const proof::Judgment paired{{p}, proof::conjunction(disjunction,reverse)};
    const std::string ordered_plan = "thenPair\nsplit\nthenAll\nleft\nassumption\nthenAll\nright\nassumption\n";
    const auto ordered = chicken::replay(ihol,paired,prefix+ordered_plan,constructive);
    assert(ordered && ordered->claim == paired);
    const auto checked_pair = proof::check_serialized(ihol,proof::serialize(*ordered),constructive);
    assert(checked_pair && checked_pair.theorem->judgment() == paired);
    assert(chicken::replay(ihol,paired,prefix+"thenAll\nthenPair\nsplit\nleft\nright\nassumption\n",constructive));

    // Completing a partial plan fails and rolls back both the split and a
    // solved branch. Running the same plan without complete commits it.
    const std::string partial = "thenPair\nsplit\nthenAll\nleft\nassumption\nnoop\n";
    assert(chicken::replay(ihol,paired,prefix+"first\ncomplete\n"+partial+ordered_plan,constructive));
    assert(!chicken::replay(ihol,paired,prefix+"first\n"+partial+ordered_plan,constructive));
    const std::string wrong_side = "thenPair\nsplit\nthenAll\nleft\nassumption\nthenAll\nleft\nassumption\n";
    assert(!chicken::replay(ihol,paired,prefix+wrong_side,constructive));
    assert(chicken::replay(ihol,paired,prefix+"first\n"+wrong_side+ordered_plan,constructive));
    assert(chicken::replay(ihol,paired,prefix+"first\nthenPair\nnoop\nnoop\nnoop\n"+ordered_plan,constructive));
    assert(chicken::replay(ihol,{{p},p},prefix+"first\nthenPair\nassumption\nnoop\nnoop\nassumption\n",
                           constructive));

    const proof::Judgment swap{{disjunction},reverse};
    const std::string swap_plan = "cases\nthenAll\nright\nassumption\nthenAll\nleft\nassumption\n";
    auto swapped=chicken::replay(ihol,swap,prefix+swap_plan,constructive);
    assert(swapped && swapped->claim == swap);
    auto checked_swap=proof::check_serialized(ihol,proof::serialize(*swapped),constructive);
    assert(checked_swap && checked_swap.theorem->judgment() == swap);
    assert(!proof::Kernel().check(theory,*swapped));
    assert(!chicken::replay(ihol,{{p},reverse},prefix+swap_plan,constructive));
    assert(!chicken::replay(ihol,swap,prefix+"cases\nthenAll\nright\nassumption\nnoop\n",constructive));
    assert(chicken::replay(ihol,swap,prefix+"first\ncases\nthenAll\nright\nassumption\nnoop\n"+swap_plan,
                           constructive));
    const proof::Judgment retain{{p,disjunction},p};
    assert(chicken::replay(ihol,retain,prefix+"cases\nassumption\nassumption\n",constructive));
    proof::Limits few_nodes;
    few_nodes.nodes = 7; // Both branch plans fit; their combined proof does not.
    rejects(proof::Status::ResourceLimit, [&] {
        chicken::replay(ihol,swap,prefix+swap_plan,constructive,few_nodes);
    });

    for (const auto* invalid : {"", "auto", "repeat 257\nauto\n", "repeat 01\nauto\n", "repeat +1\nauto\n",
                                "repeat 9999999999999999999999999999\nauto\n", "thenAll\nintro\n", "unknown\n",
                                "cases\nnoop\n", "cases 0\nnoop\nnoop\n", "auto\nnoop\n", "auto\r\n", "FSP1;",
                                "complete\n", "complete\nnoop\nnoop\n", "thenPair\nsplit\nnoop\n",
                                "thenPair\nsplit\nnoop\nnoop\nnoop\n"}) {
        rejects(proof::Status::Error, [&] { chicken::decode_plan(prefix+invalid); });
    }
    rejects(proof::Status::Error, [&] { chicken::decode_plan("CHICKENML-PLAN/2\nauto\n"); });
    rejects(proof::Status::ResourceLimit, [&] {
        chicken::decode_plan(prefix + std::string(chicken::plan_bytes,'x'));
    });
    std::string deep;
    for (std::size_t i = 0; i < chicken::plan_depth; ++i) deep += "repeat 0\n";
    rejects(proof::Status::ResourceLimit, [&] { chicken::decode_plan(prefix+deep+"noop\n"); });
    std::string wide = "noop\n";
    for (int i = 0; i < 12; ++i) wide = "first\n"+wide+wide;
    rejects(proof::Status::ResourceLimit, [&] { chicken::decode_plan(prefix+wide); });
    rejects(proof::Status::ResourceLimit, [&] {
        chicken::replay(theory, goal, prefix+"repeat 256\nrepeat 256\nnoop\n");
    });
    rejects(proof::Status::ResourceLimit, [&] { chicken::decode_plan(prefix+"first\nnoop\nnoop\n", one_node); });
    proof::Limits shallow;
    shallow.depth = 1;
    rejects(proof::Status::ResourceLimit, [&] { chicken::decode_plan(prefix+"repeat 0\nnoop\n", shallow); });
    proof::Limits no_steps;
    no_steps.steps = 0;
    rejects(proof::Status::ResourceLimit, [&] { chicken::decode_plan(prefix+"noop\n", no_steps); });

    const auto encoded = chicken::encode_goal(goal);
    proof::Limits goal_limit;
    goal_limit.bytes = encoded.size();
    assert(chicken::decode_goal(encoded, goal_limit) == goal);
    assert(chicken::encode_goal(goal, goal_limit) == encoded);
    --goal_limit.bytes;
    rejects(proof::Status::ResourceLimit, [&] { chicken::decode_goal(encoded, goal_limit); });
    rejects(proof::Status::ResourceLimit, [&] { chicken::encode_goal(goal, goal_limit); });
    rejects(proof::Status::Error, [&] { chicken::decode_goal(encoded+"x"); });
    rejects(proof::Status::ResourceLimit, [&] {
        chicken::encode_snapshot({"imp", 0, std::string(chicken::snapshot_bytes, 'x')});
    });
    // Forged/mutated target certificates are denied by independent LibProof.
    auto mutated=*cert;mutated.claim=bad;assert(!proof::Kernel().check(theory,mutated));
    std::cout<<"ChickenML replay tests passed\n";
}
