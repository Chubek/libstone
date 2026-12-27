#include <shiba30/interop.hpp>
#include <shiba30_policy.h>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <cstdlib>

namespace si=shiba30::interop;
namespace fe=shiba30::frontend;
#define CHECK(x) do {if (!(x)) throw std::runtime_error("interop check: " #x);}while(false)

template<class F> void reject(F&& f) {
    bool rejected=false;
    try{f();}catch(const std::exception&){rejected=true;}
    CHECK(rejected);
}
static si::module_spec scalar_spec(std::filesystem::path lib,bool allow) {
    using K=si::value_kind;
    using E=si::export_kind;
    return {"scalar_fixture","C ABI",std::move(lib),allow,{
        {"fixture_add",E::scalar,{K::i32,{K::i32,K::i32}}},
        {"fixture_scale",E::scalar,{K::f64,{K::f64,K::f64}}},
        {"fixture_echo",E::scalar,{K::u64,{K::u64}}},
    }};
}
int main(int argc,char** argv) {
    try {
        CHECK(argc==3);
        auto lib=std::filesystem::canonical(argv[1]);
        auto work=std::filesystem::absolute(argv[2]);
        std::filesystem::create_directories(work);
        auto marker=work/"loaded.marker";
        std::filesystem::remove(marker);
#if !defined(_WIN32)
        CHECK(setenv("SHIBA30_INTEROP_TEST_MARKER",marker.c_str(),1)==0);
#endif
        using K=si::value_kind;using E=si::export_kind;
        si::registry reg;
        auto inspect_only=scalar_spec(lib,false);
        reg.trust_module(inspect_only);
        auto inspection=reg.inspect("scalar_fixture");
        CHECK(inspection.function_matches.at("fixture_add"));
        CHECK(inspection.function_matches.at("fixture_echo"));
        CHECK(!std::filesystem::exists(marker));
        reject([&]{reg.bind("scalar_fixture","fixture_add");});
        CHECK(!std::filesystem::exists(marker));

        auto scalar=scalar_spec(lib,true);
        // Emit actual declarations for Tourchstone tools. dynidl integration
        // is independently exercised by the CTest script after execution.
        auto xbind=si::xbind_spec(scalar,{"fixture.h"},{"Rust","Python","Pascal"});
        auto idl=si::dynidl_spec(scalar);
        std::ofstream(work/"fixture.xbind")<<xbind;
        std::ofstream(work/"fixture.neo")<<idl;
        CHECK(xbind.find("xbind.func(\"fixture_add\"")!=std::string::npos);
        CHECK(idl.find("fn fixture_add(arg0: i32, arg1: i32): i32;")!=std::string::npos);
        reject([&]{si::xbind_spec(scalar,{"bad\"header"},{"Python"});});

        auto layout=si::inspect_layout({K::i32,{K::i32,K::i32},"sysv_amd64"});
        CHECK(layout.arguments.size()==2);
        if (!inspection.native_compatible || !layout.native_execution) {
            std::cout<<"Foreign ABI layout/declaration checks passed; native execution unavailable\n";
            return 77;
        }
        // Native callback services are named declarations and perform no load
        // during registry construction or validation.
        si::module_spec plugin{"frontend_fixture","C ABI",lib,true,{
            {"fixture_parse",E::handler,{}},{"fixture_semantic",E::semantic,{}},
            {"fixture_pass",E::pass,{}},{"fixture_stage",E::pass,{}}
        }};
        reg.trust_module(plugin);
        reject([&]{si::dynidl_spec(plugin);});
        auto profiles=fe::language_neutral_registry();
        profiles.add_service(reg.hook_service("foreign.parser","frontend_fixture","fixture_parse",
                                             SH_LANGUAGE,"foreign"));
        profiles.add_service(reg.semantic_service("foreign.semantic","frontend_fixture",
                                                   "fixture_semantic","foreign"));
        profiles.add_service(reg.pass_service("foreign.transform","frontend_fixture","fixture_pass",
                                               SH_TRANSFORM,{"foreign.parser"}));
        fe::profile p;
        p.name="foreign";p.base="ShibaCore";
        p.services={{fe::role::parser,"foreign.parser"},{fe::role::semantic,"foreign.semantic"},
                    {fe::role::transform,"foreign.transform"}};
        p.semantic_default=true;p.preprocess=fe::preprocessing::none;
        profiles.add_profile(std::move(p));profiles.validate();
        CHECK(!std::filesystem::exists(marker));
        fe::options denied;denied.policy=sh_restricted_policy();
        try {
            auto result=profiles.compile("foreign","4","foreign.src",denied);
            CHECK(!result.ok());
        } catch(const fe::profile_error&) {}
        CHECK(!std::filesystem::exists(marker));

        auto result=profiles.compile("foreign","4","foreign.src");
        if (!result.ok())throw std::runtime_error(result.error());
        CHECK(result.semantic_status()==SH_SEMANTIC_CHECKED);
        sh_node node{};auto root=sh_root(result.native(),SH_AST);
        CHECK(sh_get(result.native(),SH_AST,root,&node));
        CHECK(std::string(node.text)=="rewritten-by-foreign-pass");
#if defined(__GNUC__) && !defined(_WIN32)
        CHECK(std::filesystem::exists(marker));
#endif
        sh_semantic_type type{};
        CHECK(sh_semantic_type_at(result.native(),root,&type));
        CHECK(std::string(type.spelling)=="foreign.integer");
        CHECK(!profiles.compile("foreign","oops","foreign.src").ok());
        profiles.add_service(reg.stage_service("foreign.stage","frontend_fixture","fixture_stage",
            "foreign.extra",fe::artifact_level::parsed,"parse",true,{"foreign.parser"}));
        fe::profile stage_profile;
        stage_profile.name="foreign.custom";stage_profile.base="foreign";
        stage_profile.extensions={"foreign.stage"};
        profiles.add_profile(std::move(stage_profile));
        auto staged=profiles.compile("foreign.custom","4","foreign.src");
        if (!staged.ok())throw std::runtime_error(staged.error());
        CHECK(fe::stage_payload(staged.native(),"foreign.extra")=="foreign-stage");
        auto trace=fe::pipeline_trace(staged.native());
        size_t parse_stage=trace.size(),foreign_stage=trace.size(),analyze_stage=trace.size();
        for(size_t n=0;n<trace.size();++n) {
            if(trace[n].name=="parse")parse_stage=n;
            if(trace[n].name=="foreign.extra")foreign_stage=n;
            if(trace[n].name=="analyze")analyze_stage=n;
        }
        CHECK(parse_stage<foreign_stage && foreign_stage<analyze_stage);


        scalar.name="native_scalar";
        scalar.exports.push_back({"fixture_narrow",E::scalar,{K::i8,{K::i8}}});
        scalar.exports.push_back({"fixture_flip",E::scalar,{K::boolean,{K::boolean}}});
        scalar.exports.push_back({"fixture_data",E::scalar,{K::i32,{}}});
        scalar.exports.push_back({"fixture_missing",E::scalar,{K::i32,{}}});
        reg.trust_module(scalar);
        CHECK(!reg.inspect("native_scalar").function_matches.at("fixture_data"));
        reject([&]{reg.bind("native_scalar","fixture_data");});
        reject([&]{reg.bind("native_scalar","fixture_missing");});
        reject([&]{reg.bind("frontend_fixture","fixture_parse");});
        auto wrong=scalar_spec(lib,true);
        wrong.name="wrong_abi";wrong.exports[0].scalar_signature.abi="win64";
        reg.trust_module(wrong);
        reject([&]{reg.bind("wrong_abi","fixture_add");});
        auto add=reg.bind("native_scalar","fixture_add");
        CHECK(std::get<int32_t>(add.invoke({int32_t(40),int32_t(2)}))==42);
        reject([&]{add.invoke({int64_t(40),int32_t(2)});});
        reject([&]{add.invoke({int32_t(40)});});
        auto scale=reg.bind("native_scalar","fixture_scale");
        CHECK(std::get<double>(scale.invoke({1.5,2.0}))==3.0);
        auto echo=reg.bind("native_scalar","fixture_echo");
        CHECK(std::get<uint64_t>(echo.invoke({std::numeric_limits<uint64_t>::max()}))==std::numeric_limits<uint64_t>::max());
        auto narrow=reg.bind("native_scalar","fixture_narrow");
        CHECK(std::get<int8_t>(narrow.invoke({int8_t(-128)}))==-128);
        auto flip=reg.bind("native_scalar","fixture_flip");
        CHECK(std::get<bool>(flip.invoke({false})));
        // A callable owns its module and can survive the registry.
        auto keep=[&]{si::registry temporary;temporary.trust_module(scalar);return temporary.bind("native_scalar","fixture_add");}();
        CHECK(std::get<int32_t>(keep.invoke({int32_t(20),int32_t(22)}))==42);
        std::cout<<"Tourchstone interoperability checks passed\n";
        return 0;
    } catch (const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
