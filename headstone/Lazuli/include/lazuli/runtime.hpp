#ifndef LAZULI_RUNTIME_HPP
#define LAZULI_RUNTIME_HPP
#include "directives.hpp"
#include "value.hpp"
#include <atomic>
#include <functional>
#include <map>
#include <set>
namespace lazuli {
enum class Capability { Filesystem, Process, Environment, Clock, Network, Random, Native };
struct Limits {
    std::size_t max_source=1024*1024, max_steps=1000000, max_depth=256,
        max_collection=100000, max_objects=100000, max_output=1024*1024, max_stack=65536, max_integer_bits=65536;
};
struct Options {
    Limits limits{};
    std::set<Capability> capabilities;
    std::function<void(std::string_view)> output;
    const std::atomic_bool* cancel{};
    std::vector<std::string> load_paths;
    DirectiveRegistry directives;
};
class Registry;
class NativeContext {
public:
    virtual ~NativeContext()=default;
    virtual Value invoke(const Value& receiver,std::string_view method,const std::vector<Value>& args={},const Value& block={})=0;
    virtual Value yield(const Value& block,const std::vector<Value>& args={})=0;
    virtual Value constant(std::string_view name)=0;
    virtual void emit(std::string_view text)=0;
    virtual void tick()=0;
    virtual bool capability(Capability capability)const noexcept=0;
    virtual bool require(std::string_view feature)=0;
    virtual const Limits& limits()const noexcept=0;
    virtual std::size_t collect_garbage(){return 0;}
    // Optional explicit top-level evaluator for providers such as ERB. Hash
    // locals request an isolated top-level local scope, not caller Binding.
    virtual Value evaluate_toplevel(std::string_view,const Value& ={}){
        throw Error("top-level evaluation unavailable","NotImplementedError");
    }
};
using NativeFunction=std::function<Value(NativeContext&,const Value&,const std::vector<Value>&,const Value&)>;
class Registry {
public:
    using Feature=std::function<void(Registry&)>;
    using Methods=std::map<std::string,NativeFunction,std::less<>>;
private:
    std::map<std::string,Methods,std::less<>> methods_;
    Methods globals_;
    std::map<std::string,Value,std::less<>> constants_;
    std::map<std::string,Feature,std::less<>> features_;
public:
    void method(std::string cls,std::string name,NativeFunction fn){
        if(cls.empty()||name.empty()||!fn)throw Error("invalid native method registration");
        if(!methods_[std::move(cls)].emplace(std::move(name),std::move(fn)).second)throw Error("duplicate native method");
    }
    void global(std::string name,NativeFunction fn){
        if(name.empty()||!fn||!globals_.emplace(std::move(name),std::move(fn)).second)throw Error("invalid or duplicate global method");
    }
    void constant(std::string name,Value value){
        if(name.empty()||!constants_.emplace(std::move(name),std::move(value)).second)throw Error("duplicate or invalid constant");
    }
    void feature(std::string name,Feature fn){
        if(name.empty()||!fn||!features_.emplace(std::move(name),std::move(fn)).second)throw Error("invalid or duplicate feature");
    }
    const NativeFunction* find_method(std::string_view cls,std::string_view name)const{
        auto c=methods_.find(cls);if(c==methods_.end())return nullptr;
        auto m=c->second.find(name);return m==c->second.end()?nullptr:&m->second;
    }
    const NativeFunction* find_global(std::string_view name)const{auto m=globals_.find(name);return m==globals_.end()?nullptr:&m->second;}
    const Value* find_constant(std::string_view name)const{auto i=constants_.find(name);return i==constants_.end()?nullptr:&i->second;}
    const Feature* find_feature(std::string_view name)const{auto i=features_.find(name);return i==features_.end()?nullptr:&i->second;}
    bool load(std::string_view feature){
        auto* fn=find_feature(feature);if(!fn)return false;auto next=*this;auto copy=*fn;copy(next);*this=std::move(next);return true;
    }
    std::vector<std::string> method_names(std::string_view cls)const {
        std::vector<std::string> out;auto c=methods_.find(cls);if(c!=methods_.end())for(auto& [n,f]:c->second)out.push_back(n);
        return out;
    }
    std::vector<std::string> global_names()const{std::vector<std::string> out;for(auto& [n,f]:globals_)out.push_back(n);return out;}
    std::vector<std::string> constant_names()const{std::vector<std::string> out;for(auto& [n,v]:constants_)out.push_back(n);return out;}
    std::vector<std::string> feature_names()const{std::vector<std::string> out;for(auto& [n,f]:features_)out.push_back(n);return out;}
};
inline void arity(const std::vector<Value>& args,std::size_t min,std::size_t max){
    if(args.size()<min||args.size()>max)throw Error("wrong number of arguments (given "+std::to_string(args.size())+", expected "+std::to_string(min)+(min==max?"":".."+std::to_string(max))+")","ArgumentError");
}
inline void require_capability(const NativeContext& ctx,Capability cap){
    if(!ctx.capability(cap))throw Error("host capability not granted","SecurityError");
}
}
#endif
