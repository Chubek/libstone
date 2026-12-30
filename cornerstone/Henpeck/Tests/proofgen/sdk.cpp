#include "../../Plugins/ProofGen/Plugin.hpp"
#include "../../ChickenML/Extension.hpp"
#include <iostream>
namespace pg=Henpeck::proofgen;
static void check(bool b,const char* why){if(!b)throw pg::Error(why);}
int main(){
    auto nat=pg::nat_type();
    pg::Program p{{},{{"main",{},nat,pg::primitive("add",nat,{pg::number(pg::Integer(20)),pg::number(pg::Integer(22))})}},"main"};
    pg::ProofGen sdk;auto& stages=sdk.stages();std::size_t called=0;
    stages.add({"my_constant_folder",pg::PassKind::Scalars,[&](const pg::Program& input,const pg::VerifiedLimits& l){
        ++called;return pg::compile_verified_dag(input,{{pg::PassKind::Scalars,0}},l);}});
    const std::vector<pg::StageRequest> plan{{"my_constant_folder",0},{"products",1},{"control",1}};
    auto a=sdk.compile(p,plan,"python");
    check(called==1,"provider not invoked exactly once");
    check(pg::replay_stages(p,a,stages,sdk.targets())&&called==1,"replayer invoked native provider");
    check(pg::evaluate(a.compilation.verified.output).number==pg::Integer(42),"stage value");
    auto wire=pg::serialize_stages(a);check(pg::replay_stages(p,pg::load_stages(wire,p,stages,sdk.targets()),stages,sdk.targets()),"stage roundtrip");
    check(pg::replay_stages(p,a,plan,"python",stages,sdk.targets()),"independently pinned stage plan");
    auto different_plan=a;
    different_plan.plan.front().name="scalars";
    check(!pg::replay_stages(p,different_plan,plan,"python",stages,sdk.targets()),"same-kind stage replacement passed independent pin");
    bool invalid_plan=false;
    try{(void)sdk.compile(p,{{"my_constant_folder",0},{"products",2}},"python");}
    catch(const pg::Error&){invalid_plan=true;}
    check(invalid_plan&&called==1,"provider called before validating the complete DAG");
    a.plan[0].name="products";check(!pg::replay_stages(p,a,stages,sdk.targets()),"stage kind tamper");
    stages.add({"bad",pg::PassKind::Scalars,[](const pg::Program& input,const pg::VerifiedLimits& l){
        auto v=pg::compile_verified_dag(input,{{pg::PassKind::Scalars,0}},l);v.output.functions[0].body=pg::number(pg::Integer(7));return v;}});
    bool rejected=false;try{(void)pg::compile_stages(p,{{"bad",0}},stages,"python",sdk.targets());}catch(const pg::Error&){rejected=true;}check(rejected,"bad stage admitted");
    namespace dt=Firestone::proof::dtt;auto f=dt::lam(dt::nat(),dt::succ(dt::var(0)));
    auto typed=dt::Checker().check(f,dt::pi(dt::nat(),dt::nat()));check(bool(typed),"constructive term");
    auto cert=dt::serialize(typed.checked->term(),typed.checked->type());
    auto compiled=sdk.extract(cert,"python");check(pg::replay_constructive_pipeline(cert,compiled,sdk.targets()),"SDK lost original proof");
    check(!pg::replay_constructive_pipeline(cert,"rust",compiled,sdk.targets()),"SDK ignored expected target");
    check(pg::replay_constructive_pipeline(cert,pg::load_constructive_pipeline(pg::serialize_constructive_pipeline(compiled),cert,sdk.targets()),sdk.targets()),"SDK source wire");
    namespace g=pg::synthesis_detail::g;
    namespace fp=Firestone::proof;
    auto query=g::parse_joint_sygus(R"(
      (synth-fun f ((a Bool)) Bool ((B Bool (a))))
      (declare-var x Bool) (constraint (= (f x) x)) (check-synth)
    )");
    g::Plan synthesis_plan(fp::Theory{},std::move(query.domain),1);
    auto extensions=std::make_shared<Henpeck::sdk::Registry>();
    Henpeck::ChickenML::register_plan_producer(*extensions,"chicken",
        [](const auto&){return std::optional<std::string>("CHICKENML-PLAN/1\nfinite\n");});
    pg::SynthesisStrategy strategy;
    strategy.verifiers={pg::extension_verifier(extensions,"chicken")};
    auto synthesized=pg::synthesize_general_with_strategy(synthesis_plan,query.problem,strategy);
    if(!synthesized.artifact)
        throw pg::Error("ChickenML-backed synthesis: "+synthesized.diagnostic.message);
    extensions->remove("chicken");
    check(pg::replay_general(synthesis_plan,query.problem,*synthesized.artifact),"synthesis replay required an extension");
    std::cout<<"public SDK custom stages, compositional checked replay and proof-pinned extraction passed\n";
}
