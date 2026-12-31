#include <archcompute/compute.hpp>
#include <stdexcept>
#ifdef ARCHCOMPUTE_EXTENS1BL
#include <extens1bl.h>
namespace archcompute {
namespace {
struct State{
    std::span<const PlacementCandidate> candidates;
    std::size_t offset,node;
    Type type;Op op;
};
void count(ex1_call* c,void* user,const ex1_value*,size_t){
    ex1_value v{};v.type=EX1_I64;v.as.i64=static_cast<int64_t>(static_cast<State*>(user)->candidates.size());ex1_return(c,&v);
}
void info(ex1_call* c,void* user,const ex1_value* args,size_t argc){
    auto* s=static_cast<State*>(user);
    if(argc!=2||args[0].as.i64<0||static_cast<std::uint64_t>(args[0].as.i64)>=s->candidates.size()){ex1_fail(c,"invalid placement candidate index");return;}
    auto& candidate=s->candidates[static_cast<std::size_t>(args[0].as.i64)];auto field=args[1].as.i64;ex1_value v{};v.type=EX1_I64;
    if(field==0)v.as.i64=static_cast<int64_t>(candidate.score);else if(field==1)v.as.i64=static_cast<int64_t>(candidate.count);
    else if(field==2)v.as.i64=static_cast<int64_t>(s->offset);else if(field==3)v.as.i64=static_cast<int64_t>(s->node);
    else if(field==4)v.as.i64=s->type;else if(field==5)v.as.i64=s->op;else{ex1_fail(c,"unknown placement field");return;}
    ex1_return(c,&v);
}
void resource(ex1_call* c,void* user,const ex1_value* args,size_t argc){
    auto* s=static_cast<State*>(user);
    if(argc!=1||args[0].as.i64<0||static_cast<std::uint64_t>(args[0].as.i64)>=s->candidates.size()){ex1_fail(c,"invalid placement candidate index");return;}
    auto& name=s->candidates[static_cast<std::size_t>(args[0].as.i64)].resource;
    ex1_value v{};v.type=EX1_STRING;v.as.string={name.data(),name.size()};ex1_return(c,&v);
}
}
bool extens1bl_available() noexcept{return true;}
PlacementHook script_policy(unsigned language,std::string source){
    if(language<EX1_CCAMR||language>EX1_MULL||!ex1_available(static_cast<ex1_language>(language))||source.empty()||source.size()>1u<<20)
        throw std::invalid_argument("unavailable interpreter or invalid placement script");
    return [language,source=std::move(source)](std::size_t node,std::size_t offset,Type type,Op op,std::span<const PlacementCandidate> candidates){
        State state{candidates,offset,node,type,op};
        std::unique_ptr<ex1_registry,decltype(&ex1_registry_free)> registry(ex1_registry_new(),ex1_registry_free);
        if(!registry)throw std::runtime_error("Extens1bl registry allocation");
        const ex1_type one[]={EX1_I64},two[]={EX1_I64,EX1_I64};
        const ex1_function functions[]={
            {"compute.count",nullptr,0,EX1_I64,count,&state},
            {"compute.info",two,2,EX1_I64,info,&state},
            {"compute.resource",one,1,EX1_STRING,resource,&state}
        };
        for(auto& fn:functions)if(ex1_register(registry.get(),&fn)!=EX1_OK)throw std::runtime_error("Extens1bl policy registration failed");
        ex1_session* raw=nullptr;if(ex1_open(registry.get(),static_cast<ex1_language>(language),&raw)!=EX1_OK)throw std::runtime_error("Extens1bl interpreter open failed");
        std::unique_ptr<ex1_session,decltype(&ex1_close)> session(raw,ex1_close);
        const ex1_tree* answer=nullptr;
        if(ex1_eval_tree(session.get(),source.data(),source.size(),"i64",&answer)!=EX1_OK||!answer||answer->value.type!=EX1_I64)
            throw std::runtime_error(std::string("Extens1bl policy error: ")+ex1_error(session.get()));
        auto index=answer->value.as.i64;
        if(index<0||static_cast<std::uint64_t>(index)>=candidates.size())throw std::invalid_argument("script selected ineligible placement");
        return static_cast<std::size_t>(index);
    };
}
}
#else
namespace archcompute {
bool extens1bl_available() noexcept{return false;}
PlacementHook script_policy(unsigned,std::string){throw std::runtime_error("Extens1bl placement support was not built");}
}
#endif
