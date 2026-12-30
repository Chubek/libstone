#ifndef LAZULI_VM_HPP
#define LAZULI_VM_HPP
#include "bytecode.hpp"
#include "runtime.hpp"
#include "frontend.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace lazuli {
namespace vm_detail {
enum class Visibility { Public, Private, Protected };
struct Scope {
    std::shared_ptr<Scope> parent;
    std::map<std::string,Value,std::less<>> values;
    Visibility default_visibility{Visibility::Public};
    Value* find(std::string_view key){
        auto it=values.find(key);if(it!=values.end())return &it->second;
        return parent?parent->find(key):nullptr;
    }
    const Value* find(std::string_view key) const {
        auto it=values.find(key);if(it!=values.end())return &it->second;
        return parent?parent->find(key):nullptr;
    }
    void assign(std::string key,Value value){
        if(auto* old=find(key))*old=std::move(value);
        else values.emplace(std::move(key),std::move(value));
    }
};
struct Frame {
    std::shared_ptr<const Program> program;
    std::shared_ptr<Scope> scope;
    Value self, block;
    std::string lexical_class, owner, method;
    std::vector<Value> arguments;
    std::uint64_t return_target{}, break_target{}, next_target{};
};
struct Closure {
    std::shared_ptr<const Program> program;
    std::size_t function{};
    Frame captured;
    bool lambda{};
    std::uint64_t call_break_target{};
};
struct Method {
    std::shared_ptr<const Program> program;
    std::size_t function{};
    std::string lexical_class;
    std::optional<std::string> accessor;
    bool writer{};
    Visibility visibility{Visibility::Public};
};
struct ClassData {
    Value ref;
    std::string parent;
    std::vector<std::string> includes, prepends, extends;
    std::map<std::string,Method,std::less<>> methods,singletons;
    std::set<std::string,std::less<>> undefined_methods,undefined_singletons;
    std::map<std::string,Value,std::less<>> class_vars;
};
struct Control {
    enum class Kind { Return, Break, Next } kind;
    std::uint64_t target{};
    Value value;
};
struct LimitError: Error {
    explicit LimitError(std::string msg):Error(std::move(msg),"RuntimeError"){}
};
inline std::string symbol_name(const Value& v) {
    if(!v.is_string()&&!v.is_symbol())throw Error("expected Symbol or String","TypeError");
    return v.as_string();
}
inline std::string normalize_feature(std::string_view name) {
    if(name.ends_with(".rb"))name.remove_suffix(3);
    return std::string(name);
}
} // namespace vm_detail

/// One interpreter owns its globals, top-level local scope, class table,
/// native registry, execution counters and cancellation state. It is not a
/// concurrently callable object; separate instances are independent.
class Interpreter final:public NativeContext {
    using Scope=vm_detail::Scope;
    using Frame=vm_detail::Frame;
    using ClassData=vm_detail::ClassData;
    using Method=vm_detail::Method;
    using Closure=vm_detail::Closure;
    using Control=vm_detail::Control;
    using Visibility=vm_detail::Visibility;
    Heap heap_; // declared first so roots are released before collection at teardown
    Registry registry_;
    Options options_;
    std::shared_ptr<Scope> top_=std::make_shared<Scope>();
    Value main_=Value::instance("Object");
    std::map<std::string,Value,std::less<>> constants_,globals_;
    std::map<std::string,ClassData,std::less<>> classes_;
    std::set<std::string,std::less<>> loaded_,loading_;
    std::unordered_map<const Object*,std::weak_ptr<Closure>> closures_;
    Frame* active_{};
    std::size_t steps_{},depth_{},output_size_{};
    std::uint64_t next_target_{1};
    bool evaluating_{};
    std::uint64_t target(){
        if(next_target_==std::numeric_limits<std::uint64_t>::max())throw vm_detail::LimitError("control token limit");
        return next_target_++;
    }
    BytecodeLimits bytecode_limits() const {
        BytecodeLimits l;
        l.stack=std::min<std::size_t>(l.stack,options_.limits.max_stack);
        l.nesting=std::min(l.nesting,options_.limits.max_depth);
        return l;
    }
    struct Depth {
        Interpreter& vm;
        explicit Depth(Interpreter& v):vm(v){
            if(vm.depth_>=vm.options_.limits.max_depth)throw vm_detail::LimitError("call depth limit exceeded");
            ++vm.depth_;
        }
        ~Depth(){--vm.depth_;}
    };
    struct Active {
        Interpreter& vm;Frame* previous;
        Active(Interpreter& v,Frame& f):vm(v),previous(v.active_){vm.active_=&f;}
        ~Active(){vm.active_=previous;}
    };
    void remember(const Value& v,bool =false) {
        if(!v.is_object())return;
        auto obj=v.ptr();
        if(obj->items.size()>options_.limits.max_collection||obj->entries.size()>options_.limits.max_collection||
           obj->ivars.size()>options_.limits.max_collection)
            throw vm_detail::LimitError("collection size limit exceeded");
    }
    void declare(std::shared_ptr<Scope>& scope,const Function& fn,bool capture) {
        for(auto& name:fn.locals){
            if(capture&&scope->find(name))continue;
            scope->values.try_emplace(name,Value{});
        }
    }
    void add_builtin(std::string name,std::string parent,bool is_module=false) {
        auto ref=registry_.find_constant(name);
        Value value=ref&&ref->is_class()?*ref:Value::class_ref(name,is_module);
        classes_[name].ref=value;classes_[name].parent=module(value)?"":std::move(parent);
        constants_.emplace(name,value);
    }
    void initialize_classes(){
        add_builtin("BasicObject","");add_builtin("Object","BasicObject");
        add_builtin("Module","Object");add_builtin("Class","Module");
        add_builtin("Numeric","Object");add_builtin("Integer","Numeric");add_builtin("Float","Numeric");add_builtin("Rational","Numeric");add_builtin("Complex","Numeric");
        for(auto name:{"NilClass","TrueClass","FalseClass","String","Symbol","Array","Hash","Range","Regexp","Proc","Method","IO","Time","Binding"})
            add_builtin(name,"Object");
        add_builtin("File","IO");
        add_builtin("Dir","Object");
        add_builtin("Exception","Object");add_builtin("StandardError","Exception");
        for(auto name:{"RuntimeError","ArgumentError","TypeError","NameError","IndexError","RangeError","RegexpError","IOError","LocalJumpError","ZeroDivisionError","KeyError","StopIteration","SystemCallError","FrozenError"})
            add_builtin(name,"StandardError");
        classes_["FrozenError"].parent="RuntimeError";
        add_builtin("EOFError","IOError");
        classes_["KeyError"].parent="IndexError";
        classes_["StopIteration"].parent="IndexError";
        add_builtin("NoMethodError","NameError");
        add_builtin("ScriptError","Exception");add_builtin("SyntaxError","ScriptError");
        add_builtin("LoadError","ScriptError");add_builtin("NotImplementedError","ScriptError");
        add_builtin("SecurityError","Exception");add_builtin("SystemExit","Exception");
        top_->default_visibility=Visibility::Private;
    }
    ClassData& class_data(std::string name){
        if(auto it=classes_.find(name);it!=classes_.end())return it->second;
        auto* registered=registry_.find_constant(name);
        auto ref=registered&&registered->is_class()?*registered:Value::class_ref(name);
        ClassData data;data.ref=std::move(ref);
        data.parent=module(data.ref)?"":name.ends_with("Error")?"StandardError":"Object";
        return classes_.emplace(std::move(name),std::move(data)).first->second;
    }
    static bool module(const Value& v){return v.is_class()&&v.ptr()->kind==ObjectKind::Module;}
    std::optional<Value> find_constant(std::string_view name)const{
        auto it=constants_.find(name);if(it!=constants_.end())return it->second;
        if(auto* value=registry_.find_constant(name))return *value;
        return {};
    }
    static std::string parent_namespace(std::string name){
        auto pos=name.rfind("::");if(pos==name.npos)return {};name.resize(pos);return name;
    }
    std::optional<Value> lexical_constant(std::string_view name,std::string scope) const{
        if(name.starts_with("::"))return find_constant(name.substr(2));
        if(name.find("::")!=name.npos){
            for(auto at=scope;!at.empty();at=parent_namespace(at))
                if(auto v=find_constant(at+"::"+std::string(name)))return v;
            return find_constant(name);
        }
        for(auto at=scope;!at.empty();at=parent_namespace(at))
            if(auto v=find_constant(at+"::"+std::string(name)))return v;
        // Look up inherited constants after lexical namespace search.
        std::set<std::string> seen;
        for(auto at=scope;!at.empty()&&seen.insert(at).second;){
            auto it=classes_.find(at);if(it==classes_.end())break;
            at=it->second.parent;
            if(!at.empty())if(auto v=find_constant(at+"::"+std::string(name)))return v;
        }
        return find_constant(name);
    }
    std::string qualify(std::string_view name,std::string_view scope)const {
        if(name.starts_with("::"))return std::string(name.substr(2));
        if(scope.empty()||scope=="Object")return std::string(name);
        if(name.find("::")!=name.npos){
            auto prefix=name.substr(0,name.find("::"));
            if(auto value=lexical_constant(prefix,std::string(scope));value&&value->is_class())
                return value->ptr()->name+"::"+std::string(name.substr(prefix.size()+2));
        }
        return std::string(scope)+"::"+std::string(name);
    }
    void append_chain(const std::string& name,std::vector<std::string>& out,std::set<std::string>& seen,std::size_t depth=0)const{
        if(name.empty()||!seen.insert(name).second)return;
        if(depth>options_.limits.max_depth)throw vm_detail::LimitError("class ancestry depth limit exceeded");
        auto it=classes_.find(name);
        if(it==classes_.end()){out.push_back(name);if(name!="Object")append_chain("Object",out,seen,depth+1);return;}
        for(auto r=it->second.prepends.rbegin();r!=it->second.prepends.rend();++r)append_chain(*r,out,seen,depth+1);
        out.push_back(name);
        for(auto r=it->second.includes.rbegin();r!=it->second.includes.rend();++r)append_chain(*r,out,seen,depth+1);
        append_chain(it->second.parent,out,seen,depth+1);
    }
    std::vector<std::string> ancestry(std::string name)const {
        std::vector<std::string> out;std::set<std::string> seen;append_chain(name,out,seen);return out;
    }
    std::vector<std::string> dispatch_chain(const Value& receiver) {
        if(!receiver.is_class())return ancestry(receiver.class_name());
        auto name=receiver.ptr()->name;
        class_data(name);
        std::vector<std::string> out;std::set<std::string> seen,extended;
        for(auto at=name;!at.empty()&&seen.insert(at).second;){
            out.push_back("Class:"+at);
            auto it=classes_.find(at);if(it==classes_.end())break;
            for(auto r=it->second.extends.rbegin();r!=it->second.extends.rend();++r)
                append_chain(*r,out,extended);
            if(it->second.ref.ptr()->kind==ObjectKind::Module)break;
            at=it->second.parent;
        }
        auto generic=ancestry(receiver.class_name());
        for(auto& cls:generic)if(std::find(out.begin(),out.end(),cls)==out.end())out.push_back(cls);
        return out;
    }
    struct Found {
        std::string owner;
        std::optional<Method> user;
        std::optional<NativeFunction> native;
        bool blocked{};
    };
    Found lookup(const Value& receiver,std::string_view name,std::string_view after={}) {
        bool ready=after.empty();
        auto chain=dispatch_chain(receiver);
        for(auto& owner:chain){
            if(!ready){if(owner==after)ready=true;continue;}
            bool singleton=owner.starts_with("Class:");
            auto key=singleton?owner.substr(6):owner;
            auto it=classes_.find(key);
            if(it!=classes_.end()){
                const auto& undefined=singleton?it->second.undefined_singletons:it->second.undefined_methods;
                if(undefined.count(std::string(name)))return {owner,{},{},true};
                auto& table=singleton?it->second.singletons:it->second.methods;
                auto m=table.find(name);if(m!=table.end())return {owner,m->second,{},false};
            }
            if(auto* native=registry_.find_method(owner,name))return {owner,{},*native,false};
            // Support the public native module dispatch convention, while
            // preferring unambiguous Class:<name> for class-specific methods.
            if(singleton&&receiver.is_class()&&module(receiver))
                if(auto* native=registry_.find_method(key,name))return {owner,{},*native,false};
        }
        return {};
    }
    bool builtin_available(const Value& receiver,std::string_view name,bool implicit) const{
        if(name=="class"||name=="is_a?"||name=="kind_of?"||name=="instance_of?"||
           name=="respond_to?"||name=="instance_variable_get"||name=="instance_variable_set"||
           name=="instance_variable_defined?"||name=="instance_variables"||name=="methods")return true;
        if(receiver.is_proc()&&(name=="call"||name=="[]"||name=="yield"||name=="lambda?"||name=="arity"||name=="to_proc"))return true;
        if(receiver.is_class()&&(name=="name"||name=="ancestors"||name=="superclass"||name=="include"||
           name=="prepend"||name=="extend"||name=="attr_reader"||name=="attr_writer"||name=="attr_accessor"||
           name=="private"||name=="protected"||name=="public"||name=="alias_method"||name=="remove_method"||
           name=="undef_method"||name=="const_get"||name=="const_set"||name=="const_defined?"||
           name=="==="||(!module(receiver)&&name=="new")))return true;
        return implicit&&(name=="block_given?"||name=="proc"||name=="lambda");
    }
    bool is_kind(const Value& receiver,std::string_view name) const{
        auto chain=ancestry(receiver.class_name());return std::find(chain.begin(),chain.end(),name)!=chain.end();
    }
    void check_visibility(const Found& f,const Value& receiver,bool implicit)const {
        if(!f.user)return;
        if(f.user->visibility==Visibility::Public||implicit)return;
        if(f.user->visibility==Visibility::Protected&&active_&&is_kind(active_->self,receiver.class_name()))return;
        throw Error("non-public method "+f.owner,"NoMethodError");
    }
    std::map<std::string,Method,std::less<>>& instance_methods(const Value& cls){
        if(!cls.is_class())throw Error("expected Class or Module","TypeError");
        return class_data(cls.ptr()->name).methods;
    }
    void mixin(const Value& receiver,const std::vector<Value>& args,std::string_view how) {
        if(args.empty())throw Error("wrong number of arguments","ArgumentError");
        auto& dst=class_data(receiver.ptr()->name);
        auto& mix=how=="prepend"?dst.prepends:how=="extend"?dst.extends:dst.includes;
        for(auto it=args.rbegin();it!=args.rend();++it){
            if(!module(*it))throw Error("expected Module","TypeError");
            auto name=it->ptr()->name;auto& m=class_data(name);
            // Module ancestry has no superclass; prevent cycles even across
            // include/prepend/extend combinations.
            if(name==receiver.ptr()->name)throw Error("cyclic include detected","ArgumentError");
            auto chain=ancestry(name);
            if(std::find(chain.begin(),chain.end(),receiver.ptr()->name)!=chain.end())throw Error("cyclic include detected","ArgumentError");
            if(m.ref.ptr()->kind!=ObjectKind::Module)throw Error("expected Module","TypeError");
            if(std::find(mix.begin(),mix.end(),name)==mix.end())mix.push_back(std::move(name));
        }
    }
    std::shared_ptr<Closure> closure_from(const Value& block) {
        if(!block.is_proc())throw Error("no block given","LocalJumpError");
        // Do not static_cast an arbitrary native payload supplied by an embedder.
        // Only VM-created Proc objects appear in this registry.
        auto it=closures_.find(block.ptr().get());
        if(it==closures_.end())throw Error("foreign Proc payload","TypeError");
        auto c=it->second.lock();
        if(!c||block.ptr()->payload.get()!=c.get())throw Error("invalid Proc payload","TypeError");
        return c;
    }
    Value make_closure(std::shared_ptr<Closure> closure) {
        if(closures_.size()>=options_.limits.max_objects)std::erase_if(closures_,[](auto& x){return x.second.expired();});
        auto value=Value::proc(closure,closure->lambda);
        closures_[value.ptr().get()]=closure;
        remember(value);return value;
    }
    Value attached_block(const Value& block,std::uint64_t break_target){
        if(block.is_nil())return {};
        auto c=closure_from(block);
        auto copy=std::make_shared<Closure>(*c);copy->call_break_target=break_target;return make_closure(std::move(copy));
    }
    std::optional<Value> builtin(const Value& receiver,std::string_view method,const std::vector<Value>& args,const Value& block,bool implicit) {
        if(method=="class"){arity(args,0,0);return class_data(receiver.class_name()).ref;}
        if(method=="is_a?"||method=="kind_of?"||method=="instance_of?"){
            arity(args,1,1);if(!args[0].is_class())throw Error("class or module required","TypeError");
            auto name=args[0].ptr()->name;
            return Value::boolean(method=="instance_of?"?receiver.class_name()==name:is_kind(receiver,name));
        }
        if(method=="respond_to?"){
            arity(args,1,2);auto name=vm_detail::symbol_name(args[0]);auto f=lookup(receiver,name);
            bool allow_private=args.size()==2&&args[1].truthy();
            bool visible=f.user&& (allow_private||f.user->visibility==Visibility::Public);
            bool present=!f.blocked&&(visible||bool(f.native)||builtin_available(receiver,name,allow_private));
            return Value::boolean(present);
        }
        if(method=="methods"){
            arity(args,0,1);std::set<std::string> names;
            for(auto& cls:dispatch_chain(receiver)){
                bool singleton=cls.starts_with("Class:");
                auto i=classes_.find(singleton?cls.substr(6):cls);
                if(i!=classes_.end())for(auto& [n,m]:singleton?i->second.singletons:i->second.methods)
                    if(m.visibility!=Visibility::Private)names.insert(n);
                for(auto& n:registry_.method_names(cls))names.insert(n);
            }
            Value::Array values;for(auto& n:names)values.push_back(Value::symbol(n));return Value::array(std::move(values));
        }
        if(method=="instance_variable_get"||method=="instance_variable_set"||method=="instance_variable_defined?"){
            arity(args,method=="instance_variable_set"?2:1,method=="instance_variable_set"?2:1);
            auto name=vm_detail::symbol_name(args[0]);if(name.size()<2||name[0]!='@'||name[1]=='@')throw Error("invalid instance variable name","NameError");
            if(!receiver.is_object()){
                if(method=="instance_variable_set")throw Error("can't modify frozen value","FrozenError");
                return method=="instance_variable_defined?"?Value(false):Value{};
            }
            auto p=receiver.ptr();auto it=p->ivars.find(name);
            if(method=="instance_variable_defined?")return Value::boolean(it!=p->ivars.end());
            if(method=="instance_variable_get")return it==p->ivars.end()?Value{}:it->second;
            if(receiver.frozen())throw Error("can't modify frozen object","FrozenError");
            p->ivars[name]=args[1];return args[1];
        }
        if(method=="instance_variables"){
            arity(args,0,0);Value::Array out;
            if(receiver.is_object())for(auto& [n,v]:receiver.ptr()->ivars)out.push_back(Value::symbol(n));
            return Value::array(std::move(out));
        }
        if(implicit&&(method=="proc"||method=="lambda")){
            arity(args,0,0);auto c=closure_from(block);auto copy=std::make_shared<Closure>(*c);copy->lambda=method=="lambda";return make_closure(std::move(copy));
        }
        if(implicit&&method=="block_given?"){
            arity(args,0,0);return Value::boolean(active_&&!active_->block.is_nil());
        }
        if(receiver.is_proc()){
            if(method=="call"||method=="[]"||method=="yield")return yield(receiver,args);
            if(method=="lambda?"){arity(args,0,0);return Value::boolean(closure_from(receiver)->lambda);}
            if(method=="arity"){
                arity(args,0,0);auto c=closure_from(receiver);auto& fn=c->program->functions[c->function];
                auto required=static_cast<std::int64_t>(required_after(fn,0));bool variable=!fn.defaults.empty();
                for(auto& p:fn.parameters)if(p.starts_with("*"))variable=true;
                return Value::integer(variable?-required-1:required);
            }
            if(method=="to_proc"){arity(args,0,0);return receiver;}
        }
        if(!receiver.is_class())return {};
        auto name=receiver.ptr()->name;
        if(method=="name"){arity(args,0,0);return Value::string(name);}
        if(method=="ancestors"){
            arity(args,0,0);Value::Array out;for(auto& cls:ancestry(name))out.push_back(class_data(cls).ref);return Value::array(std::move(out));
        }
        if(method=="superclass"){
            arity(args,0,0);auto parent=class_data(name).parent;return parent.empty()?Value{}:class_data(parent).ref;
        }
        if(method=="==="){arity(args,1,1);return Value::boolean(is_kind(args[0],name));}
        if(method=="new"&&!module(receiver)){
            auto object=Value::instance(name);remember(object);
            auto init=lookup(object,"initialize");
            if(init.user||init.native){
                (void)dispatch(object,"initialize",args,block,true);
            }else arity(args,0,0);
            return object;
        }
        if(method=="include"||method=="prepend"||method=="extend"){
            mixin(receiver,args,method);return receiver;
        }
        if(method=="attr_reader"||method=="attr_writer"||method=="attr_accessor"){
            Value::Array result;auto& methods=instance_methods(receiver);
            auto visibility=active_?active_->scope->default_visibility:Visibility::Public;
            for(auto& item:args){
                auto attr=vm_detail::symbol_name(item);
                if(attr.empty()||attr.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=attr.npos)
                    throw Error("invalid attribute name","NameError");
                if(method!="attr_writer"){Method m;m.accessor="@"+attr;m.visibility=visibility;methods[attr]=std::move(m);result.push_back(Value::symbol(attr));}
                if(method!="attr_reader"){Method m;m.accessor="@"+attr;m.writer=true;m.visibility=visibility;methods[attr+"="]=std::move(m);result.push_back(Value::symbol(attr+"="));}
            }
            return Value::array(std::move(result));
        }
        if(method=="public"||method=="private"||method=="protected"){
            auto visibility=method=="public"?Visibility::Public:method=="private"?Visibility::Private:Visibility::Protected;
            if(args.empty()){
                if(active_)active_->scope->default_visibility=visibility;
                return Value{};
            }
            auto& methods=instance_methods(receiver);
            for(auto& item:args){
                auto m=methods.find(vm_detail::symbol_name(item));if(m==methods.end())throw Error("method not defined in class","NameError");
                m->second.visibility=visibility;
            }
            return args.size()==1?args[0]:Value::array(args);
        }
        if(method=="alias_method"){
            arity(args,2,2);auto& methods=instance_methods(receiver);
            auto dst=vm_detail::symbol_name(args[0]),src=vm_detail::symbol_name(args[1]);
            auto i=methods.find(src);if(i==methods.end())throw Error("method not defined in class","NameError");methods[dst]=i->second;
            class_data(name).undefined_methods.erase(dst);return Value::symbol(dst);
        }
        if(method=="remove_method"||method=="undef_method"){
            if(args.empty())throw Error("wrong number of arguments","ArgumentError");
            auto& info=class_data(name);
            for(auto& item:args){
                auto which=vm_detail::symbol_name(item);
                if(method=="remove_method"){
                    if(!info.methods.erase(which))throw Error("method not defined in class","NameError");
                }else{info.methods.erase(which);info.undefined_methods.insert(which);}
            }
            return receiver;
        }
        if(method=="const_get"||method=="const_defined?"||method=="const_set"){
            arity(args,method=="const_set"?2:1,method=="const_set"?2:1);
            auto key=vm_detail::symbol_name(args[0]);auto path=qualify(key,name);
            auto value=find_constant(path);
            if(method=="const_defined?")return Value::boolean(bool(value));
            if(method=="const_get"){if(!value)throw Error("uninitialized constant "+path,"NameError");return *value;}
            set_constant(path,args[1]);return args[1];
        }
        return {};
    }
    static bool special_parameter(std::string_view n){return n.starts_with("*")||n.starts_with("&");}
    static std::size_t required_after(const Function& fn,std::size_t index){
        std::size_t n=0;for(;index<fn.parameters.size();++index){
            auto& param=fn.parameters[index];if(!special_parameter(param)&&!fn.defaults.count(param))++n;
        }return n;
    }
    void bind_parameters(Frame& frame,const Function& fn,const std::vector<Value>& args,const Value& block,bool strict){
        std::size_t max=0;bool rest=false;
        for(auto& param:fn.parameters){
            if(param.starts_with("*"))rest=true;
            else if(!param.starts_with("&"))++max;
        }
        if(strict)arity(args,required_after(fn,0),rest?std::numeric_limits<std::size_t>::max():max);
        std::size_t at=0;
        for(std::size_t pos=0;pos<fn.parameters.size();++pos){
            auto& param=fn.parameters[pos];
            auto remaining_required=required_after(fn,pos+1);
            if(param.starts_with("&"))frame.scope->values[param.substr(1)]=block;
            else if(param.starts_with("*")){
                auto remaining=args.size()-at;
                auto take=remaining>remaining_required?remaining-remaining_required:0;
                Value::Array items;items.reserve(take);
                for(std::size_t k=0;k<take;++k)items.push_back(args[at++]);
                frame.scope->values[param.substr(1)]=Value::array(std::move(items));
            }else if(auto def=fn.defaults.find(param);def!=fn.defaults.end()){
                frame.scope->values[param]=args.size()-at>remaining_required?args[at++]:shared(def->second,frame);
            }else frame.scope->values[param]=at<args.size()?args[at++]:Value{};
        }
    }
    std::vector<Value> expand_args(std::vector<Value> raw,const Instruction& insn){
        if(insn.splats.empty())return raw;
        std::vector<Value> out;
        std::size_t splat{};
        auto append=[&](Value v){
            if(out.size()>=limits().max_collection)throw vm_detail::LimitError("splat collection limit exceeded");
            out.push_back(std::move(v));
        };
        for(std::size_t i=0;i<raw.size();++i){
            if(splat>=insn.splats.size()||insn.splats[splat]!=i){append(raw[i]);continue;}
            ++splat;auto value=raw[i];if(value.is_nil())continue;
            if(!value.is_array()){
                auto conversion=lookup(value,"to_a");
                if(conversion.user||conversion.native){
                    value=dispatch(value,"to_a",{}, {},false);
                    if(value.is_nil()){append(raw[i]);continue;}
                    if(!value.is_array())throw Error("to_a did not return Array","TypeError");
                }else{append(value);continue;}
            }
            for(auto& item:value.array_items())append(item);
        }
        return out;
    }
    Value forwarded_block(Value value){
        if(value.is_nil()||value.is_proc())return value;
        auto result=dispatch(value,"to_proc",{}, {},false);
        if(!result.is_proc())throw Error("to_proc did not return Proc","TypeError");
        return result;
    }
    Value run_method(const Found& found,const Value& receiver,std::string_view name,
                     const std::vector<Value>& args,const Value& block) {
        const auto method=*found.user;
        if(method.accessor){
            arity(args,method.writer?1u:0u,method.writer?1u:0u);
            if(!receiver.is_object()){
                if(method.writer)throw Error("can't modify frozen value","FrozenError");
                return {};
            }
            auto obj=receiver.ptr();auto it=obj->ivars.find(*method.accessor);
            if(!method.writer)return it==obj->ivars.end()?Value{}:it->second;
            if(receiver.frozen())throw Error("can't modify frozen object","FrozenError");
            obj->ivars[*method.accessor]=args[0];remember(receiver);return args[0];
        }
        const auto& fn=method.program->functions.at(method.function);
        Frame f;f.program=method.program;f.scope=std::make_shared<Scope>();f.self=receiver;
        f.block=block;f.lexical_class=method.lexical_class;f.owner=found.owner;f.method=std::string(name);f.arguments=args;
        f.return_target=target();
        declare(f.scope,fn,false);
        try{bind_parameters(f,fn,args,block,true);return run(method.function,f);}
        catch(Control& c){if(c.kind==Control::Kind::Return&&c.target==f.return_target)return c.value;throw;}
    }
    Value dispatch(const Value& receiver,std::string_view method,const std::vector<Value>& args,
                   const Value& block,bool implicit=false,std::string_view after={},bool missing=true){
        Depth depth(*this);tick();
        if(args.size()>options_.limits.max_collection)throw vm_detail::LimitError("argument count limit exceeded");
        if(method.empty())throw Error("empty method name","NoMethodError");
        auto found=lookup(receiver,method,after);
        if(found.blocked)throw Error("undefined method "+std::string(method),"NoMethodError");
        if(found.user){check_visibility(found,receiver,implicit);return run_method(found,receiver,method,args,block);}
        if(found.native){
            if(after.empty()&&(found.owner=="Object"||found.owner=="BasicObject")&&builtin_available(receiver,method,implicit))
                if(auto result=builtin(receiver,method,args,block,implicit)){remember(*result);return *result;}
            auto result=(*found.native)(*this,receiver,args,block);
            remember(receiver);remember(result);return result;
        }
        if(after.empty()){
            // Treat Kernel-like global natives as implicit methods only,
            // after a user's class-specific implementation.
            if(implicit){
                if(method=="raise"||method=="fail"){
                    if(args.empty()){
                        auto current=globals_.find("$!");
                        if(current!=globals_.end()&&current->second.is_object()&&current->second.ptr()->kind==ObjectKind::Exception)
                            throw Error(current->second.ptr()->text,current->second.class_name());
                    }else if(args[0].is_class()){
                        auto chain=ancestry(args[0].ptr()->name);
                        if(std::find(chain.begin(),chain.end(),"Exception")==chain.end())
                            throw Error("exception class/object expected","TypeError");
                    }
                }
                if(auto* native=registry_.find_global(method)){
                    auto fn=*native;auto value=fn(*this,receiver,args,block);remember(value);return value;
                }
            }
            if(auto result=builtin(receiver,method,args,block,implicit)){remember(*result);return *result;}
            if(missing&&method!="method_missing"){
                auto fallback=lookup(receiver,"method_missing");
                if(fallback.user||fallback.native){
                    std::vector<Value> actual;actual.reserve(args.size()+1);actual.push_back(Value::symbol(std::string(method)));
                    actual.insert(actual.end(),args.begin(),args.end());
                    return dispatch(receiver,"method_missing",actual,block,true,{},false);
                }
            }
        }
        throw Error(std::string(after.empty()?"undefined method '":"no superclass method '")+std::string(method)+"' for "+receiver.inspect(),"NoMethodError");
    }
    Value call(const Value& receiver,std::string_view method,const std::vector<Value>& args,const Value& block,bool implicit){
        if(block.is_nil())return dispatch(receiver,method,args,{},implicit);
        auto id=target();auto bound=attached_block(block,id);
        try{return dispatch(receiver,method,args,bound,implicit);}
        catch(Control& c){if(c.kind==Control::Kind::Break&&c.target==id)return c.value;throw;}
    }
    Value class_var(Frame& frame,std::string_view name,bool write,Value value={}){
        auto owner=frame.lexical_class.empty()?frame.self.dispatch_class():frame.lexical_class;
        for(auto& cls:ancestry(owner)){
            auto& data=class_data(cls);
            auto it=data.class_vars.find(name);
            if(it!=data.class_vars.end()){if(write)it->second=value;return it->second;}
        }
        if(write){class_data(owner).class_vars[std::string(name)]=value;return value;}
        throw Error("uninitialized class variable "+std::string(name),"NameError");
    }
    Value literal(const Instruction& i) {
        switch(static_cast<Kind>(i.arg)){
        case Kind::Nil:return {};
        case Kind::Bool:return Value::boolean(i.text=="true");
        case Kind::Integer:return parse_integer(i.text,options_.limits.max_integer_bits);
        case Kind::Float:{
            std::string text=i.text;std::erase(text,'_');
            double value{};auto parsed=std::from_chars(text.data(),text.data()+text.size(),value,std::chars_format::general);
            if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size())throw Error("invalid Float literal","SyntaxError");
            return Value::floating(value);}
        case Kind::String:return Value::string(i.text);
        case Kind::Symbol:return Value::symbol(i.text);
        case Kind::Regex:{
            auto nul=i.text.find('\0');
            return Value::regex(i.text.substr(0,nul),nul==i.text.npos?std::string{}:i.text.substr(nul+1));}
        default:throw BytecodeError("bad literal",i.span);
        }
    }
    Value open_class(const Instruction& i,Frame& frame,const Value& super,bool is_module) {
        auto qualified=qualify(i.text,frame.lexical_class);
        auto existing=find_constant(qualified);Value ref;
        if(existing){
            if(!existing->is_class()||module(*existing)!=is_module)throw Error(qualified+" has incompatible constant type","TypeError");
            ref=*existing;
            auto& data=class_data(qualified);
            if(!super.is_nil()&&(!super.is_class()||module(super)||data.parent!=super.ptr()->name))
                throw Error("superclass mismatch for "+qualified,"TypeError");
        }else{
            if(!super.is_nil()&&(!super.is_class()||module(super)))throw Error("superclass must be Class","TypeError");
            auto parent=is_module?std::string{}:super.is_nil()?std::string("Object"):super.ptr()->name;
            ref=Value::class_ref(qualified,is_module);
            ClassData data;data.ref=ref;data.parent=std::move(parent);
            classes_[qualified]=std::move(data);constants_[qualified]=ref;
        }
        Frame body=frame;body.scope=std::make_shared<Scope>();body.self=ref;body.lexical_class=qualified;
        body.block={};body.return_target=body.break_target=body.next_target=0;body.owner.clear();body.method.clear();
        declare(body.scope,frame.program->functions[i.arg],false);
        (void)class_data(qualified);
        return run(i.arg,body);
    }
    Value define_method(const Instruction& i,Frame& frame){
        auto owner=frame.self.is_class()?frame.self.ptr()->name:frame.lexical_class.empty()?"Object":frame.lexical_class;
        auto name=i.text;bool singleton=false;
        if(name.starts_with("self.")){
            singleton=true;name.erase(0,5);
            if(!frame.self.is_class())throw Error("singleton method on non-class object not supported","NotImplementedError");
            owner=frame.self.ptr()->name;
        }
        if(name.empty())throw Error("empty method name","NameError");
        auto& info=class_data(owner);
        auto& methods=singleton?info.singletons:info.methods;
        Method method;method.program=frame.program;method.function=i.arg;method.lexical_class=frame.lexical_class;
        method.visibility=singleton?Visibility::Public:frame.scope->default_visibility;
        if(name=="initialize"&&!singleton)method.visibility=Visibility::Private;
        methods[name]=std::move(method);
        if(singleton)info.undefined_singletons.erase(name);else info.undefined_methods.erase(name);
        return Value::symbol(std::move(name));
    }
    Value shared(std::size_t fn,Frame frame){
        // Shared subfunctions (loops, case, rescue, ensure) have no scope
        // boundary and preserve all nonlocal control-flow tokens.
        declare(frame.scope,frame.program->functions[fn],true);
        return run(fn,frame);
    }
    bool exception_matches(const Error& e,const Value& cls){
        if(!cls.is_class())throw Error("rescue class or module required","TypeError");
        if(!classes_.count(e.ruby_class)){
            // Native libraries can introduce a distinct Ruby exception class
            // without installing explicit superclass metadata. Such ordinary
            // errors are StandardError descendants unless the VM knows an
            // alternate ancestry.
            auto& data=class_data(e.ruby_class);data.parent="StandardError";
        }
        auto chain=ancestry(e.ruby_class);
        return std::find(chain.begin(),chain.end(),cls.ptr()->name)!=chain.end();
    }
    Value try_expression(const TryPlan& plan,Frame& frame) {
        Value result;std::exception_ptr pending;bool rescued=false;
        try{
            try{
                result=shared(plan.body,frame);
            }catch(const vm_detail::LimitError&){throw;}
            catch(const Error& e){
                if(e.ruby_class=="NoMemoryError")throw;
                bool matched=false;
                for(auto& clause:plan.rescues){
                    bool matches=false;
                    if(clause.classes.empty())matches=exception_matches(e,class_data("StandardError").ref);
                    else for(auto id:clause.classes)if(exception_matches(e,shared(id,frame))){matches=true;break;}
                    if(!matches)continue;
                    matched=true;
                    Value exception=Value::exception(e.ruby_class,e.what());
                    auto previous=globals_.find("$!");std::optional<Value> old;
                    if(previous!=globals_.end())old=previous->second;
                    globals_["$!"]=exception;
                    struct Restore{std::map<std::string,Value,std::less<>>& globals;std::optional<Value> old;
                        ~Restore(){if(old)globals["$!"]=std::move(*old);else globals.erase("$!");}
                    }restore{globals_,std::move(old)};
                    if(!clause.binding.empty())frame.scope->assign(clause.binding,exception);
                    struct ClearBinding { std::shared_ptr<Scope> scope;std::string binding;
                        ~ClearBinding(){if(!binding.empty())if(auto* value=scope->find(binding))*value={};}
                    } clear{frame.scope,clause.binding};
                    result=shared(clause.body,frame);
                    break;
                }
                if(!matched)throw;
                rescued=true;
            }
            if(plan.otherwise&&!rescued)result=shared(*plan.otherwise,frame);
        }catch(...){pending=std::current_exception();}
        if(plan.ensure)(void)shared(*plan.ensure,frame);
        if(pending)std::rethrow_exception(pending);
        return result;
    }
    Value loop(const Instruction& i,Frame& frame){
        const auto id=target();Frame body=frame;body.break_target=id;body.next_target=id;
        while(true){
            auto condition=shared(i.arg,frame).truthy();
            if(i.text=="until")condition=!condition;
            if(!condition)return {};
            try{(void)shared(i.aux,body);}
            catch(Control& c){
                if(c.target!=id)throw;
                if(c.kind==Control::Kind::Break)return c.value;
                if(c.kind!=Control::Kind::Next)throw;
            }
            tick();
        }
    }
    Value case_expression(const CasePlan& plan,const Value& subject,Frame& frame){
        for(auto& clause:plan.clauses){
            for(auto id:clause.patterns){
                auto pattern=shared(id,frame);
                if(plan.subjectless?pattern.truthy():dispatch(pattern,"===",{subject},{},false).truthy())
                    return shared(clause.body,frame);
            }
        }
        return shared(plan.otherwise,frame);
    }
    Value run(std::size_t fn_id,Frame& frame) {
        Depth depth(*this);Active active(*this,frame);
        const auto& fn=frame.program->functions.at(fn_id);
        std::vector<Value> stack;
        auto push=[&](Value v){
            if(stack.size()>=options_.limits.max_stack)throw vm_detail::LimitError("operand stack limit exceeded");
            remember(v);stack.push_back(std::move(v));
        };
        auto pop=[&]()->Value{
            if(stack.empty())throw BytecodeError("operand stack underflow");
            auto value=std::move(stack.back());stack.pop_back();return value;
        };
        auto pop_args=[&](std::size_t n)->std::vector<Value>{
            if(n>stack.size())throw BytecodeError("argument stack underflow");
            auto first=stack.end()-static_cast<std::ptrdiff_t>(n);
            std::vector<Value> args;args.reserve(n);
            for(auto it=first;it!=stack.end();++it)args.push_back(std::move(*it));
            stack.erase(first,stack.end());return args;
        };
        auto peek=[&]()->Value&{if(stack.empty())throw BytecodeError("operand stack underflow");return stack.back();};
        auto local=[&](std::string_view name)->Value*{return frame.scope->find(name);};
        for(std::size_t pc=0;pc<fn.code.size();){
            const auto& i=fn.code[pc++];tick();
            switch(i.op){
            case Op::Literal:push(literal(i));break;
            case Op::Self:push(frame.self);break;
            case Op::Local:
                if(!i.aux){if(auto* value=local(i.text)){push(*value);break;}}
                push(dispatch(frame.self,i.text,{}, {},true));
                break;
            case Op::Instance:{
                if(!frame.self.is_object()){push({});break;}
                auto ptr=frame.self.ptr();auto value=ptr->ivars.find(i.text);
                push(value==ptr->ivars.end()?Value{}:value->second);break;}
            case Op::ClassVar:push(class_var(frame,i.text,false));break;
            case Op::Global:{
                auto it=globals_.find(i.text);push(it==globals_.end()?Value{}:it->second);break;}
            case Op::Constant:{
                auto value=lexical_constant(i.text,frame.lexical_class);
                if(!value)throw Error("uninitialized constant "+i.text,"NameError");
                push(*value);break;}
            case Op::StoreLocal:frame.scope->assign(i.text,peek());break;
            case Op::StoreInstance:
                if(frame.self.frozen())throw Error("can't modify frozen object","FrozenError");
                frame.self.ptr()->ivars[i.text]=peek();remember(frame.self);break;
            case Op::StoreClassVar:(void)class_var(frame,i.text,true,peek());break;
            case Op::StoreGlobal:globals_[i.text]=peek();break;
            case Op::StoreConstant:set_constant(qualify(i.text,frame.lexical_class),peek());break;
            case Op::Pop:(void)pop();break;
            case Op::Dup:push(peek());break;
            case Op::DupN:{
                if(i.arg>stack.size())throw BytecodeError("dup underflow",i.span);
                auto begin=stack.end()-static_cast<std::ptrdiff_t>(i.arg);std::vector<Value> copy(begin,stack.end());
                for(auto& v:copy)push(v);
                break;}
            case Op::DropBelow:{
                auto value=pop();if(i.arg>stack.size())throw BytecodeError("drop underflow",i.span);
                stack.resize(stack.size()-i.arg);push(std::move(value));break;}
            case Op::Array:
                if(i.arg>options_.limits.max_collection)throw vm_detail::LimitError("Array size limit exceeded");
                push(Value::array(expand_args(pop_args(i.arg),i)));break;
            case Op::Hash:{
                if(i.arg>options_.limits.max_collection)throw vm_detail::LimitError("Hash size limit exceeded");
                auto items=pop_args(i.arg*2-i.splats.size());auto hash=Value::hash();
                std::size_t item=0,splat=0;
                for(std::size_t j=0;j<i.arg;++j){
                    if(splat<i.splats.size()&&i.splats[splat]==j){
                        ++splat;auto value=items[item++];
                        if(value.is_nil())continue;
                        if(!value.is_hash())value=dispatch(value,"to_hash",{}, {},false);
                        if(!value.is_hash())throw Error("to_hash did not return Hash","TypeError");
                        for(auto& [key,v]:value.hash_items()){
                            tick();hash_set(hash,key,v);remember(hash);
                        }
                    }else{hash_set(hash,items[item],items[item+1]);item+=2;remember(hash);}
                }
                push(std::move(hash));break;}
            case Op::Range:{auto last=pop(),first=pop();push(Value::range(first,last,i.arg!=0));break;}
            case Op::Interpolate:{
                auto items=pop_args(i.arg);std::string text;
                for(auto& v:items){
                    auto str=dispatch(v,"to_s",{}, {},false);
                    if(!str.is_string())throw Error("to_s must return String","TypeError");
                    if(str.as_string().size()>options_.limits.max_source-text.size())throw vm_detail::LimitError("interpolated String size limit");
                    text+=str.as_string();
                }
                push(Value::string(std::move(text)));break;}
            case Op::Call:{
                Value block;if(i.aux&1u)block=pop();
                auto args=expand_args(pop_args(i.arg),i);auto receiver=pop();
                if(i.aux&4u)push(dispatch(receiver,i.text,args,forwarded_block(block),(i.aux&2u)!=0));
                else push(call(receiver,i.text,args,block,(i.aux&2u)!=0));
                break;}
            case Op::Setter:{
                auto value=pop();auto args=expand_args(pop_args(i.arg),i);auto receiver=pop();args.push_back(value);
                (void)dispatch(receiver,i.text,args,{},false);push(std::move(value));break;}
            case Op::Yield:push(yield(frame.block,expand_args(pop_args(i.arg),i)));break;
            case Op::Super:{
                if(frame.owner.empty()||frame.method.empty())throw Error("super called outside a method","NoMethodError");
                auto block=i.aux&2u?forwarded_block(pop()):frame.block;
                auto args=i.aux&1u?frame.arguments:expand_args(pop_args(i.arg),i);
                push(dispatch(frame.self,frame.method,args,block,true,frame.owner));break;}
            case Op::Closure:{
                auto closure=std::make_shared<Closure>();closure->program=frame.program;closure->function=i.arg;closure->captured=frame;
                closure->lambda=frame.program->functions[i.arg].kind==FunctionKind::Lambda;
                push(make_closure(std::move(closure)));break;}
            case Op::Define:push(define_method(i,frame));break;
            case Op::OpenClass:{auto super=pop();push(open_class(i,frame,super,false));break;}
            case Op::OpenModule:push(open_class(i,frame,{},true));break;
            case Op::Loop:push(loop(i,frame));break;
            case Op::Try:push(try_expression(frame.program->tries[i.arg],frame));break;
            case Op::Case:{auto subject=pop();push(case_expression(frame.program->cases[i.arg],subject,frame));break;}
            case Op::Jump:pc=i.arg;break;
            case Op::JumpFalse:if(!pop().truthy())pc=i.arg;break;
            case Op::JumpTrue:if(pop().truthy())pc=i.arg;break;
            case Op::Return:
                if(!frame.return_target)throw Error("unexpected return","LocalJumpError");
                throw Control{Control::Kind::Return,frame.return_target,pop()};
            case Op::Break:
                if(!frame.break_target)throw Error("unexpected break","LocalJumpError");
                throw Control{Control::Kind::Break,frame.break_target,pop()};
            case Op::Next:
                if(!frame.next_target)throw Error("unexpected next","LocalJumpError");
                throw Control{Control::Kind::Next,frame.next_target,pop()};
            case Op::Ret:return pop();
            default:throw BytecodeError("unknown opcode",i.span);
            }
        }
        throw BytecodeError("unterminated function");
    }
    struct Evaluation {
        Interpreter& vm;bool outer;
        explicit Evaluation(Interpreter& v):vm(v),outer(!v.evaluating_){
            if(outer){vm.steps_=vm.output_size_=0;vm.evaluating_=true;}
        }
        ~Evaluation(){if(outer)vm.evaluating_=false;}
    };
    template<class Callable> Value protect(Callable&& callback) {
        try{return callback();}
        catch(const Control&){throw Error("unexpected nonlocal control flow","LocalJumpError");}
    }
    Value execute_owned(std::shared_ptr<const Program> program,std::shared_ptr<Scope> scope) {
        Frame f;f.program=std::move(program);f.scope=std::move(scope);f.self=main_;
        auto entry=f.program->entry;declare(f.scope,f.program->functions[entry],true);
        return run(entry,f);
    }
    static std::string read_file(const std::filesystem::path& path,std::size_t limit){
        std::ifstream in(path,std::ios::binary);if(!in)throw Error("cannot load file "+path.string(),"LoadError");
        std::string text;char buffer[4096];
        while(in){
            in.read(buffer,sizeof buffer);auto n=static_cast<std::size_t>(in.gcount());
            if(n>limit-text.size())throw vm_detail::LimitError("source size limit exceeded");
            text.append(buffer,n);
        }
        if(!in.eof())throw Error("cannot read file "+path.string(),"LoadError");
        return text;
    }
public:
    explicit Interpreter(Registry registry={},Options options={})
        :heap_(options.limits.max_objects),registry_(std::move(registry)),options_(std::move(options)){
        if(!options_.limits.max_source||!options_.limits.max_steps||!options_.limits.max_depth||
           !options_.limits.max_collection||!options_.limits.max_objects||!options_.limits.max_stack)
            throw std::invalid_argument("interpreter limits must be positive");
        // Class metadata and embedding roots are permanent until this VM is
        // destroyed; dynamically allocated user values are accounted by Heap.
        initialize_classes();
    }
    Interpreter(const Interpreter&)=delete;Interpreter& operator=(const Interpreter&)=delete;
    Interpreter(Interpreter&&)=delete;Interpreter& operator=(Interpreter&&)=delete;
    ~Interpreter() override {
        // Proc handles are session-affine. Break the captured-scope links
        // before releasing top-level roots; otherwise a local containing its
        // own closure forms a cycle opaque to the conservative object heap.
        for(auto& [key,weak]:closures_)if(auto closure=weak.lock()){
            closure->captured.scope.reset();closure->captured.block={};
            closure->captured.arguments.clear();closure->captured.self={};
        }
    }
    const Limits& limits()const noexcept override{return options_.limits;}
    bool capability(Capability capability)const noexcept override{return options_.capabilities.contains(capability);}
    void tick() override {
        if(options_.cancel&&options_.cancel->load(std::memory_order_relaxed))
            throw vm_detail::LimitError("execution cancelled");
        if(steps_>=options_.limits.max_steps)throw vm_detail::LimitError("instruction budget exceeded");
        ++steps_;
    }
    void emit(std::string_view text) override {
        if(text.size()>options_.limits.max_output-output_size_)throw vm_detail::LimitError("output byte limit exceeded");
        output_size_+=text.size();
        if(options_.output)options_.output(text);
    }
    void set_output(std::function<void(std::string_view)> output){if(evaluating_)throw std::logic_error("cannot set output while executing");options_.output=std::move(output);}
    void set_cancel_flag(const std::atomic_bool* cancel){if(evaluating_)throw std::logic_error("cannot set cancellation flag while executing");options_.cancel=cancel;}
    void set_local(std::string name,Value value){if(name.empty())throw Error("empty local name","NameError");top_->assign(std::move(name),std::move(value));}
    Value get_local(std::string_view name)const{auto* v=top_->find(name);return v?*v:Value{};}
    void set_global(std::string name,Value value){if(name.empty())throw Error("empty global name","NameError");globals_[std::move(name)]=std::move(value);}
    Value get_global(std::string_view name)const{auto it=globals_.find(name);return it==globals_.end()?Value{}:it->second;}
    void set_constant(std::string name,Value value){
        if(name.starts_with("::"))name.erase(0,2);
        if(name.empty())throw Error("empty constant name","NameError");
        constants_[std::move(name)]=std::move(value);
    }
    Value constant(std::string_view name) override {
        auto qualified=lexical_constant(name,active_?active_->lexical_class:"");
        if(!qualified)throw Error("uninitialized constant "+std::string(name),"NameError");
        return *qualified;
    }
    std::vector<std::string> local_names()const{
        std::vector<std::string> names;for(auto& [n,v]:top_->values)names.push_back(n);return names;
    }
    std::vector<std::string> method_names()const{
        std::set<std::string> names;
        for(auto& n:registry_.global_names())names.insert(n);
        for(auto& cls:ancestry("Object")){
            for(auto& n:registry_.method_names(cls))names.insert(n);
            auto it=classes_.find(cls);if(it!=classes_.end())for(auto& [n,m]:it->second.methods)names.insert(n);
        }
        for(auto& [n,v]:constants_)names.insert(n);
        for(auto& n:registry_.constant_names())names.insert(n);
        return {names.begin(),names.end()};
    }
    std::size_t collect_garbage() override{
        auto count=heap_.collect();
        std::erase_if(closures_,[](auto& x){return x.second.expired();});
        return count;
    }
    /// Public verifier/compilation entry: complete parsing and verification
    /// before touching persistent state.
    Value eval(std::string_view source){
        if(source.size()>limits().max_source)throw vm_detail::LimitError("source byte limit exceeded");
        auto ast=parse(source,"(eval)",local_names());
        auto p=lazuli::compile(ast,bytecode_limits());
        return execute(p);
    }
    Value evaluate_toplevel(std::string_view source,const Value& locals={}) override{
        try{
            if(locals.is_nil())return eval(source);
            if(!locals.is_hash())throw Error("expected hash of locals","TypeError");
            if(source.size()>limits().max_source)throw vm_detail::LimitError("source byte limit exceeded");
            auto scope=std::make_shared<Scope>();scope->values=top_->values;scope->default_visibility=top_->default_visibility;
            for(auto& [key,value]:locals.hash_items()){
                if(!key.is_string()&&!key.is_symbol())throw Error("invalid local variable name","NameError");
                auto name=key.as_string();auto tokens=lex(name);
                if(tokens.size()!=2||tokens.front().kind!=TokenKind::Identifier||tokens.front().text!=name)
                    throw Error("invalid local variable name "+name,"NameError");
                if(scope->values.size()>=limits().max_collection&&!scope->values.contains(name))throw Error("local variable limit","RangeError");
                scope->values[name]=value;
            }
            std::vector<std::string> names;for(auto& [n,v]:scope->values)names.push_back(n);
            auto owned=std::make_shared<const Program>(lazuli::compile(parse(source,"(template)",names),bytecode_limits()));
            verify(*owned,bytecode_limits());
            Evaluation evaluation(*this);HeapScope heap_scope(heap_);
            if(evaluation.outer)return protect([&]{return execute_owned(owned,scope);});
            return execute_owned(owned,scope);
        }catch(const ParseError& e){throw Error(e.what(),"SyntaxError");}
        catch(const BytecodeError& e){throw Error(e.what(),"SyntaxError");}
    }
    Value execute(const Program& p){
        verify(p,bytecode_limits());
        auto owned=std::make_shared<const Program>(p);
        Evaluation evaluation(*this);HeapScope heap_scope(heap_);
        if(evaluation.outer)return protect([&]{return execute_owned(owned,top_);});
        return execute_owned(owned,top_);
    }
    Value invoke(const Value& receiver,std::string_view method,const std::vector<Value>& args={},const Value& block={}) override {
        Evaluation evaluation(*this);HeapScope heap_scope(heap_);
        auto callback=[&]{return call(receiver,method,args,block,false);};
        return evaluation.outer?protect(callback):callback();
    }
    Value yield(const Value& block,const std::vector<Value>& args={}) override {
        Evaluation evaluation(*this);HeapScope heap_scope(heap_);
        auto callback=[&]()->Value{
            auto closure=closure_from(block);auto& fn=closure->program->functions[closure->function];
            if(args.size()>limits().max_collection)throw vm_detail::LimitError("block argument count limit exceeded");
            Frame f=closure->captured;f.program=closure->program;f.scope=std::make_shared<Scope>();f.scope->parent=closure->captured.scope;
            declare(f.scope,fn,true);
            const std::vector<Value>* actual=&args;
            if(!closure->lambda&&fn.parameters.size()>1&&args.size()==1&&args[0].is_array())
                actual=&args[0].array_items();
            auto id=target();f.next_target=id;
            f.break_target=closure->lambda?id:closure->call_break_target;
            if(closure->lambda)f.return_target=id;
            try{bind_parameters(f,fn,*actual,{},closure->lambda);return run(closure->function,f);}
            catch(Control& c){
                if(c.target==id&&(c.kind==Control::Kind::Next||closure->lambda))return c.value;
                throw;
            }
        };
        return evaluation.outer?protect(callback):callback();
    }
    bool require(std::string_view feature) override {
        HeapScope heap_scope(heap_);Evaluation evaluation(*this);
        auto name=vm_detail::normalize_feature(feature);
        if(name.empty()||name.find('\0')!=name.npos)throw Error("invalid feature name","LoadError");
        if(loaded_.count(name)||loading_.count(name))return false;
        loading_.insert(name);
        struct LoadingGuard{std::set<std::string,std::less<>>& loading;std::string name;~LoadingGuard(){loading.erase(name);}}guard{loading_,name};
        if(registry_.load(name)){loaded_.insert(name);return true;}
        if(!capability(Capability::Filesystem))throw Error("cannot load such file -- "+name,"LoadError");
        std::filesystem::path relative(name+".rb"),selected;
        std::error_code ec;
        for(auto& root:options_.load_paths){
            auto base=std::filesystem::weakly_canonical(root,ec);if(ec){ec.clear();continue;}
            auto candidate=std::filesystem::weakly_canonical(base/relative,ec);if(ec){ec.clear();continue;}
            auto in_root=candidate.lexically_relative(base);
            if(in_root.empty()||in_root.is_absolute()||*in_root.begin()=="..")continue;
            if(std::filesystem::is_regular_file(candidate,ec)&&!ec){selected=std::move(candidate);break;}
            ec.clear();
        }
        if(selected.empty())throw Error("cannot load such file -- "+name,"LoadError");
        auto identity=selected.string();
        if(loaded_.count(identity)||loading_.count(identity)){loaded_.insert(name);return false;}
        loading_.insert(identity);LoadingGuard file_guard{loading_,identity};
        auto source=read_file(selected,limits().max_source);
        auto program=std::make_shared<const Program>(lazuli::compile(parse(source),bytecode_limits()));
        auto scope=std::make_shared<Scope>();scope->default_visibility=Visibility::Private;
        (void)protect([&]{return execute_owned(program,scope);});
        loaded_.insert(name);loaded_.insert(identity);return true;
    }
};
}
#endif // LAZULI_VM_HPP
