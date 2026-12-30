#pragma once
#include "../Solvers/Engine.hpp"
namespace henpeck::logics {
namespace fp=Firestone::proof;
// A resource contract is a bounded multiset of nonnegative mathematical
// integer quantities, not a coercion of linear logic to ordinary HOL.
// A caller proves consumption <= available and exact balance for each kind.
struct Resource {std::string name;fp::Term available, consumed, remaining;};
inline std::vector<fp::Judgment> resource_obligations(const fp::Context& pre,const std::vector<Resource>& resources,fp::Limits limits={}) {
    fp::Budget b(limits);std::set<std::string> seen;std::vector<fp::Judgment> out;
    auto le=[](fp::Term a,fp::Term c){return fp::binary(fp::Op::Le,std::move(a),std::move(c));};
    auto add=[&](fp::Term p){b.tick();fp::bounded(out.size()<limits.nodes,"resource obligation limit");out.push_back({pre,std::move(p)});};
    for(const auto& r:resources){fp::check_name(r.name);fp::require(seen.insert(r.name).second,"duplicate resource kind");
        fp::require(r.available.type()==fp::Type::integer()&&r.consumed.type()==fp::Type::integer()&&r.remaining.type()==fp::Type::integer(),"resource quantity must be Int");
        add(le(fp::integer(0),r.available));add(le(fp::integer(0),r.consumed));add(le(fp::integer(0),r.remaining));
        add(le(r.consumed,r.available));auto sum=fp::binary(fp::Op::Add,r.consumed,r.remaining);
        // Split exact equality into two affine bounds (the kernel's linear
        // rule is a strict contradiction rule for inequality conclusions).
        add(le(sum,r.available));add(le(r.available,sum));
    }return out;
}
// Separation of mathematical half-open intervals. No physical memory,
// allocation, provenance, C pointer wrapping or frame rule is inferred.
struct Region {fp::Term start,size;};
inline std::vector<fp::Judgment> region_obligations(const fp::Context& assumptions,const std::vector<Region>& regions,fp::Limits limits={}) {
    fp::Budget b(limits);std::vector<fp::Judgment> out;
    auto le=[](fp::Term a,fp::Term c){return fp::binary(fp::Op::Le,std::move(a),std::move(c));};
    auto add=[&](fp::Term p){b.tick();fp::bounded(out.size()<limits.nodes,"region obligation limit");out.push_back({assumptions,std::move(p)});};
    for(const auto& r:regions){fp::require(r.start.type()==fp::Type::integer()&&r.size.type()==fp::Type::integer(),"region coordinate must be Int");add(le(fp::integer(0),r.start));add(le(fp::integer(0),r.size));}
    for(std::size_t i=0;i<regions.size();++i)for(std::size_t j=i+1;j<regions.size();++j){
        const auto& a=regions[i];const auto& c=regions[j];auto end_a=fp::binary(fp::Op::Add,a.start,a.size),end_c=fp::binary(fp::Op::Add,c.start,c.size);
        add(fp::disjunction(fp::equal(a.size,fp::integer(0)),fp::disjunction(fp::equal(c.size,fp::integer(0)),fp::disjunction(le(end_a,c.start),le(end_c,a.start)))));
    }
    return out;
}
}
