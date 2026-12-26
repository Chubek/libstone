#pragma once
#include "Symbol.hpp"
namespace Firestone::proof {
// Preflight for monomorphic simple constructor argument types (not an admission
// rule for DTT). Recursive occurrences in any function domain are forbidden.
inline bool contains_sort(const Type& type,const std::string& name,Budget& b){
    b.tick();if(type.kind()==Sort::Named&&type.name()==name)return true;
    for(const auto& t:type.children())if(contains_sort(t,name,b))return true;
    return false;
}
inline bool strictly_positive(const Type& type,const std::string& recursive,Budget& b){
    b.tick();
    if(type.kind()==Sort::Arrow)
        return !contains_sort(type.children()[0],recursive,b)&&strictly_positive(type.children()[1],recursive,b);
    return true;
}
inline bool check_constructor_positivity(const std::vector<Type>& arguments,const std::string& recursive,Limits limits={}){
    check_name(recursive);Budget b(limits);
    for(const auto& a:arguments)if(!strictly_positive(a,recursive,b))return false;
    return true;
}
}
