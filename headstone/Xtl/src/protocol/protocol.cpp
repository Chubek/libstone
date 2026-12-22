#include "abnf.hpp"
#include "tcl.h"
#include <libmeta/Protocol.hpp>

#include <algorithm>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using xtl::protocol::Abnf;
using firestone::meta::MetaBinding;
using firestone::meta::MetaClass;
using firestone::meta::MetaField;
using firestone::meta::MetaObject;
using firestone::meta::Protocol;
using firestone::meta::Syntax;
using firestone::meta::SyntaxList;

struct TclFailure { int code; };
void check(int code) { if (code != TCL_OK) throw TclFailure{code}; }
class Obj {
    Tcl_Obj* p_;
public:
    explicit Obj(Tcl_Obj* p):p_(p) {
        if (!p_) throw std::bad_alloc();
        Tcl_IncrRefCount(p_);
    }
    Obj(const Obj& other):Obj(other.p_) {}
    Obj(Obj&& other) noexcept:p_(std::exchange(other.p_,nullptr)) {}
    ~Obj() { if (p_) Tcl_DecrRefCount(p_); }
    Tcl_Obj* get() const { return p_; }
};
Obj str(std::string_view s) { return Obj(Tcl_NewStringObj(s.data(),Tcl_Size(s.size()))); }
Obj integer(std::size_t n) { return Obj(Tcl_NewWideIntObj(Tcl_WideInt(n))); }
std::string value(Tcl_Obj* obj) {
    Tcl_Size n=0; auto s=Tcl_GetStringFromObj(obj,&n);
    return std::string(s,std::size_t(n));
}
void put(Tcl_Interp* ip,const Obj& dict,std::string_view key,const Obj& val) {
    check(Tcl_DictObjPut(ip,dict.get(),str(key).get(),val.get()));
}
void append(Tcl_Interp* ip,const Obj& list,const Obj& val) {
    check(Tcl_ListObjAppendElement(ip,list.get(),val.get()));
}
Obj eval(Tcl_Interp* ip,const std::vector<Obj>& args) {
    std::vector<Tcl_Obj*> argv;
    for (const auto& a:args) argv.push_back(a.get());
    check(Tcl_EvalObjv(ip,Tcl_Size(argv.size()),argv.data(),0));
    return Obj(Tcl_GetObjResult(ip));
}
void result(Tcl_Interp* ip,const Obj& obj) { Tcl_SetObjResult(ip,obj.get()); }
int fail(Tcl_Interp* ip,const char* msg) {
    Tcl_SetObjResult(ip,Tcl_NewStringObj(msg,-1)); return TCL_ERROR;
}
template<class F> int protect(Tcl_Interp* ip,F&& fn) noexcept {
    try { fn(); return TCL_OK; }
    catch (const TclFailure& e) { return e.code; }
    catch (const std::exception& e) { return fail(ip,e.what()); }
    catch (...) { return fail(ip,"protocol: unknown internal failure"); }
}
void require(bool cond,const char* msg) { if (!cond) throw std::runtime_error(msg); }
std::string canonical(Tcl_Interp* ip,std::string_view input) {
    require(input.find('\0')==std::string_view::npos,"protocol: NUL in command name");
    if (input.starts_with("::")) return std::string(input);
    auto ns=value(eval(ip,{str("::namespace"),str("current")}).get());
    return ns+(ns=="::"?"":"::")+std::string(input);
}
enum class Mode {text,binary,ascii};
std::string mode_name(Mode mode) {
    return mode==Mode::binary?"binary":mode==Mode::ascii?"ascii":"text";
}
Mode mode(Tcl_Interp* ip,Tcl_Obj* raw,bool packet) {
    auto s=value(eval(ip,{str("::alias"),str("-resolve"),Obj(raw)}).get());
    const std::string prefix=packet?"::meta::protocol::packet::":"::meta::protocol::abnf::";
    if (s.starts_with(prefix)) s.erase(0,prefix.size());
    if (s=="binary" || (!packet && s=="binay")) return Mode::binary;
    if (s=="text" || s=="utf8") return Mode::text;
    if (packet && s=="ascii") return Mode::ascii;
    if (!packet && s=="ascii") return Mode::text;
    throw std::runtime_error("protocol: unknown "+std::string(packet?"packet":"ABNF")+" mode "+s);
}
std::string wire(Tcl_Interp* ip,Tcl_Obj* obj,Mode m) {
    if (m!=Mode::binary) return value(obj);
    Tcl_Size n=0; auto bytes=Tcl_GetBytesFromObj(ip,obj,&n);
    if (!bytes) throw TclFailure{TCL_ERROR};
    return std::string(reinterpret_cast<const char*>(bytes),std::size_t(n));
}
Obj wire_obj(std::string_view bytes,Mode m) {
    if (m==Mode::binary)
        return Obj(Tcl_NewByteArrayObj(reinterpret_cast<const unsigned char*>(bytes.data()),Tcl_Size(bytes.size())));
    return str(bytes);
}
using Prefix=std::vector<std::string>;
Prefix callback(Tcl_Interp* ip,Tcl_Obj* arg,const std::string& ns) {
    Tcl_Size n=0; Tcl_Obj** elements=nullptr;
    check(Tcl_ListObjGetElements(ip,arg,&n,&elements));
    require(n>0,"protocol: empty handler prefix");
    Prefix words;
    for (Tcl_Size i=0;i<n;++i) words.push_back(value(elements[i]));
    auto& head=words[0];
    require(!head.empty() && head.find('\0')==std::string::npos,"protocol: invalid handler command");
    if (head.starts_with("this::")) head=ns+"::"+head.substr(6);
    else if (!head.starts_with("::")) head=ns+"::"+head;
    return words;
}
Obj prefix_obj(Tcl_Interp* ip,const Prefix& prefix) {
    Obj list(Tcl_NewListObj(0,nullptr));
    for (const auto& word:prefix) append(ip,list,str(word));
    return list;
}
Obj invoke(Tcl_Interp* ip,const Prefix& prefix,const Obj& arg) {
    std::vector<Obj> argv;
    for (const auto& word:prefix) argv.push_back(str(word));
    argv.push_back(arg);
    return eval(ip,argv);
}

struct Draft {
    std::string name, grammar, start;
    Mode envelope_mode=Mode::text,response_mode=Mode::text;
    Prefix transport,envelope,response;
    bool grammar_set=false;
};
struct Definition {
    Draft draft;
    MetaObject descriptor;
    Abnf abnf;
};
struct State { std::vector<Draft*> pending; };
constexpr const char* assoc="xtl::protocol::state";
State& state(Tcl_Interp* ip) {
    auto* s=static_cast<State*>(Tcl_GetAssocData(ip,assoc,nullptr));
    if (!s) throw std::runtime_error("protocol: interpreter state unavailable");
    return *s;
}
struct Pending {
    State& state;
    Pending(State& s,Draft& d):state(s) { state.pending.push_back(&d); }
    ~Pending() { state.pending.pop_back(); }
};
const Protocol& contract() {
    static const Protocol p(Syntax::identifier("xtl-wire-protocol"),{
        Syntax::identifier("transport"),Syntax::identifier("envelope-mode"),
        Syntax::identifier("envelope-handler"),Syntax::identifier("grammar"),
        Syntax::identifier("start"),Syntax::identifier("response-mode"),
        Syntax::identifier("response-handler")
    });
    return p;
}
MetaObject describe(Tcl_Interp* ip,const Draft& d) {
    std::vector<MetaField> fields;
    for (const auto& name:contract().required_fields()) fields.push_back({name});
    MetaClass schema(Syntax::identifier(d.name),std::move(fields));
    require(contract().matches(schema),"protocol: libmeta contract mismatch");
    std::vector<MetaBinding> bindings;
    auto bind=[&](const char* key,const std::string& val) {
        bindings.emplace_back(Syntax::identifier(key),Syntax::atom(val));
    };
    if (!d.transport.empty()) bind("transport",value(prefix_obj(ip,d.transport).get()));
    if (!d.envelope.empty()) {
        bind("envelope-mode",mode_name(d.envelope_mode));
        bind("envelope-handler",value(prefix_obj(ip,d.envelope).get()));
    }
    if (d.grammar_set) { bind("grammar",d.grammar); bind("start",d.start); }
    if (!d.response.empty()) {
        bind("response-mode",mode_name(d.response_mode));
        bind("response-handler",value(prefix_obj(ip,d.response).get()));
    }
    return MetaObject(std::move(schema),std::move(bindings));
}
Obj reflection(Tcl_Interp* ip,const Definition& d) {
    Obj dict(Tcl_NewDictObj());
    auto reflected=d.descriptor.reflect();
    put(ip,dict,"name",str(reflected.children[0].text));
    for (std::size_t i=1;i<reflected.children.size();++i) {
        const auto& field=reflected.children[i].children;
        put(ip,dict,field[0].text,str(field[1].text));
    }
    return dict;
}
Obj parsed(Tcl_Interp* ip,const Abnf& abnf,const Obj& input,Mode m,bool prefix) {
    auto bytes=wire(ip,input.get(),m);
    auto match=abnf.parse(bytes,prefix);
    require(match.matched,"ABNF: input does not match the envelope grammar");
    auto data=std::string_view(bytes);
    Obj dict(Tcl_NewDictObj()),captures(Tcl_NewDictObj());
    put(ip,dict,"consumed",integer(match.consumed));
    put(ip,dict,"envelope",wire_obj(data.substr(0,match.consumed),m));
    put(ip,dict,"payload",wire_obj(data.substr(match.consumed),m));
    // Keep spans rather than copying potentially quadratic recursive captures.
    std::map<std::string,std::vector<const xtl::protocol::Capture*>> groups;
    for (const auto& capture:match.captures) groups[capture.rule].push_back(&capture);
    for (const auto& [rule,group]:groups) {
        Obj list(Tcl_NewListObj(0,nullptr));
        for (auto c:group) {
            Obj span(Tcl_NewListObj(0,nullptr));
            append(ip,span,integer(c->offset)); append(ip,span,integer(c->length));
            append(ip,list,span);
        }
        put(ip,captures,rule,list);
    }
    put(ip,dict,"captures",captures);
    return dict;
}
Obj dispatch(Tcl_Interp* ip,const Definition& def,const Obj& input) {
    const auto& d=def.draft;
    auto envelope=parsed(ip,def.abnf,input,d.envelope_mode,true);
    auto semantic=invoke(ip,d.envelope,envelope);
    auto response=invoke(ip,d.response,semantic);
    auto bytes=wire(ip,response.get(),d.response_mode);
    if (d.response_mode==Mode::ascii)
        require(std::all_of(bytes.begin(),bytes.end(),[](unsigned char c){return c<128;}),
                "protocol: response is not ASCII");
    return wire_obj(bytes,d.response_mode);
}

enum class Setter {transport,envelope,response,grammar};
int set_field(Tcl_Interp* ip,int objc,Tcl_Obj* const* objv,Setter which) {
    return protect(ip,[&] {
        auto& pending=state(ip).pending;
        require(!pending.empty(),"protocol: setters are only valid inside a protocol definition");
        auto& d=*pending.back();
        switch (which) {
        case Setter::transport:
            require(objc==2,"usage: set_transport handler");
            require(d.transport.empty(),"protocol: duplicate transport");
            d.transport=callback(ip,objv[1],d.name);
            break;
        case Setter::envelope: {
            require(objc==3 || objc==5,"usage: set_envelope mode ?start grammar? handler");
            require(d.envelope.empty(),"protocol: duplicate envelope");
            auto m=mode(ip,objv[1],false);
            auto handler=callback(ip,objv[objc-1],d.name);
            if (objc==5) {
                require(!d.grammar_set,"protocol: duplicate grammar");
                d.start=value(objv[2]); d.grammar=value(objv[3]); d.grammar_set=true;
            }
            d.envelope_mode=m; d.envelope=std::move(handler);
            break;
        }
        case Setter::response: {
            require(objc==3,"usage: set_response mode handler");
            require(d.response.empty(),"protocol: duplicate response");
            auto m=mode(ip,objv[1],true);
            auto handler=callback(ip,objv[2],d.name);
            d.response_mode=m; d.response=std::move(handler);
            break;
        }
        case Setter::grammar:
            require(objc==3,"usage: set_grammar start grammar");
            require(!d.grammar_set,"protocol: duplicate grammar");
            d.start=value(objv[1]); d.grammar=value(objv[2]); d.grammar_set=true;
            break;
        }
        Tcl_ResetResult(ip);
    });
}
template<Setter S> int setter(ClientData,Tcl_Interp* ip,int n,Tcl_Obj* const* v) {
    return set_field(ip,n,v,S);
}
using Handle=std::shared_ptr<const Definition>;
void delete_handle(ClientData data) { delete static_cast<Handle*>(data); }
int instance(ClientData data,Tcl_Interp* ip,int n,Tcl_Obj* const* v) {
    // A handler may delete or rename the protocol command during dispatch.
    auto def=*static_cast<Handle*>(data);
    return protect(ip,[&] {
        require(n>=2,"usage: protocolName describe | parse bytes | receive bytes | exchange request");
        auto op=value(v[1]);
        if (op=="describe") {
            require(n==2,"usage: protocolName describe");
            result(ip,reflection(ip,*def));
        } else {
            require(n==3,"usage: protocolName parse bytes | receive bytes | exchange request");
            if (op=="parse") result(ip,parsed(ip,def->abnf,Obj(v[2]),def->draft.envelope_mode,true));
            else if (op=="receive") result(ip,dispatch(ip,*def,Obj(v[2])));
            else if (op=="exchange") {
                auto bytes=invoke(ip,def->draft.transport,Obj(v[2]));
                result(ip,dispatch(ip,*def,bytes));
            } else throw std::runtime_error("protocol: unknown operation "+op);
        }
    });
}
int define(ClientData,Tcl_Interp* ip,int n,Tcl_Obj* const* v) {
    return protect(ip,[&] {
        require(n==3,"usage: protocol name {body}");
        auto name=value(v[1]);
        require(!name.empty() && !name.ends_with("::"),"protocol: invalid name");
        Draft draft;
        draft.name=canonical(ip,name);
        require(!Tcl_FindCommand(ip,draft.name.c_str(),nullptr,0),"protocol: command already exists");
        // this:: is a genuine late-bound namespace alias, also usable inside handlers.
        eval(ip,{str("::alias"),str(draft.name+"::this"),str(draft.name)});
        {
            Pending pending(state(ip),draft);
            eval(ip,{str("::namespace"),str("eval"),str(draft.name),Obj(v[2])});
        }
        auto descriptor=describe(ip,draft);
        require(!draft.start.empty(),"protocol: empty ABNF start rule");
        Abnf grammar(draft.grammar,draft.start);
        require(!Tcl_FindCommand(ip,draft.name.c_str(),nullptr,0),"protocol: definition body created a conflicting command");
        auto name_copy=draft.name;
        auto handle=std::make_unique<Handle>(
            std::make_shared<Definition>(Definition{std::move(draft),std::move(descriptor),std::move(grammar)}));
        require(Tcl_CreateObjCommand(ip,name_copy.c_str(),instance,handle.get(),delete_handle)!=nullptr,
                "protocol: cannot register definition");
        handle.release();
        result(ip,str(name_copy));
    });
}
int abnf_parse(ClientData,Tcl_Interp* ip,int n,Tcl_Obj* const* v) {
    return protect(ip,[&] {
        require(n>=4 && n<=6,"usage: abnf::parse grammar start bytes ?mode? ?full|prefix?");
        auto m=n>=5?mode(ip,v[4],false):Mode::text;
        auto option=n==6?value(v[5]):"full";
        require(option=="full" || option=="prefix","ABNF: expected full or prefix");
        Abnf grammar(value(v[1]),value(v[2]));
        result(ip,parsed(ip,grammar,Obj(v[3]),m,option=="prefix"));
    });
}
int abnf_validate(ClientData,Tcl_Interp* ip,int n,Tcl_Obj* const* v) {
    return protect(ip,[&] {
        require(n==3,"usage: abnf::validate grammar start");
        Abnf grammar(value(v[1]),value(v[2]));
        result(ip,integer(1));
    });
}
}

extern "C" int Xtl_ProtocolInit(Tcl_Interp* ip) {
    return protect(ip,[&] {
        auto s=std::make_unique<State>();
        Tcl_SetAssocData(ip,assoc,[](ClientData data,Tcl_Interp*) {delete static_cast<State*>(data);},s.get());
        s.release();
        auto command=[&](const char* name,Tcl_ObjCmdProc* proc) {
            require(Tcl_CreateObjCommand(ip,name,proc,nullptr,nullptr)!=nullptr,"protocol: registration failed");
        };
        command("::protocol",define);
        command("::meta::protocol::define",define);
        command("::meta::protocol::set_transport",setter<Setter::transport>);
        command("::meta::protocol::set_envelope",setter<Setter::envelope>);
        command("::meta::protocol::set_envolope",setter<Setter::envelope>);
        command("::meta::protocol::set_response",setter<Setter::response>);
        command("::meta::protocol::set_grammar",setter<Setter::grammar>);
        command("::meta::protocol::abnf::parse",abnf_parse);
        command("::meta::protocol::abnf::validate",abnf_validate);
        check(Tcl_PkgProvide(ip,"xtl::protocol","1.0"));
    });
}
