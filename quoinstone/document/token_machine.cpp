#include "token_machine.hpp"
#include "format_io.hpp"
#include "utf8.hpp"
#include <algorithm>
#include <charconv>
#include <limits>
#include <set>
#include <utility>

namespace quoinstone::document {
namespace {
bool digit(const Token& t) { return t.text.size()==1 && t.text[0]>='0' && t.text[0]<='9' && (t.cat==Cat::other||t.cat==Cat::letter); }
bool control(const Token& t) { return t.cat==Cat::control || t.cat==Cat::active; }
bool digit_parameter(const Token& t) { return digit(t) && t.text!="0"; }
bool conditional(const Token& t) { return t.cat==Cat::control && (t.text=="iftrue"||t.text=="iffalse"||t.text=="ifdefined"||t.text=="ifnum"); }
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
    auto scalar=[&](size_t& p){size_t a=p; unsigned char c=source_[p++]; p+=c<128?0:c<224?1:c<240?2:3;return source_.substr(a,p-a);};
    while(pos_<source_.size()) {
        auto at=pos_; auto s=scalar(pos_); auto cat=category(s);tick(at);
        if(cat==Cat::ignored) continue;
        if(cat==Cat::invalid) throw SourceError(at,"invalid category-code character");
        if(cat==Cat::comment){ while(pos_<source_.size()&&source_[pos_]!='\n'&&source_[pos_]!='\r') ++pos_; if(pos_<source_.size()&&source_[pos_++]=='\r'&&pos_<source_.size()&&source_[pos_]=='\n')++pos_; line_empty_=true;space_pending_=false;continue; }
        if(cat==Cat::newline) {
            if(s=="\r"&&pos_<source_.size()&&source_[pos_]=='\n')++pos_;
            if(line_empty_) { if(space_pending_) {space_pending_=false;return Token{Cat::control,"par",at};} continue; }
            line_empty_=true;space_pending_=true;return Token{Cat::space," ",at};
        }
        if(cat==Cat::space){ if(line_empty_||space_pending_)continue;space_pending_=true;return Token{Cat::space," ",at}; }
        line_empty_=false;space_pending_=false;
        if(cat==Cat::escape) {
            if(pos_==source_.size())throw SourceError(at,"dangling escape");
            std::string name=scalar(pos_);
            if(category(name)==Cat::letter) {
                while(pos_<source_.size()){auto q=pos_;auto next=scalar(q);if(category(next)!=Cat::letter)break;name+=next;pos_=q;}
                // Control-word following horizontal spaces are ignored, as is one line ending.
                while(pos_<source_.size()&&(source_[pos_]==' '||source_[pos_]=='\t'))++pos_;
                if(pos_<source_.size()&&(source_[pos_]=='\n'||source_[pos_]=='\r')) {
                    if(source_[pos_++]=='\r'&&pos_<source_.size()&&source_[pos_]=='\n')++pos_;
                    line_empty_=true;space_pending_=true;
                }
            }
            return Token{Cat::control,std::move(name),at};
        }
        return Token{cat,std::move(s),at};
    }
        if (inputs_.empty()) return {};
        auto parent = std::move(inputs_.back());
        inputs_.pop_back();
        source_ = std::move(parent.source);
        input_file_ = std::move(parent.file);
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
const TokenMachine::Macro* TokenMachine::macro(const Token& t)const {if(!control(t))return nullptr;auto k=key(t);for(auto it=frames_.rbegin();it!=frames_.rend();++it){auto p=it->macros.find(k);if(p!=it->macros.end())return &p->second;}return nullptr;}
void TokenMachine::assign(const std::string& k,Macro m,bool global){if(global){for(auto&f:frames_)f.macros.erase(k);frames_.front().macros[k]=std::move(m);}else frames_.back().macros[k]=std::move(m);}
Tokens TokenMachine::group(Token begin){if(begin.cat!=Cat::begin)throw SourceError(begin.offset,"expected opening group");Tokens out;size_t d=1;while(d){auto t=need("group");if(t.cat==Cat::begin){if(++d>limits_.groups)throw SourceError(t.offset,"group limit");}if(t.cat==Cat::end&&!--d)break;out.push_back(std::move(t));if(out.size()>limits_.output_tokens)throw SourceError(begin.offset,"group token limit");}return out;}
Tokens TokenMachine::argument(){auto t=nonspace("argument");if(t.cat==Cat::begin)return group(std::move(t));if(t.cat==Cat::end)throw SourceError(t.offset,"unexpected group end");return {std::move(t)};}
Tokens TokenMachine::delimited(const Tokens& delim){
    if(delim.empty())return argument();
    Tokens out;size_t depth=0;
    while(true){auto t=need("delimited argument");out.push_back(t);
        if(t.cat==Cat::begin)++depth;
        else if(t.cat==Cat::end){if(!depth)throw SourceError(t.offset,"unexpected group end in argument");--depth;}
        if(!depth&&out.size()>=delim.size()&&std::equal(delim.rbegin(),delim.rend(),out.rbegin())){out.resize(out.size()-delim.size());return out;}
        if(out.size()>limits_.output_tokens)throw SourceError(t.offset,"argument limit");
    }
}
Tokens TokenMachine::replacement(const Token& call,Macro m){
    for(auto& expected:m.prefix)if(!(need("macro prefix")==expected))throw SourceError(call.offset,"macro prefix mismatch: "+call.text);
    std::vector<Tokens> args;for(auto& d:m.delimiters)args.push_back(delimited(d));
    Tokens out;
    for(size_t i=0;i<m.replacement.size();++i){auto t=m.replacement[i];if(t.cat==Cat::parameter){if(++i==m.replacement.size())throw SourceError(call.offset,"dangling parameter");auto p=m.replacement[i];if(p.cat==Cat::parameter)out.push_back(p);else if(digit_parameter(p)&&size_t(p.text[0]-'1')<args.size()){auto& a=args[p.text[0]-'1'];if(a.size()>limits_.output_tokens-out.size())throw SourceError(call.offset,"macro replacement limit");out.insert(out.end(),a.begin(),a.end());}else throw SourceError(call.offset,"bad parameter");}else out.push_back(std::move(t));if(out.size()>limits_.output_tokens)throw SourceError(call.offset,"macro replacement limit");}
    return out;
}
bool TokenMachine::is_control(const Token&t,std::string_view name)const{return t.cat==Cat::control&&t.text==name;}
Tokens TokenMachine::one(Token t,bool eager,size_t depth){
    if(depth>=limits_.groups)throw SourceError(t.offset,"expansion nesting limit");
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
            if(out.size()>limits_.output_tokens)throw SourceError(t.offset,"string token limit");
        }
        return out;
    }
    if(is_control(t,"expandafter")){auto first=need("expandafter first");auto second=need("expandafter second");auto r=one(second,eager,depth+1);r.insert(r.begin(),first);return r;}
    if(is_control(t,"csname")){std::string name;while(true){auto n=need("csname");if(is_control(n,"endcsname"))break;if(macro(n)){prepend(one(n,eager,depth+1));continue;}if(control(n)||n.cat==Cat::begin||n.cat==Cat::end)throw SourceError(n.offset,"invalid csname");if(n.cat!=Cat::space)name+=n.text; if(name.size()>4096)throw SourceError(n.offset,"csname limit");}return {{Cat::control,name,t.offset}};}
    if(is_control(t,"the")){
        auto reg=nonspace("the register");
        if (is_control(reg,"numexpr")) return one(std::move(reg),eager,depth+1);
        if(!is_control(reg,"count"))throw SourceError(reg.offset,"the expects a count register or numexpr");
        auto v=std::to_string(count(register_index()));Tokens out;for(char c:v)out.push_back({Cat::other,std::string(1,c),t.offset});return out;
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
    Token stop{Cat::invalid,"@edef",pos_}; pending_.push_front(stop);prepend(body);Tokens out;
    while(true){auto next=raw();if(!next)throw SourceError(pos_,"unterminated expanded definition");auto t=std::move(*next);if(t.cat==Cat::invalid&&t.text=="@edef")break;
        if(t.frozen){t.frozen=false;out.push_back(t);continue;}
        bool expandable=(macro(t)&&!macro(t)->protect)||is_control(t,"noexpand")||is_control(t,"string")||is_control(t,"expandafter")||is_control(t,"csname")||is_control(t,"the")||is_control(t,"numexpr");
        auto r=one(t,true);
        if(!expandable&&r.size()==1&&r.front()==t&&!r.front().frozen)out.push_back(t);
        else prepend(r);
        if(out.size()>limits_.output_tokens)throw SourceError(t.offset,"expanded definition limit");
    }return out;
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
    Macro m;m.delimiters.resize(n);m.replacement=group(t);validate_replacement(m.replacement,n);
    bool exists=macro(name.front());if(provide&&exists)return;if((renew&&!exists)||(!renew&&!provide&&exists))throw SourceError(command.offset,"newcommand/renewcommand definition conflict");
    assign(key(name.front()),std::move(m),global_);
}
long long TokenMachine::number(std::size_t depth){
    if(depth>=limits_.groups)throw SourceError(pos_,"numeric nesting limit");
    auto expand = [&](Token token) {
        while (!token.frozen && macro(token)) {
            prepend(replacement(token, *macro(token)));
            token = need("integer");
        }
        return token;
    };
    auto first = [&]() {
        auto token = expand(nonspace("integer"));
        while (token.cat == Cat::space) token = expand(nonspace("integer"));
        return token;
    };
    auto t=first();std::string s;if(t.text=="-"||t.text=="+"){if(t.text=="-")s="-";t=first();}
    if(is_control(t,"count") || is_control(t,"numexpr")){
        long long value;
        if (is_control(t,"count")) {
            const auto index = number(depth + 1);
            if (index < 0 || index > 65535) throw SourceError(t.offset,"count index out of range");
            value = count(static_cast<unsigned>(index));
        } else value = scan_numexpr(depth + 1);
        if(s.empty())return value;
        if(value==std::numeric_limits<long long>::min())throw SourceError(t.offset,"count overflow");
        return -value;
    }
    while(digit(t)){s+=t.text;auto next=raw();if(!next){t={Cat::invalid,"",pos_};break;}t=expand(std::move(*next));}
    if(t.cat!=Cat::space&&(t.cat!=Cat::invalid||t.text=="@edef"))unread(t);
    long long v=0;auto r=std::from_chars(s.data(),s.data()+s.size(),v);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())throw SourceError(t.offset,"invalid integer");return v;}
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
void TokenMachine::scope_begin(size_t at,bool brace){if(frames_.size()>=limits_.groups)throw SourceError(at,"scope depth limit");frames_.emplace_back();brace_groups_.push_back(brace);}
void TokenMachine::scope_end(size_t at,bool brace){if(frames_.size()==1)throw SourceError(at,"unmatched group end");if(brace_groups_.back()!=brace)throw SourceError(at,"mismatched group end");frames_.pop_back();brace_groups_.pop_back();}
void TokenMachine::skip_branch(bool until_else){size_t depth=0;while(true){auto t=need("conditional");if(conditional(t))++depth;else if(is_control(t,"fi")){if(!depth){conditions_.pop_back();return;}--depth;}else if(!depth&&until_else&&is_control(t,"else"))return;}}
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
    if (inputs_.size() == limits_.groups) throw SourceError(pos_, "input nesting limit");
    auto [text, path] = input(filename, input_file_);
    if (text.size() > limits_.source_bytes - input_bytes_) throw SourceError(pos_, "input size limit exceeded");
    input_bytes_ += text.size();
    validate_utf8(text);
    inputs_.push_back({std::move(source_), std::move(input_file_), pos_, line_empty_, space_pending_, std::move(pending_)});
    pending_.clear();
    source_ = std::move(text);
    input_file_ = std::move(path);
    pos_ = 0;
    line_empty_ = true;
    space_pending_ = false;
}

Tokens TokenMachine::run(const Script& script, const Input& input, bool plain, bool dumping){
    Tokens out;
    while(auto tok=raw()){auto t=std::move(*tok);bool frozen=t.frozen;t.frozen=false;
        if(!frozen&&control(t)){
            if(macro(t)){prepend(replacement(t,*macro(t)));continue;}
            if(t.cat==Cat::control){
                  auto n=t.text;
                  if (script && n=="quoinrunscript" && !global_) {
                      const auto open=nonspace("script index");
                      if (open.cat!=Cat::begin) throw SourceError(t.offset,"expected a script index group");
                      const auto index=number();
                      if (index<0 || need("script index").cat!=Cat::end)
                          throw SourceError(t.offset,"invalid script index");
                       const auto emitted = script(static_cast<std::size_t>(index),*this);
                       prepend(emitted.literal ? literal_tokens(emitted.text) : lex_script_tokens(emitted.text));
                      continue;
                  }
                 if(n=="global"){global_=true;continue;}
                 if(global_&&n!="protected"&&n!="def"&&n!="gdef"&&n!="edef"&&n!="xdef"&&n!="newcommand"&&n!="renewcommand"&&n!="providecommand"&&n!="let"&&n!="catcode"&&n!="count"&&n!="advance"&&n!="multiply"&&n!="divide")
                     throw SourceError(t.offset,"global prefix without assignment");
                bool protect=false;if(n=="protected"){protect=true;t=nonspace("protected definition");n=t.text;}
                if(n=="def"||n=="gdef"||n=="edef"||n=="xdef"){define(t,global_||n=="gdef"||n=="xdef",n=="edef"||n=="xdef",protect);global_=false;continue;}
                if(protect)throw SourceError(t.offset,"protected must precede a definition");
                if(n=="newcommand"||n=="renewcommand"||n=="providecommand"){newcommand(t,n=="renewcommand",n=="providecommand");global_=false;continue;}
                if(n=="let"){auto a=nonspace("let name");auto b=nonspace("let value");if(b.text=="=")b=nonspace("let value");if(!control(a))throw SourceError(a.offset,"let needs control sequence");Macro m;if(auto p=macro(b))m=*p;else{b.frozen=true;m.replacement={b};}assign(key(a),std::move(m),global_);global_=false;continue;}
                if(n=="catcode"){auto ch=nonspace("catcode character");if(ch.text=="`")ch=need("catcode character");auto eq=nonspace("catcode assignment");if(eq.text!="=")unread(eq);auto value=number();if(value<0||value>15||ch.text.empty())throw SourceError(ch.offset,"invalid catcode");if(global_){for(auto&f:frames_)f.cats.erase(ch.text);frames_.front().cats[ch.text]=Cat(value);}else frames_.back().cats[ch.text]=Cat(value);global_=false;continue;}
                if(n=="count"){auto i=register_index();auto eq=nonspace("count assignment");if(eq.text!="=")unread(eq);put_count(i,number());global_=false;continue;}
                 if(n=="advance"||n=="multiply"||n=="divide"){auto r=nonspace("arithmetic register");if(!is_control(r,"count"))throw SourceError(r.offset,"arithmetic only supports count");auto i=register_index();auto b=nonspace("arithmetic value");if(b.cat==Cat::letter&&b.text=="b"){auto y=need("by");if(y.cat!=Cat::letter||y.text!="y")throw SourceError(y.offset,"expected by");}else unread(b);auto value=number(),old=count(i),result=old;
                     if(n=="advance"){if((value>0&&old>std::numeric_limits<long long>::max()-value)||(value<0&&old<std::numeric_limits<long long>::min()-value))throw SourceError(t.offset,"count overflow");result=old+value;}
                     else if(n=="multiply"){const auto lo=std::numeric_limits<long long>::min(),hi=std::numeric_limits<long long>::max();
                         if((old>0&&((value>0&&old>hi/value)||(value<0&&value<lo/old)))||(old<0&&((value>0&&old<lo/value)||(value<0&&old<hi/value))))throw SourceError(t.offset,"count overflow");
                         result=old*value;}
                     else {if(value==0)throw SourceError(t.offset,"division by zero");if(old==std::numeric_limits<long long>::min()&&value==-1)throw SourceError(t.offset,"count overflow");result=old/value;}
                     put_count(i,result);global_=false;continue;}
                if(conditional(t)){bool yes=n=="iftrue";if(n=="ifdefined")yes=macro(nonspace("ifdefined"))!=nullptr; if(n=="ifnum"){auto a=number();auto cmp=nonspace("comparison");auto b=number();if(cmp.text=="=")yes=a==b;else if(cmp.text=="<")yes=a<b;else if(cmp.text==">")yes=a>b;else throw SourceError(cmp.offset,"invalid numeric comparison");}conditions_.push_back(yes);if(!yes)skip_branch(true);continue;}
                if(n=="else"){if(conditions_.empty()||!conditions_.back())throw SourceError(t.offset,"unexpected else");skip_branch(false);continue;}
                if(n=="fi"){if(conditions_.empty())throw SourceError(t.offset,"unexpected fi");conditions_.pop_back();continue;}
                 if(n=="begingroup"){scope_begin(t.offset,false);continue;}if(n=="endgroup"){scope_end(t.offset,false);continue;}
                 if(n=="relax")continue;
                 if(n=="input" && input){open_input(input);continue;}
                 if(n=="endinput" && input){pos_=source_.size();continue;}
                 if(n=="dump" && dumping)break;
                 if(plain && (n=="bye"||n=="end"))break;
                 if(plain && (n=="nopagenumbers"||n=="vfill"))continue;
                 if(plain && n=="eject"){prepend({{Cat::control,"newpage",t.offset}});continue;}
                 if(n=="errmessage"){
                     std::string message;
                     for(const auto& token : argument()) message+=token.text;
                     throw SourceError(t.offset,message);
                 }
                  if(n=="noexpand"||n=="string"||n=="expandafter"||n=="csname"||n=="the"||n=="numexpr"){prepend(one(t));continue;}
            }
        }
        if(global_)throw SourceError(t.offset,"global prefix without assignment");
         if(t.cat==Cat::begin)scope_begin(t.offset,true);else if(t.cat==Cat::end)scope_end(t.offset,true);
        out.push_back(std::move(t));if(out.size()>limits_.output_tokens)throw SourceError(pos_,"output token limit");
    }
    if(global_||frames_.size()!=1||!conditions_.empty())throw SourceError(pos_,"unclosed group or conditional");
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
    out.number(state.macros.size());
    for (const auto& [name, macro] : state.macros) {
        out.text(name);
        out.number(macro.protect);
        tokens(macro.prefix);
        tokens(macro.replacement);
        out.number(macro.delimiters.size());
        for (const auto& delimiter : macro.delimiters) tokens(delimiter);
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
        Macro macro;
        macro.protect = in.number(1);
        macro.prefix = tokens();
        macro.replacement = tokens();
        for (auto arity = in.number(9); arity; --arity) macro.delimiters.push_back(tokens());
        validate_replacement(macro.replacement, macro.delimiters.size());
        if (!state.macros.emplace(std::move(name), std::move(macro)).second) format_io::invalid();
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
    frames_.front() = std::move(state);
}
}
