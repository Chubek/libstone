#pragma once
#include "directives.hpp"
#include "frontend_lexer.hpp"
#include <initializer_list>
#include <set>
#include <utility>
namespace lazuli {
namespace frontend_detail {
inline Node make(Kind kind, Span span, std::string text={}, std::vector<Node> children={},std::vector<std::string> names={}) {
    return {kind,span,std::move(text),std::move(children),std::move(names)};
}
inline Node nothing(std::size_t p) {return make(Kind::Nil,{p,p});}
inline void shift_spans(Node& n,std::size_t offset,Span outer,bool exact) {
    if(exact)n.span={n.span.begin+offset,n.span.end+offset};
    else n.span=outer;
    for(auto& child:n.children)shift_spans(child,offset,outer,exact);
}
class Parser {
    std::string_view source_;
    std::string source_name_;
    std::vector<Token> tokens_;
    std::size_t at_=0,nodes_=0;
    unsigned depth_=0, interpolation_depth_=0;
    bool block_default_=false;
    std::vector<std::set<std::string,std::less<>>> locals_{{}};
    const Token& current(std::size_t n=0) const {
        return tokens_[std::min(at_+n,tokens_.size()-1)];
    }
    const Token& previous() const { return tokens_[at_?at_-1:0]; }
    bool eof() const {return current().kind==TokenKind::End;}
    bool is(std::string_view s,std::size_t n=0) const {
        const auto& t=current(n);
        return (t.kind==TokenKind::Keyword||t.kind==TokenKind::Operator||
                t.kind==TokenKind::Punctuation||t.kind==TokenKind::Newline)&&t.text==s;
    }
    bool kind(TokenKind k,std::size_t n=0) const {return current(n).kind==k;}
    bool one_of(std::initializer_list<std::string_view> names) const {
        for(auto s:names)if(is(s))return true;
        return false;
    }
    Token take() {
        if(eof()) error(current().span,true,"unexpected end of Ruby source");
        return tokens_[at_++];
    }
    bool eat(std::string_view s){if(is(s)&&!eof()){++at_;return true;}return false;}
    [[noreturn]] void fail(std::string what) const {
        error(current().span,eof(),std::move(what));
    }
    Token expect(std::string_view s) {
        if(!is(s))fail("expected '"+std::string(s)+"'");
        return take();
    }
    bool sep() const {return kind(TokenKind::Newline)||is(";");}
    bool separators() {
        bool any=false;while(sep()){take();any=true;}return any;
    }
    void newlines(){while(kind(TokenKind::Newline))take();}
    bool line_break(std::size_t a,std::size_t b) const {
        if(a>b||b>source_.size())return false;
        return source_.substr(a,b-a).find('\n')!=std::string_view::npos;
    }
    bool separated(std::size_t a,std::size_t b) const {return a<b&&!line_break(a,b);}
    void receiver_continuation(){
        if(!kind(TokenKind::Newline))return;
        std::size_t next=1;
        // A leading . or &. continues over comment-only lines. A blank
        // line (or an embedded =begin comment) ends the expression.
        while(kind(TokenKind::Newline,next)){
            auto line=source_.substr(current(next-1).span.end,
                current(next).span.begin-current(next-1).span.end);
            while(!line.empty()&&horiz(line.front()))line.remove_prefix(1);
            if(!line.starts_with('#'))return;
            ++next;
        }
        if(is(".",next)||is("&.",next))at_+=next;
    }
    Span from(std::size_t begin) const {return {begin,previous().span.end};}
    Node node(Kind k,Span s,std::string text={},std::vector<Node> c={},std::vector<std::string> n={}) {
        if(++nodes_>262144)error(s,false,"AST node limit exceeded");
        return make(k,s,std::move(text),std::move(c),std::move(n));
    }
    struct Depth {
        Parser& parser;
        explicit Depth(Parser& p):parser(p){
            if(++parser.depth_>256)parser.fail("parser nesting limit exceeded");
        }
        ~Depth(){--parser.depth_;}
    };
    bool local(std::string_view name) const {return locals_.back().find(name)!=locals_.back().end();}
    void define(std::string name){locals_.back().insert(std::move(name));}
    void push_scope(bool captured){locals_.push_back(captured?locals_.back():std::set<std::string,std::less<>>{});}
    void pop_scope(){locals_.pop_back();}
    bool begins_value(bool command_argument=false) const {
        switch(current().kind){
        case TokenKind::Identifier:case TokenKind::Constant:case TokenKind::Ivar:
        case TokenKind::Cvar:case TokenKind::Gvar:case TokenKind::Integer:
        case TokenKind::Float:case TokenKind::String:case TokenKind::Interpolated:
        case TokenKind::Symbol:case TokenKind::Regex:case TokenKind::Words:case TokenKind::Symbols:
            return true;
        case TokenKind::Keyword:
            return one_of({"nil","true","false","self","super","yield","begin","case","__FILE__","__LINE__"});
        default:
            if(one_of({"(","[","->","::","!" ,"~","*"}))return true;
            if(is("{"))return !command_argument;
            // Command syntax's negative argument must be lexically joined
            // to its operand; otherwise parse as subtraction/addition.
            if(one_of({"+","-","&"}))return !command_argument||current().span.end==current(1).span.begin;
            return false;
        }
    }
    std::string qualified_name() {
        bool absolute=eat("::");
        if(!kind(TokenKind::Constant))fail("expected constant name");
        std::string name=absolute?"::":"";
        name+=take().text;
        while(is("::")&&kind(TokenKind::Constant,1)) {
            take();
            if(!kind(TokenKind::Constant))fail("expected constant after '::'");
            name+="::"+take().text;
        }
        return name;
    }
    Node body(std::initializer_list<std::string_view> ends,Kind k=Kind::Block) {
        Depth guard(*this);
        separators();
        std::size_t begin=current().span.begin;
        std::vector<Node> statements;
        while(!eof()&&!one_of(ends)){
            auto before=at_;
            statements.push_back(statement());
            if(at_==before)fail("parser made no progress");
            if(!separators()&&!eof()&&!one_of(ends))
                fail("expected statement separator");
        }
        const auto end=statements.empty()?begin:statements.back().span.end;
        return node(k,{begin,end},"",std::move(statements));
    }
    void header_end(std::string_view marker) {
        if(eat(marker)){separators();return;}
        if(!separators())fail("expected '"+std::string(marker)+"' or newline");
    }
    std::vector<std::string> parameters(std::string_view close,bool parenthesized,std::vector<Node>& defaults) {
        std::vector<std::string> names;
        std::set<std::string> seen;
        bool rest_seen=false,block_seen=false;
        if(parenthesized)newlines();
        if((parenthesized&&is(close))||(!parenthesized&&sep()))return names;
        do {
            if(parenthesized)newlines();
            if(block_seen)fail("block parameter must be last");
            if(one_of({"**","..."}))fail("keyword rest and forwarded parameters are not supported");
            bool rest=eat("*"),block=!rest&&eat("&");
            if(rest&&rest_seen)fail("duplicate rest parameter");
            if(rest)rest_seen=true;
            if(block)block_seen=true;
            if(!kind(TokenKind::Identifier))fail("expected parameter name");
            auto t=take();
            if(!seen.insert(t.text).second)error(t.span,false,"duplicate parameter name");
            if(t.text.back()=='?'||t.text.back()=='!')error(t.span,false,"invalid parameter identifier");
            names.push_back((rest?"*":block?"&":"")+t.text);define(t.text);
            if(is(":"))fail("keyword parameters are not supported");
            if(eat("=")){
                if(rest||block)fail("rest or block parameter cannot have a default");
                if(rest_seen)fail("optional parameter after rest is not supported");
                newlines();
                auto old=block_default_;block_default_=close=="|";
                auto value=expression(3,false,false);block_default_=old;
                auto end=value.span.end;
                defaults.push_back(node(Kind::Assign,{t.span.begin,end},"=",{node(Kind::Var,t.span,t.text),std::move(value)}));
            }
            if(parenthesized)newlines();
        }while(eat(","));
        return names;
    }
    Node block_literal(bool braces,Kind variant=Kind::BlockLiteral) {
        auto opener=take();
        push_scope(true);
        std::vector<std::string> names;std::vector<Node> defaults;
        if(eat("||")){} // empty parameter list
        else if(eat("|")){
            if(!is("|"))names=parameters("|",true,defaults);
            expect("|");
        }
        auto b=braces?body({"}"}):body({"end"});
        expect(braces?"}":"end");pop_scope();
        defaults.push_back(std::move(b));
        return node(variant,from(opener.span.begin),"",std::move(defaults),std::move(names));
    }
    Node lambda() {
        auto t=expect("->");push_scope(true);
        std::vector<std::string> names;std::vector<Node> defaults;
        if(eat("(")){
            names=parameters(")",true,defaults);expect(")");
        }else if(kind(TokenKind::Identifier)||one_of({"*","&"}))names=parameters("",false,defaults);
        newlines();
        if(!one_of({"{","do"}))fail("expected lambda body");
        bool braces=eat("{");if(!braces)expect("do");
        auto b=braces?body({"}"}):body({"end"});
        expect(braces?"}":"end");pop_scope();
        defaults.push_back(std::move(b));
        return node(Kind::Lambda,from(t.span.begin),"",std::move(defaults),std::move(names));
    }
    Node interpolated_node(const Token& t) {
        if(interpolation_depth_>=32)error(t.span,false,"nested interpolation limit exceeded");
        std::vector<Node> parts;
        const auto& raw=t.text;
        // Exact offsets are available for the usual quoted form; dedented
        // heredocs and percent forms may not preserve raw byte positions.
        std::size_t base=t.span.begin+1;
        if(t.span.begin<source_.size() && source_[t.span.begin]=='%') {
            base=t.span.begin+2;
            if(base<source_.size() && std::string_view("qQwWiIrsx").find(source_[t.span.begin+1])!=std::string_view::npos)++base;
        }
        bool exact=base<=source_.size()&&source_.substr(base,raw.size())==raw;
        auto segment=[&](std::size_t begin,std::size_t end){
            if(begin==end)return;
            Span s=exact?Span{base+begin,base+end}:t.span;
            parts.push_back(node(Kind::String,s,decode_string(std::string_view(raw).substr(begin,end-begin),false,s)));
        };
        std::size_t begin=0,p=0;
        while(p<raw.size()){
            if(raw[p]=='\\'){p=std::min(p+2,raw.size());continue;}
            if(raw[p]!='#'||p+1>=raw.size()){++p;continue;}
            if(raw[p+1]=='{'){
                segment(begin,p);
                auto end=interpolation_close(raw,p+2,exact?base:t.span.begin);
                try {
                    std::vector<std::string> scope(locals_.back().begin(),locals_.back().end());
                    Parser inner(std::string_view(raw).substr(p+2,end-p-2),source_name_,interpolation_depth_+1,scope);
                    inner.locals_=locals_;
                    auto parsed=inner.program();
                    // A braced interpolation can consist of multiple Ruby
                    // statements; its result is the last statement's value.
                    Node expr;
                    if(parsed.children.size()==1)expr=std::move(parsed.children.front());
                    else {expr=std::move(parsed);expr.kind=Kind::Block;}
                    shift_spans(expr,base+p+2,t.span,exact);
                    locals_=std::move(inner.locals_);
                    parts.push_back(std::move(expr));
                } catch(const ParseError& e){
                    auto s=exact?Span{base+p+2+e.span.begin,base+p+2+e.span.end}:t.span;
                    error(s,false,std::string("invalid string interpolation: ")+e.what());
                }
                begin=p=end+1;continue;
            }
            if(raw[p+1]=='@'||raw[p+1]=='$'){
                auto b=p+1,q=b+1;
                if(raw[b]=='@'&&q<raw.size()&&raw[q]=='@')++q;
                if(q<raw.size()&&ascii_alpha(static_cast<unsigned char>(raw[q]))){
                    while(q<raw.size()&&ident_continue(static_cast<unsigned char>(raw[q])))++q;
                    segment(begin,p);
                    auto name=raw.substr(b,q-b);
                    auto k=name[0]=='$'?Kind::Gvar:name.size()>1&&name[1]=='@'?Kind::Cvar:Kind::Ivar;
                    parts.push_back(node(k,exact?Span{base+b,base+q}:t.span,std::move(name)));
                    begin=p=q;continue;
                }
            }
            ++p;
        }
        segment(begin,raw.size());
        return node(Kind::Interpolated,t.span,"",std::move(parts));
    }
    Node string_sequence(Token first) {
        auto initial=first.kind==TokenKind::Interpolated?interpolated_node(first):
            node(Kind::String,first.span,std::move(first.text));
        while((kind(TokenKind::String)||kind(TokenKind::Interpolated))&&
              !line_break(initial.span.end,current().span.begin)){
            auto t=take();
            auto next=t.kind==TokenKind::Interpolated?interpolated_node(t):
                node(Kind::String,t.span,std::move(t.text));
            if(initial.kind==Kind::String&&next.kind==Kind::String){
                initial.text+=next.text;initial.span.end=next.span.end;
            }else{
                auto s=Span{initial.span.begin,next.span.end};std::vector<Node> parts;
                if(initial.kind==Kind::Interpolated)parts=std::move(initial.children);
                else parts.push_back(std::move(initial));
                if(next.kind==Kind::Interpolated)
                    for(auto& child:next.children)parts.push_back(std::move(child));
                else parts.push_back(std::move(next));
                initial=node(Kind::Interpolated,s,"",std::move(parts));
            }
        }
        return initial;
    }
    Node words(const Token& t) {
        std::vector<Node> parts;
        std::string raw;
        auto flush=[&]{
            if(raw.empty())return;
            bool full=!t.flags.empty()&&(t.flags[0]=='W'||t.flags[0]=='I');
            std::string s;
            if(full)s=decode_string(raw,false,t.span);
            else for(std::size_t i=0;i<raw.size();++i){
                if(raw[i]=='\\'&&i+1<raw.size()&&(space(raw[i+1])||raw[i+1]=='\\'||
                    (t.flags.size()>=3&&(raw[i+1]==t.flags[1]||raw[i+1]==t.flags[2]))))s+=raw[++i];
                else s+=raw[i];
            }
            parts.push_back(node(t.kind==TokenKind::Words?Kind::String:Kind::Symbol,t.span,std::move(s)));
            raw.clear();
        };
        for(std::size_t i=0;i<t.text.size();++i){
            char c=t.text[i];
            if(c=='\\'&&i+1<t.text.size()){raw+=c;raw+=t.text[++i];}
            else if(space(c))flush();
            else raw+=c;
        }
        flush();
        return node(Kind::Array,t.span,"",std::move(parts));
    }
    Node pair() {
        auto begin=current().span.begin;
        Node key;
        if((kind(TokenKind::Identifier)||kind(TokenKind::Constant)||kind(TokenKind::String))&&is(":",1)){
            auto label=take();expect(":");
            key=node(Kind::Symbol,label.span,label.text);
            // Ruby 3 shorthand hash labels use the local/implicit method.
            newlines();
            if(one_of({",","}",")"})){
                auto is_local=label.kind==TokenKind::Identifier&&local(label.text);
                auto value=node(label.kind==TokenKind::Constant?Kind::Constant:Kind::Var,label.span,label.text,{},
                    label.kind==TokenKind::Identifier&&!is_local?std::vector<std::string>{"unbound"}:std::vector<std::string>{});
                return node(Kind::Pair,{begin,previous().span.end},"",{std::move(key),std::move(value)});
            }
        }else{
            key=expression(4,false,false);
            expect("=>");
        }
        newlines();
        auto value=expression(3,true,false);
        auto end=value.span.end;
        return node(Kind::Pair,{begin,end},"",{std::move(key),std::move(value)});
    }
    bool label_start() const {
        return (kind(TokenKind::Identifier)||kind(TokenKind::Constant)||kind(TokenKind::String))&&is(":",1);
    }
    Node hash() {
        auto t=expect("{");newlines();
        std::vector<Node> pairs;
        if(!is("}")){
            for(;;) {
                if(eat("**")){
                    auto begin=previous().span.begin;auto value=expression(3,true,false);auto end=value.span.end;
                    pairs.push_back(node(Kind::Splat,{begin,end},"**",{std::move(value)}));
                }else pairs.push_back(pair());
                newlines();
                if(!eat(","))break;
                newlines();if(is("}"))break;
            }
        }
        expect("}");
        return node(Kind::Hash,from(t.span.begin),"",std::move(pairs));
    }
    Node array() {
        auto t=expect("[");newlines();
        std::vector<Node> elems;
        if(!is("]")){
            for(;;) {
                if(eat("*")){
                    auto b=previous().span.begin;auto e=expression(3,true,false);auto end=e.span.end;
                    elems.push_back(node(Kind::Splat,{b,end},"",{std::move(e)}));
                } else elems.push_back(expression(3,true,false));
                newlines();if(!eat(","))break;newlines();if(is("]"))break;
            }
        }
        expect("]");
        return node(Kind::Array,from(t.span.begin),"",std::move(elems));
    }
    bool forwarding_argument() const {
        if(!is("..."))return false;
        std::size_t next=1;
        while(kind(TokenKind::Newline,next))++next;
        return is(")",next)||is(",",next)||is(";",next);
    }
    std::vector<Node> arguments(bool parens,bool allow_nested=true) {
        std::vector<Node> args;
        if(parens)newlines();
        if(parens&&is(")"))return args;
        for(;;) {
            if(label_start()){
                auto b=current().span.begin;
                std::vector<Node> pairs;
                pairs.push_back(pair());if(parens)newlines();
                while(is(",")&&(kind(TokenKind::Identifier,1)||kind(TokenKind::Constant,1)||kind(TokenKind::String,1))&&is(":",2)){
                    take();pairs.push_back(pair());if(parens)newlines();
                }
                auto end=pairs.back().span.end;
                args.push_back(node(Kind::Hash,{b,end},"",std::move(pairs)));
                if(is(",")&&!is(")",1)) fail("positional arguments after keyword hash are not supported");
            }else if(eat("*")){
                auto b=previous().span.begin;
                auto value=expression(3,allow_nested,false);auto e=value.span.end;
                args.push_back(node(Kind::Splat,{b,e},"",{std::move(value)}));
            }else if(eat("&")){
                auto b=previous().span.begin;
                auto value=expression(3,allow_nested,false);auto end=value.span.end;
                args.push_back(node(Kind::Splat,{b,end},"&",{std::move(value)}));
                if(parens)newlines();
                if(is(","))fail("passed block must be last argument");
                break;
            }else if(is("**"))fail("keyword splat is not supported");
            else if(forwarding_argument())fail("argument forwarding is not supported");
            else args.push_back(expression(3,allow_nested,false));
            if(parens)newlines();
            if(!eat(","))break;
            newlines();
            if(parens&&is(")"))break;
            if(!parens&&!begins_value(true)&&!label_start()&&!one_of({"..","..."}))
                fail("expected command argument after ','");
        }
        return args;
    }
    static bool receiver_call(Kind kind){return kind==Kind::Call||kind==Kind::SafeCall;}
    Node call_from(Node left,std::vector<Node> args,std::size_t end) {
        if(left.kind==Kind::Var||(left.kind==Kind::Constant&&left.text.find("::")==std::string::npos)){
            auto begin=left.span.begin;auto name=std::move(left.text);
            std::vector<Node> c;c.push_back(node(Kind::Implicit,{begin,begin}));
            for(auto& arg:args)c.push_back(std::move(arg));
            return node(Kind::Call,{begin,end},std::move(name),std::move(c));
        }
        if(receiver_call(left.kind)&&left.children.size()==1){
            for(auto& arg:args)left.children.push_back(std::move(arg));
            left.span.end=end;return left;
        }
        fail("arguments require a method name");
    }
    std::string method_name() {
        if(kind(TokenKind::Identifier)||kind(TokenKind::Constant)||kind(TokenKind::Keyword))return take().text;
        if(eat("[")){
            auto close=expect("]");
            return close.span.end==current().span.begin&&eat("=")?"[]=":"[]";
        }
        if(one_of({"+","-","+@","-@","*","/","%","**","==","===","!=","<",">","<=",">=","<=>","=~","!~","<<",">>","&","|","^","~","!"}))
            return take().text;
        fail("expected method name");
    }
    Node constant_value() {
        auto begin=current().span.begin;auto name=qualified_name();
        return node(Kind::Constant,from(begin),std::move(name));
    }
    Node dispatch_keyword() {
        auto t=take();
        if(t.text=="nil")return node(Kind::Nil,t.span);
        if(t.text=="true"||t.text=="false")return node(Kind::Bool,t.span,t.text);
        if(t.text=="self")return node(Kind::Self,t.span);
        if(t.text=="__LINE__"){
            auto line=1+std::count(source_.begin(),source_.begin()+static_cast<std::ptrdiff_t>(t.span.begin),'\n');
            return node(Kind::Integer,t.span,std::to_string(line));
        }
        if(t.text=="__FILE__")return node(Kind::String,t.span,source_name_);
        if(t.text=="__ENCODING__")error(t.span,false,"__ENCODING__ requires the encoding object model");
        if(t.text=="super"||t.text=="yield"){
            auto k=t.text=="super"?Kind::Super:Kind::Yield;
            std::string mode;
            std::vector<Node> args;
            if(eat("(")){args=arguments(true);expect(")");}
            else if(begins_value(true)&&separated(t.span.end,current().span.begin))args=arguments(false);
            else if(k==Kind::Super)mode="forward";
            if(k==Kind::Yield&&!args.empty()&&args.back().kind==Kind::Splat&&args.back().text=="&")
                error(t.span,false,"yield cannot receive an explicit block");
            return node(k,from(t.span.begin),std::move(mode),std::move(args));
        }
        error(t.span,false,"unsupported or misplaced Ruby keyword '"+t.text+"'");
    }
    Node primary(bool allow_command,bool allow_do) {
        Depth guard(*this);
        if(is("if")||is("unless"))return conditional();
        if(is("while")||is("until"))return loop_statement();
        if(is("begin"))return begin_statement();
        if(is("case"))return case_statement();
        if(is("->"))return lambda();
        if(one_of({"..","..."})){
            auto op=take();newlines();
            auto right=expression(6,allow_command,allow_do);auto end=right.span.end;
            return node(Kind::Range,{op.span.begin,end},op.text,{nothing(op.span.begin),std::move(right)});
        }
        if(is("["))return array();
        if(is("{"))return hash();
        if(is("(")){
            auto open=take();newlines();
            if(eat(")"))return node(Kind::Nil,from(open.span.begin));
            auto b=body({")"});expect(")");
            if(b.children.size()==1){auto n=std::move(b.children.front());n.span=from(open.span.begin);return n;}
            b.span=from(open.span.begin);return b;
        }
        if(is("::")||kind(TokenKind::Constant))return constant_value();
        if(one_of({"-","+","!","~","not"})){
            auto op=take();newlines();
            // Exponentiation binds tighter than unary minus. Unary plus and
            // not/bang follow Ruby's respective high/low precedence.
            int min=op.text=="not"?3:op.text=="-"?16:17;
            auto value=expression(min,allow_command,allow_do);auto end=value.span.end;
            return node(Kind::Unary,{op.span.begin,end},op.text,{std::move(value)});
        }
        if(kind(TokenKind::Keyword))return dispatch_keyword();
        if(eof())fail("expected expression");
        auto t=take();
        switch(t.kind){
        case TokenKind::Integer:return node(Kind::Integer,t.span,t.text);
        case TokenKind::Float:return node(Kind::Float,t.span,t.text);
        case TokenKind::String:case TokenKind::Interpolated:return string_sequence(std::move(t));
        case TokenKind::Symbol:return node(Kind::Symbol,t.span,t.text);
        case TokenKind::Regex:return node(Kind::Regex,t.span,t.text,{},t.flags.empty()?std::vector<std::string>{}:std::vector<std::string>{t.flags});
        case TokenKind::Words:case TokenKind::Symbols:return words(t);
        case TokenKind::Identifier:return node(Kind::Var,t.span,t.text,{},
            local(t.text)?std::vector<std::string>{}:std::vector<std::string>{"unbound"});
        case TokenKind::Ivar:return node(Kind::Ivar,t.span,t.text);
        case TokenKind::Cvar:return node(Kind::Cvar,t.span,t.text);
        case TokenKind::Gvar:return node(Kind::Gvar,t.span,t.text);
        default:error(t.span,false,"expected expression, got '"+t.text+"'");
        }
    }
    Node postfix(Node left,bool allow_command,bool allow_do) {
        bool callable_without_arguments=left.kind==Kind::Var||
            (left.kind==Kind::Constant&&left.text.find("::")==std::string::npos);
        for(;;){
            receiver_continuation();
            if(is(".")||is("&.")){
                bool safe=take().text=="&.";
                newlines();
                auto begin=left.span.begin;auto name=is("(")?std::string("call"):method_name();
                left=node(safe?Kind::SafeCall:Kind::Call,from(begin),std::move(name),{std::move(left)});
                callable_without_arguments=true;
                continue;
            }
            if(is("::")){
                take();auto begin=left.span.begin;
                auto name=method_name();left=node(Kind::Call,from(begin),std::move(name),{std::move(left)});
                callable_without_arguments=true;continue;
            }
            if(is("(") && (left.kind==Kind::Var || callable_without_arguments)){
                take();auto args=arguments(true);expect(")");
                left=call_from(std::move(left),std::move(args),previous().span.end);
                callable_without_arguments=false;continue;
            }
            if(is("[") && (!separated(left.span.end,current().span.begin) ||
                (left.kind==Kind::Var&&local(left.text)))){
                auto begin=left.span.begin;take();newlines();
                std::vector<Node> c;c.push_back(std::move(left));
                if(!is("]")){
                    do {newlines();c.push_back(expression(3,true,false));newlines();}while(eat(",")&&!is("]"));
                }
                expect("]");left=node(Kind::Index,from(begin),"",std::move(c));callable_without_arguments=false;continue;
            }
            bool known_local=left.kind==Kind::Var&&local(left.text);
            // A known local followed by an unambiguous value still forms an
            // explicit command (Ruby accepts p=3; p 4). An operator-like
            // argument must instead be parsed as the local's binary operator.
            bool local_operator=known_local&&one_of({"+","-","*","&","..","..."});
            if(allow_command&&callable_without_arguments&&!local_operator&&
               separated(left.span.end,current().span.begin)&&(begins_value(true)||label_start())){
                auto args=arguments(false);auto end=previous().span.end;
                left=call_from(std::move(left),std::move(args),end);
                callable_without_arguments=false;continue;
            }
            if(is("{") || (allow_do&&is("do"))){
                if(left.kind==Kind::Var) {
                    auto end=left.span.end;left=call_from(std::move(left),{},end);
                }
                if(!receiver_call(left.kind))break;
                if(!left.children.empty()&&(left.children.back().kind==Kind::BlockLiteral||
                    (left.children.back().kind==Kind::Splat&&left.children.back().text=="&")))
                    fail("method call already has a block");
                auto block=block_literal(is("{"));
                left.span.end=block.span.end;left.children.push_back(std::move(block));
                callable_without_arguments=false;continue;
            }
            break;
        }
        return left;
    }
    static int precedence(std::string_view op) {
        if(op=="?")return 4;
        auto spec=generated::find_operator(op);
        // Insert ternary between assignment and range in generated levels.
        return spec?int(spec->precedence)+(spec->precedence>=4?1:0):0;
    }
    bool valid_target(const Node& left) const {
        // A named selector is writable, but an explicit argument list
        // (including empty parentheses) or a grouped call is not.
        return left.kind==Kind::Var||left.kind==Kind::Constant||left.kind==Kind::Ivar||
            left.kind==Kind::Cvar||left.kind==Kind::Gvar||left.kind==Kind::Index||
            (receiver_call(left.kind)&&left.children.size()==1&&left.span.end>left.span.begin&&
             source_[left.span.end-1]!=')'&&
             !left.text.empty()&&ascii_alpha(static_cast<unsigned char>(left.text.front()))&&
             ident_continue(static_cast<unsigned char>(left.text.back())));
    }
    Node expression(int minimum=1,bool allow_command=true,bool allow_do=true) {
        Depth guard(*this);
        auto left=postfix(primary(allow_command,allow_do),allow_command,allow_do);
        for(;;) {
            if(block_default_&&is("|"))break;
            auto pr=(kind(TokenKind::Operator)||kind(TokenKind::Keyword))?precedence(current().text):0;
            if(pr<minimum||pr==0)break;
            auto op=take();
            if(op.text=="?"){
                newlines();auto yes=expression(1,true,false);expect(":");newlines();
                auto no=expression(pr,true,allow_do);auto end=no.span.end;
                left=node(Kind::If,{left.span.begin,end},"",{std::move(left),std::move(yes),std::move(no)});
                continue;
            }
            auto begin=left.span.begin;
            if(pr==3){
                if(!valid_target(left))error(left.span,false,"invalid assignment target");
                if(left.kind==Kind::Var){
                    if(left.text.back()=='?'||left.text.back()=='!')error(left.span,false,"invalid local assignment name");
                    define(left.text);left.names.clear();
                }
            }
            if(pr==5&&(sep()||eof()||one_of({")","]","}",",","then","end","else","when","do"}))){
                left=node(Kind::Range,{begin,op.span.end},op.text,{std::move(left),nothing(op.span.end)});
                continue;
            }
            newlines();
            auto spec=generated::find_operator(op.text);
            auto right=expression(spec&&spec->right_associative?pr:pr+1,allow_command,allow_do);
            auto end=right.span.end;
            Kind k=pr==3?Kind::Assign:pr==5?Kind::Range:
                op.text=="and"||op.text=="or"||op.text=="&&"||op.text=="||"?Kind::Logical:Kind::Binary;
            left=node(k,{begin,end},op.text,{std::move(left),std::move(right)});
        }
        return left;
    }
    Node negate(Node n) {
        auto s=n.span;return node(Kind::Unary,s,"!",{std::move(n)});
    }
    Node if_tail(Token t,bool consume_end) {
        auto cond=expression(1,true,false);
        if(t.text=="unless")cond=negate(std::move(cond));
        header_end("then");
        auto yes=body({"elsif","else","end"});
        Node no=nothing(current().span.begin);
        if(is("elsif")){
            if(t.text=="unless")fail("elsif is not permitted after unless");
            no=if_tail(take(),false);
        }else if(eat("else"))no=body({"end"});
        if(consume_end)expect("end");
        auto end=previous().span.end;
        return node(Kind::If,{t.span.begin,end},"",{std::move(cond),std::move(yes),std::move(no)});
    }
    Node conditional(){return if_tail(take(),true);}
    Node loop_statement(){
        auto t=take();
        auto cond=expression(1,true,false);header_end("do");
        auto b=body({"end"});expect("end");
        return node(t.text=="while"?Kind::While:Kind::Until,from(t.span.begin),"",{std::move(cond),std::move(b)});
    }
    Node rescue_tail(Node main,std::size_t begin) {
        std::vector<Node> parts;parts.push_back(std::move(main));
        while(eat("rescue")){
            auto b=previous().span.begin;
            std::vector<Node> children;std::vector<std::string> names;
            if(!sep()&&!one_of({"then","=>","else","ensure","rescue","end"})){
                do {children.push_back(expression(4,false,false));}while(eat(","));
            }
            if(eat("=>")){
                if(!kind(TokenKind::Identifier))fail("rescue binding needs a local name");
                names.push_back(take().text);define(names.back());
            }
            header_end("then");
            children.push_back(body({"rescue","else","ensure","end"}));
            auto end=children.back().span.end;
            parts.push_back(node(Kind::Rescue,{b,end},"",std::move(children),std::move(names)));
        }
        if(eat("else")){
            if(parts.size()==1)fail("else requires a rescue clause");
            parts.push_back(body({"ensure","end"}));
        }
        if(eat("ensure")){
            auto b=previous().span.begin;
            auto final=body({"end"});auto end=final.span.end;
            parts.push_back(node(Kind::Ensure,{b,end},"",{std::move(final)}));
        }
        if(parts.size()==1)return std::move(parts.front());
        auto end=parts.back().span.end;
        return node(Kind::Begin,{begin,end},"",std::move(parts));
    }
    Node begin_statement() {
        auto t=expect("begin");
        auto b=body({"rescue","else","ensure","end"});
        auto n=rescue_tail(std::move(b),t.span.begin);expect("end");
        n.span=from(t.span.begin);
        if(n.kind==Kind::Block) return node(Kind::Begin,n.span,"",{std::move(n)});
        return n;
    }
    Node case_statement() {
        auto t=expect("case");
        bool subjectless=sep()||is("when");
        Node subject=subjectless?nothing(t.span.end):expression(1,true,false);
        if(!is("when")&&!separators())fail("expected case separator");
        std::vector<Node> parts;parts.push_back(std::move(subject));
        while(eat("when")){
            auto begin=previous().span.begin;std::vector<Node> clauses;
            do {clauses.push_back(expression(3,true,false));}while(eat(","));
            header_end("then");
            clauses.push_back(body({"when","else","end","in"}));
            auto end=clauses.back().span.end;
            parts.push_back(node(Kind::When,{begin,end},"",std::move(clauses)));
        }
        if(is("in"))fail("pattern matching case/in is not supported");
        if(parts.size()==1)fail("case requires a when clause");
        if(eat("else"))parts.push_back(body({"end"}));
        else parts.push_back(nothing(current().span.begin));
        expect("end");
        return node(Kind::Case,from(t.span.begin),subjectless?"subjectless":"",std::move(parts));
    }
    Node def_statement() {
        auto t=expect("def");
        std::string name;
        if(eat("self")){expect(".");name="self."+method_name();}
        else name=method_name();
        if(is("=")&&previous().span.end==current().span.begin&&
           (is("(",1)||kind(TokenKind::Identifier,1))){take();name+="=";}
        push_scope(false);
        std::vector<std::string> names;std::vector<Node> defaults;
        if(eat("(")){
            names=parameters(")",true,defaults);expect(")");
        }else if(kind(TokenKind::Identifier)||one_of({"*","&"}))names=parameters("",false,defaults);
        if(eat("=")){
            if(name.ends_with("="))fail("setter method cannot use an endless definition");
            auto expr=expression(1,true,true);auto range=expr.span;
            auto b=node(Kind::Block,range,"",{std::move(expr)});
            pop_scope();
            defaults.push_back(std::move(b));
            return node(Kind::Def,from(t.span.begin),std::move(name),std::move(defaults),std::move(names));
        }
        if(!separators())fail("expected newline after method declaration");
        auto block=body({"rescue","else","ensure","end"});
        auto b=rescue_tail(std::move(block),t.span.begin);
        expect("end");pop_scope();
        defaults.push_back(std::move(b));
        return node(Kind::Def,from(t.span.begin),std::move(name),std::move(defaults),std::move(names));
    }
    Node class_statement() {
        auto t=take();
        if(is("<<"))fail("singleton class definition is not supported");
        auto name=qualified_name();
        bool is_class=t.text=="class";
        std::vector<Node> c;
        if(is_class){
            if(eat("<"))c.push_back(expression(1,false,false));
            else c.push_back(nothing(current().span.begin));
        }
        if(!separators())fail("expected newline after class or module declaration");
        push_scope(false);c.push_back(body({"end"}));expect("end");pop_scope();
        return node(is_class?Kind::Class:Kind::Module,from(t.span.begin),std::move(name),std::move(c));
    }
    Node jump_statement() {
        auto t=take();Kind k=t.text=="return"?Kind::Return:t.text=="break"?Kind::Break:Kind::Next;
        std::vector<Node> args;
        if(begins_value(true)&&!line_break(t.span.end,current().span.begin)){
            args.push_back(expression(3,true,false));
            while(eat(","))args.push_back(expression(3,true,false));
        }
        if(args.size()>1){
            auto s=Span{args.front().span.begin,args.back().span.end};auto arr=node(Kind::Array,s,"",std::move(args));
            args.clear();args.push_back(std::move(arr));
        }
        return node(k,from(t.span.begin),"",std::move(args));
    }
    Node statement() {
        Depth guard(*this);
        Node n;
        if(is("def"))n=def_statement();
        else if(is("class")||is("module"))n=class_statement();
        else if(one_of({"return","break","next"}))n=jump_statement();
        else if(one_of({"for","redo","retry","alias","undef","BEGIN","END","defined?"}))
            fail("unsupported Ruby statement '"+current().text+"'");
        else n=expression(1,true,true);
        // Postfix conditions and loops wrap their preceding expression. They
        // cannot be consumed as command arguments.
        if(one_of({"if","unless","while","until"})){
            auto op=take();auto cond=expression(1,true,false);
            auto begin=n.span.begin,end=cond.span.end;
            if(op.text=="if"||op.text=="unless"){
                if(op.text=="unless")cond=negate(std::move(cond));
                n=node(Kind::If,{begin,end},"",{std::move(cond),std::move(n),nothing(end)});
            }else n=node(op.text=="while"?Kind::While:Kind::Until,{begin,end},"",{std::move(cond),std::move(n)});
        }
        if(eat("rescue")){
            auto begin=n.span.begin;
            auto alternative=expression(3,true,false);auto end=alternative.span.end;
            auto r=node(Kind::Rescue,alternative.span,"",{std::move(alternative)});
            n=node(Kind::Begin,{begin,end},"",{std::move(n),std::move(r)});
        }
        return n;
    }
public:
    explicit Parser(std::string_view source,std::string_view source_name="(eval)",unsigned interpolation_depth=0,
                    const std::vector<std::string>& initial_locals={},std::vector<Directive>* directives=nullptr):
        source_(source),source_name_(source_name),interpolation_depth_(interpolation_depth) {
        locals_.back().insert(initial_locals.begin(),initial_locals.end());
        for(auto& t:lex(source,initial_locals)){
            if(t.kind!=TokenKind::Comment)tokens_.push_back(std::move(t));
            else if(interpolation_depth==0){
                auto directive=DirectiveParser(t.text,t.span.begin).parse();
                if(directive&&directives)directives->push_back(std::move(*directive));
            }
        }
    }
    Node program() {
        auto n=body({},Kind::Program);n.span={0,source_.size()};
        return n;
    }
};
}
inline Node parse(std::string_view source,std::string_view source_name="(eval)",
                  const std::vector<std::string>& initial_locals={},std::vector<Directive>* directives=nullptr) {
    std::vector<Directive> parsed;
    auto program=frontend_detail::Parser(source,source_name,0,initial_locals,directives?&parsed:nullptr).program();
    if(directives)*directives=std::move(parsed);
    return program;
}
} // namespace lazuli
