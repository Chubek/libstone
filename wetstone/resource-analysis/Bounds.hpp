#pragma once
#include "../utils/IR.hpp"
#include <functional>
namespace wetstone::resource {
struct Bound {std::optional<std::uint64_t> maximum;std::string reason;};
using Cost=std::function<std::optional<std::uint64_t>(const ir::Instruction&)>;
inline Bound maximum_path(const ir::Function& f,const Cost& cost){
    f.validate();std::set<ir::BlockId> active;std::map<ir::BlockId,std::optional<std::uint64_t>> cache;
    auto add=[](std::uint64_t a,std::uint64_t b)->std::optional<std::uint64_t>{if(b>UINT64_MAX-a)return {};return a+b;};
    std::function<std::optional<std::uint64_t>(ir::BlockId)> visit=[&](auto b)->std::optional<std::uint64_t>{
        if(cache.contains(b))return cache.at(b);
        if(!active.insert(b).second)return {};
        std::optional<std::uint64_t> total=0;std::uint64_t tail=0;
        for(const auto& i:f.block(b).instructions){auto c=cost(i);if(!c||!total){total={};break;}total=add(*total,*c);}
        for(auto s:f.successors(b)){auto v=visit(s);if(!v)total={};else tail=std::max(tail,*v);}
        if(total)total=add(*total,tail);
        active.erase(b);return cache[b]=total;
    };
    auto r=visit(f.entry);return {r,r?"acyclic CFG, caller-supplied instruction costs":"cycle, unknown cost or overflow"};
}
inline Bound instruction_count(const ir::Function& f){return maximum_path(f,[](const auto&){return std::optional<std::uint64_t>(1);});}
}
