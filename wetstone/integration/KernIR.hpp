#pragma once
#include "../queries/Datalog.hpp"
#include <kernir/model.hpp>
namespace wetstone::integration::kernir_adapter {
struct Facts {query::Database database;bool complete=true;};
// Binding references and AST ownership come directly from validated KernIR.
// This yields dependency queries between exports, not inferred C effects.
inline Facts analyze(const am8::kernir::Module& module,std::size_t budget=1000000){
    am8::kernir::verify(module);Facts out;
    auto spend=[&](){if(!budget){out.complete=false;return false;}--budget;return true;};
    std::map<std::uint32_t,std::set<std::string>> exported;
    for(const auto& d:module.dependencies){if(!spend())return out;out.database["include"].insert({d});}
    for(const auto& e:module.exports){if(!spend())return out;exported[e.node].insert(e.name);out.database["export"].insert({e.name,std::to_string(e.node),e.contract});}
    for(std::size_t n=0;n<module.nodes.size();++n){
        if(!spend())return out;const auto& node=module.nodes[n];auto id=std::to_string(n);
        out.database["node"].insert({id,node.kind});
        for(auto c:node.children){if(!spend())return out;out.database["child"].insert({id,std::to_string(c)});}
        if(node.declaration>=0)out.database["binding"].insert({id,std::to_string(node.declaration)});
    }
    for(const auto& e:module.exports){
        std::vector<std::uint32_t> todo{e.node};std::set<std::uint32_t> seen;
        while(!todo.empty()){
            if(!spend())return out;auto n=todo.back();todo.pop_back();if(!seen.insert(n).second)continue;
            const auto& node=module.nodes[n];if(node.declaration>=0){
                auto it=exported.find(static_cast<std::uint32_t>(node.declaration));
                if(it!=exported.end())for(const auto& target:it->second)out.database["references_export"].insert({e.name,target});
            }
            todo.insert(todo.end(),node.children.begin(),node.children.end());
        }
    }return out;
}
}
