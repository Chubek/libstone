#include <archcompute/compute.hpp>
#include <libproof/LibProof.hpp>
#include <stdexcept>
namespace archcompute {
namespace {
namespace p=Firestone::proof;
p::Term num(std::size_t v){return p::Term::number(p::Integer(std::to_string(v)));}
p::Term le(p::Term a,p::Term b){return p::binary(p::Op::Le,std::move(a),std::move(b));}
p::Judgment judgment(std::size_t off,std::size_t n,std::size_t total,std::size_t cap){
    // Local numerical claims: positive tile, fits the working buffer cap,
    // and lies in the logical workload. Global coverage is independently checked.
    return {{},p::conjunction(le(num(1),num(n)),p::conjunction(le(num(n),num(cap)),
        le(p::binary(p::Op::Add,num(off),num(n)),num(total))))};
}
}
std::string certify_tile(std::size_t off,std::size_t n,std::size_t total,std::size_t cap){
    auto j=judgment(off,n,total,cap);
    auto c=p::run_tactic(p::finite_tactic(),p::Theory{},j);
    if(!c||!p::Kernel().check(p::Theory{},*c))throw std::runtime_error("tile arithmetic proof failed");
    return p::serialize(*c);
}
bool verify_tile(std::size_t off,std::size_t n,std::size_t total,std::size_t cap,std::string_view wire){
    try{if(wire.size()>1u<<20)return false;auto c=p::deserialize(wire);
        return c.claim==judgment(off,n,total,cap)&&static_cast<bool>(p::Kernel().check(p::Theory{},c));}
    catch(...){return false;}
}
}
