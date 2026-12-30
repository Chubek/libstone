#pragma once
#include <map>
#include <set>
#include <stdexcept>
namespace wetstone::temporal {
// Finite total transition systems; dead ends are interpreted as self loops.
class CTL {
    std::map<unsigned,std::set<unsigned>> edges;
    std::set<unsigned> states;
public:
    explicit CTL(std::map<unsigned,std::set<unsigned>> graph):edges(std::move(graph)){
        for(const auto& [n,es]:edges){states.insert(n);states.insert(es.begin(),es.end());}
        for(auto n:states)if(edges[n].empty())edges[n].insert(n);
    }
    const std::set<unsigned>& universe()const{return states;}
    std::set<unsigned> neg(const std::set<unsigned>& p)const{
        std::set<unsigned> r;for(auto n:states)if(!p.contains(n))r.insert(n);return r;
    }
    std::set<unsigned> ex(const std::set<unsigned>& p)const{
        std::set<unsigned> r;for(const auto& [n,es]:edges)for(auto m:es)if(p.contains(m)){r.insert(n);break;}return r;
    }
    std::set<unsigned> ax(const std::set<unsigned>& p)const{return neg(ex(neg(p)));}
    std::set<unsigned> until(const std::set<unsigned>& p,const std::set<unsigned>& q,bool all=false)const{
        std::set<unsigned> r;for(auto n:q)if(states.contains(n))r.insert(n);
        for(;;){auto next=all?ax(r):ex(r);auto old=r;for(auto n:next)if(p.contains(n))r.insert(n);if(old==r)return r;}
    }
    std::set<unsigned> ef(const std::set<unsigned>& p)const{return until(states,p);}
    std::set<unsigned> af(const std::set<unsigned>& p)const{return until(states,p,true);}
    std::set<unsigned> eg(const std::set<unsigned>& p)const{return neg(af(neg(p)));}
    std::set<unsigned> ag(const std::set<unsigned>& p)const{return neg(ef(neg(p)));}
};
}
