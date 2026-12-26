#include "Test.hpp"
#include <fstream>
static void save(const std::string& path,const std::string& data){
    std::ofstream out(path,std::ios::binary);out.write(data.data(),static_cast<std::streamsize>(data.size()));CHECK(bool(out));
}
int main(int argc,char** argv){
    CHECK(argc==2);std::string prefix=argv[1];
    Theory theory;auto p=bvar("p");auto proof=ProofSearch(theory).prove({{},implies(p,p)});CHECK(proof);
    save(prefix+"/theory.fst",serialize_theory(theory));save(prefix+"/identity.fsp",serialize(*proof));
    auto bad=*proof;bad.claim.conclusion=p;save(prefix+"/false.fsp",serialize(bad));
    auto ax_theory=theory.with_axiom("A",Term::truth(false));auto ax=make_cert(ax_theory,{{Rule::Axiom,{},{},"A"}},{{},Term::truth(false)});
    save(prefix+"/axiom.fst",serialize_theory(ax_theory));save(prefix+"/axiom.fsp",serialize(ax));
    namespace dt=Firestone::proof::dtt;
    save(prefix+"/identity.fsd",dt::serialize(dt::lam(dt::nat(),dt::var(0)),dt::pi(dt::nat(),dt::nat())));
}
