#ifndef EXTENS1BL_HPP
#define EXTENS1BL_HPP
#include "extens1bl.h"
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
namespace extens1bl {
class Error : public std::runtime_error {
public:
    ex1_status status;
    Error(ex1_status s,const char* message):std::runtime_error(message&&*message?message:ex1_status_name(s)),status(s){}
};
struct Tree {
    using List=std::vector<Tree>;
    using Map=std::map<std::string,Tree,std::less<>>;
    using Data=std::variant<std::monostate,bool,int64_t,double,std::string,List,Map>;
    Data data;
    // Copy an SDK result before the next evaluation. No interpreter object
    // or borrowed string survives the copy.
    static Tree copy(const ex1_tree& v){
        switch(v.value.type){
        case EX1_NIL:return {};
        case EX1_BOOL:return {v.value.as.boolean!=0};
        case EX1_I64:return {v.value.as.i64};
        case EX1_F64:return {v.value.as.f64};
        case EX1_STRING:return {std::string(v.value.as.string.data,v.value.as.string.size)};
        case EX1_LIST:{
            List a;a.reserve(v.count);
            for(size_t i=0;i<v.count;++i)a.push_back(copy(v.items[i]));
            return {std::move(a)};
        }
        case EX1_MAP:{
            Map a;
            for(size_t i=0;i<v.count;++i)a.emplace(std::string(v.keys[i].data,v.keys[i].size),copy(v.items[i]));
            return {std::move(a)};
        }
        }throw Error(EX1_TYPE,"unknown tree tag");
    }
};
class Registry {
    std::unique_ptr<ex1_registry,decltype(&ex1_registry_free)> ptr{ex1_registry_new(),&ex1_registry_free};
public:
    Registry(){if(!ptr)throw Error(EX1_MEMORY,"registry allocation failed");}
    Registry(Registry&&)=default;
    Registry& operator=(Registry&&)=default;
    const ex1_registry* get()const noexcept{return ptr.get();}
    void add(const ex1_function& f){
        auto rc=ex1_register(ptr.get(),&f);
        if(rc!=EX1_OK)throw Error(rc,ex1_registry_error(ptr.get()));
    }
    void add(const ex1_tree_function& f){
        auto rc=ex1_register_tree(ptr.get(),&f);
        if(rc!=EX1_OK)throw Error(rc,ex1_registry_error(ptr.get()));
    }
    size_t size()const noexcept{return ex1_registry_count(ptr.get());}
};
class Session {
    std::unique_ptr<ex1_session,decltype(&ex1_close)> ptr{nullptr,&ex1_close};
public:
    Session(const Registry& registry,ex1_language language){
        ex1_session* s=nullptr;
        auto rc=ex1_open(registry.get(),language,&s);
        if(rc!=EX1_OK)throw Error(rc,"session creation failed");
        ptr.reset(s);
    }
    Session(Session&&)=default;
    Session& operator=(Session&&)=default;
    Tree eval(std::string_view source,const std::string& type){
        const ex1_tree* result=nullptr;
        auto rc=ex1_eval_tree(ptr.get(),source.data(),source.size(),type.c_str(),&result);
        if(rc!=EX1_OK)throw Error(rc,ex1_error(ptr.get()));
        return Tree::copy(*result);
    }
    ex1_session* get()const noexcept{return ptr.get();}
};
}
#endif
