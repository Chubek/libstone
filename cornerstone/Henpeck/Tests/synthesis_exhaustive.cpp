#include "Algorithms/Synthesis/Exhaustive.hpp"
#include "Algorithms/Synthesis/GrammarText.hpp"
#include <iostream>
namespace s=henpeck::algorithms::synthesis;
namespace p=Firestone::proof;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    p::Theory t;
    auto b=p::Type::boolean();
    auto x=p::Term::free("x",b),r=p::Term::free("r",b);
    s::Query q{s::parse_grammar("((S Bool (A (not S))) (A Bool (x false S)))",{x}),{x},r,{{},p::equal(r,p::negate(x))}};
    auto result=s::cegis(t,q);
    CHECK(result.candidate&&result.proof&&result.candidate->depth()==2);
    auto optimal=s::certify_exhaustive(t,q,2,result.candidate,result.proof);
    CHECK(optimal.diagnostic.status==p::Status::Checked);
    CHECK(optimal.evidence.refutations.size()==2);
    CHECK(s::check_exhaustive(t,q,optimal.evidence).status==p::Status::Checked);
    auto forged=optimal.evidence;forged.refutations.erase(forged.refutations.begin());
    CHECK(s::check_exhaustive(t,q,forged).status==p::Status::Error);
    forged=optimal.evidence;
    forged.refutations.begin()->second.insert_or_assign(x,p::Integer(2));
    CHECK(s::check_exhaustive(t,q,forged).status==p::Status::Error);
    forged=optimal.evidence;forged.height=33;
    CHECK(s::check_exhaustive(t,q,forged).status==p::Status::ResourceLimit);
    auto no=s::certify_exhaustive(t,q,1);
    CHECK(no.diagnostic.status==p::Status::Checked&&!no.evidence.entire_grammar);
    CHECK(s::certify_exhaustive(t,q,2).diagnostic.status==p::Status::Unknown);
    q.grammar=s::parse_grammar("((S Bool (A (and U D))) (A Bool (x false S)) (U Bool (true (not U))) (D Bool (D)))",{x});
    auto finite=s::certify_exhaustive(t,q,1);
    CHECK(finite.diagnostic.status==p::Status::Checked&&finite.evidence.entire_grammar);
    CHECK(s::check_exhaustive(t,q,finite.evidence).status==p::Status::Checked);
    q.grammar=s::parse_grammar("((S Bool ((not A))) (A Bool (false)))",{x});
    auto shallow=s::certify_exhaustive(t,q,1);
    CHECK(shallow.diagnostic.status==p::Status::Checked&&!shallow.evidence.entire_grammar&&shallow.evidence.refutations.empty());
    auto exact=s::certify_exhaustive(t,q,2);
    CHECK(exact.diagnostic.status==p::Status::Checked&&exact.evidence.entire_grammar);
    q.grammar=s::parse_grammar("((S Bool (x false (not S))))",{x});
    forged=no.evidence;forged.entire_grammar=true;
    CHECK(s::check_exhaustive(t,q,forged).status==p::Status::Error);
    auto limited=p::Limits{};limited.nodes=2;
    CHECK(s::certify_exhaustive(t,q,2,{},{},{},{},limited).diagnostic.status==p::Status::ResourceLimit);
    auto i=p::Type::integer();auto y=p::Term::free("y",i),z=p::Term::free("z",i);
    s::Query iq{s::parse_grammar("((I Int (0 y)))",{y}),{y},z,{{},p::equal(z,p::integer(7))}};
    CHECK(s::certify_exhaustive(t,iq,2).diagnostic.status==p::Status::Checked);
    iq.specification.assumptions.insert(p::equal(y,p::integer(17)));
    std::vector<p::Values> samples{{{y,p::Integer(17)}}};
    CHECK(s::certify_exhaustive(t,iq,2,{},{},samples).diagnostic.status==p::Status::Checked);
    CHECK(s::certify_exhaustive(t,iq,2).diagnostic.status!=p::Status::Checked);
    std::cout<<"bounded and finite exhaustion, minimum height evidence replayed\n";
}
