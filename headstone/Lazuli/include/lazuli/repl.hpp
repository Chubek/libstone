#ifndef LAZULI_REPL_HPP
#define LAZULI_REPL_HPP
// REPLGen is an optional UI consumer; the language runtime does not include it.
#include "lazuli.hpp"
#include "generated.hpp"
#include <replgen/sdk.hpp>
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace lazuli {
namespace repl_detail {
inline replgen::Range range(Span span){return {span.begin,span.end};}
inline std::string diagnostic(std::string_view source,Span span,std::string_view type,std::string_view message){
    std::size_t line=1,column=1;
    for(std::size_t p=0;p<std::min(source.size(),span.begin);++p)
        if(source[p]=='\n'){++line;column=1;}else ++column;
    return std::string(type)+" at "+std::to_string(line)+":"+std::to_string(column)+": "+std::string(message);
}
inline std::string diagnostic(std::string_view source,const ParseError& e){
    return diagnostic(source,e.span,"SyntaxError",e.what());
}
using KeywordIndex=std::map<std::size_t,const Token*>;
inline void node_ranges(replgen::Analysis& out,const Node& n,const KeywordIndex& starts,const KeywordIndex& ends,std::size_t depth=0){
    if(depth>512)return;
    if(n.span.end>n.span.begin)out.nodes.push_back({range(n.span),kind_name(n.kind)});
    // Keyword pairs are reported only when a real AST construct has both its
    // opening and closing token. This avoids treating postfix if/while as blocks.
    auto block=n.kind==Kind::Class||n.kind==Kind::Module||n.kind==Kind::Def||
        n.kind==Kind::If||n.kind==Kind::While||n.kind==Kind::Until||n.kind==Kind::Case||
        n.kind==Kind::Begin||n.kind==Kind::BlockLiteral||n.kind==Kind::Lambda;
    if(block) {
        auto first_it=starts.find(n.span.begin),close_it=ends.find(n.span.end);
        const Token* first=first_it==starts.end()?nullptr:first_it->second;
        const Token* close=close_it==ends.end()?nullptr:close_it->second;
        if(first&&close&&first->span.end<=close->span.begin) {
            auto open=first->text;
            if(open=="class"||open=="module"||open=="def"||open=="if"||open=="unless"||
               open=="while"||open=="until"||open=="case"||open=="begin"||open=="do")
                out.pairs.push_back({range(first->span),range(close->span)});
        }
    }
    for(const auto& child:n.children)node_ranges(out,child,starts,ends,depth+1);
}
inline replgen::Role role(TokenKind k) {
    using K=TokenKind;using R=replgen::Role;
    switch(k) {
    case K::Keyword:return R::keyword;
    case K::Integer:case K::Float:case K::String:case K::Interpolated:case K::Symbol:
    case K::Regex:case K::Words:case K::Symbols:return R::literal;
    case K::Identifier:case K::Constant:case K::Ivar:case K::Cvar:case K::Gvar:return R::name;
    case K::Comment:return R::comment;
    default:return R::punctuation;
    }
}
inline char closing(std::string_view token) {
    if(token=="(")return ')';
    if(token=="[")return ']';
    if(token=="{")return '}';
    return 0;
}
inline replgen::Analysis analyze(std::string_view source,const std::vector<std::string>& locals={}) {
    replgen::Analysis out;
    if(source.size()>replgen::max_input) {out.diagnostic="REPL input size limit exceeded";return out;}
    try {
        auto tokens=lex(source,locals);
        std::vector<std::pair<char,replgen::Range>> stack;
        KeywordIndex starts,ends;
        for(const auto& token:tokens) {
            if(token.kind==TokenKind::End||token.kind==TokenKind::Newline)continue;
            out.highlights.push_back({range(token.span),role(token.kind)});
            if(token.kind==TokenKind::Keyword){
                starts.emplace(token.span.begin,&token);
                if(token.text=="end")ends.emplace(token.span.end,&token);
            }
            if(token.kind!=TokenKind::Punctuation)continue;
            if(auto want=closing(token.text))stack.push_back({want,range(token.span)});
            else if(token.text==")"||token.text=="]"||token.text=="}") {
                if(!stack.empty()&&stack.back().first==token.text[0]) {
                    out.pairs.push_back({stack.back().second,range(token.span)});
                    stack.pop_back();
                } else stack.clear();
            }
        }
        out.indent=static_cast<unsigned>(std::min<std::size_t>(stack.size()*2,64));
        auto program=parse(source,"(eval)",locals);
        node_ranges(out,program,starts,ends);
        out.state=replgen::ParseState::complete;
    } catch(const ParseError& e) {
        out.state=e.incomplete?replgen::ParseState::incomplete:replgen::ParseState::invalid;
        out.diagnostic=diagnostic(source,e);
        if(e.incomplete&&!out.indent)out.indent=2;
        if(!e.incomplete&&e.span.valid(source.size())&&e.span.begin!=e.span.end)
            out.highlights.push_back({range(e.span),replgen::Role::error});
    } catch(const std::exception& e){out.diagnostic=e.what();}
    return out;
}
inline bool name_byte(unsigned char c) {
    return std::isalnum(c)||c=='_'||c=='?'||c=='!'||c=='@'||c=='$'||c>=0x80;
}
inline replgen::Range word(std::string_view source,std::size_t cursor) {
    if(cursor>source.size()||!replgen::boundary(source,cursor))return {};
    std::size_t begin=cursor,end=cursor;
    while(begin&&name_byte(static_cast<unsigned char>(source[begin-1])))--begin;
    while(end<source.size()&&name_byte(static_cast<unsigned char>(source[end])))++end;
    return {begin,end};
}
}
class ReplLanguage : public replgen::Language {
    std::unique_ptr<Interpreter> vm_;
    std::string last_{"nil"};
protected:
    Interpreter& interpreter() noexcept { return *vm_; }
    void reset_interpreter() {
        vm_ = make_interpreter();
        last_ = "nil";
    }
public:
    explicit ReplLanguage(Options options={}):vm_(make_interpreter(std::move(options))) {}
    bool background_safe()const noexcept override{return true;}
    replgen::Analysis analyze(std::string_view source)override{return repl_detail::analyze(source);}
    replgen::Result evaluate(std::string_view source,const replgen::Execution& context)override {
        if(context.cancelled)return {false,"Cancelled"};
        struct Reset {
            Interpreter& vm;
            ~Reset(){vm.set_cancel_flag(nullptr);vm.set_output({});}
        } reset{*vm_};
        vm_->set_output(context.write);vm_->set_cancel_flag(&context.cancelled);
        try {
            auto result=vm_->eval(source);
            last_=result.inspect();
            return {true,last_};
        }catch(const ParseError& e){return {false,repl_detail::diagnostic(source,e)};}
        catch(const Error& e){return {false,e.ruby_class+": "+e.what()};}
        catch(const std::exception& e){return {false,e.what()};}
    }
    std::vector<replgen::Candidate> complete(std::string_view source,std::size_t cursor)override {
        if(cursor>source.size()||!replgen::boundary(source,cursor))return {};
        const auto replace=repl_detail::word(source,cursor);
        auto prefix=source.substr(replace.begin,cursor-replace.begin);
        std::vector<replgen::Candidate> out;
        auto add=[&](std::string_view name,double score){
            if(name.starts_with(prefix)&&name.size()>=prefix.size())
                out.push_back({replace,std::string(name),std::string(name),score});
        };
        // All of these names are observational snapshots. No reflection that
        // invokes const_missing/method_missing, or user-defined inspection.
        for(auto name:generated::keywords)add(name,30);
        for(const auto& name:vm_->method_names())add(name,50);
        for(const auto& name:vm_->local_names())add(name,60);
        return replgen::rank(source,std::move(out));
    }
    replgen::Result inspect()override{return {true,last_};}
    replgen::Result debug(std::string_view command)override {
        if(command=="locals") {
            std::string out;
            for(const auto& name:vm_->local_names())out+=name+" = "+vm_->get_local(name).inspect()+"\n";
            return {true,out.empty()?"No local variables":out};
        }
        return {false,"Lazuli debugger supports 'locals' inspection only; stepping is not implemented"};
    }
};
inline std::unique_ptr<replgen::Language> make_repl_language(){return std::make_unique<ReplLanguage>();}
inline void configure_repl(replgen::Registry& registry){
    registry.script_engine("ruby",[](replgen::Registry& r,std::string name,std::string source){
        if(repl_detail::analyze(source).state!=replgen::ParseState::complete)
            throw std::invalid_argument("invalid Ruby directive source");
        r.directive(std::move(name),[source=std::move(source)](replgen::DirectiveContext& ctx,std::string_view args){
            // A directive has its own restricted interpreter, independent of
            // the interactive session. Pass data, never interpolate code.
            Options options;options.output=ctx.write;options.cancel=&ctx.cancelled;
            auto vm=make_interpreter(std::move(options));
            try {
                vm->set_local("repl_args",Value::string(std::string(args)));
                return replgen::Result{true,vm->eval(source).inspect()};
            }catch(const std::exception& e){return replgen::Result{false,e.what()};}
        });
    });
    registry.directive("ruby-version",[](replgen::DirectiveContext&,std::string_view){
        return replgen::Result{true,"Lazuli "+std::string(generated::version)+" (Ruby "+std::string(generated::ruby_target)+" compatibility target)"};
    });
}
}
#endif
