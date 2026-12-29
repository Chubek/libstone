#include "../Replay.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace chicken = Henpeck::ChickenML;
namespace proof = Firestone::proof;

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
    assert(chicken::replay(theory,goal,prefix+"thenAll\nrepeat 1\nintro\nthenAll\nsplit\nassumption\n"));
    assert(chicken::replay(theory,proof::Judgment{{},proof::equal(p,p)},prefix+"refl\n"));
    assert(!chicken::replay(theory,bad,prefix+"finite\n"));
    for(auto invalid:{"", "auto\n", "repeat 257\nauto\n", "repeat 01\nauto\n", "thenAll\nintro\n", "unknown\n", "auto\nnoop\n"}){
        bool failed=false;try{chicken::replay(theory,goal,prefix+invalid);}catch(const proof::Error&){failed=true;}
        // auto alone is a valid plan.
        if(std::string(invalid)!="auto\n")assert(failed);
    }
    // Forged/mutated target certificates are denied by independent LibProof.
    auto mutated=*cert;mutated.claim=bad;assert(!proof::Kernel().check(theory,mutated));
    std::cout<<"ChickenML replay tests passed\n";
}
