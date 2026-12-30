#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>
#include <stdexcept>
namespace wetstone::concurrency {
struct Event {unsigned thread;std::string object;enum Kind {Acquire,Release,Read,Write,AtomicRead,AtomicWrite} kind;};
struct Report {std::set<std::pair<std::string,std::string>> order;std::set<std::string> cycles;std::set<std::string> possible_races;bool balanced=true;};
inline Report analyze(const std::vector<Event>& events){
    Report out;std::map<unsigned,std::set<std::string>> held;
    struct Access {unsigned thread;bool writes,atomic;std::set<std::string> locks;};
    std::map<std::string,std::vector<Access>> accesses;
    for(const auto& e:events){
        auto& locks=held[e.thread];
        if(e.kind==Event::Acquire){for(const auto& l:locks)out.order.emplace(l,e.object);if(!locks.insert(e.object).second)out.balanced=false;}
        else if(e.kind==Event::Release){if(!locks.erase(e.object))out.balanced=false;}
        else {
            bool w=e.kind==Event::Write||e.kind==Event::AtomicWrite,a=e.kind==Event::AtomicRead||e.kind==Event::AtomicWrite;
            for(const auto& old:accesses[e.object])if(old.thread!=e.thread&&(w||old.writes)&&!(a&&old.atomic)){
                bool common=false;for(const auto& l:locks)common|=old.locks.contains(l);
                if(!common)out.possible_races.insert(e.object);
            }
            accesses[e.object].push_back({e.thread,w,a,locks});
        }
    }
    for(const auto& [t,l]:held)if(!l.empty())out.balanced=false;
    std::map<std::string,std::set<std::string>> adj;
    for(const auto& [a,b]:out.order)adj[a].insert(b);
    for(const auto& [a,edges]:adj){std::vector<std::string> stack(edges.begin(),edges.end());std::set<std::string> seen;
        while(!stack.empty()){auto b=stack.back();stack.pop_back();if(b==a){out.cycles.insert(a);break;}if(!seen.insert(b).second)continue;
            if(auto it=adj.find(b);it!=adj.end())stack.insert(stack.end(),it->second.begin(),it->second.end());}}
    return out;
}
}
