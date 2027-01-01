#include <archcompute/compute.hpp>
#include <libproof/LibProof.hpp>
#include <limits>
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
p::Judgment dag_judgment(const Program& program,const Plan& plan,std::size_t budget){
    program.validate();
    // Limit expression depth and verification work independently of the general
    // planner limits. These are arithmetic certificates, not resource proofs.
    if(program.nodes.size()>128||plan.tiles.size()>128)throw std::invalid_argument("DAG proof size limit");
    auto claim=p::Term::truth(true);
    auto add=[&](p::Term t){claim=p::conjunction(std::move(claim),std::move(t));};
    std::size_t bytes=0, pos=0;
    for(std::size_t i=0;i<program.nodes.size();++i){
        const auto& n=program.nodes[i];
        if(n.count>(std::numeric_limits<std::size_t>::max()-bytes)/sizeof(Word))throw std::invalid_argument("DAG buffer overflow");
        bytes+=n.count*sizeof(Word);
        if(n.op==AC_INPUT)continue;
        add(le(num(n.left+1),num(i)));
        if(n.op!=AC_SUM)add(le(num(n.right+1),num(i)));
        const auto total=program.nodes[n.left].count;
        std::size_t off=0;
        while(pos<plan.tiles.size()&&plan.tiles[pos].node==i){
            const auto& t=plan.tiles[pos++];
            // Validate before integer arithmetic; include equalities in the claim.
            if(t.offset!=off||!t.count||t.count>total-off)throw std::invalid_argument("invalid DAG partition");
            add(le(num(off),num(t.offset)));
            add(le(num(t.offset),num(off)));
            add(le(num(1),num(t.count)));
            off+=t.count;
            add(le(num(off),num(total)));
        }
        add(le(num(total),num(off)));
        if(off!=total)throw std::invalid_argument("incomplete DAG partition");
    }
    if(pos!=plan.tiles.size())throw std::invalid_argument("misordered DAG partition");
    add(le(num(bytes),num(budget)));
    return {{},std::move(claim)};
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
std::string certify_dag_constraints(const Program& program,const Plan& plan,std::size_t budget){
    auto j=dag_judgment(program,plan,budget);
    auto c=p::run_tactic(p::finite_tactic(),p::Theory{},j);
    if(!c||!p::Kernel().check(p::Theory{},*c))throw std::runtime_error("DAG constraint proof failed");
    auto wire=p::serialize(*c);
    if(wire.size()>1u<<20)throw std::runtime_error("DAG proof size limit");
    return wire;
}
bool verify_dag_constraints(const Program& program,const Plan& plan,std::size_t budget,std::string_view wire){
    try{
        if(wire.size()>1u<<20)return false;
        auto c=p::deserialize(wire);
        return c.claim==dag_judgment(program,plan,budget)&&static_cast<bool>(p::Kernel().check(p::Theory{},c));
    }catch(...){return false;}
}
}
