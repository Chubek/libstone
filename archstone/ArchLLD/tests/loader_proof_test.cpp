#include "../src/embedding_internal.hpp"
#include <iostream>
#include <stdexcept>
using namespace archlld;
using namespace archlld::embed_detail;
#define CHECK(x) do { if(!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; return 1; } } while(false)
int main(int argc,char** argv){
    auto rejects=[](auto fn){try{fn();}catch(const std::exception&){return true;}return false;};
    archlld_prepared_image p;p.prepared=true;p.image.preferred_base=0x1000;
    p.image.regions.push_back({0x1000,4,0,{42,0,0,0}});
    p.image.fixups.push_back({0x1000,42,0,32,42,false,false,"test"});
    certify_image(p);verify_image(p);CHECK(p.proof_checked);
    CHECK(argc>=2);
    auto* context=archlld_open(argv[1]);CHECK(context);
    auto* space=archlld_space_new();CHECK(space);
    archlld_plan* plan=nullptr;
    CHECK(!archlld_prepared_image_plan(context,space,&p,"valid",&plan));CHECK(plan);
    archlld_plan_free(plan);plan=nullptr;
    auto invalid_plan=p;invalid_plan.image.regions[0].contents[0]=43;
    CHECK(archlld_prepared_image_plan(context,space,&invalid_plan,"invalid",&plan));
    CHECK(!plan&&archlld_space_version(space)==0);
    archlld_space_free(space);archlld_close(context);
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
