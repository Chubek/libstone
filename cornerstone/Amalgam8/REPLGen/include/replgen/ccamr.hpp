#pragma once
#include "sdk.hpp"
#include <ccamr/embed.hpp>
#include <ccamr/vm.hpp>
#include <ccamr/parser.hpp>
#include <set>
#include <cctype>
namespace replgen {
namespace lua_detail {
inline Range span(ccamr::Span s){return {s.begin.offset,s.end.offset};}
inline void blocks(Analysis& a,const ccamr::Block& b){
    a.nodes.push_back({span(b.span),"block"});
    for(auto& ptr:b.statements){
        auto& st=*ptr;a.nodes.push_back({span(st.span),"statement"});
        std::visit([&](auto& n){
            if constexpr(requires{n.body;})blocks(a,n.body);
            if constexpr(requires{n.function;})if(n.function)blocks(a,n.function->body);
            if constexpr(requires{n.clauses;}){for(auto& c:n.clauses)blocks(a,c.body);if(n.else_body)blocks(a,*n.else_body);}
        },st.node);
    }
}
inline Analysis analyze(std::string_view source){
    using K=ccamr::TokenKind;Analysis a;
    try{
        std::vector<std::pair<K,Range>> stack;
        std::size_t previous=0;
        for(auto& t:ccamr::lex(source)){
            auto gap=source.substr(previous,t.span.begin.offset-previous);
            auto comment=gap.find("--");
            if(comment!=gap.npos)a.highlights.push_back({{previous+comment,t.span.begin.offset},Role::comment});
            previous=t.span.end.offset;
            auto r=span(t.span);auto k=t.kind;
            if(k==K::end)continue;
            auto role=k>=K::kw_and&&k<=K::kw_while?Role::keyword:
                k==K::number||k==K::string?Role::literal:k==K::name?Role::name:Role::punctuation;
            a.highlights.push_back({r,role});
            if(k==K::lparen||k==K::lbrace||k==K::lbracket)stack.emplace_back(k,r);
            if(k==K::rparen||k==K::rbrace||k==K::rbracket){
                auto expected=k==K::rparen?K::lparen:k==K::rbrace?K::lbrace:K::lbracket;
                if(!stack.empty()&&stack.back().first==expected){a.pairs.push_back({stack.back().second,r});stack.pop_back();}
                else stack.clear();
            }
        }
        a.indent=static_cast<unsigned>(std::min<std::size_t>(stack.size()*2,64));
        auto chunk=ccamr::parse(source);blocks(a,chunk.body);a.state=ParseState::complete;
    } catch(const ccamr::Error& e){
        a.diagnostic=e.what();auto msg=std::string_view(e.what());
        auto where=e.where();
        // Parser EOF and lexer's specifically unfinished tokens mean continuation.
        auto eof=where.begin.offset>=source.size()||
            msg.find("near <eof>")!=msg.npos||msg.find("near 'eof'")!=msg.npos;
        auto unfinished=msg.find("unfinished")!=msg.npos||msg.find("unterminated")!=msg.npos;
        a.state=(e.category()==ccamr::ErrorCategory::syntax&&eof)||
            (e.category()==ccamr::ErrorCategory::lexical&&unfinished)?ParseState::incomplete:ParseState::invalid;
        if(a.state==ParseState::incomplete&&!a.indent)a.indent=2;
    }
    return a;
}
// A scoped thread-local bridge is needed because CCAMR's NativeFn is a plain
// function pointer. It never retains an execution sink after the call.
inline thread_local const Execution* active=nullptr;
struct Scope {
    const Execution* old;
    explicit Scope(const Execution& x):old(active){active=&x;}
    ~Scope(){active=old;}
};
inline ccamr::Value write(ccamr::State&,std::span<const ccamr::Value> args,ccamr::Span){
    if(active&&!args.empty())if(auto* s=args[0].as_string())active->write(*s);
    return {};
}
inline Result result(ccamr::EmbedResult r){
    if(!r.ok())return {false,r.message};
    if(r.value.is_nil())return {true,{}};
    std::string out;if(!ccamr::value_tostring(r.value,out))out=r.value.type();
    return {true,std::move(out)};
}
inline Range word(std::string_view s,std::size_t p){
    auto start=p;while(start&&(std::isalnum(static_cast<unsigned char>(s[start-1]))||s[start-1]=='_'))--start;
    auto end=p;while(end<s.size()&&(std::isalnum(static_cast<unsigned char>(s[end]))||s[end]=='_'))++end;
    return {start,end};
}
}
class LuaLanguage final:public Language {
    ccamr::Engine engine_;
    ccamr::ExecResult session_;
    std::set<std::string,std::less<>> names_;
    std::string last_;
public:
    LuaLanguage(){if(!engine_.is_open()||!engine_.register_function("__ccamr.host.write",lua_detail::write))throw std::runtime_error("cannot initialize CCAMR");
        session_=ccamr::run_retained(*engine_.state(),
          "local compile,raise=load,error; return function(source) local f,e=compile(source,'=repl','t'); if not f then raise(e) end; return f() end");
    }
    bool background_safe() const noexcept override{return true;}
    Analysis analyze(std::string_view s) override{return lua_detail::analyze(s);}
    Result evaluate(std::string_view s,const Execution& ctx) override{
        if(ctx.cancelled)return {false,"Cancelled"};
        lua_detail::Scope scope(ctx);
        Result result;
        try {
            ccamr::Value arg{std::string(s)};
            auto value=session_.call_fresh_budget(std::span<const ccamr::Value>(&arg,1),&ctx.cancelled);
            if(!value.is_nil()&&!ccamr::value_tostring(value,result.text))result.text=value.type();
            result.ok=true;
        }catch(const std::exception& e){result={false,e.what()};}
        if(result.ok){last_=result.text;try{for(auto& t:ccamr::lex(s))if(t.kind==ccamr::TokenKind::name&&names_.size()<4096)names_.insert(t.text);}catch(...){}}
        return result;
    }
    std::vector<Candidate> complete(std::string_view s,std::size_t p) override{
        auto r=lua_detail::word(s,p);auto prefix=s.substr(r.begin,p-r.begin);
        std::vector<Candidate> v;
        for(auto n:{"function","local","return","while","for","if","else","elseif","then","end","repeat","until","print","pairs","ipairs","type","tostring","math","string","table"})if(std::string_view(n).starts_with(prefix))v.push_back({r,n,n,50});
        for(auto& n:names_)if(n.starts_with(prefix))v.push_back({r,n,n,60});
        return v;
    }
    Result inspect() override{return {true,last_.empty()?"nil":last_};}
};
inline std::unique_ptr<Language> make_lua(){return std::make_unique<LuaLanguage>();}
inline void lua_directive(Registry& r,std::string name,std::string script){
    if(script.size()>max_input)throw std::invalid_argument("Lua directive source exceeds limit");
    if(lua_detail::analyze(script).state!=ParseState::complete)throw std::invalid_argument("invalid Lua directive source");
    r.directive(std::move(name),[script=std::move(script)](DirectiveContext& ctx,std::string_view args){
        ccamr::Engine engine;
        if(!engine.is_open()||!engine.register_function("__ccamr.host.write",lua_detail::write)||
           !engine.set_global("repl_args",ccamr::Value(std::string(args))))return Result{false,"CCAMR initialization failed"};
        Execution execution{ctx.write,ctx.cancelled};lua_detail::Scope scope(execution);
        return lua_detail::result(engine.eval(script));
    });
}
inline void register_ccamr_scripts(Registry& registry){registry.script_engine("ccamr",lua_directive);}

}
