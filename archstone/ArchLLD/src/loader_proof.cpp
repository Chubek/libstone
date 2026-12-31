#include "embedding_internal.hpp"
#include <set>
namespace archlld::embed_detail {
namespace {
RelocationClaim claim(const loader::Fixup& f){
    return {f.symbol,f.address,f.addend,f.bits,f.pc_relative,f.is_signed,f.encoded};
}
bool field_matches(const loader::Image& image,const loader::Fixup& f){
    if(f.bits!=32&&f.bits!=64&&f.bits!=8&&f.bits!=16)return false;
    unsigned width=f.bits/8;
    for(auto& region:image.regions){
        if(f.address<region.address)continue;
        auto offset=f.address-region.address;
        if(offset<=region.size&&width<=region.size-offset&&
           offset<=region.contents.size()&&width<=region.contents.size()-offset)
            return archbfo::read(region.contents,offset,width,archbfo::Endian::little)==f.encoded;
    }
    return false;
}
}
void certify_image(archlld_prepared_image& p){
    archbfo::require(p.prepared,"inspection does not have prepared-image proofs");
    archbfo::require(p.image.fixups.size()<=100000,"loader proof count limit");
    // Keep an unsuccessful attempt from leaving partial or stale evidence.
    p.proof_checked=false;p.layout_proofs.clear();p.fixup_proofs.clear();
    size_t total=0;uint64_t prior=p.image.preferred_base;
    auto budget=[&](size_t n){archbfo::require(n<=(128u<<20)-total,"loader certificate byte budget");total+=n;};
    std::set<uint64_t> patched;
    for(auto& region:p.image.regions){
        archbfo::require(region.contents.size()<=region.size,"loader region contents exceed size");
        auto end=archbfo::add(region.address,region.size);LayoutClaim q{region.address,region.size,end,1,prior};
        auto proof=prove_layout(q);budget(proof.size());archbfo::require(verify_layout(q,proof),"loader layout proof rejected");
        p.layout_proofs.push_back({q,std::move(proof)});prior=end;
    }
    for(auto& f:p.image.fixups){
        archbfo::require(field_matches(p.image,f),"loader evidence disagrees with final field");
        for(unsigned b=0;b<f.bits/8;++b)archbfo::require(patched.insert(archbfo::add(f.address,b)).second,"duplicate loader fixup claim");
        auto q=claim(f);auto proof=prove_relocation(q);budget(proof.size());
        archbfo::require(verify_relocation(q,proof),"loader relocation proof rejected");
        p.fixup_proofs.push_back(std::move(proof));
    }
    p.proof_checked=true;
}
void verify_image(const archlld_prepared_image& p){
    archbfo::require(p.proof_checked&&p.layout_proofs.size()==p.image.regions.size()&&p.fixup_proofs.size()==p.image.fixups.size(),"loader image has no complete local evidence");
    uint64_t prior=p.image.preferred_base;
    for(size_t n=0;n<p.image.regions.size();++n){
        auto& r=p.image.regions[n];auto& l=p.layout_proofs[n];auto end=archbfo::add(r.address,r.size);
        archbfo::require(r.contents.size()<=r.size,"loader region contents exceed size");
        LayoutClaim q{r.address,r.size,end,1,prior};
        archbfo::require(verify_layout(q,l.certificate),"loader layout evidence mismatch");prior=end;
    }
    std::set<uint64_t> patched;
    for(size_t n=0;n<p.image.fixups.size();++n){
        auto& f=p.image.fixups[n];archbfo::require(field_matches(p.image,f)&&verify_relocation(claim(f),p.fixup_proofs[n]),"loader fixup evidence mismatch");
        for(unsigned b=0;b<f.bits/8;++b)archbfo::require(patched.insert(archbfo::add(f.address,b)).second,"duplicate loader fixup claim");
    }
}
}
