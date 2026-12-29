#include "ChickenML/Host.hpp"
#include "Frontend/Frontend.hpp"
#include <iostream>

#if defined(__unix__) || defined(__APPLE__)
namespace chicken = Henpeck::ChickenML;
namespace proof = Firestone::proof;

static int child_mode(std::string_view mode) {
    if (mode == "oversized") {
        std::cout << std::string(chicken::plan_bytes + 1, 'x');
    } else if (mode == "hang-after-eof") {
        close(STDOUT_FILENO);
        for (;;) pause();
    } else {
        std::cout << "CHICKENML-PLAN/1\nauto\n";
        return 1; // Valid-looking stdout from a failed interpreter.
    }
    return 0;
}

static bool host_rejects(chicken::Module module, proof::Status expected, std::string_view message) {
    const proof::Theory theory;
    const proof::Judgment goal{{}, proof::Term::truth(true)};
    try { chicken::module_tactic(std::move(module))(theory, goal, {}, {}); }
    catch (const proof::Error& e) {
        return e.status() == expected && std::string_view(e.what()).find(message) != std::string_view::npos;
    }
    return false;
}
#endif

int main(int argc,char** argv){
#if defined(__unix__) || defined(__APPLE__)
    if (argc > 4) return child_mode(argv[1]);
    if(argc!=4)return 2;
    henpeck::Session s;
    chicken::Module module;
    module.runtime=argv[1];module.parser=argv[2];module.source=argv[3];
    s.register_tactic("chicken",Henpeck::ChickenML::module_tactic(module));
    henpeck::Workspace w(std::move(s));
    w.load("theory T:HOL { theorem id:forall p:Bool,p->p proof {intro p; chicken;} }");
    if(w.session().proofs().size()!=1)return 1;
    bool failed=false;
    try{w.load("theory B:HOL { theorem no:false proof {chicken;} }");}catch(const std::exception&){failed=true;}
    if(!failed || w.session().proofs().size()!=1)return 1;

    module.interpreter = argv[0];
    module.runtime = "oversized";
    if (!host_rejects(module, proof::Status::ResourceLimit, "output limit")) return 1;
    module.runtime = "failed";
    if (!host_rejects(module, proof::Status::Error, "interpreter failed")) return 1;
    module.runtime = "hang-after-eof";
    module.timeout_ms = 250;
    if (!host_rejects(module, proof::Status::ResourceLimit, "host timeout")) return 1;
    std::cout<<"ChickenML source via Shiba parser to Henpeck kernel passed\n";
#else
    (void)argc;(void)argv;return 77;
#endif
}
