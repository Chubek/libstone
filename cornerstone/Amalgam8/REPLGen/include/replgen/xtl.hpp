#pragma once
#include "sdk.hpp"
#include <tcl.h>
#include <set>
namespace replgen {
namespace tcl_detail {
struct Interp {
    Tcl_Interp* p=Tcl_CreateInterp();
    Interp(){if(!p)throw std::runtime_error("cannot create Xtl interpreter");}
    ~Interp(){Tcl_DeleteInterp(p);}
    Interp(const Interp&)=delete;Interp& operator=(const Interp&)=delete;
};
inline std::string result(Tcl_Interp* p){
    Tcl_Size n{};auto* s=Tcl_GetStringFromObj(Tcl_GetObjResult(p),&n);return s&&n>=0?std::string(s,static_cast<std::size_t>(n)):std::string{};
}
inline Analysis analyze(std::string_view source){
    Analysis a;
    if(source.find('\0')!=source.npos){a.diagnostic="NUL in Tcl source";return a;}
    Interp parser;
    std::string input(source);
    std::size_t offset=0;
    while(offset<input.size()){
        Tcl_Parse parse{};
        auto rc=Tcl_ParseCommand(parser.p,input.data()+offset,static_cast<Tcl_Size>(input.size()-offset),0,&parse);
        struct Guard{Tcl_Parse* p;~Guard(){Tcl_FreeParse(p);}}guard{&parse};
        if(rc!=TCL_OK){a.state=parse.incomplete?ParseState::incomplete:ParseState::invalid;a.diagnostic=result(parser.p);a.indent=2;return a;}
        auto range=[&](const char* start,Tcl_Size len)->Range{
            if(!start||len<0||start<input.data()||start>input.data()+input.size())return {};
            auto begin=static_cast<std::size_t>(start-input.data());auto count=static_cast<std::size_t>(len);
            return count<=input.size()-begin?Range{begin,begin+count}:Range{};
        };
        auto cmd=range(parse.commandStart,parse.commandSize);
        if(!cmd.size()||cmd.end<=offset){a.state=ParseState::complete;return a;}
        a.nodes.push_back({cmd,"command"});
        auto comment=range(parse.commentStart,parse.commentSize);
        if(comment.size())a.highlights.push_back({comment,Role::comment});
        for(Tcl_Size i=0;i<parse.numTokens;++i){
            auto& t=parse.tokenPtr[i];auto r=range(t.start,t.size);
            if(!r.size())continue;
            if(t.type==TCL_TOKEN_WORD||t.type==TCL_TOKEN_SIMPLE_WORD){
                a.nodes.push_back({r,"word"});
                if(r.size()>=2&&((input[r.begin]=='{'&&input[r.end-1]=='}')||(input[r.begin]=='"'&&input[r.end-1]=='"')))
                    a.pairs.push_back({{r.begin,r.begin+1},{r.end-1,r.end}});
            } else if(t.type==TCL_TOKEN_COMMAND&&r.size()>=2)
                a.pairs.push_back({{r.begin,r.begin+1},{r.end-1,r.end}});
            if(t.type==TCL_TOKEN_VARIABLE)a.highlights.push_back({r,Role::name});
            if(t.type==TCL_TOKEN_TEXT)a.highlights.push_back({r,Role::literal});
        }
        offset=cmd.end;
    }
    a.state=ParseState::complete;return a;
}
inline thread_local const Execution* active=nullptr;
inline int puts(ClientData,Tcl_Interp* ip,int objc,Tcl_Obj* const objv[]){
    try{
        auto* ctx=active;if(!ctx)return TCL_ERROR;
        bool nl=true;int at=1;
        if(objc==3&&std::string_view(Tcl_GetString(objv[1]))=="-nonewline"){nl=false;at=2;}
        if(objc!=at+1){Tcl_SetObjResult(ip,Tcl_NewStringObj("REPL puts ?-nonewline? string",-1));return TCL_ERROR;}
        Tcl_Size n{};auto* s=Tcl_GetStringFromObj(objv[at],&n);
        if(s&&n>=0){std::string value(s,static_cast<std::size_t>(n));if(nl)value+='\n';ctx->write(value);}
        return TCL_OK;
    }catch(...){return TCL_ERROR;}
}
inline Result eval(Tcl_Interp* ip,std::string_view script,const Execution& ctx){
    if(ctx.cancelled)return {false,"Cancelled"};
    // Only the duration of this call may reference the output sink. The
    // callback stores no client data, so even a renamed puts cannot retain it.
    auto* previous=active;active=&ctx;
    Tcl_CreateObjCommand(ip,"puts",puts,nullptr,nullptr);
    struct Guard{const Execution* previous;~Guard(){active=previous;}}guard{previous};
    auto rc=Tcl_EvalEx(ip,script.data(),static_cast<Tcl_Size>(script.size()),0);
    return {rc==TCL_OK,result(ip)};
}
}
class TclLanguage final:public Language {
    tcl_detail::Interp interp_;
    std::string last_;
public:
    Analysis analyze(std::string_view s) override{return tcl_detail::analyze(s);}
    Result evaluate(std::string_view s,const Execution& ctx) override{
        auto r=tcl_detail::eval(interp_.p,s,ctx);if(r.ok)last_=r.text;return r;
    }
    std::vector<Candidate> complete(std::string_view s,std::size_t p) override{
        auto start=p;while(start&&s[start-1]!=' '&&s[start-1]!='\n'&&s[start-1]!=';'&&s[start-1]!='\t')--start;
        auto end=p;while(end<s.size()&&s[end]!=' '&&s[end]!='\n'&&s[end]!=';'&&s[end]!='\t')++end;
        auto prefix=s.substr(start,p-start);std::vector<Candidate> out;
        for(auto name:{"set","puts","proc","expr","if","while","foreach","for","list","dict","string","lindex","lappend","return","catch","namespace","incr"})
            if(std::string_view(name).starts_with(prefix))out.push_back({{start,end},name,name,50});
        return out;
    }
    Result inspect() override{return {true,last_};}
};
inline std::unique_ptr<Language> make_tcl(){return std::make_unique<TclLanguage>();}
inline void xtl_directive(Registry& r,std::string name,std::string script){
    if(script.size()>max_input||tcl_detail::analyze(script).state!=ParseState::complete)throw std::invalid_argument("invalid Tcl directive");
    r.directive(std::move(name),[script=std::move(script)](DirectiveContext& ctx,std::string_view arg){
        tcl_detail::Interp interp;
        auto* obj=Tcl_NewStringObj(arg.data(),static_cast<Tcl_Size>(arg.size()));
        Tcl_IncrRefCount(obj);auto* set=Tcl_SetVar2Ex(interp.p,"repl_args",nullptr,obj,TCL_GLOBAL_ONLY);Tcl_DecrRefCount(obj);
        if(!set)return Result{false,tcl_detail::result(interp.p)};
        return tcl_detail::eval(interp.p,script,{ctx.write,ctx.cancelled});
    });
}
inline void register_xtl_scripts(Registry& registry){registry.script_engine("xtl",xtl_directive);}

}
