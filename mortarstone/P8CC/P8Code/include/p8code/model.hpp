#pragma once
#include "isa.hpp"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace p8code {
using Id = std::uint32_t;
using Word = std::uint64_t;
inline constexpr Id none = std::numeric_limits<Id>::max();
inline constexpr Id boolean = 0, i8 = 1, u8 = 2, i16 = 3, u16 = 4,
                     i32 = 5, u32 = 6, i64 = 7, u64 = 8;
inline constexpr std::size_t max_items = 4096, max_code = 65536, max_bytes = 16u<<20,
                             max_stack = 1024, max_type_depth = 64;
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
inline void require(bool yes, std::string_view message) {
    if (!yes) throw Error(std::string(message));
}
template<class T> const T& at(const std::vector<T>& v, std::uint64_t i) {
    require(i < v.size(), "index outside descriptor"); return v[static_cast<std::size_t>(i)];
}
enum class Kind : std::uint8_t { boolean, sint, uint, own, record, sum, closure, builder, buffer, closure_shared, closure_mut, future, tx, rx, set64, nursery, join, taskid, send_offer, recv_offer, timer_offer, select_set, character, enumeration, array, rc, arc, gc, pinned, cell, atomic, mutex, guard, regex, utf8, command_template, command, waker, generator, actor_ref, mailbox, behavior, session_endpoint, cell_ref, cell_result, process_cap, process, pipe, event_cap };
struct Type {
    Kind kind{};
    Id arg = 0; // bit width, owning pointee, or closure function
    std::vector<std::vector<Id>> variants; // record has one field list
    bool operator==(const Type&) const = default;
};
inline std::vector<Type> builtin_types() {
    return {{Kind::boolean,1,{}},{Kind::sint,8,{}},{Kind::uint,8,{}},
            {Kind::sint,16,{}},{Kind::uint,16,{}},{Kind::sint,32,{}},
            {Kind::uint,32,{}},{Kind::sint,64,{}},{Kind::uint,64,{}}};
}
struct StackType { Id type = none, variant = none; bool operator==(const StackType&) const = default; };
struct Constant { Id type; Word bits; bool operator==(const Constant&) const = default; };
struct Instruction {
    Opcode op{};
    std::vector<std::int64_t> args;
    bool operator==(const Instruction&) const = default;
};
struct Block {
    std::vector<StackType> input;
    std::vector<Instruction> code;
    bool operator==(const Block&) const = default;
};
struct Signature {
    std::vector<Id> params, results;
    bool operator==(const Signature&) const = default;
};
struct Resume { Id pending=none, ready=none; bool operator==(const Resume&) const = default; };
struct Function {
    Id signature = 0;
    std::vector<Id> captures, locals; // params, captures, then locals form the frame
    std::vector<Block> blocks;
    std::vector<std::vector<Id>> case_tables;
    bool async=false;
    std::vector<Resume> resumes;
    bool operator==(const Function&) const = default;
};
struct StorageDecl {Id type,initial=none;bool operator==(const StorageDecl&) const=default;};
struct Handler {Id function,type,block;bool operator==(const Handler&)const=default;};
struct Witness {Id signature;std::vector<Id> methods;bool operator==(const Witness&)const=default;};
struct CommandArg {Id slot=none;std::string literal;bool operator==(const CommandArg&)const=default;};
struct CommandDesc {std::string program;Id arity;std::vector<CommandArg> args;bool operator==(const CommandDesc&)const=default;};
struct Module {
    std::uint64_t required = 1, optional = 0;
    std::vector<Type> types = builtin_types();
    std::vector<Constant> constants;
    std::vector<Signature> signatures;
    std::vector<Function> functions;
    Id entry = 0;
    std::vector<StorageDecl> globals{},tls{},tasklocals{};
    std::vector<Handler> handlers{};
    std::vector<Id> imports{};
    std::vector<Witness> witnesses{};
    std::vector<std::string> texts{};
    std::vector<CommandDesc> commands{};
    bool operator==(const Module&) const = default;
};
struct KindDecl {std::string_view name;Kind kind;Word feature;bool typed;};
inline constexpr KindDecl extensions[]={
 {"nursery",Kind::nursery,8,false},{"join",Kind::join,8,true},{"taskid",Kind::taskid,8,false},
 {"send_offer",Kind::send_offer,16,true},{"recv_offer",Kind::recv_offer,16,true},{"timer_offer",Kind::timer_offer,16,false},{"select_set",Kind::select_set,16,true},
 {"char",Kind::character,1,false},{"enum",Kind::enumeration,1,false},{"array",Kind::array,1,false},
 {"rc",Kind::rc,512,true},{"arc",Kind::arc,640,true},{"gc",Kind::gc,512,true},{"pinned",Kind::pinned,4096,true},{"cell",Kind::cell,512,true},
 {"atomic",Kind::atomic,128,true},{"mutex",Kind::mutex,128,true},{"guard",Kind::guard,128,true},
 {"regex",Kind::regex,256,false},{"utf8",Kind::utf8,256,false},{"command_template",Kind::command_template,256,true},{"command",Kind::command,256,false},
 {"waker",Kind::waker,8,false},{"generator",Kind::generator,8,true},
 {"actor_ref",Kind::actor_ref,64,true},{"mailbox",Kind::mailbox,64,true},{"behavior",Kind::behavior,64,false},{"session",Kind::session_endpoint,2048,false},{"cell_ref",Kind::cell_ref,512,true},{"cell_result",Kind::cell_result,512,true},
 {"process_cap",Kind::process_cap,1024,false},{"process",Kind::process,1024,false},{"pipe",Kind::pipe,1024,false},{"event_cap",Kind::event_cap,1024,false}
};
inline const KindDecl* kind_decl(Kind k){for(const auto& d:extensions)if(d.kind==k)return &d;return nullptr;}
inline const KindDecl* kind_decl(std::string_view n){for(const auto& d:extensions)if(d.name==n)return &d;return nullptr;}
inline bool extended_manifest(const Module& m){
    return !m.handlers.empty()||!m.imports.empty()||!m.witnesses.empty()||!m.texts.empty()||!m.commands.empty();
}
inline bool valid_utf8(std::string_view text) {
    for(std::size_t i=0;i<text.size();){auto c=static_cast<unsigned char>(text[i++]);if(c<128)continue;
        unsigned n;Word cp,min;
        if(c>=0xc2&&c<=0xdf){n=1;cp=c&31;min=128;}
        else if(c>=0xe0&&c<=0xef){n=2;cp=c&15;min=2048;}
        else if(c>=0xf0&&c<=0xf4){n=3;cp=c&7;min=65536;}
        else return false;
        if(n>text.size()-i)return false;
        while(n--){auto d=static_cast<unsigned char>(text[i++]);if((d&0xc0)!=0x80)return false;cp=(cp<<6)|(d&63);}
        if(cp<min||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff))return false;
    }return true;
}
inline bool closure_kind(Kind k) {return k==Kind::closure||k==Kind::closure_shared||k==Kind::closure_mut;}
inline Kind closure_mode(Id n) {require(n<=2,"invalid closure kind");return n==0?Kind::closure_shared:n==1?Kind::closure_mut:Kind::closure;}
inline bool scalar(const Type& t) {
    return t.kind == Kind::boolean || t.kind == Kind::sint || t.kind == Kind::uint;
}
inline bool copy_type(const Type& t) {return scalar(t)||t.kind==Kind::set64||t.kind==Kind::character||t.kind==Kind::enumeration||t.kind==Kind::taskid||t.kind==Kind::behavior;}
inline bool integer(const Type& t) { return t.kind == Kind::sint || t.kind == Kind::uint; }
inline Word mask(unsigned w) { require(w>0&&w<=64,"invalid bit width"); return w==64 ? ~Word{0} : (Word{1}<<w)-1; }
inline bool fits(const Type& t, std::int64_t v) {
    if (t.kind == Kind::boolean) return v==0 || v==1;
    if (t.kind == Kind::uint) return v>=0 && static_cast<Word>(v)<=mask(t.arg);
    if (t.kind != Kind::sint) return false;
    if (t.arg==64) return true;
    const auto lim = std::int64_t{1}<<(t.arg-1);
    return v>=-lim && v<lim;
}
inline Id arg(const Instruction& i, std::size_t n) {
    auto x = at(i.args,n);
    require(x>=0 && static_cast<Word>(x)<none,"expected unsigned descriptor operand");
    return static_cast<Id>(x);
}
inline std::size_t operand_count(const OpcodeInfo& i) {
    return i.operands.empty()?0:1+std::count(i.operands.begin(),i.operands.end(),',');
}
inline Id find_type(const Module& m, Kind k, Id a) {
    for(Id i=0;i<m.types.size();++i)
        if(m.types[i].kind==k && m.types[i].arg==a) return i;
    throw Error("required constructed type is undeclared");
}
inline std::vector<Id> frame_types(const Module& m,const Function& f) {
    auto r=at(m.signatures,f.signature).params;
    r.insert(r.end(),f.captures.begin(),f.captures.end());
    r.insert(r.end(),f.locals.begin(),f.locals.end());
    return r;
}
inline Id unique_sum(const Module& m,const std::vector<std::vector<Id>>& v) {
    Id result=none;
    for(Id i=0;i<m.types.size();++i)if(m.types[i].kind==Kind::sum&&m.types[i].variants==v) {
        require(result==none,"ambiguous channel status sum");result=i;
    }
    require(result!=none,"channel status sum not declared");return result;
}
inline Id send_status(const Module& m,Id t){return unique_sum(m,{{},{t},{t}});}
inline Id recv_status(const Module& m,Id t){return unique_sum(m,{{t},{},{}});}
inline bool channel_payload(const Module& m,Id root) {
    // Until the mobile-name profile is implemented, exclude all endpoints and
    // opaque executable captures from payload graphs; this also excludes queue cycles.
    std::vector<bool> seen(m.types.size());std::vector<Id> todo{root};
    while(!todo.empty()){
        auto x=todo.back();todo.pop_back();require(x<m.types.size(),"bad type graph");if(seen[x])continue;seen[x]=true;
        const auto& t=m.types[x];
        if(copy_type(t))continue;
        if(t.kind==Kind::own||t.kind==Kind::buffer||t.kind==Kind::builder)todo.push_back(t.arg);
        else if((t.kind==Kind::tx||t.kind==Kind::rx||t.kind==Kind::actor_ref)&&(m.required&32)&&t.arg!=root)todo.push_back(t.arg);
        else if(t.kind==Kind::record||t.kind==Kind::sum||t.kind==Kind::array)
            for(const auto& v:t.variants)for(auto y:v)todo.push_back(y);
        else return false;
    }
    return true;
}
inline Id unique_record(const Module& m,const std::vector<Id>& v) {
    Id result=none;for(Id i=0;i<m.types.size();++i)if(m.types[i].kind==Kind::record&&m.types[i].variants==std::vector<std::vector<Id>>{v}) {
        require(result==none,"ambiguous structural record");result=i;
    }require(result!=none,"required structural record not declared");return result;
}
inline Id singleton(const Module& m,Kind k){return find_type(m,k,0);}
inline Id option_type(const Module& m,Id t){return unique_sum(m,{{},{t}});}
inline Id outcome_type(const Module& m,Id t){return unique_sum(m,{{t},{},{}});}
inline Id send_result(const Module& m,Id t,Kind endpoint=Kind::tx){return unique_record(m,{find_type(m,endpoint,t),send_status(m,t)});}
inline Id recv_result(const Module& m,Id t,Kind endpoint=Kind::rx){return unique_record(m,{find_type(m,endpoint,t),option_type(m,t)});}
inline bool type_property(const Module& m,Id root,bool unpin=false) {
    std::vector<bool> seen(m.types.size());std::vector<Id> todo{root};
    while(!todo.empty()){
        auto x=todo.back();todo.pop_back();require(x<m.types.size(),"bad type graph");if(seen[x])continue;seen[x]=true;
        const auto& t=m.types[x];
        if(copy_type(t)||t.kind==Kind::regex||t.kind==Kind::utf8||t.kind==Kind::command)continue;
        if(t.kind==Kind::guard||t.kind==Kind::pinned||t.kind==Kind::cell_ref||t.kind==Kind::cell_result)return false;
        if(t.kind==Kind::own||t.kind==Kind::buffer||t.kind==Kind::builder||t.kind==Kind::rc||t.kind==Kind::arc||t.kind==Kind::cell||t.kind==Kind::mutex||t.kind==Kind::atomic)todo.push_back(t.arg);
        else if(t.kind==Kind::record||t.kind==Kind::sum||t.kind==Kind::array)for(const auto& v:t.variants)for(auto y:v)todo.push_back(y);
        else if(closure_kind(t.kind)){if(unpin)return false;for(auto y:at(m.functions,t.arg).captures)todo.push_back(y);}
        else if(unpin)return false;
    }
    return true;
}
inline bool gc_payload(const Module& m,Id root){
    std::vector<bool> seen(m.types.size());std::vector<Id> todo{root};
    while(!todo.empty()){auto x=todo.back();todo.pop_back();require(x<m.types.size(),"bad GC type");if(seen[x])continue;seen[x]=true;
        const auto& t=m.types[x];if(copy_type(t)||t.kind==Kind::utf8||t.kind==Kind::regex)continue;
        if(t.kind==Kind::gc||t.kind==Kind::own||t.kind==Kind::buffer)todo.push_back(t.arg);
        else if(t.kind==Kind::record||t.kind==Kind::sum||t.kind==Kind::array)for(const auto& v:t.variants)for(auto y:v)todo.push_back(y);
        else return false;
    }return true;
}
inline bool transient_type(const Module& m,Id root){
    std::vector<bool> seen(m.types.size());std::vector<Id> todo{root};
    while(!todo.empty()){auto x=todo.back();todo.pop_back();require(x<m.types.size(),"bad transient type");if(seen[x])continue;seen[x]=true;const auto& t=m.types[x];
        if(t.kind==Kind::cell_ref||t.kind==Kind::cell_result)return true;
        if(t.kind==Kind::record||t.kind==Kind::sum||t.kind==Kind::array)for(const auto& v:t.variants)for(auto y:v)todo.push_back(y);
        else if(t.kind==Kind::own||t.kind==Kind::buffer||t.kind==Kind::builder||t.kind==Kind::future||t.kind==Kind::cell||t.kind==Kind::rc||t.kind==Kind::arc||t.kind==Kind::gc||t.kind==Kind::mutex||t.kind==Kind::guard)todo.push_back(t.arg);
    }return false;
}
inline bool memory_order_allowed(const Module& m,Id order){return order==0||((m.required&8192)&&order<=4);}
inline bool native_result_type(const Type& t){return scalar(t)||t.kind==Kind::process_cap||t.kind==Kind::event_cap;}
inline bool clone_type(const Type& t) {
    return copy_type(t)||t.kind==Kind::rc||t.kind==Kind::arc||t.kind==Kind::cell||t.kind==Kind::mutex||t.kind==Kind::gc||t.kind==Kind::regex||t.kind==Kind::utf8||t.kind==Kind::actor_ref;
}
inline Id unit_type(const Module& m) {
    Id result=none;
    for(Id i=0;i<m.types.size();++i)if(m.types[i].kind==Kind::record&&m.types[i].variants==std::vector<std::vector<Id>>{{}}) {
        require(result==none,"ambiguous unit record");result=i;
    }
    require(result!=none,"unit record not declared");return result;
}
inline Id offer_result(const Module& m,Id offer) {
    auto t=at(m.types,offer);
    if(t.kind==Kind::send_offer)return send_result(m,t.arg);
    if(t.kind==Kind::recv_offer)return recv_result(m,t.arg);
    require(t.kind==Kind::timer_offer,"not an offer");return unit_type(m);
}
inline const std::vector<Id>& select_offers(const Module& m,Id layout) {
    const auto& t=at(m.types,layout);require(t.kind==Kind::record&&t.variants.size()==1&&!t.variants[0].empty()&&t.variants[0].size()<=64,"invalid select layout");
    return t.variants[0];
}
inline Id choice_type(const Module& m,Id layout) {
    const auto& offers=select_offers(m,layout);
    std::vector<std::vector<Id>> variants;
    for(std::size_t i=0;i<offers.size();++i){
        std::vector<Id> fields{offer_result(m,offers[i])};
        for(std::size_t j=0;j<offers.size();++j)if(j!=i)fields.push_back(offers[j]);
        variants.push_back(std::move(fields));
    }
    return unique_sum(m,variants);
}
inline const std::vector<Id>& protocol(const Module& m,Id layout) {
    const auto& t=at(m.types,layout);require(t.kind==Kind::record&&t.variants.size()==1&&t.variants[0].size()<=64,"invalid finite protocol layout");
    for(auto x:t.variants[0]){auto k=at(m.types,x);require((k.kind==Kind::tx||k.kind==Kind::rx)&&channel_payload(m,k.arg),"invalid protocol action");}
    return t.variants[0];
}
inline Id session_type(const Module& m,Id protocol_id,Id state,Id role){
    for(Id i=0;i<m.types.size();++i){const auto& t=m.types[i];if(t.kind==Kind::session_endpoint&&t.arg==protocol_id&&t.variants==std::vector<std::vector<Id>>{{state,role}})return i;}
    throw Error("required protocol endpoint state not declared");
}
inline Id session_result(const Module& m,const Type& endpoint,bool send){
    auto state=endpoint.variants[0][0],role=endpoint.variants[0][1];const auto& actions=protocol(m,endpoint.arg);
    require(state<actions.size(),"completed session endpoint");
    auto action=at(m.types,actions[state]);
    require(send==((action.kind==Kind::tx)!=(role!=0)),"protocol action not dual");
    std::vector<Id> v{session_type(m,endpoint.arg,state+1,role)};
    if(!send)v.push_back(action.arg);
    return unique_sum(m,{v,{}});
}
inline Id generator_type(const Module& m,Id f) {
    for(Id i=0;i<m.types.size();++i)if(m.types[i].kind==Kind::generator&&m.types[i].arg==f)return i;
    return none;
}
inline Id gen_step(const Module& m,Id generator) {
    const auto& t=at(m.types,generator);require(t.kind==Kind::generator,"expected generator");
    const auto& sig=at(m.signatures,at(m.functions,t.arg).signature);
    return unique_sum(m,{{t.variants[0][0],generator},{sig.results[0]}});
}
inline Id behavior_type(const Module& m,Id f){return find_type(m,Kind::behavior,f);}
inline Id actor_message(const Module& m,Id f) {
    const auto& fn=at(m.functions,f);const auto& sig=at(m.signatures,fn.signature);
    require(fn.async&&sig.params.size()==2&&sig.results==std::vector<Id>{unit_type(m)},"actor body must take state/mailbox and return unit");
    const auto& t=at(m.types,sig.params[1]);require(t.kind==Kind::mailbox,"actor body lacks mailbox");return t.arg;
}
struct FrameLayout {
    std::vector<Id> types, region;
    std::vector<std::vector<Id>> allocation;
    std::size_t lexical_count=0;
    Id global_base=none,tls_base=none,task_base=none;
};
inline FrameLayout layout(const Module& m,const Function& f) {
    FrameLayout r;
    r.types=frame_types(m,f);r.lexical_count=r.types.size();
    r.region.resize(r.lexical_count,0);
    for(const auto& b:f.blocks) {
        std::vector<Id> ids(b.code.size(),none);
        for(std::size_t k=0;k<b.code.size();++k)if(b.code[k].op==Opcode::ALLOCA) {
            require(r.types.size()<max_stack,"frame allocation site limit");
            const auto& i=b.code[k];auto t=arg(i,0),reg=arg(i,1);
            require(reg!=0,"ALLOCA requires explicit region");at(m.types,t);
            ids[k]=static_cast<Id>(r.types.size());r.types.push_back(t);r.region.push_back(reg);
        }
        r.allocation.push_back(std::move(ids));
    }
    auto append=[&](const std::vector<StorageDecl>& ds){for(auto d:ds){require(r.types.size()<max_stack,"storage root limit");r.types.push_back(d.type);r.region.push_back(0);}};
    r.global_base=static_cast<Id>(r.types.size());append(m.globals);
    r.tls_base=static_cast<Id>(r.types.size());append(m.tls);
    r.task_base=static_cast<Id>(r.types.size());append(m.tasklocals);
    return r;
}
inline void validate_catalogue(const Module& m) {
    require((m.required&1)!=0 && ((m.required|m.optional)&~Word{0xffff})==0
        && !(m.required&m.optional),"invalid feature masks");
    for(auto p:profiles) if(m.required&p.bit)
        require((m.required&p.dependencies)==p.dependencies,"missing profile dependency");
    require(m.types.size()>=9 && m.types.size()<=max_items,"invalid type count");
    auto builtin=builtin_types();
    require(std::equal(builtin.begin(),builtin.end(),m.types.begin()),"builtin type IDs changed");
    require(m.constants.size()<=max_items && m.signatures.size()<=max_items &&
            !m.functions.empty() && m.functions.size()<=max_items,"module descriptor limit");
    require(m.entry<m.functions.size(),"invalid entry function");
    for(Id i=9;i<m.types.size();++i) {
        const auto& t=m.types[i];
        if(const auto* d=kind_decl(t.kind)) {
            require((m.required&d->feature)==d->feature,"extended type feature missing");
            if(t.kind==Kind::generator){const auto& f=at(m.functions,t.arg);require(f.async&&t.variants.size()==1&&t.variants[0].size()==1,"generator body/descriptor");
                at(m.types,t.variants[0][0]);for(Id j=9;j<i;++j)require(!(m.types[j].kind==Kind::generator&&m.types[j].arg==t.arg),"duplicate generator function");}
            else if(t.kind==Kind::behavior){actor_message(m,t.arg);require(t.variants.empty(),"behavior metadata");for(Id j=9;j<i;++j)require(!(m.types[j]==t),"duplicate behavior");}
            else if(t.kind==Kind::session_endpoint){
                require(t.variants.size()==1&&t.variants[0].size()==2,"bad endpoint descriptor");
                const auto& actions=protocol(m,t.arg);require(t.variants[0][0]<=actions.size()&&t.variants[0][1]<=1,"invalid endpoint state");
                for(Id j=9;j<i;++j)require(!(m.types[j]==t),"duplicate endpoint state");
            }
            else if(t.kind==Kind::character)require((t.arg==8||t.arg==32)&&t.variants.empty(),"bad character type");
            else if(t.kind==Kind::enumeration)require(t.arg>0&&t.variants.empty(),"bad enum type");
            else if(t.kind==Kind::array) {
                require(t.arg<=max_items&&t.variants.size()==1&&t.variants[0].size()==t.arg,"bad array layout");
                for(auto x:t.variants[0]){at(m.types,x);require(x==t.variants[0][0],"heterogeneous array");}
                require(t.arg>0,"zero length fixed array not supported");
            } else {
                require(t.variants.empty(),"extended type payload");
                if(d->typed)at(m.types,t.arg);else require(t.arg==0,"unexpected type argument");
                if(t.kind==Kind::atomic)require(integer(at(m.types,t.arg))||t.arg==boolean,"atomic scalar required");
                if(t.kind==Kind::mutex)require(type_property(m,t.arg),"mutex payload must be suspension-safe");
                if(t.kind==Kind::pinned)require(at(m.types,t.arg).kind==Kind::own,"pin requires Own type");
                for(Id j=9;j<i;++j)require(!(m.types[j]==t),"duplicate extended type");
            }
        } else if(t.kind==Kind::set64) {
            require(t.arg==u8&&t.variants.empty(),"set64 must use u8 ordinals");
            for(Id j=9;j<i;++j) require(!(m.types[j]==t),"duplicate set64");
        } else if(t.kind==Kind::own || closure_kind(t.kind) || t.kind==Kind::builder || t.kind==Kind::buffer || t.kind==Kind::future || t.kind==Kind::tx || t.kind==Kind::rx) {
            require(t.variants.empty(),"indirection type payload");
            if(!closure_kind(t.kind)) { at(m.types,t.arg); require(m.required&2,"ownership profile required"); if(t.kind==Kind::future)require(m.required&8,"async profile required");if(t.kind==Kind::tx||t.kind==Kind::rx)require(m.required&16,"CSP profile required"); }
            else { require(!at(m.functions,t.arg).async,"closure cannot target async body"); require(m.required&4,"higher-order profile required"); }
            for(Id j=9;j<i;++j) {
                require(!(m.types[j]==t),"duplicate constructed type");
                require(!(closure_kind(t.kind)&&closure_kind(m.types[j].kind)&&m.types[j].arg==t.arg),"function has conflicting closure kinds");
            }
        } else {
            require(t.kind==Kind::record || t.kind==Kind::sum,"invalid custom type");
            require(t.arg==0 && !t.variants.empty() && t.variants.size()<=max_items &&
                    (t.kind!=Kind::record || t.variants.size()==1),"invalid aggregate descriptor");
            for(const auto& v:t.variants) {
                require(v.size()<=max_items,"aggregate arity limit");
                for(auto x:v) at(m.types,x);
            }
        }
    }
    // Reject inline cycles (indirection through own/closure breaks the layout cycle).
    std::vector<unsigned> heights(m.types.size()), active(m.types.size());
    auto depth=[&](auto&& self,Id x,unsigned nesting)->unsigned {
        require(nesting<=max_type_depth,"inline type depth limit");
        if(heights[x]) { require(heights[x]+nesting-1<=max_type_depth,"inline type depth limit"); return heights[x]; }
        require(!active[x],"infinite inline recursive type");
        active[x]=1; unsigned h=1;
        const auto& t=m.types[x];
        if(t.kind==Kind::record||t.kind==Kind::sum||t.kind==Kind::array)for(const auto& v:t.variants) for(auto y:v) h=std::max(h,1+self(self,y,nesting+1));
        active[x]=0; return heights[x]=h;
    };
    for(Id x=0;x<m.types.size();++x) depth(depth,x,1);
    for(auto c:m.constants) {
        const auto& t=at(m.types,c.type);
        if(t.kind==Kind::behavior||t.kind==Kind::waker)require(c.bits==0,"invalid descriptor constant");
        else if(t.kind==Kind::utf8)require(c.bits<m.texts.size(),"text constant outside pool");
        else if(t.kind==Kind::command_template){require(c.bits<m.commands.size(),"command template outside pool");const auto& layout=at(m.types,t.arg);require(layout.kind==Kind::record&&layout.variants[0].size()==m.commands[c.bits].arity,"command arity mismatch");for(auto field:layout.variants[0])require(at(m.types,field).kind==Kind::utf8,"command argument type");}
        else if(t.kind==Kind::character)require(t.arg==8?c.bits<=255:c.bits<=0x10ffff&&!(c.bits>=0xd800&&c.bits<=0xdfff),"invalid character constant");
        else if(t.kind==Kind::enumeration)require(c.bits<t.arg,"invalid enum constant");
        else if(t.kind==Kind::atomic)require((c.bits&~mask(at(m.types,t.arg).arg))==0,"invalid atomic initializer");
        else require(scalar(t) && (c.bits&~mask(t.arg))==0,"invalid scalar constant");
    }
    require(m.handlers.size()<=max_items&&m.imports.size()<=max_items&&m.witnesses.size()<=max_items&&m.texts.size()<=max_items&&m.commands.size()<=max_items,"extended manifest limit");
    for(auto h:m.handlers){at(m.types,h.type);at(at(m.functions,h.function).blocks,h.block);}
    for(auto i:m.imports)at(m.signatures,i);
    for(const auto& w:m.witnesses){at(m.signatures,w.signature);require(!w.methods.empty()&&w.methods.size()<=max_items,"witness method limit");
        for(auto f:w.methods){auto& fn=at(m.functions,f);require(fn.signature==w.signature&&!fn.async&&fn.captures.empty(),"witness method signature");}}
    for(const auto& t:m.texts)require(t.size()<=1048576&&valid_utf8(t),"invalid UTF-8 literal");
    for(const auto& c:m.commands){require(c.arity<=1024&&c.args.size()<=1024&&!c.program.empty()&&c.program.size()<=65536&&c.program.find('\0')==std::string::npos,"invalid command descriptor");
        for(const auto& a:c.args)require(a.slot==none?(a.literal.size()<=65536&&a.literal.find('\0')==std::string::npos):a.slot<c.arity&&a.literal.empty(),"invalid command argument descriptor");}
    for(const auto* declarations:{&m.globals,&m.tls,&m.tasklocals}){
        require(declarations->size()<=max_items,"storage descriptor limit");
        for(auto d:*declarations){at(m.types,d.type);require(type_property(m,d.type),"storage type must be suspend-safe");
            if(d.initial!=none)require(at(m.constants,d.initial).type==d.type,"storage initializer type mismatch");}
    }
    auto types=[&](const std::vector<Id>& v) {
        require(v.size()<=max_stack,"type vector limit");
        for(auto x:v) {at(m.types,x);require(!transient_type(m,x),"transient cell type in ordinary storage/signature");}
    };
    for(const auto& s:m.signatures) {types(s.params); types(s.results);}
    std::size_t count=0, blocks=0;
    for(const auto& f:m.functions) {
        const auto& sg=at(m.signatures,f.signature); types(f.captures); types(f.locals);
        if(f.async) {
            require((m.required&8)&&f.captures.empty()&&sg.results.size()==1,"async body needs profile, one result, no captures");
            for(auto p:sg.params)require(type_property(m,p),"async parameter is not suspension-safe");
            require(f.resumes.size()<=max_items,"resume table limit");
            for(auto r:f.resumes) {
                at(f.blocks,r.ready);
                if(r.pending!=none) {
                    const auto slots=frame_types(m,f);require(r.pending>=sg.params.size()&&at(m.types,at(slots,r.pending)).kind==Kind::future,"pending field must be future local");
                }
            }
        } else require(f.resumes.empty(),"resume metadata outside async body");
        require(frame_types(m,f).size()<=max_stack,"frame limit");
        require(f.captures.empty() || (m.required&4),"captures need higher-order profile");
        require(!f.blocks.empty() && f.blocks.size()<=max_items &&
                f.case_tables.size()<=max_items,"block/table limit");
        blocks+=f.blocks.size(); require(blocks<=max_code,"module block limit");
        require(f.blocks[0].input.empty(),"entry block stack must be empty");
        for(const auto& tab:f.case_tables) {
            require(!tab.empty()&&tab.size()<=max_items,"case table limit");
            for(auto b:tab) at(f.blocks,b);
        }
        for(const auto& b:f.blocks) {
            require(b.input.size()<=max_stack && !b.code.empty()&&b.code.size()<=max_code,"block size limit");
            for(auto s:b.input) {
                const auto& t=at(m.types,s.type);
                if(s.variant!=none) require((t.kind==Kind::sum&&s.variant<t.variants.size())||(t.kind==Kind::cell_result&&s.variant<2),"bad variant refinement");
            }
            count+=b.code.size(); require(count<=max_code,"module instruction limit");
            for(std::size_t j=0;j<b.code.size();++j) {
                const auto& i=b.code[j]; auto info=lookup(i.op);
                require(info!=nullptr,"reserved/unknown opcode");
                require((m.required&info->requires_mask)==info->requires_mask,"opcode feature missing");
                require(i.args.size()==operand_count(*info),"bad operand count");
                auto fields=info->operands;
                for(auto v:i.args) {
                    const auto comma=fields.find(',');
                    const auto kind=fields.substr(0,comma);
                    if(kind!="integer_immediate") require(v>=0 && static_cast<Word>(v)<none,"invalid unsigned operand");
                    if(comma!=std::string_view::npos) fields.remove_prefix(comma+1);
                }
                require(info->terminator==(j+1==b.code.size()),"terminator must end block");
            }
        }
    }
    require(m.functions[m.entry].captures.empty(),"entry cannot have captures");
}
} // namespace p8code
