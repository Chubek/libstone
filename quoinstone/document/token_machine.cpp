#include "token_machine.hpp"
#include "format_io.hpp"
#include "utf8.hpp"
#include <algorithm>
#include <limits>
#include <set>
#include <utility>

namespace quoinstone::document {
namespace {
bool digit(const Token& t) { return t.text.size()==1 && t.text[0]>='0' && t.text[0]<='9' && (t.cat==Cat::other||t.cat==Cat::letter); }
bool control(const Token& t) { return t.cat==Cat::control || t.cat==Cat::active; }
bool digit_parameter(const Token& t) { return digit(t) && t.text!="0"; }

int integer_digit(const Token& token, int radix) {
    if (token.cat == Cat::other && digit(token)) {
        const auto value = token.text[0] - '0';
        return value < radix ? value : -1;
    }
    if (radix == 16 && (token.cat == Cat::letter || token.cat == Cat::other) &&
        token.text.size() == 1 && token.text[0] >= 'A' && token.text[0] <= 'F')
        return token.text[0] - 'A' + 10;
    return -1;
}
unsigned character_code(const Token& token) {
    const auto& text = token.text;
    const auto width = text.empty() ? 0 : utf8_width(text, 0);
    if (!width || width != text.size()) throw SourceError(token,"expected one character after backtick");
    const auto lead = static_cast<unsigned char>(text[0]);
    if (width == 1) return lead;
    unsigned value = lead & (0x7fU >> width);
    for (std::size_t i = 1; i < width; ++i)
        value = (value << 6) | (static_cast<unsigned char>(text[i]) & 0x3fU);
    return value;
}
void validate_utf8(std::string_view input) {
    for(size_t i=0;i<input.size();) {
        const auto width = utf8_width(input, i);
        if (!width) throw SourceError(i, "invalid UTF-8");
        if (input[i] == '\0') throw SourceError(i, "NUL in document");
        i += width;
    }
}
}
TokenMachine::TokenMachine(std::string_view input, TokenLimits limits): source_(input), input_bytes_(input.size()), limits_(limits) {
    if(input.size()>limits.source_bytes) throw SourceError(0,"source limit exceeded");
    validate_utf8(input);
}
void TokenMachine::tick(std::size_t at) { if(++steps_>limits_.steps) throw SourceError(at,"token expansion limit exceeded"); }
Cat TokenMachine::category(std::string_view s) const {
    for(auto it=frames_.rbegin();it!=frames_.rend();++it) { auto p=it->cats.find(std::string(s)); if(p!=it->cats.end()) return p->second; }
    if(s.size()!=1) return Cat::other;
    switch(s[0]) {
        case '\\':return Cat::escape; case '{':return Cat::begin; case '}':return Cat::end;
        case '$':return Cat::math; case '&':return Cat::align; case '\r':case '\n':return Cat::newline;
        case '#':return Cat::parameter; case '^':return Cat::superscript; case '_':return Cat::subscript;
        case '%':return Cat::comment; case ' ':case '\t':return Cat::space; case '~':return Cat::active;
        default: return ((s[0]>='a'&&s[0]<='z')||(s[0]>='A'&&s[0]<='Z'))?Cat::letter:Cat::other;
    }
}
std::optional<Token> TokenMachine::raw() {
    for (;;) {
    if(!pending_.empty()){ Token t=std::move(pending_.front());pending_.pop_front();tick(t.offset);return t; }
    if(captured_depth_)return {};
    auto scalar=[&](size_t& p){size_t a=p; unsigned char c=source_[p++]; p+=c<128?0:c<224?1:c<240?2:3;return source_.substr(a,p-a);};
    while(pos_<source_.size()) {
        auto at=pos_; auto s=scalar(pos_); auto cat=category(s);tick(at);
        if(cat==Cat::ignored) continue;
        if(cat==Cat::invalid) throw SourceError(Token{cat,s,at,false,input_file_,pos_,original_},"invalid category-code character");
        if(cat==Cat::comment){ while(pos_<source_.size()&&source_[pos_]!='\n'&&source_[pos_]!='\r') ++pos_; if(pos_<source_.size()&&source_[pos_++]=='\r'&&pos_<source_.size()&&source_[pos_]=='\n')++pos_; line_empty_=true;space_pending_=false;continue; }
        if(cat==Cat::newline) {
            if(s=="\r"&&pos_<source_.size()&&source_[pos_]=='\n')++pos_;
            if(line_empty_) { if(space_pending_) {space_pending_=false;return Token{Cat::control,"par",at,false,input_file_,pos_,false};} continue; }
            line_empty_=true;space_pending_=true;return Token{Cat::space," ",at,false,input_file_,pos_,original_};
        }
        if(cat==Cat::space){ if(line_empty_||space_pending_)continue;space_pending_=true;return Token{Cat::space," ",at,false,input_file_,pos_,original_}; }
        line_empty_=false;space_pending_=false;
        if(cat==Cat::escape) {
            if(pos_==source_.size())throw SourceError(Token{Cat::escape,"\\",at,false,input_file_,pos_,original_},"dangling escape");
            std::string name=scalar(pos_);
            std::size_t word_end=pos_;
            if(category(name)==Cat::letter) {
                while(pos_<source_.size()){auto q=pos_;auto next=scalar(q);if(category(next)!=Cat::letter)break;name+=next;pos_=q;}
                word_end=pos_;
                // Control-word following horizontal spaces are ignored, as is one line ending.
                while(pos_<source_.size()&&(source_[pos_]==' '||source_[pos_]=='\t'))++pos_;
                if(pos_<source_.size()&&(source_[pos_]=='\n'||source_[pos_]=='\r')) {
                    if(source_[pos_++]=='\r'&&pos_<source_.size()&&source_[pos_]=='\n')++pos_;
                    line_empty_=true;space_pending_=true;
                }
            }
            return Token{Cat::control,std::move(name),at,false,input_file_,word_end,original_};
        }
        return Token{cat,std::move(s),at,false,input_file_,pos_,original_};
    }
        if (inputs_.empty()) return {};
        auto parent = std::move(inputs_.back());
        inputs_.pop_back();
        source_ = std::move(parent.source);
        input_file_ = std::move(parent.file);
        original_=parent.original;
        pos_ = parent.pos;
        line_empty_ = parent.line_empty;
        space_pending_ = parent.space_pending;
        pending_ = std::move(parent.pending);
    }
}
Token TokenMachine::need(const char* why){auto t=raw();if(!t||(t->cat==Cat::invalid&&t->text=="@edef"))throw SourceError(pos_,std::string("unexpected end reading ")+why);return std::move(*t);}
Token TokenMachine::nonspace(const char* why){Token t=need(why);while(t.cat==Cat::space)t=need(why);return t;}
void TokenMachine::unread(Token t){pending_.push_front(std::move(t));}
void TokenMachine::prepend(const Tokens& ts){if(ts.size()>limits_.output_tokens||pending_.size()>limits_.output_tokens-ts.size())throw SourceError(pos_,"pending token limit");for(auto it=ts.rbegin();it!=ts.rend();++it)pending_.push_front(*it);}
std::string TokenMachine::key(const Token& t){return t.cat==Cat::active?"@active:"+t.text:t.text;}
// Registry of native commands. Semantic frontend extensions have their own
// registry and cannot acquire executable primitive semantics by spelling.
namespace {
bool native_primitive(std::string_view name) {
    constexpr std::string_view names[]={
        "global","protected","def","gdef","edef","xdef","newcommand","renewcommand",
        "providecommand","let","futurelet","countdef","dimendef","skipdef","toksdef","catcode","count","dimen","skip","toks","setbox","box","copy",
        "hbox","vbox","qdraw","hskip","vskip","kern","hfil","hfill","hss","vfil","vfill",
        "penalty","insert","advance","multiply","divide","iftrue","iffalse","ifdefined",
        "ifnum","ifdim","ifx","if","ifcat","ifodd","ifcase","ifcsname","unless","or","else","fi","begingroup","endgroup","relax","input","endinput",
        "dump","bye","end","nopagenumbers","eject","errmessage","noexpand","string",
        "expandafter","csname","endcsname","the","number","romannumeral","numexpr","quoinrunscript"};
    return std::find(std::begin(names),std::end(names),name)!=std::end(names);
}
}
const TokenMachine::Macro* TokenMachine::macro(const Token& t) const {
    if(!control(t))return nullptr;
    auto k=key(t);
    for(auto it=frames_.rbegin();it!=frames_.rend();++it) {
        auto p=it->meanings.find(k);
        if(p!=it->meanings.end())return std::get_if<Macro>(&p->second);
    }
    return nullptr;
}
TokenMachine::Meaning TokenMachine::meaning(const Token& t) const {
    if(!control(t))return t;
    auto k=key(t);
    for(auto it=frames_.rbegin();it!=frames_.rend();++it)
        if(auto p=it->meanings.find(k);p!=it->meanings.end())return p->second;
    if(t.cat==Cat::control&&native_primitive(t.text))return Primitive{t.text};
    return std::monostate{};
}
std::string_view TokenMachine::primitive(const Token& t) const {
    if(!control(t))return {};
    auto k=key(t);
    for(auto it=frames_.rbegin();it!=frames_.rend();++it) {
        if(auto p=it->meanings.find(k);p!=it->meanings.end()) {
            if(auto v=std::get_if<Primitive>(&p->second))return v->name;
            return {};
        }
    }
    return t.cat==Cat::control&&native_primitive(t.text)?std::string_view(t.text):std::string_view{};
}
std::string_view TokenMachine::register_name(const Token& t) const {
    static constexpr std::string_view names[]={"count","dimen","skip","toks"};
    auto m=meaning(t);
    if(auto r=std::get_if<Register>(&m))return names[static_cast<unsigned>(r->kind)];
    auto p=primitive(t);
    for(auto name:names)if(p==name)return name;
    return {};
}
unsigned TokenMachine::register_index(const Token& t) {
    auto m=meaning(t);
    if(auto r=std::get_if<Register>(&m))return r->index;
    if(register_name(t).empty())throw SourceError(t,"expected register");
    return register_index();
}
void TokenMachine::assign(const std::string& k,Meaning m,bool global) {
    if(global){
        for(auto& f:frames_)f.meanings.erase(k);
        frames_.front().meanings[k]=std::move(m);
    }else frames_.back().meanings[k]=std::move(m);
}

Tokens TokenMachine::group(Token begin){if(begin.cat!=Cat::begin)throw SourceError(begin,"expected opening group");Tokens out;size_t d=1;while(d){auto t=need("group");if(t.cat==Cat::begin){if(++d>limits_.groups)throw SourceError(t,"group limit");}if(t.cat==Cat::end&&!--d)break;out.push_back(std::move(t));if(out.size()>limits_.output_tokens)throw SourceError(begin,"group token limit");}return out;}
Tokens TokenMachine::argument(){auto t=nonspace("argument");if(t.cat==Cat::begin)return group(std::move(t));if(t.cat==Cat::end)throw SourceError(t,"unexpected group end");return {std::move(t)};}
Tokens TokenMachine::bracket_argument(Token opening) {
    Tokens out;size_t depth=0;
    for(;;){
        auto t=need("optional argument");
        if(t.cat==Cat::other&&t.text=="]"&&!depth)return out;
        if(t.cat==Cat::begin){if(++depth>limits_.groups)throw SourceError(t,"optional argument nesting limit");}
        else if(t.cat==Cat::end){if(!depth)throw SourceError(t,"unmatched group in optional argument");--depth;}
        out.push_back(std::move(t));
        if(out.size()>limits_.output_tokens)throw SourceError(opening,"optional argument limit");
    }
}
Tokens TokenMachine::token_register(unsigned i) const {
    for(auto f=frames_.rbegin();f!=frames_.rend();++f)
        if(auto p=f->toks.find(i);p!=f->toks.end())return p->second;
    return {};
}
Tokens TokenMachine::delimited(const Tokens& delim){
    if(delim.empty())return argument();
    Tokens out;size_t depth=0;
    while(true){auto t=need("delimited argument");out.push_back(t);
        if(t.cat==Cat::begin)++depth;
        else if(t.cat==Cat::end){if(!depth)throw SourceError(t,"unexpected group end in argument");--depth;}
        if(!depth&&out.size()>=delim.size()&&std::equal(delim.rbegin(),delim.rend(),out.rbegin())){out.resize(out.size()-delim.size());return out;}
        if(out.size()>limits_.output_tokens)throw SourceError(t,"argument limit");
    }
}
Tokens TokenMachine::replacement(const Token& call,Macro m){
    for(auto& expected:m.prefix)if(!(need("macro prefix")==expected))throw SourceError(call,"macro prefix mismatch: "+call.text);
    std::vector<Tokens> args;
    size_t i=0;
    if(m.optional_first){
        auto next=raw();while(next&&next->cat==Cat::space)next=raw();
        if(next&&next->cat==Cat::other&&next->text=="[")args.push_back(bracket_argument(*next));
        else{if(next)unread(*next);args.push_back(*m.optional_first);}
        ++i;
    }
    for(;i<m.delimiters.size();++i)args.push_back(delimited(m.delimiters[i]));
    Tokens out;
    for(size_t i=0;i<m.replacement.size();++i){auto t=m.replacement[i];if(t.cat==Cat::parameter){if(++i==m.replacement.size())throw SourceError(call,"dangling parameter");auto p=m.replacement[i];if(p.cat==Cat::parameter)out.push_back(p);else if(digit_parameter(p)&&size_t(p.text[0]-'1')<args.size()){auto& a=args[p.text[0]-'1'];if(a.size()>limits_.output_tokens-out.size())throw SourceError(call,"macro replacement limit");out.insert(out.end(),a.begin(),a.end());}else throw SourceError(call,"bad parameter");}else {t.original=false;out.push_back(std::move(t));}if(out.size()>limits_.output_tokens)throw SourceError(call,"macro replacement limit");}
    return out;
}
bool TokenMachine::is_control(const Token&t,std::string_view name)const{return primitive(t)==name;}
Tokens TokenMachine::one(Token t,bool eager,size_t depth){
    if(depth>=limits_.groups)throw SourceError(t,"expansion nesting limit");
    if(t.frozen){t.frozen=false;return {t};}
    if(auto m=macro(t);m&&!(eager&&m->protect))return replacement(t,*m);
    if(is_control(t,"noexpand")){auto n=need("noexpand");n.frozen=true;return {n};}
    if(is_control(t,"string")){
        auto n=need("string");
        std::string spelling=(n.cat==Cat::control?"\\":"")+n.text;
        Tokens out;
        // Token text is UTF-8: emit one token per scalar, not per byte.
        for(size_t i=0;i<spelling.size();){
            auto start=i;auto c=static_cast<unsigned char>(spelling[i++]);
            i+=c<128?0:c<224?1:c<240?2:3;
            auto s=spelling.substr(start,i-start);
            out.push_back({s==" "?Cat::space:Cat::other,std::move(s),t.offset});
            if(out.size()>limits_.output_tokens)throw SourceError(t,"string token limit");
        }
        return out;
    }
    if(is_control(t,"expandafter")){auto first=need("expandafter first");auto second=need("expandafter second");auto r=one(second,eager,depth+1);r.insert(r.begin(),first);return r;}
    if(is_control(t,"csname"))return {{Cat::control,scan_csname(eager,depth+1),t.offset}};
    if(is_control(t,"number")||is_control(t,"romannumeral")){
        auto value=number(depth+1);std::string spelling;
        if(is_control(t,"number"))spelling=std::to_string(value);
        else if(value>0){
            if(static_cast<unsigned long long>(value)/1000>limits_.output_tokens)
                throw SourceError(t,"Roman numeral token limit");
            constexpr std::pair<int,std::string_view> digits[]={{1000,"m"},{900,"cm"},{500,"d"},{400,"cd"},{100,"c"},{90,"xc"},{50,"l"},{40,"xl"},{10,"x"},{9,"ix"},{5,"v"},{4,"iv"},{1,"i"}};
            for(auto [n,letters]:digits)while(value>=n){
                if(spelling.size()+letters.size()>limits_.output_tokens)throw SourceError(t,"Roman numeral token limit");
                spelling+=letters;value-=n;
            }
        }
        Tokens out;for(char c:spelling)out.push_back({Cat::other,std::string(1,c),t.offset});return out;
    }
    if(is_control(t,"the")){
        auto reg=nonspace("the register");while(macro(reg)){prepend(replacement(reg,*macro(reg)));reg=nonspace("the register");}
        auto kind=register_name(reg);
        if (kind=="toks") {auto tokens=token_register(register_index(reg));if(eager)for(auto& x:tokens)x.frozen=true;return tokens;}
        if (is_control(reg,"numexpr")) return one(std::move(reg),eager,depth+1);
        std::string v;
        if(kind=="count")v=std::to_string(count(register_index(reg)));
        else if(kind=="dimen")v=texlayout::pt_string(dimen(register_index(reg)));
        else if(kind=="skip"){
            auto g=skip(register_index(reg));v=texlayout::pt_string(g.width);
            auto component=[&](texlayout::Sp amount,unsigned order,std::string_view keyword){if(!amount)return;auto n=texlayout::pt_string(amount);if(order){n.resize(n.size()-2);n+="fi"+std::string(order,'l');}v+=" "+std::string(keyword)+" "+n;};
            component(g.stretch,g.stretch_order,"plus");component(g.shrink,g.shrink_order,"minus");
        }else throw SourceError(reg,"the expects a count, dimen, skip or numexpr");
        Tokens out;for(char c:v)out.push_back({c==' '?Cat::space:Cat::other,std::string(1,c),t.offset});return out;
    }
    if(is_control(t,"numexpr")) {
        Tokens out;
        for(char c : std::to_string(scan_numexpr(depth + 1))) out.push_back({Cat::other,std::string(1,c),t.offset});
        return out;
    }
    return {t};
}
Tokens TokenMachine::expand_definition(Tokens body) {
    // A sentinel bounds eager expansion to this replacement token list.
    const auto condition_depth=conditions_.size();
    Token stop{Cat::invalid,"@edef",pos_}; pending_.push_front(stop);prepend(body);Tokens out;
    while(true){auto next=raw();if(!next)throw SourceError(pos_,"unterminated expanded definition");auto t=std::move(*next);if(t.cat==Cat::invalid&&t.text=="@edef")break;
        if(t.frozen){t.frozen=false;out.push_back(t);continue;}
        if(conditional_token(t,condition_depth))continue;
        bool expandable=(macro(t)&&!macro(t)->protect)||is_control(t,"noexpand")||is_control(t,"string")||is_control(t,"expandafter")||is_control(t,"csname")||is_control(t,"the")||is_control(t,"numexpr")||is_control(t,"number")||is_control(t,"romannumeral");
        auto r=one(t,true);
        if(!expandable&&r.size()==1&&r.front()==t&&!r.front().frozen)out.push_back(t);
        else prepend(r);
        if(out.size()>limits_.output_tokens)throw SourceError(t,"expanded definition limit");
    }
    if(conditions_.size()!=condition_depth)throw SourceError(pos_,"unclosed conditional in edef");
    return out;
}
void TokenMachine::validate_replacement(const Tokens& body,std::size_t arity) const {
    for(size_t i=0;i<body.size();++i) if(body[i].cat==Cat::parameter) {
        const auto at=body[i].offset;
        if(++i==body.size() || (body[i].cat!=Cat::parameter &&
            (!digit_parameter(body[i]) || size_t(body[i].text[0]-'0')>arity)))
            throw SourceError(at,"invalid replacement parameter");
    }
}
void TokenMachine::define(const Token& command,bool global,bool eager,bool protect){
    auto name=nonspace("definition name");if(!control(name))throw SourceError(name.offset,"expected control sequence");
    Macro m;m.protect=protect;Tokens* current=&m.prefix;auto t=need("parameter text");
    while(t.cat!=Cat::begin){if(t.cat==Cat::parameter){auto p=need("parameter number");if(!digit_parameter(p)||size_t(p.text[0]-'0')!=m.delimiters.size()+1)throw SourceError(p.offset,"parameters must be consecutive");m.delimiters.emplace_back();current=&m.delimiters.back();}else current->push_back(t);t=need("definition body");}
    m.replacement=group(t);validate_replacement(m.replacement,m.delimiters.size());if(eager)m.replacement=expand_definition(std::move(m.replacement));assign(key(name),std::move(m),global);(void)command;
}
void TokenMachine::newcommand(const Token& command,bool renew,bool provide){
    auto name=argument();if(name.size()!=1||!control(name.front()))throw SourceError(command.offset,"newcommand requires one control sequence");
    auto t=nonspace("newcommand body");unsigned n=0;
    if(t.cat==Cat::other&&t.text=="["){auto d=nonspace("arity");if(!digit(d))throw SourceError(d.offset,"expected arity 0..9");n=unsigned(d.text[0]-'0');auto close=nonspace("arity end");if(close.text!="]")throw SourceError(close.offset,"expected ]");t=nonspace("newcommand body");}
    Macro m;m.delimiters.resize(n);
    if(t.cat==Cat::other&&t.text=="["){if(!n)throw SourceError(t,"optional default requires at least one argument");m.optional_first=bracket_argument(t);t=nonspace("newcommand body");}
    m.replacement=group(t);validate_replacement(m.replacement,n);
    bool exists=!std::holds_alternative<std::monostate>(meaning(name.front()));if(provide&&exists)return;if((renew&&!exists)||(!renew&&!provide&&exists))throw SourceError(command.offset,"newcommand/renewcommand definition conflict");
    assign(key(name.front()),std::move(m),global_);
}
long long TokenMachine::number(std::size_t depth){
    if (depth >= limits_.groups) throw SourceError(pos_,"numeric nesting limit");
    const auto next = [&]() -> Token {
        while (auto token = raw()) {
            if (const auto* definition = token->frozen ? nullptr : macro(*token))
                prepend(replacement(*token, *definition));
            else if(!token->frozen&&(is_control(*token,"number")||is_control(*token,"romannumeral")||is_control(*token,"the")||is_control(*token,"expandafter")||is_control(*token,"csname"))){
                if(depth+1>=limits_.groups)throw SourceError(*token,"numeric nesting limit");
                prepend(one(*token,false,depth+1));
            }
            else{
                if(!token->frozen&&control(*token)){auto m=meaning(*token);if(auto ch=std::get_if<Token>(&m))return *ch;}
                return std::move(*token);
            }
        }
        return {Cat::invalid,"",pos_};
    };
    bool negative = false;
    auto t = next();
    for (;;) {
        if (t.cat != Cat::space) {
            if (t.cat != Cat::other || (t.text != "+" && t.text != "-")) break;
            if (t.text == "-") negative = !negative;
        }
        t = next();
    }

    constexpr auto minimum = std::numeric_limits<long long>::min();
    if (register_name(t)=="count" || is_control(t,"numexpr")) {
        long long value;
        if (register_name(t)=="count") {
            auto m=meaning(t);
            if(auto r=std::get_if<Register>(&m))value=count(r->index);
            else {const auto index=number(depth+1);if(index<0||index>65535)throw SourceError(t,"count index out of range");value=count(static_cast<unsigned>(index));}
        } else value = scan_numexpr(depth + 1);
        if (!negative) return value;
        if (value == minimum) throw SourceError(t,"count overflow");
        return -value;
    }
    if (t.cat == Cat::other && t.text == "`") {
        // The character following the backtick is read without expansion.
        const auto value = static_cast<long long>(character_code(need("character constant")));
        if (auto stop = raw(); stop && stop->cat != Cat::space) unread(std::move(*stop));
        return negative ? -value : value;
    }

    int radix = 10;
    if (t.cat == Cat::other && (t.text == "'" || t.text == "\"")) {
        radix = t.text == "'" ? 8 : 16;
        t = next();
    }
    auto d = integer_digit(t, radix);
    if (d < 0) throw SourceError(t,"invalid integer");
    constexpr auto maximum = static_cast<unsigned long long>(std::numeric_limits<long long>::max());
    const auto limit = maximum + negative;
    unsigned long long value = 0;
    do {
        if (value > (limit - d) / radix) throw SourceError(t,"count overflow");
        value = value * radix + d;
        t = next();
        d = integer_digit(t, radix);
    } while (d >= 0);
    if (t.cat != Cat::space && (t.cat != Cat::invalid || !t.text.empty())) unread(std::move(t));
    if (value > maximum) return minimum;
    const auto signed_value = static_cast<long long>(value);
    return negative ? -signed_value : signed_value;
}
long long TokenMachine::integer_expression(std::size_t depth, unsigned precedence) {
    if (depth >= limits_.groups) throw SourceError(pos_, "numeric nesting limit");
    auto first = nonspace("integer expression");
    long long value;
    if (first.cat == Cat::other && first.text == "(") {
        value = integer_expression(depth + 1);
        const auto close = nonspace("integer expression close");
        if (close.cat != Cat::other || close.text != ")") throw SourceError(close.offset, "expected ) in integer expression");
    } else {
        unread(std::move(first));
        value = number(depth + 1);
    }
    while (auto token = raw()) {
        if (token->cat == Cat::space) continue;
        const auto& op = token->text;
        const unsigned level = token->cat != Cat::other ? 0 :
                               op == "*" || op == "/" ? 2 : op == "+" || op == "-" ? 1 : 0;
        if (level < precedence) {
            unread(std::move(*token));
            break;
        }
        const auto rhs = integer_expression(depth + 1, level + 1);
        long long result;
        bool overflow = false;
        if (op == "+") overflow = __builtin_add_overflow(value, rhs, &result);
        else if (op == "-") overflow = __builtin_sub_overflow(value, rhs, &result);
        else if (op == "*") overflow = __builtin_mul_overflow(value, rhs, &result);
        else {
            if (!rhs) throw SourceError(token->offset, "division by zero");
            if (value == std::numeric_limits<long long>::min() && rhs == -1)
                throw SourceError(token->offset, "integer expression overflow");
            result = value / rhs;
            auto magnitude = [](long long v) -> unsigned long long {
                return v < 0 ? 0ULL - static_cast<unsigned long long>(v) : static_cast<unsigned long long>(v);
            };
            const auto remainder = magnitude(value % rhs);
            const auto divisor = magnitude(rhs);
            if (remainder >= divisor - remainder) result += (value < 0) == (rhs < 0) ? 1 : -1;
        }
        if (overflow) throw SourceError(token->offset, "integer expression overflow");
        value = result;
    }
    return value;
}

long long TokenMachine::scan_numexpr(std::size_t depth) {
    const auto value = integer_expression(depth);
    if (auto stop = raw(); stop && !is_control(*stop, "relax")) unread(std::move(*stop));
    return value;
}
unsigned TokenMachine::register_index(){auto n=number();if(n<0||n>65535)throw SourceError(pos_,"count index out of range");return unsigned(n);}
long long TokenMachine::count(unsigned i)const{for(auto f=frames_.rbegin();f!=frames_.rend();++f){auto p=f->counts.find(i);if(p!=f->counts.end())return p->second;}return 0;}
void TokenMachine::put_count(unsigned i,long long v){if(global_){for(auto& f:frames_)f.counts.erase(i);frames_.front().counts[i]=v;}else frames_.back().counts[i]=v;}
texlayout::Sp TokenMachine::dimen(unsigned i)const{for(auto f=frames_.rbegin();f!=frames_.rend();++f){auto p=f->dimens.find(i);if(p!=f->dimens.end())return p->second;}return 0;}
texlayout::Glue TokenMachine::skip(unsigned i)const{for(auto f=frames_.rbegin();f!=frames_.rend();++f){auto p=f->skips.find(i);if(p!=f->skips.end())return p->second;}return {};}
void TokenMachine::put_dimen(unsigned i,texlayout::Sp n){texlayout::checked(n);if(global_){for(auto&f:frames_)f.dimens.erase(i);frames_.front().dimens[i]=n;}else frames_.back().dimens[i]=n;}
void TokenMachine::put_skip(unsigned i,texlayout::Glue g){if(global_){for(auto&f:frames_)f.skips.erase(i);frames_.front().skips[i]=g;}else frames_.back().skips[i]=g;}
Token TokenMachine::numerical_token(){while(auto token=raw()){auto t=std::move(*token);if(!t.frozen&&(macro(t)||is_control(t,"the")||is_control(t,"numexpr")||is_control(t,"number")||is_control(t,"romannumeral")||is_control(t,"expandafter")||is_control(t,"csname"))){prepend(one(t));continue;}return t;}return {Cat::invalid,"",pos_};}
bool TokenMachine::keyword(std::string_view word){
    Tokens saved;auto t=numerical_token();while(t.cat==Cat::space){saved.push_back(t);t=numerical_token();}
    for(size_t i=0;i<word.size();++i){if(t.cat!=Cat::invalid||!t.text.empty())saved.push_back(t);if(t.text!=word.substr(i,1)||control(t)){prepend(saved);return false;}if(i+1<word.size())t=numerical_token();}return true;
}
texlayout::Sp TokenMachine::scan_dimension(unsigned* order){
    using namespace texlayout;
    auto t=numerical_token();while(t.cat==Cat::space)t=numerical_token();bool neg=false;
    while(t.text=="+"||t.text=="-"){if(t.text=="-")neg=!neg;t=numerical_token();while(t.cat==Cat::space)t=numerical_token();}
    if(order)*order=0;
    if(register_name(t)=="dimen"||register_name(t)=="skip"){auto n=register_name(t)=="dimen"?dimen(register_index(t)):skip(register_index(t)).width;return neg?-n:n;}
    std::string num=neg?"-":"";bool point=false;
    while(digit(t)||(t.text=="."&&!point)){point|=t.text==".";num+=t.text;if(num.size()>32)throw SourceError(t,"dimension literal too long");t=numerical_token();}
    if(t.cat!=Cat::invalid||!t.text.empty())unread(t);
    std::string unit;
    if(order){for(auto candidate:{"filll","fill","fil"})if(keyword(candidate)){unit=candidate;*order=unsigned(unit.size()-2);break;}}
    if(unit.empty())for(auto candidate:{"sp","pt","pc","bp","in","cm","mm","dd","cc"})if(keyword(candidate)){unit=candidate;break;}
    if(unit.empty())throw SourceError(t,"expected TeX dimension unit");
    // TeX absorbs one optional space after a dimension literal. Do not
    // consume a following nonspace token or the eager-expansion sentinel.
    if(auto stop=raw();stop&&stop->cat!=Cat::space)unread(std::move(*stop));
    try{return dimension(num,unit);}catch(const std::exception&e){throw SourceError(t,e.what());}
}
texlayout::Glue TokenMachine::scan_glue(){
    auto t=numerical_token();while(t.cat==Cat::space)t=numerical_token();
    if(register_name(t)=="skip")return skip(register_index(t));
    if(t.cat!=Cat::invalid||!t.text.empty())unread(t);
    texlayout::Glue g;g.width=scan_dimension();
    if(keyword("plus"))g.stretch=scan_dimension(&g.stretch_order);
    if(keyword("minus"))g.shrink=scan_dimension(&g.shrink_order);
    if(g.stretch<0||g.shrink<0)throw SourceError(pos_,"negative glue flexibility unsupported");return g;
}
Tokens TokenMachine::scan_drawing(Token command) {
    Tokens out{command};
    out.front().text="qtexdrawing";
    auto add_field=[&](std::string value) {
        out.push_back({Cat::begin,"{",command.offset});
        out.push_back({Cat::other,std::move(value),command.offset});
        out.push_back({Cat::end,"}",command.offset});
    };
    for (const auto* field : {"drawing width","drawing height","drawing depth"}) {
        const auto start=nonspace(field);
        if (start.cat!=Cat::begin) throw SourceError(start,std::string("expected braced ")+field);
        const auto value=scan_dimension();
        const auto end=nonspace(field);
        if (end.cat!=Cat::end) throw SourceError(end,std::string("unexpected token in ")+field);
        if (value<0) throw SourceError(start,std::string("negative ")+field);
        add_field(std::to_string(value));
    }

    // The operation list is data. TeX control tokens in it must not execute.
    const auto start=nonspace("drawing operations");
    auto body=group(start);
    out.push_back(start);
    for (auto& token : body) {
        if (token.cat==Cat::control) {
            if (token.text.size()!=1 ||
                std::string_view("{}\\%#&_$ ").find(token.text)==std::string_view::npos)
                throw SourceError(token,"unsupported control sequence in drawing operations");
            token.text.insert(0,"\\");
        }
        token.cat=Cat::other;
        out.push_back(std::move(token));
    }
    out.push_back({Cat::end,"}",command.offset});
    return out;
}
Tokens TokenMachine::layout_tokens(std::string name,const std::string& value,std::size_t at){
    Tokens out{{Cat::control,std::move(name),at},{Cat::begin,"{",at}};
    for(char c:value)out.push_back({Cat::other,std::string(1,c),at});out.push_back({Cat::end,"}",at});return out;
}
void TokenMachine::scope_begin(size_t at,bool brace){if(frames_.size()>=limits_.groups)throw SourceError(at,"scope depth limit");frames_.emplace_back();brace_groups_.push_back(brace);}
void TokenMachine::scope_end(size_t at,bool brace){if(frames_.size()==1)throw SourceError(at,"unmatched group end");if(brace_groups_.back()!=brace)throw SourceError(at,"mismatched group end");frames_.pop_back();brace_groups_.pop_back();}
bool TokenMachine::is_conditional(const Token& t) const {
    auto n=primitive(t);
    return n=="iftrue"||n=="iffalse"||n=="ifdefined"||n=="ifnum"||n=="ifdim"||n=="ifx"||
           n=="if"||n=="ifcat"||n=="ifodd"||n=="ifcase"||n=="ifcsname";
}
Token TokenMachine::expanded_operand() {
    for(;;){
        auto t=need("expanded operand");
        if(t.frozen){t.frozen=false;return t;}
        if(macro(t)||is_control(t,"noexpand")||is_control(t,"string")||
           is_control(t,"expandafter")||is_control(t,"csname")||is_control(t,"the")||
           is_control(t,"number")||is_control(t,"romannumeral")||is_control(t,"numexpr")){
            prepend(one(t));continue;
        }
        auto m=meaning(t);if(auto ch=std::get_if<Token>(&m))return *ch;
        return t;
    }
}
std::string TokenMachine::scan_csname(bool eager,std::size_t depth) {
    if(depth>=limits_.groups)throw SourceError(pos_,"csname nesting limit");
    std::string name;
    auto floor=conditions_.size();
    for(;;){
        auto t=need("csname");
        if(!t.frozen&&is_control(t,"endcsname")){
            if(conditions_.size()!=floor)throw SourceError(t,"unclosed conditional in csname");
            return name;
        }
        if(!t.frozen&&conditional_token(t,floor))continue;
        if(!t.frozen&&((macro(t)&&!(eager&&macro(t)->protect))||is_control(t,"noexpand")||
           is_control(t,"string")||is_control(t,"expandafter")||is_control(t,"csname")||
           is_control(t,"the")||is_control(t,"number")||is_control(t,"romannumeral")||is_control(t,"numexpr"))){
            prepend(one(t,eager,depth+1));continue;
        }
        if(control(t)||t.cat==Cat::begin||t.cat==Cat::end)throw SourceError(t,"invalid csname");
        // Spaces produced by expansion are part of the name in TeX.
        name+=t.text;if(name.size()>4096)throw SourceError(t,"csname limit");
    }
}
bool TokenMachine::condition(const Token& t) {
    auto n=std::string(primitive(t));
    if(n=="iftrue")return true;
    if(n=="iffalse")return false;
    if(n=="ifdefined"){
        auto v=need("ifdefined");
        return !std::holds_alternative<std::monostate>(meaning(v));
    }
    if(n=="ifcsname"){
        auto name=scan_csname(false,0);
        return !std::holds_alternative<std::monostate>(meaning({Cat::control,std::move(name),t.offset}));
    }
    if(n=="ifodd")return number()%2!=0;
    if(n=="ifx"){
        auto a=need("ifx first"),b=need("ifx second");
        return meaning(a)==meaning(b);
    }
    if(n=="if"||n=="ifcat"){
        auto a=expanded_operand(),b=expanded_operand();
        if(n=="ifcat")return (control(a)?Cat::control:a.cat)==(control(b)?Cat::control:b.cat);
        if(control(a)||control(b))return control(a)&&control(b);
        return a.text==b.text;
    }
    if(n=="ifnum"||n=="ifdim"){
        auto a=n=="ifdim"?scan_dimension():number();
        auto cmp=expanded_operand();while(cmp.cat==Cat::space)cmp=expanded_operand();
        auto b=n=="ifdim"?scan_dimension():number();
        if(cmp.cat==Cat::other&&cmp.text=="=")return a==b;
        if(cmp.cat==Cat::other&&cmp.text=="<")return a<b;
        if(cmp.cat==Cat::other&&cmp.text==">")return a>b;
        throw SourceError(cmp,"invalid numeric comparison");
    }
    throw SourceError(t,"invalid conditional");
}
bool TokenMachine::conditional_token(const Token& t,std::size_t floor) {
    auto n=primitive(t);
    if(is_conditional(t)||n=="unless"){
        auto test=t;bool invert=n=="unless";
        if(invert){test=nonspace("unless conditional");if(!is_conditional(test)||is_control(test,"ifcase"))throw SourceError(test,"unless expects a boolean conditional");}
        if(conditions_.size()>=limits_.groups)throw SourceError(t,"conditional nesting limit");
        if(is_control(test,"ifcase")){
            auto index=number();conditions_.push_back(Branch::case_branch);
            if(index!=0)skip_branch(true,index);
        }else{
            bool yes=condition(test)!=invert;
            conditions_.push_back(yes?Branch::then_branch:Branch::else_branch);
            if(!yes)skip_branch(true);
        }
        return true;
    }
    if(n=="else"||n=="or"||n=="fi"){
        if(conditions_.size()<=floor)throw SourceError(t,"unexpected "+std::string(n));
        auto branch=conditions_.back();
        if(n=="fi"){conditions_.pop_back();return true;}
        if(branch==Branch::else_branch||(n=="or"&&branch!=Branch::case_branch))
            throw SourceError(t,"unexpected "+std::string(n));
        skip_branch(false);return true;
    }
    return false;
}
void TokenMachine::skip_branch(bool until_else,long long case_index){
    size_t depth=0;
    const bool cases=conditions_.back()==Branch::case_branch;
    for(;;){
        auto t=need("conditional");
        if(is_conditional(t)){if(++depth>=limits_.groups)throw SourceError(t,"conditional nesting limit");}
        else if(is_control(t,"fi")){
            if(!depth){conditions_.pop_back();return;}--depth;
        }else if(!depth&&until_else&&is_control(t,"else")){
            conditions_.back()=Branch::else_branch;return;
        }else if(!depth&&until_else&&is_control(t,"or")){
            if(!cases)throw SourceError(t,"unexpected or");
            if(case_index>0&&--case_index==0)return;
        }
    }
}
Tokens TokenMachine::lex_script_tokens(std::string_view source) {
    TokenMachine input(source, limits_);
    input.line_empty_ = false;
    for (const auto& frame : frames_)
        for (const auto& [character, cat] : frame.cats) input.frames_.front().cats[character] = cat;
    Tokens tokens;
    while (auto token = input.raw()) {
        tick(pos_);
        if (tokens.size() == limits_.output_tokens) throw SourceError(pos_, "script token limit");
        token->offset = pos_;
        tokens.push_back(std::move(*token));
    }
    return tokens;
}

std::string TokenMachine::expand_script_tokens(std::string_view source) {
    std::string result;
    for (const auto& token : expand_definition(lex_script_tokens(source))) {
        if (token.cat == Cat::control) result += '\\';
        result += token.text;
        if (token.cat == Cat::control && category(token.text.substr(0, 1)) == Cat::letter) result += ' ';
        if (result.size() > limits_.source_bytes) throw SourceError(pos_, "script expansion limit");
    }
    return result;
}

void TokenMachine::define_script_macro(const std::string& name, unsigned arity, std::string_view source) {
    Macro definition;
    definition.delimiters.resize(arity);
    definition.replacement=lex_script_tokens(source);
    std::size_t depth=0;
    for (const auto& token : definition.replacement) {
        if (token.cat==Cat::begin) ++depth;
        if (token.cat==Cat::end) {
            if (!depth) throw SourceError(pos_,"unbalanced scripted macro");
            --depth;
        }
    }
    if (depth) throw SourceError(pos_,"unbalanced scripted macro");
    validate_replacement(definition.replacement,arity);
    assign(name,std::move(definition),false);
}

Tokens TokenMachine::literal_tokens(std::string_view text) {
    validate_utf8(text);
    Tokens result;
    for (std::size_t at = 0; at < text.size();) {
        auto width = utf8_width(text, at);
        result.push_back({Cat::other, std::string(text.substr(at, width)), pos_});
        at += width;
        if (result.size() > limits_.output_tokens) throw SourceError(pos_, "string token limit");
    }
    return result;
}

void TokenMachine::open_input(const Input& input) {
    auto first = nonspace("input filename");
    Tokens name;
    if (first.cat == Cat::begin) name = group(std::move(first));
    else {
        name.push_back(std::move(first));
        while (auto token = raw()) {
            if (token->cat == Cat::space) break;
            if (control(*token) || token->cat == Cat::end || token->cat == Cat::begin) {
                unread(std::move(*token));
                break;
            }
            name.push_back(std::move(*token));
        }
    }
    std::string filename;
    for (const auto& token : name) {
        if (control(token)) throw SourceError(pos_, "expected literal input filename");
        filename += token.text;
    }
    if (inputs_.size() >= std::min(limits_.groups,max_include_depth_)) throw SourceError(pos_, "input nesting limit");
    auto [text, path] = input(filename, input_file_);
    if(path==input_file_ || std::any_of(inputs_.begin(),inputs_.end(),[&](const auto& frame){return frame.file==path;}))
        throw SourceError(pos_,"recursive TeX input: "+path);
    if (text.size() > limits_.source_bytes - input_bytes_) throw SourceError(pos_, "input size limit exceeded");
    input_bytes_ += text.size();
    validate_utf8(text);
    inputs_.push_back({std::move(source_), std::move(input_file_), pos_, line_empty_, space_pending_, std::move(pending_),original_});
    pending_.clear();
    source_ = std::move(text);
    input_file_ = std::move(path);
    original_=check_original_&&check_original_(input_file_,source_);
    pos_ = 0;
    line_empty_ = true;
    space_pending_ = false;
}

Tokens TokenMachine::run(const Script& script, const Input& input, bool plain, bool dumping){return execute(script,input,plain,dumping);}
Tokens TokenMachine::execute(const Script& script, const Input& input, bool plain, bool dumping){
    const auto frame_depth=frames_.size(),condition_depth=conditions_.size();
    Tokens out;
    while(auto tok=raw()){auto t=std::move(*tok);bool frozen=t.frozen;t.frozen=false;
        if(!frozen&&control(t)){
            if(macro(t)){prepend(replacement(t,*macro(t)));continue;}
            auto meaning_value=meaning(t);
            if(auto ch=std::get_if<Token>(&meaning_value)){
                t.cat=ch->cat;t.text=ch->text;t.frozen=false;
                unread(std::move(t));continue;
            }
            if(std::holds_alternative<Primitive>(meaning_value)||std::holds_alternative<Register>(meaning_value)){
                // Preserve original token identity for expansion and comparisons.
            }else if(std::holds_alternative<std::monostate>(meaning_value)){
                // An explicitly undefined alias is not a frontend command.
                auto k=key(t);
                if(std::any_of(frames_.begin(),frames_.end(),[&](const auto& f){return f.meanings.contains(k);}))
                    throw SourceError(t,"undefined control sequence "+t.text);
            }
            if(t.cat==Cat::control||std::holds_alternative<Primitive>(meaning_value)||std::holds_alternative<Register>(meaning_value)){
                  auto n=std::holds_alternative<Primitive>(meaning_value)?std::get<Primitive>(meaning_value).name:std::holds_alternative<Register>(meaning_value)?std::string(register_name(t)):t.text;
                  if (script && n=="quoinrunscript" && !global_) {
                      const auto open=nonspace("script index");
                      if (open.cat!=Cat::begin) throw SourceError(t,"expected a script index group");
                      const auto index=number();
                      if (index<0 || need("script index").cat!=Cat::end)
                          throw SourceError(t,"invalid script index");
                       const auto emitted = script(static_cast<std::size_t>(index),*this);
                       prepend(emitted.literal ? literal_tokens(emitted.text) : lex_script_tokens(emitted.text));
                      continue;
                  }
                 if(n=="global"){global_=true;continue;}
                 if(global_&&n!="protected"&&n!="def"&&n!="gdef"&&n!="edef"&&n!="xdef"&&n!="newcommand"&&n!="renewcommand"&&n!="providecommand"&&n!="let"&&n!="futurelet"&&n!="countdef"&&n!="dimendef"&&n!="skipdef"&&n!="toksdef"&&n!="catcode"&&n!="count"&&n!="dimen"&&n!="skip"&&n!="toks"&&n!="setbox"&&n!="advance"&&n!="multiply"&&n!="divide")
                     throw SourceError(t,"global prefix without assignment");
                bool protect=false;if(n=="protected"){protect=true;t=nonspace("protected definition");n=std::string(primitive(t));}
                if(n=="def"||n=="gdef"||n=="edef"||n=="xdef"){define(t,global_||n=="gdef"||n=="xdef",n=="edef"||n=="xdef",protect);global_=false;continue;}
                if(protect)throw SourceError(t,"protected must precede a definition");
                if(n=="newcommand"||n=="renewcommand"||n=="providecommand"){newcommand(t,n=="renewcommand",n=="providecommand");global_=false;continue;}
                if(n=="let"){
                    auto a=nonspace("let name"),b=nonspace("let value");
                    if(!control(a))throw SourceError(a,"let needs control sequence");
                    if(b.cat==Cat::other&&b.text=="="){
                        b=need("let value");if(b.cat==Cat::space)b=need("let value");
                    }
                    assign(key(a),meaning(b),global_);global_=false;continue;
                }
                if(n=="futurelet"){
                    auto name=nonspace("futurelet name");if(!control(name))throw SourceError(name,"futurelet needs control sequence");
                    auto first=need("futurelet first"),second=need("futurelet second");
                    assign(key(name),meaning(second),global_);global_=false;
                    unread(second);unread(first);continue;
                }
                if(n=="countdef"||n=="dimendef"||n=="skipdef"||n=="toksdef"){
                    auto name=nonspace("register alias name");if(!control(name))throw SourceError(name,"register alias needs control sequence");
                    auto t=nonspace("register alias index");if(t.cat!=Cat::other||t.text!="=")unread(t);
                    auto kind=n=="countdef"?RegisterKind::count:n=="dimendef"?RegisterKind::dimen:n=="skipdef"?RegisterKind::skip:RegisterKind::toks;
                    auto index=register_index();assign(key(name),Register{kind,index},global_);global_=false;continue;
                }
                if(n=="catcode"){auto ch=nonspace("catcode character");if(ch.text=="`")ch=need("catcode character");auto eq=nonspace("catcode assignment");if(eq.text!="=")unread(eq);auto value=number();if(value<0||value>15||ch.text.empty())throw SourceError(ch,"invalid catcode");if(global_){for(auto&f:frames_)f.cats.erase(ch.text);frames_.front().cats[ch.text]=Cat(value);}else frames_.back().cats[ch.text]=Cat(value);global_=false;continue;}
                if(n=="count"){auto i=register_index(t);auto eq=nonspace("count assignment");if(eq.text!="=")unread(eq);put_count(i,number());global_=false;continue;}
                if(n=="toks"){
                    auto i=register_index(t);auto t=nonspace("token register assignment");
                    if(t.cat==Cat::other&&t.text=="=")t=nonspace("token register value");
                    auto value=register_name(t)=="toks"?token_register(register_index(t)):group(t);
                    if(global_){for(auto& f:frames_)f.toks.erase(i);frames_.front().toks[i]=std::move(value);}
                    else frames_.back().toks[i]=std::move(value);
                    global_=false;continue;
                }
                if(n=="setbox"){
                    auto i=register_index();auto box=nonspace("box assignment");if(box.text=="=")box=nonspace("box constructor");
                    if(!is_control(box,"hbox")&&!is_control(box,"vbox"))throw SourceError(box,"setbox requires hbox or vbox");
                    auto start=nonspace("box group");if(start.cat!=Cat::begin)throw SourceError(start,"natural box requires a braced list");auto body=group(start);
                    bool g=global_;global_=false;auto outer=std::move(pending_);pending_.clear();prepend(body);scope_begin(t.offset,false);++captured_depth_;
                    Tokens built=execute(script,input,false,false);--captured_depth_;scope_end(t.offset,false);pending_=std::move(outer);
                    Tokens stored{box,start};stored.insert(stored.end(),std::make_move_iterator(built.begin()),std::make_move_iterator(built.end()));stored.push_back({Cat::end,"}",t.offset});
                    if(g){for(auto&f:frames_)f.boxes.erase(i);frames_.front().boxes[i]=std::move(stored);}else frames_.back().boxes[i]=std::move(stored);continue;
                }
                if(n=="box"||n=="copy"){
                    auto i=register_index();for(auto f=frames_.rbegin();f!=frames_.rend();++f)if(auto p=f->boxes.find(i);p!=f->boxes.end()){
                        if(p->second.size()>limits_.output_tokens-out.size())throw SourceError(t,"box output token limit");out.insert(out.end(),p->second.begin(),p->second.end());if(n=="box")p->second.clear();break;
                    }continue;
                }
                 if(n=="dimen"||n=="skip"){auto i=register_index(t);auto eq=nonspace("register assignment");if(eq.text!="=")unread(eq);if(n=="dimen")put_dimen(i,scan_dimension());else put_skip(i,scan_glue());global_=false;continue;}
                 if(n=="qdraw"){
                     auto drawing=scan_drawing(t);
                     if(drawing.size()>limits_.output_tokens-out.size())throw SourceError(t,"drawing output token limit");
                     out.insert(out.end(),std::make_move_iterator(drawing.begin()),std::make_move_iterator(drawing.end()));
                     continue;
                 }
                 if(n=="hskip"||n=="vskip"||n=="kern"||n=="hfil"||n=="hfill"||n=="hss"||n=="vfil"||n=="vfill"){
                    texlayout::Glue g;
                    if(n=="kern")g.width=scan_dimension();else if(n=="hskip"||n=="vskip")g=scan_glue();else {g.stretch=texlayout::unity;g.stretch_order=(n=="hfill"||n=="vfill")?2:1;if(n=="hss"){g.shrink=g.stretch;g.shrink_order=1;}}
                    auto name=n=="kern"?"qtexkern":n.starts_with("v")?"qtexvskip":"qtexhskip";
                    auto value=std::to_string(g.width)+","+std::to_string(g.stretch)+","+std::to_string(g.shrink)+","+std::to_string(g.stretch_order)+","+std::to_string(g.shrink_order);
                    prepend(layout_tokens(name,value,t.offset));continue;
                }
                if(n=="penalty"){auto p=number();if(p<-10000)p=-10000;if(p>10000)p=10000;prepend(layout_tokens("qtexpenalty",std::to_string(p),t.offset));continue;}
                if(n=="insert"){auto i=number();if(i<0||i>255)throw SourceError(t,"insertion class out of range");prepend(layout_tokens("qtexinsert",std::to_string(i),t.offset));continue;}
                 if(n=="advance"||n=="multiply"||n=="divide"){auto r=nonspace("arithmetic register");if(register_name(r)=="dimen"){
                     auto i=register_index(r);keyword("by");auto old=dimen(i);auto value=n=="advance"?scan_dimension():number();
                     try{if(n=="advance")put_dimen(i,texlayout::checked(old+value));else if(n=="divide"){if(!value)throw std::runtime_error("division by zero");put_dimen(i,old/value);}else{if(old&& (value>texlayout::max_dimen/std::abs(old)||value<-texlayout::max_dimen/std::abs(old)))throw std::overflow_error("TeX dimension overflow");put_dimen(i,old*value);}}catch(const std::exception&e){throw SourceError(t,e.what());}global_=false;continue;
                 }if(register_name(r)!="count")throw SourceError(r,"arithmetic only supports count and dimen");auto i=register_index(r);auto b=nonspace("arithmetic value");if(b.cat==Cat::letter&&b.text=="b"){auto y=need("by");if(y.cat!=Cat::letter||y.text!="y")throw SourceError(y.offset,"expected by");}else unread(b);auto value=number(),old=count(i),result=old;
                     if(n=="advance"){if((value>0&&old>std::numeric_limits<long long>::max()-value)||(value<0&&old<std::numeric_limits<long long>::min()-value))throw SourceError(t,"count overflow");result=old+value;}
                     else if(n=="multiply"){const auto lo=std::numeric_limits<long long>::min(),hi=std::numeric_limits<long long>::max();
                         if((old>0&&((value>0&&old>hi/value)||(value<0&&value<lo/old)))||(old<0&&((value>0&&old<lo/value)||(value<0&&old<hi/value))))throw SourceError(t,"count overflow");
                         result=old*value;}
                     else {if(value==0)throw SourceError(t,"division by zero");if(old==std::numeric_limits<long long>::min()&&value==-1)throw SourceError(t,"count overflow");result=old/value;}
                     put_count(i,result);global_=false;continue;}
                if(conditional_token(t,condition_depth))continue;
                 if(n=="begingroup"){scope_begin(t.offset,false);continue;}if(n=="endgroup"){if(frames_.size()<=frame_depth)throw SourceError(t,"unexpected endgroup");scope_end(t.offset,false);continue;}
                 if(n=="relax")continue;
                 if(n=="input" && input){if(captured_depth_)throw SourceError(t,"input inside captured box unsupported");try{open_input(input);}catch(const std::exception& e){throw SourceError(t,e.what());}continue;}
                 if(n=="endinput" && input){pos_=source_.size();continue;}
                 if(n=="dump" && dumping)break;
                 if(plain && (n=="bye"||n=="end"))break;
                 if(plain && (n=="nopagenumbers"))continue;
                 if(plain && n=="eject"){prepend({{Cat::control,"newpage",t.offset}});continue;}
                 if(n=="errmessage"){
                     std::string message;
                     for(const auto& token : argument()) message+=token.text;
                     throw SourceError(t,message);
                 }
                  if(n=="noexpand"||n=="string"||n=="expandafter"||n=="csname"||n=="the"||n=="numexpr"||n=="number"||n=="romannumeral"){prepend(one(t));continue;}
                if(std::holds_alternative<Primitive>(meaning_value)){t.cat=Cat::control;t.text=n;}
            }
        }
        if(global_)throw SourceError(t,"global prefix without assignment");
         if(t.cat==Cat::begin)scope_begin(t.offset,true);else if(t.cat==Cat::end){if(frames_.size()<=frame_depth)throw SourceError(t,"unexpected group end");scope_end(t.offset,true);}
        out.push_back(std::move(t));if(out.size()>limits_.output_tokens)throw SourceError(pos_,"output token limit");
    }
    if(global_||frames_.size()!=frame_depth||conditions_.size()!=condition_depth)throw SourceError(pos_,"unclosed group or conditional");
    return out;
}

void TokenMachine::dump(format_io::Writer& out) const {
    const auto& state = frames_.front();
    auto tokens = [&](const Tokens& list) {
        out.number(list.size());
        for (const auto& token : list) {
            out.number(static_cast<unsigned>(token.cat));
            out.text(token.text);
            out.number(token.frozen);
        }
    };
    out.number(state.meanings.size());
    for (const auto& [name, meaning] : state.meanings) {
        out.text(name);
        out.number(static_cast<unsigned>(meaning.index()));
        if(auto p=std::get_if<Primitive>(&meaning))out.text(p->name);
        else if(auto p=std::get_if<Token>(&meaning))tokens({*p});
        else if(auto r=std::get_if<Register>(&meaning)){out.number(static_cast<unsigned>(r->kind));out.number(r->index);}
        else if(auto macro=std::get_if<Macro>(&meaning)){
            out.number(macro->protect);
            tokens(macro->prefix);
            tokens(macro->replacement);
            out.number(macro->delimiters.size());
            for(const auto& delimiter:macro->delimiters)tokens(delimiter);
            out.number(bool(macro->optional_first));
            if(macro->optional_first)tokens(*macro->optional_first);
        }
    }
    out.number(state.cats.size());
    for (const auto& [character, cat] : state.cats) {
        out.text(character);
        out.number(static_cast<unsigned>(cat));
    }
    out.number(state.counts.size());
    for (const auto& [index, value] : state.counts) {
        out.number(index);
        out.integer(value);
    }
    out.number(state.dimens.size());for(const auto&[i,n]:state.dimens){out.number(i);out.integer(n);}
    out.number(state.skips.size());for(const auto&[i,g]:state.skips){out.number(i);out.integer(g.width);out.integer(g.stretch);out.integer(g.shrink);out.number(g.stretch_order);out.number(g.shrink_order);}
    out.number(state.boxes.size());for(const auto&[i,b]:state.boxes){out.number(i);tokens(b);}
    out.number(state.toks.size());for(const auto&[i,b]:state.toks){out.number(i);tokens(b);}
}

void TokenMachine::load(format_io::Reader& in) {
    Frame state;
    auto tokens = [&]() {
        Tokens result;
        for (auto count = in.number(limits_.output_tokens); count; --count) {
            const auto cat = static_cast<Cat>(in.number(static_cast<unsigned>(Cat::control)));
            auto text = in.text();
            validate_utf8(text);
            if (cat == Cat::invalid) format_io::invalid();
            result.push_back({cat, std::move(text), 0, bool(in.number(1))});
        }
        return result;
    };
    for (auto count = in.number(limits_.steps); count; --count) {
        auto name = in.text();
        validate_utf8(name);
        Meaning m;
        unsigned kind=in.version()>=3?in.number(in.version()>=4?4:3):2;
        if(kind==1){auto op=in.text();if(!native_primitive(op))format_io::invalid();m=Primitive{std::move(op)};}
        else if(kind==3){auto t=tokens();if(t.size()!=1||control(t.front()))format_io::invalid();m=std::move(t.front());}
        else if(kind==4){m=Register{static_cast<RegisterKind>(in.number(3)),in.number(65535)};}
        else if(kind==2){
            Macro macro;
            macro.protect=in.number(1);
            macro.prefix=tokens();macro.replacement=tokens();
            for(auto arity=in.number(9);arity;--arity)macro.delimiters.push_back(tokens());
            if(in.version()>=3&&in.number(1)){if(macro.delimiters.empty())format_io::invalid();macro.optional_first=tokens();}
            validate_replacement(macro.replacement,macro.delimiters.size());m=std::move(macro);
        }
        if(!state.meanings.emplace(std::move(name),std::move(m)).second)format_io::invalid();
    }
    for (auto count = in.number(limits_.steps); count; --count) {
        auto character = in.text();
        validate_utf8(character);
        if (character.empty() || !state.cats.emplace(std::move(character), static_cast<Cat>(in.number(15))).second)
            format_io::invalid();
    }
    for (auto count = in.number(65536); count; --count) {
        auto index = in.number(65535);
        if (!state.counts.emplace(index, in.integer()).second) format_io::invalid();
    }
    if(in.version()>=2){
        auto dim=[&]{auto n=in.integer();if(n < -texlayout::max_dimen||n > texlayout::max_dimen)format_io::invalid();return n;};
        for(auto count=in.number(65536);count;--count){auto i=in.number(65535);if(!state.dimens.emplace(i,dim()).second)format_io::invalid();}
        for(auto count=in.number(65536);count;--count){auto i=in.number(65535);texlayout::Glue g{dim(),dim(),dim(),in.number(3),in.number(3)};if(g.stretch<0||g.shrink<0||!state.skips.emplace(i,g).second)format_io::invalid();}
        for(auto count=in.number(65536);count;--count){auto i=in.number(65535);auto b=tokens();if(!b.empty()&&(b.size()<3||!control(b.front())||(b.front().text!="hbox"&&b.front().text!="vbox")||b[1].cat!=Cat::begin||b.back().cat!=Cat::end))format_io::invalid();if(!state.boxes.emplace(i,std::move(b)).second)format_io::invalid();}
    }
    if(in.version()>=3)for(auto n=in.number(65536);n;--n){auto i=in.number(65535);if(!state.toks.emplace(i,tokens()).second)format_io::invalid();}
    frames_.front() = std::move(state);
}
}
