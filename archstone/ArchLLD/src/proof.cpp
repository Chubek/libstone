#include <archlld/proof.hpp>
#include <libproof/LibProof.hpp>
#include <stdexcept>
namespace archlld {
namespace {
namespace p=Firestone::proof;
p::Term num(std::uint64_t v){return p::Term::number(p::Integer(std::to_string(v)));}
p::Term signed_num(std::int64_t v){return p::Term::number(p::Integer(std::to_string(v)));}
p::Term le(p::Term a,p::Term b){return p::binary(p::Op::Le,std::move(a),std::move(b));}
p::Term land(p::Term a,p::Term b){return p::conjunction(std::move(a),std::move(b));}
p::Judgment relocation(const RelocationClaim& c){
    if(!c.bits||c.bits>64)throw std::invalid_argument("invalid relocation field width");
    p::Integer modulus(1);for(unsigned i=0;i<c.bits;++i)modulus*=p::Integer(2);
    p::Integer enc(std::to_string(c.encoded));
    if(enc>=modulus)throw std::invalid_argument("noncanonical encoded field");
    const auto half=modulus/p::Integer(2);
    auto interpreted=c.is_signed&&enc>=half?enc-modulus:enc;
    auto lower=p::Term::number(c.is_signed?-half:p::Integer(0));
    auto upper=p::Term::number((c.is_signed?half:modulus)-p::Integer(1));
    auto v=p::binary(p::Op::Add,num(c.symbol),signed_num(c.addend));
    if(c.pc_relative)v=p::binary(p::Op::Sub,v,num(c.place));
    return {{},land(p::equal(v,p::Term::number(interpreted)),land(le(lower,v),le(v,upper)))};
}
p::Judgment layout(const LayoutClaim& c){
    if(!c.alignment||(c.alignment&(c.alignment-1)))throw std::invalid_argument("invalid layout alignment");
    auto start=num(c.start),end=num(c.end);
    auto aligned=p::equal(start,p::binary(p::Op::Mul,num(c.alignment),num(c.start/c.alignment)));
    auto extent=p::equal(end,p::binary(p::Op::Add,start,num(c.size)));
    return {{},land(aligned,land(extent,le(num(c.prior_end),start)))};
}
std::string prove(const p::Judgment& j){
    auto cert=p::run_tactic(p::finite_tactic(),p::Theory{},j);
    if(!cert||cert->claim!=j||!p::Kernel().check(p::Theory{},*cert))
        throw std::runtime_error("ArchLLD arithmetic claim was not proved");
    return p::serialize(*cert);
}
bool verify(const p::Judgment& j,std::string_view wire){
    auto cert=p::deserialize(wire);
    return cert.claim==j && static_cast<bool>(p::Kernel().check(p::Theory{},cert));
}
}
std::string prove_relocation(const RelocationClaim& c){return prove(relocation(c));}
bool verify_relocation(const RelocationClaim& c,std::string_view wire){try{return verify(relocation(c),wire);}catch(...){return false;}}
std::string prove_layout(const LayoutClaim& c){return prove(layout(c));}
bool verify_layout(const LayoutClaim& c,std::string_view wire){try{return verify(layout(c),wire);}catch(...){return false;}}
}
