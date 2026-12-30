#pragma once
#include "Flow.hpp"
#include <map>
#include <functional>

namespace press {
// Engine-independent command effects; not a TeX scanner or macro expander.
using Value=std::variant<Q,std::string,Box>;
struct Group{std::map<std::string,std::optional<Value>> restore;};
struct Event{
    enum class Kind{Shipout,ExternalWrite} kind;
    Box page;
    std::string channel,payload;
};
struct Machine {
    std::map<std::string,Value> registers;
    std::vector<Group> groups;
    Inline inline_list;
    Block block_list;
    std::vector<Event> events;
    void begin(Limits l={}){bounded(groups.size()<l.depth,"group depth limit");groups.emplace_back();}
    void end(){
        require(!groups.empty(),"group underflow");
        for(auto& p:groups.back().restore){if(p.second)registers.insert_or_assign(p.first,*p.second);else registers.erase(p.first);}
        groups.pop_back();
    }
    void assign(std::string key,Value value,bool global=false,Limits l={}){
        require(!key.empty(),"empty register name");
        bounded(key.size()<=l.bytes,"register name limit");
        if(auto*s=std::get_if<std::string>(&value))bounded(s->size()<=l.bytes,"register value limit");
        if(auto*b=std::get_if<Box>(&value))b->validate(l);
        bounded(registers.count(key)||registers.size()<l.items,"register count limit");
        if(global){for(auto& g:groups)g.restore.erase(key);}
        else if(!groups.empty()){
            auto& g=groups.back().restore;
            if(!g.count(key)){
                bounded(g.size()<l.items,"group restore limit");
                auto it=registers.find(key);g.emplace(key,it==registers.end()?std::optional<Value>{}:std::optional<Value>{it->second});
            }
        }
        registers.insert_or_assign(std::move(key),std::move(value));
    }
    void ship(Box page,Limits l={}){
        page.validate(l);bounded(events.size()<l.items,"event limit");
        events.push_back({Event::Kind::Shipout,std::move(page),{},{}});
    }
    void write(std::string channel,std::string bytes,Limits l={}){
        bounded(events.size()<l.items&&channel.size()<=l.bytes&&bytes.size()<=l.bytes,"write event limit");
        events.push_back({Event::Kind::ExternalWrite,{},std::move(channel),std::move(bytes)});
    }
};
using Command=std::function<void(Machine&,Limits)>;
// State publication is atomic on failure. External effects are recorded;
// the caller decides how/when to dispatch them. Callbacks are trusted host code.
inline Machine run(Machine state,const std::vector<Command>& commands,Limits l={}){
    bounded(commands.size()<=l.items,"command count limit");
    for(auto& cmd:commands){require(bool(cmd),"empty command");cmd(state,l);}return state;
}
}
