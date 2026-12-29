#include "Algorithms/SymbolicExecution/Termination.hpp"
#include <iostream>
namespace a=henpeck::algorithms::symbolic_execution;
namespace p=Firestone::proof;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    using a::Command;
    p::Theory t;
    auto n=p::Term::free("n",p::Type::integer()),m=p::Term::free("m",p::Type::integer());
    auto zero=p::integer(0),one=p::integer(1),nn=p::binary(p::Op::Le,zero,n);
    auto guard=p::binary(p::Op::Lt,zero,n);auto dec=Command::assign(n,p::binary(p::Op::Sub,n,one));
    a::Program program{{n},nn,Command::loop(guard,nn,dec),p::equal(n,zero)};
    a::Rankings ranks{{{}, {n}}};
    auto r=a::verify_total(t,program,ranks);
    if(r.diagnostic.status!=p::Status::Checked)std::cerr<<r.diagnostic.message<<"\n";
    CHECK(r.diagnostic.status==p::Status::Checked);
    CHECK(a::check_total(t,program,ranks,r.certificates).status==p::Status::Checked);
    CHECK(a::check_total(t,program,{},r.certificates).status==p::Status::Error);
    auto bad=ranks;bad[{0}]={n};CHECK(a::check_total(t,program,bad,r.certificates).status==p::Status::Error);
    bad=ranks;bad[{}]={p::unary(p::Op::Neg,n)};CHECK(a::check_total(t,program,bad,r.certificates).status!=p::Status::Checked);
    auto found=a::discover_total(t,program);
    CHECK(found.diagnostic.status==p::Status::Checked);
    auto tight=p::Limits{};
    a::detail::Executor planner(t,program,tight,{},&ranks);
    (void)planner.run(a::Mode::Paths);
    tight.steps=planner.steps_used();
    CHECK(a::check_total(t,program,ranks,r.certificates,tight).status==p::Status::ResourceLimit);
    CHECK(a::check_total(t,program,{{{}, {}}},r.certificates).status==p::Status::Error);
    auto divergent=program;divergent.code=Command::loop(guard,nn,Command::skip());
    CHECK(a::verify_total(t,divergent,ranks).diagnostic.status!=p::Status::Checked);
    auto forged=r.certificates;forged.pop_back();
    CHECK(a::check_total(t,program,ranks,forged).status==p::Status::Error);
    // Outer and inner ranking obligations cannot be omitted. Inner loop
    // decreases m; outer iteration first resets m, then decreases n.
    auto mm=p::binary(p::Op::Le,zero,m);
    auto inv=p::conjunction(nn,mm);
    auto inner=Command::loop(p::binary(p::Op::Lt,zero,m),mm,Command::assign(m,p::binary(p::Op::Sub,m,one)));
    a::Program nested{{n,m},inv,Command::loop(guard,inv,Command::sequence({Command::assign(m,n),inner,dec})),p::negate(guard)};
    a::Rankings both{{{}, {n}},{{0,1},{m}}};
    auto nr=a::verify_total(t,nested,both);
    if(nr.diagnostic.status!=p::Status::Checked)std::cerr<<nr.diagnostic.message<<"\n";
    CHECK(nr.diagnostic.status==p::Status::Checked);
    both.erase({0,1});CHECK(a::check_total(t,nested,both,nr.certificates).status==p::Status::Error);

    // The rank must stay nonnegative even when the counter is positive.
    // A shifted distance from the guard works with a single discovery trial.
    auto ten=p::integer(10),below=p::binary(p::Op::Lt,n,ten),at_most=p::binary(p::Op::Le,n,ten);
    auto inc=Command::assign(n,p::binary(p::Op::Add,n,one));
    a::Program up{{n},at_most,Command::loop(below,at_most,inc),p::equal(n,ten)};
    auto shifted=a::discover_total(t,up,1);
    if(shifted.diagnostic.status!=p::Status::Checked)std::cerr<<shifted.diagnostic.message<<"\n";
    CHECK(shifted.diagnostic.status==p::Status::Checked);
    CHECK(shifted.rankings.at({})==std::vector<p::Term>{p::binary(p::Op::Sub,ten,n)});
    CHECK(a::check_total(t,up,shifted.rankings,shifted.certificates).status==p::Status::Checked);
    auto reset=p::Term::free("reset",n.type());
    auto reset_ok=p::binary(p::Op::Le,zero,reset);
    auto m_positive=p::binary(p::Op::Lt,zero,m);
    auto dec_m=Command::assign(m,p::binary(p::Op::Sub,m,one));
    auto body=Command::branch(m_positive,dec_m,Command::sequence({dec,Command::assign(m,reset)}));
    a::Program lex{{n,m,reset},p::conjunction(inv,reset_ok),Command::loop(guard,inv,body),p::negate(guard)};
    auto pair=a::discover_total(t,lex,4);
    if(pair.diagnostic.status!=p::Status::Checked)std::cerr<<pair.diagnostic.message<<"\n";
    CHECK(pair.diagnostic.status==p::Status::Checked);
    CHECK((pair.rankings.at({})==std::vector<p::Term>{n,m}));
    CHECK(a::check_total(t,lex,pair.rankings,pair.certificates).status==p::Status::Checked);
    std::cout<<"total correctness, rank discovery and nested call coverage passed\n";
}
