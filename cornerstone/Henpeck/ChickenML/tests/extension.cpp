#include "../Extension.hpp"
#include <cassert>
int main(int argc,char** argv){
    assert(argc==5);
    namespace chicken=Henpeck::ChickenML;
    namespace proof=Firestone::proof;
    namespace sdk=Henpeck::sdk;
    chicken::Module m;m.runtime=argv[1];m.parser=argv[2];m.source=argv[3];
    sdk::Registry registry;
    chicken::register_script(registry,"ml",m);
    auto p=proof::Term::free("p",proof::Type::boolean());
    proof::Theory theory;proof::Judgment goal{{},proof::implies(p,p)};
    auto result=registry.prove("ml",theory,goal);assert(result);
    m.source=argv[4];chicken::register_filter(registry,"decorate",m);
    auto view=registry.filter("decorate",{*result.check.theorem,"Original proof"});
    assert(view&&view.presentation->theorem.judgment()==goal&&view.presentation->text=="ChickenML proof report:\nOriginal proof");
}
