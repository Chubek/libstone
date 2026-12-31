#include "../src/embedding_internal.hpp"
#include <iostream>
#include <stdexcept>
using namespace archlld;
using namespace archlld::embed_detail;
#define CHECK(x) do { if(!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; return 1; } } while(false)
int main(){
    auto rejects=[](auto fn){try{fn();}catch(const std::exception&){return true;}return false;};
    archlld_prepared_image p;p.prepared=true;p.image.preferred_base=0x1000;
    p.image.regions.push_back({0x1000,4,0,{42,0,0,0}});
    p.image.fixups.push_back({0x1000,42,0,32,42,false,false,"test"});
    certify_image(p);verify_image(p);CHECK(p.proof_checked);
    auto duplicate=p;duplicate.image.fixups.push_back(duplicate.image.fixups[0]);
    duplicate.fixup_proofs.push_back(duplicate.fixup_proofs[0]);
    CHECK(rejects([&]{verify_image(duplicate);}));
    CHECK(rejects([&]{certify_image(duplicate);}));CHECK(!duplicate.proof_checked);
    auto oversized=p;oversized.image.regions[0].contents.push_back(0);
    CHECK(rejects([&]{verify_image(oversized);}));
    CHECK(rejects([&]{certify_image(oversized);}));CHECK(!oversized.proof_checked);
    auto tampered=p;tampered.image.regions[0].contents[0]=43;
    CHECK(rejects([&]{verify_image(tampered);}));
    auto crossing=p;crossing.image.fixups[0].address=0x1001;
    CHECK(rejects([&]{certify_image(crossing);}));
    certify_image(p);verify_image(p);CHECK(p.layout_proofs.size()==1&&p.fixup_proofs.size()==1);
    std::cout<<"loader evidence hardening passed\n";
}
