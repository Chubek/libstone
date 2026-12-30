#pragma once
#include "ast.hpp"
#include "generated.hpp"
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lazuli {
enum class TokenKind {
    End, Newline, Identifier, Constant, Ivar, Cvar, Gvar, Integer, Float,
    String, Interpolated, Symbol, Regex, Keyword, Operator, Punctuation, Comment,
    Words, Symbols
};
struct Token {
    TokenKind kind{};
    Span span{};
    std::string text;
    // Regex option letters; for word literals, a marker indicating interpolation.
    std::string flags;
};
namespace frontend_detail {
[[noreturn]] inline void error(Span span, bool incomplete, std::string message) {
    throw ParseError(span, std::move(message), incomplete);
}
inline bool ascii_alpha(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 128;
}
inline bool ascii_digit(unsigned char c) { return c >= '0' && c <= '9'; }
inline bool ident_continue(unsigned char c) { return ascii_alpha(c) || ascii_digit(c); }
inline bool horiz(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f'; }
inline bool space(char c) { return horiz(c) || c == '\n'; }
inline int digit_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
inline std::string decimal_digits(std::string_view digits, unsigned radix) {
    // Decimal input is retained exactly (without separators), even before
    // integer-size policy is applied by the runtime. Convert other bases.
    std::string result;
    if (radix == 10) {
        for (char c : digits) if (c != '_') result += c;
        auto at = result.find_first_not_of('0');
        return at == std::string::npos ? "0" : result.substr(at);
    }
    result = "0";
    // Refuse pathologically large nondecimal conversions, which are quadratic.
    if (digits.size() > 16384) throw std::length_error("nondecimal literal exceeds conversion limit");
    for (char c : digits) {
        if (c == '_') continue;
        unsigned carry = static_cast<unsigned>(digit_value(c));
        for (std::size_t i = result.size(); i-- > 0;) {
            unsigned n = unsigned(result[i] - '0') * radix + carry;
            result[i] = char('0' + n % 10);
            carry = n / 10;
        }
        while (carry) {
            result.insert(result.begin(), char('0' + carry % 10));
            carry /= 10;
        }
    }
    return result;
}
inline bool keyword(std::string_view s) { return generated::is_keyword(s); }
inline char closing(char c) {
    switch(c) { case '(':return ')'; case '[':return ']'; case '{':return '}'; case '<':return '>'; default:return c; }
}
inline void utf8(std::string& out, unsigned long cp, Span where) {
    if (cp > 0x10ffffUL || (cp >= 0xd800UL && cp <= 0xdfffUL))
        error(where,false,"invalid Unicode scalar in string literal");
    if (cp < 0x80) out += char(cp);
    else if (cp < 0x800) {
        out += char(0xc0 | (cp >> 6)); out += char(0x80 | (cp & 63));
    } else if (cp < 0x10000) {
        out += char(0xe0 | (cp >> 12)); out += char(0x80 | ((cp >> 6)&63)); out += char(0x80 | (cp&63));
    } else {
        out += char(0xf0 | (cp >> 18)); out += char(0x80 | ((cp >> 12)&63));
        out += char(0x80 | ((cp >> 6)&63)); out += char(0x80 | (cp&63));
    }
}
// Decode literal source. In single quotes only apostrophes/backslashes (and
// a percent literal's delimiter) are special. Double quote escapes include
// Ruby byte/octal/Unicode escape forms; unsupported control/meta combinations
// are rejected instead of silently translated.
inline std::string decode_string(std::string_view s, bool single, Span where, char delimiter='\0',char opening='\0') {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c != '\\') { out += c; continue; }
        if (++i == s.size()) error(where,false,"dangling string escape");
        char k = s[i];
        if (single) {
            if (k != '\\' && k != '\'' && k != delimiter && k != opening) out += '\\';
            out += k;
            continue;
        }
        switch (k) {
        case '\n': break;
        case 'n': out += '\n'; break; case 't': out += '\t'; break;
        case 'r': out += '\r'; break; case 'f': out += '\f'; break;
        case 'v': out += '\v'; break; case 'b': out += '\b'; break;
        case 'a': out += '\a'; break; case 'e': out += '\x1b'; break;
        case 's': out += ' '; break;
        case 'x': {
            unsigned cp=0, n=0;
            while (n<2 && i+1<s.size() && digit_value(s[i+1])>=0) {
                cp = cp*16+unsigned(digit_value(s[++i])); ++n;
            }
            if (!n) error(where,false,"invalid hexadecimal escape");
            out += char(cp); break;
        }
        case 'u': {
            if (i+1<s.size() && s[i+1]=='{') {
                ++i;
                bool any=false;
                while (i+1<s.size() && s[i+1]!='}') {
                    if (space(s[i+1])) { ++i; continue; }
                    unsigned long cp=0; unsigned n=0;
                    while (i+1<s.size() && digit_value(s[i+1])>=0) {
                        if (n++ == 6) error(where,false,"Unicode escape is too long");
                        cp=cp*16+unsigned(digit_value(s[++i]));
                    }
                    if (!n) error(where,false,"invalid Unicode escape");
                    utf8(out,cp,where); any=true;
                    if (i+1<s.size() && s[i+1]!='}' && !space(s[i+1]))
                        error(where,false,"invalid Unicode escape separator");
                }
                if (!any || i+1>=s.size() || s[++i]!='}') error(where,false,"invalid Unicode escape");
            } else {
                unsigned long cp=0;
                for (unsigned j=0;j<4;++j) {
                    if (i+1>=s.size() || digit_value(s[i+1])<0)
                        error(where,false,"invalid Unicode escape");
                    cp=cp*16+unsigned(digit_value(s[++i]));
                }
                utf8(out,cp,where);
            }
            break;
        }
        case 'c': case 'C': case 'M': error(where,false,"control/meta string escape is not supported");
        default:
            if (k >= '0' && k <= '7') {
                unsigned cp=unsigned(k-'0');
                for (unsigned j=1;j<3 && i+1<s.size() && s[i+1]>='0' && s[i+1]<='7';++j)
                    cp=cp*8+unsigned(s[++i]-'0');
                out += char(cp & 255U);
            } else out += k;
        }
    }
    return out;
}
inline bool interpolated(std::string_view raw) {
    for (std::size_t i=0;i<raw.size();++i) {
        if(raw[i]=='\\') { if(i+1<raw.size()) ++i; continue; }
        if(raw[i]=='#' && i+1<raw.size() && (raw[i+1]=='{' || raw[i+1]=='@' || raw[i+1]=='$'))return true;
    }
    return false;
}
// Balance an interpolation's braces while respecting nested strings and
// comments. The parser later parses the extracted Ruby source normally.
inline std::size_t interpolation_close(std::string_view source, std::size_t p, std::size_t base=0) {
    unsigned depth=1;
    while(p<source.size()) {
        char c=source[p++];
        if(c=='\\') { if(p<source.size()) ++p; }
        else if(c=='\'' || c=='"' || c=='`') {
            bool closed=false;
            while(p<source.size()) {
                char q=source[p++];
                if(q=='\\') { if(p<source.size()) ++p; }
                else if(q==c) { closed=true;break; }
            }
            if(!closed) break;
        } else if(c=='#') {
            while(p<source.size() && source[p]!='\n')++p;
        } else if(c=='{') {
            if(++depth>256)error({base+p-1,base+p},false,"interpolation nesting limit exceeded");
        } else if(c=='}' && --depth==0) return p-1;
    }
    error({base+(p? p-1:0),base+p},true,"unterminated string interpolation");
}
class Lexer {
    std::string_view source_;
    std::size_t pos_=0;
    bool expression_begin_=true;
    bool had_space_=false;
    bool after_receiver_operator_=false;
    bool receiver_name_=false;
    std::vector<Token> tokens_;
    // Ruby decides slash/argument ambiguity with a local-variable table.
    // The parser owns exact lexical scopes; this lexer retains names
    // introduced by assignments and block/method parameter lists for
    // ambiguous lexical contexts, never treating a known local as a command.
    std::set<std::string,std::less<>> local_names_;
    bool method_header_=false, method_name_seen_=false, block_parameters_=false;
    char peek(std::size_t n=0) const {
        return n<source_.size()-pos_ ? source_[pos_+n] : '\0';
    }
    bool starts(std::string_view s) const { return source_.substr(pos_,s.size())==s; }
    bool eof() const { return pos_==source_.size(); }
    Span span(std::size_t begin) const { return {begin,pos_}; }
    char get() { if(eof())return '\0'; return source_[pos_++]; }
    void token(TokenKind kind,std::size_t begin,std::string text={},std::string flags={}) {
        if (tokens_.size() >= 262144) error({begin,pos_},false,"token limit exceeded");
        if(kind==TokenKind::Operator) {
            auto op=generated::find_operator(text);
            if(op&&op->precedence==3&&!receiver_name_&&!tokens_.empty()&&tokens_.back().kind==TokenKind::Identifier)
                local_names_.insert(tokens_.back().text);
            if(text=="|"&&!tokens_.empty()){
                const auto& prev=tokens_.back();
                if(block_parameters_)block_parameters_=false;
                else if(prev.text=="do"||prev.text=="{")block_parameters_=true;
            }
        }
        if(kind==TokenKind::Keyword&&text=="def"){method_header_=true;method_name_seen_=false;}
        if(kind==TokenKind::Identifier&&method_header_){
            if(method_name_seen_)local_names_.insert(text);
            method_name_seen_=true;
        }
        if(kind==TokenKind::Identifier&&block_parameters_)local_names_.insert(text);
        if(kind==TokenKind::Newline||(kind==TokenKind::Punctuation&&text==";"))method_header_=false;
        tokens_.push_back({kind,span(begin),std::move(text),std::move(flags)});
        const auto& t=tokens_.back();
        if(kind!=TokenKind::Comment&&kind!=TokenKind::Newline){
            receiver_name_=after_receiver_operator_&&kind==TokenKind::Identifier;
            after_receiver_operator_=(kind==TokenKind::Punctuation&&t.text==".")||
                (kind==TokenKind::Operator&&t.text=="&.");
        }
        switch(kind) {
        case TokenKind::Comment: return;
        case TokenKind::Identifier:case TokenKind::Constant:case TokenKind::Ivar:
        case TokenKind::Cvar:case TokenKind::Gvar:case TokenKind::Integer:
        case TokenKind::Float:case TokenKind::String:case TokenKind::Interpolated:
        case TokenKind::Symbol:case TokenKind::Regex:case TokenKind::Words:case TokenKind::Symbols:
            expression_begin_=false;break;
        case TokenKind::Keyword:
            expression_begin_=t.text!="nil"&&t.text!="true"&&t.text!="false"&&t.text!="self"
                &&t.text!="end"&&t.text!="__LINE__"&&t.text!="__FILE__"&&t.text!="__ENCODING__";
            break;
        case TokenKind::Punctuation:
            expression_begin_=t.text!=")" && t.text!="]" && t.text!="}";
            break;
        default:expression_begin_=true;
        }
        had_space_=false;
    }
    // Return unescaped source text; preserve nested percent delimiters.
    std::string quoted(char open, char close, bool interpolate, std::size_t begin) {
        unsigned depth=1;
        std::string raw;
        while(!eof()) {
            char c=get();
            if(c=='\\') {
                raw+=c;
                if(eof())error({begin,pos_},true,"unterminated literal");
                raw+=get();
            } else if(interpolate && c=='#' && peek()=='{') {
                raw+="#{"; ++pos_;
                auto end=interpolation_close(source_,pos_);
                raw+=source_.substr(pos_,end+1-pos_);
                pos_=end+1;
            } else if(open!=close && c==open) {
                if(++depth>256)error(span(begin),false,"literal nesting limit exceeded");
                raw+=c;
            } else if(c==close) {
                if(--depth==0)return raw;
                raw+=c;
            } else raw+=c;
        }
        error({begin,pos_},true,"unterminated literal");
    }
    void string_literal(std::size_t begin,char quote) {
        auto raw=quoted(quote,quote,quote=='"',begin);
        if(quote=='"' && interpolated(raw))token(TokenKind::Interpolated,begin,std::move(raw));
        else token(TokenKind::String,begin,decode_string(raw,quote=='\'',span(begin),quote));
    }
    void regex_literal(std::size_t begin,char open,char close) {
        auto raw=quoted(open,close,true,begin);
        if(interpolated(raw))error(span(begin),false,"interpolated regex is not supported");
        std::string flags;
        while(peek() && ascii_alpha(static_cast<unsigned char>(peek()))) {
            char c=get();
            if(std::string_view("imxounes").find(c)==std::string_view::npos)
                error(span(begin),false,"unknown regexp option");
            if(flags.find(c)==std::string::npos)flags+=c;
        }
        token(TokenKind::Regex,begin,std::move(raw),std::move(flags));
    }
    bool command_identifier() const {
        return !tokens_.empty()&&tokens_.back().kind==TokenKind::Identifier&&
            (receiver_name_||!local_names_.contains(tokens_.back().text));
    }
    bool possible_regex() const {
        if(expression_begin_)return true;
        // Ruby's command argument form permits a slash literal without
        // parentheses. A whitespace-delimited slash remains division.
        return had_space_&&command_identifier()&&peek(1)!='\0'&&!space(peek(1))&&peek(1)!='=';
    }
    bool percent(std::size_t begin) {
        if(!expression_begin_ && (!had_space_ || (!tokens_.empty() &&
            tokens_.back().kind==TokenKind::Identifier && !command_identifier())))return false;
        char form='Q';
        std::size_t intro=1;
        if(std::string_view("qQwWiIrsx").find(peek(1))!=std::string_view::npos && peek(1)!='\0') {
            form=peek(1); intro=2;
        }
        char open=peek(intro);
        if(!open || ident_continue(static_cast<unsigned char>(open)) || space(open) || open=='=')return false;
        // With no explicit type, whitespace around '%' commonly indicates
        // modulo; only use the shorthand at an expression boundary.
        if(intro==1 && !expression_begin_)return false;
        if(form=='x')error({begin,begin+intro+1},false,"command execution literal is not supported");
        pos_+=intro+1;
        const char close=closing(open);
        if(form=='r') {regex_literal(begin,open,close);return true;}
        bool interp=form=='Q'||form=='W'||form=='I';
        auto raw=quoted(open,close,interp,begin);
        if(form=='w'||form=='W'||form=='i'||form=='I') {
            if(interp&&interpolated(raw))error(span(begin),false,"interpolated word arrays are not supported");
            token(form=='w'||form=='W'?TokenKind::Words:TokenKind::Symbols,begin,
                std::move(raw),std::string{form,open,close});return true;
        }
        if(form=='s')token(TokenKind::Symbol,begin,decode_string(raw,true,span(begin),close,open));
        else if(interp && interpolated(raw))token(TokenKind::Interpolated,begin,std::move(raw));
        else token(TokenKind::String,begin,decode_string(raw,!interp,span(begin),close,open));
        return true;
    }
    bool heredoc(std::size_t begin) {
        if(!starts("<<") || (!expression_begin_ && !had_space_))return false;
        std::size_t p=pos_+2;
        char modifier='\0';
        if(p<source_.size() && (source_[p]=='-'||source_[p]=='~'))modifier=source_[p++];
        char quote='\0';
        if(p<source_.size() && (source_[p]=='\'' || source_[p]=='"'))quote=source_[p++];
        if(p==source_.size() || !ascii_alpha(static_cast<unsigned char>(source_[p])))return false;
        if(!expression_begin_&&!modifier&&!quote&&!command_identifier())return false;
        std::size_t start=p;
        while(p<source_.size() && ident_continue(static_cast<unsigned char>(source_[p])))++p;
        const auto marker=source_.substr(start,p-start);
        if(quote) {
            if(p==source_.size()||source_[p]!=quote)return false;
            ++p;
        }
        // Support a standalone heredoc as the last expression on the physical
        // line: deferred multiple heredocs and trailing delimiters are
        // explicitly rejected rather than corrupting token order.
        while(p<source_.size() && horiz(source_[p]))++p;
        auto comment_begin=std::string_view::npos;
        auto comment_end=p;
        if(p<source_.size() && source_[p]=='#'){
            comment_begin=p;
            while(p<source_.size()&&source_[p]!='\n')++p;
            comment_end=p;
        }
        if(p==source_.size())error({begin,p},true,"heredoc needs a body");
        if(source_[p]!='\n')error({begin,p},false,"heredoc with trailing syntax is not supported");
        std::size_t body=++p, finish=p, terminator=p;
        bool found=false;
        while(p<=source_.size()) {
            auto end=source_.find('\n',p);
            if(end==std::string_view::npos)end=source_.size();
            auto line=source_.substr(p,end-p);
            if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
            if(modifier)while(!line.empty()&&horiz(line.front()))line.remove_prefix(1);
            if(line==marker){finish=p;terminator=end;found=true;break;}
            if(end==source_.size())break;
            p=end+1;
        }
        if(!found)error({begin,source_.size()},true,"unterminated heredoc");
        std::string raw(source_.substr(body,finish-body));
        if(modifier=='~') {
            std::size_t indent=std::numeric_limits<std::size_t>::max();
            auto next_column=[](std::size_t col,char c){return c=='\t'?(col/8+1)*8:col+1;};
            for(std::size_t b=0;b<raw.size();) {
                auto e=raw.find('\n',b);if(e==std::string::npos)e=raw.size();
                std::size_t k=b,col=0;
                while(k<e&&(raw[k]==' '||raw[k]=='\t')){col=next_column(col,raw[k]);++k;}
                if(k<e)indent=std::min(indent,col);
                b=e+1;
            }
            if(indent!=std::numeric_limits<std::size_t>::max()){
                std::string dedented;
                for(std::size_t b=0;b<raw.size();) {
                    auto e=raw.find('\n',b);if(e==std::string::npos)e=raw.size();
                    std::size_t k=b,col=0;
                    while(k<e && (raw[k]==' '||raw[k]=='\t') && next_column(col,raw[k])<=indent){
                        col=next_column(col,raw[k]);++k;
                    }
                    dedented+=raw.substr(k,e-k+(e<raw.size()?1:0));b=e+1;
                }
                raw=std::move(dedented);
            }
        }
        pos_=terminator;
        if(quote!='\''&&interpolated(raw))token(TokenKind::Interpolated,begin,std::move(raw));
        else if(quote=='\'')token(TokenKind::String,begin,std::move(raw));
        else token(TokenKind::String,begin,decode_string(raw,false,span(begin)));
        if(comment_begin!=std::string_view::npos){
            // The opening-line comment is Ruby source, unlike the heredoc body.
            pos_=comment_end;
            token(TokenKind::Comment,comment_begin,std::string(source_.substr(comment_begin,comment_end-comment_begin)));
            pos_=terminator;
        }
        return true;
    }
    void number(std::size_t begin) {
        unsigned radix=10;
        std::size_t digits=begin;
        if(peek()=='0') {
            char x=peek(1);
            if(x=='x'||x=='X')radix=16;
            else if(x=='b'||x=='B')radix=2;
            else if(x=='o'||x=='O')radix=8;
            else if(x=='d'||x=='D')radix=10;
            else if(ascii_digit(static_cast<unsigned char>(x)) || x=='_')radix=8;
            if(x=='x'||x=='X'||x=='b'||x=='B'||x=='o'||x=='O'||x=='d'||x=='D'){pos_+=2;digits=pos_;}
        }
        auto consume_digits=[&](unsigned base){
            bool any=false, underscore=false;
            while(!eof()){
                char c=peek();int d=digit_value(c);
                if(c=='_'){
                    if(!any||underscore)error({begin,pos_+1},false,"invalid numeric separator");
                    underscore=true;++pos_;
                }else if(d>=0&&unsigned(d)<base){any=true;underscore=false;++pos_;}
                else break;
            }
            if(!any||underscore)error(span(begin),eof()&&!any,"invalid numeric literal");
        };
        consume_digits(radix);
        bool floating=false;
        if(radix==10 && digits==begin) {
            if(peek()=='.'&&ascii_digit(static_cast<unsigned char>(peek(1)))) {
                ++pos_;consume_digits(10);floating=true;
            }
            if(peek()=='e'||peek()=='E') {
                ++pos_;if(peek()=='+'||peek()=='-')++pos_;
                consume_digits(10);floating=true;
            }
        }
        if(peek() && ident_continue(static_cast<unsigned char>(peek())))
            error({begin,pos_+1},false,"invalid numeric suffix or digit");
        auto raw=source_.substr(digits,pos_-digits);
        if(floating){
            std::string s;for(char c:raw)if(c!='_')s+=c;
            token(TokenKind::Float,begin,std::move(s));
        }else {
            try {token(TokenKind::Integer,begin,decimal_digits(raw,radix));}
            catch(const std::length_error& e){error(span(begin),false,e.what());}
        }
    }
    bool line_start() const {return pos_==0||source_[pos_-1]=='\n';}
    void comment(std::size_t begin) {
        while(!eof()&&peek()!='\n')++pos_;
        token(TokenKind::Comment,begin,std::string(source_.substr(begin,pos_-begin)));
    }
public:
    explicit Lexer(std::string_view source,const std::vector<std::string>& initial={}):source_(source) {
        local_names_.insert(initial.begin(),initial.end());
    }
    std::vector<Token> run() {
        if(source_.size()>1024*1024)error({0,source_.size()},false,"Ruby source exceeds 1 MiB frontend limit");
        if(source_.substr(0,3)=="\xef\xbb\xbf")pos_=3;
        while(!eof()) {
            std::size_t begin=pos_;char c=peek();
            if(c=='\0')error({begin,begin+1},false,"NUL byte in Ruby source");
            if(horiz(c)){++pos_;had_space_=true;continue;}
            if(c=='\\'&&peek(1)=='\n'){pos_+=2;had_space_=true;continue;}
            if(c=='#'){comment(begin);continue;}
            if(line_start()&&starts("=begin")&&(pos_+6==source_.size()||space(peek(6)))){
                ++pos_;bool found=false;
                while(!eof()){
                    if(line_start()&&starts("=end")&&(pos_+4==source_.size()||space(peek(4)))){
                        while(!eof()&&peek()!='\n')++pos_;
                        found=true;break;
                    }
                    ++pos_;
                }
                if(!found)error({begin,pos_},true,"unterminated embedded comment");
                token(TokenKind::Comment,begin,std::string(source_.substr(begin,pos_-begin)));continue;
            }
            if(line_start() && starts("__END__") && (pos_+7==source_.size()||peek(7)=='\n'||peek(7)=='\r')) {
                // Source after __END__ is not executable. Exposing DATA is a
                // runtime feature; this frontend only separates the suffix.
                pos_=source_.size();break;
            }
            if(c=='\n'){++pos_;token(TokenKind::Newline,begin,"\n");continue;}
            if(ascii_digit(static_cast<unsigned char>(c))){number(begin);continue;}
            if(ascii_alpha(static_cast<unsigned char>(c))) {
                ++pos_;while(!eof()&&ident_continue(static_cast<unsigned char>(peek())))++pos_;
                if((peek()=='?'||peek()=='!')&&peek(1)!='=')++pos_;
                std::string s(source_.substr(begin,pos_-begin));
                TokenKind k=!after_receiver_operator_&&keyword(s)?TokenKind::Keyword:
                    (c>='A'&&c<='Z'?TokenKind::Constant:TokenKind::Identifier);
                token(k,begin,std::move(s));continue;
            }
            if(c=='@'||c=='$') {
                ++pos_;TokenKind k=c=='$'?TokenKind::Gvar:TokenKind::Ivar;
                if(c=='@'&&peek()=='@'){++pos_;k=TokenKind::Cvar;}
                if(c=='$' && ascii_digit(static_cast<unsigned char>(peek()))) {
                    while(ascii_digit(static_cast<unsigned char>(peek())))++pos_;
                } else if(c=='$' && std::string_view("~*&`'+=!?@/\\;,.<>$:\"0").find(peek())!=std::string_view::npos && peek()) {
                    ++pos_;
                } else {
                    if(!ascii_alpha(static_cast<unsigned char>(peek())))error(span(begin),false,"invalid variable name");
                    while(ident_continue(static_cast<unsigned char>(peek())))++pos_;
                }
                token(k,begin,std::string(source_.substr(begin,pos_-begin)));continue;
            }
            if(c=='\''||c=='"'){++pos_;string_literal(begin,c);continue;}
            if(c=='`')error({begin,begin+1},false,"command execution literal is not supported");
            bool symbol_boundary=expression_begin_||(had_space_&&command_identifier());
            if(c==':'&&peek(1)!=':'&&symbol_boundary && (ascii_alpha(static_cast<unsigned char>(peek(1)))||peek(1)=='\''||peek(1)=='"')) {
                ++pos_;
                if(peek()=='\''||peek()=='"') {
                    char q=get(); auto raw=quoted(q,q,q=='"',begin);
                    if(q=='"'&&interpolated(raw))error(span(begin),false,"interpolated symbol is not supported");
                    token(TokenKind::Symbol,begin,decode_string(raw,q=='\'',span(begin),q));
                }else{
                    auto b=pos_++;
                    while(ident_continue(static_cast<unsigned char>(peek())))++pos_;
                    if(peek()=='?'||peek()=='!'||(peek()=='='&&peek(1)!='>'&&peek(1)!='='))++pos_;
                    token(TokenKind::Symbol,begin,std::string(source_.substr(b,pos_-b)));
                }
                continue;
            }
            if(c==':'&&peek(1)!=':'&&symbol_boundary) {
                constexpr std::string_view symbol_ops[]={"[]=","<=>","===","+@","-@","[]","==","!=","=~","!~","**","<<",">>","<=",">=",
                    "+","-","*","/","%","<",">","&","|","^","~","!","`"};
                bool found=false;
                for(auto op:symbol_ops)if(source_.substr(pos_+1,op.size())==op){
                    pos_+=op.size()+1;token(TokenKind::Symbol,begin,std::string(op));found=true;break;
                }
                if(found)continue;
            }
            if(c=='?'&&peek(1)&&!space(peek(1))&&symbol_boundary) {
                // Ruby's character literal is a one-character String.
                ++pos_;auto start=pos_;
                if(get()=='\\') {
                    if(eof())error({begin,pos_},true,"incomplete character escape");
                    char esc=get();
                    if(esc=='x')for(unsigned i=0;i<2&&digit_value(peek())>=0;++i)++pos_;
                    else if(esc=='u'){
                        if(peek()=='{'){++pos_;while(!eof()&&peek()!='}')++pos_;if(eof())error(span(begin),true,"incomplete Unicode character escape");++pos_;}
                        else for(unsigned i=0;i<4&&digit_value(peek())>=0;++i)++pos_;
                    }else if(esc>='0'&&esc<='7')
                        for(unsigned i=1;i<3&&peek()>='0'&&peek()<='7';++i)++pos_;
                }else {
                    unsigned char first=static_cast<unsigned char>(source_[start]);
                    unsigned need=first<128?0:first>=0xc2&&first<=0xdf?1:first>=0xe0&&first<=0xef?2:first>=0xf0&&first<=0xf4?3:4;
                    if(need==4)error(span(begin),false,"invalid character literal encoding");
                    while(need--){
                        if(eof()||(static_cast<unsigned char>(peek())&0xc0)!=0x80)error(span(begin),false,"invalid UTF-8 character literal");
                        ++pos_;
                    }
                }
                token(TokenKind::String,begin,decode_string(source_.substr(start,pos_-start),false,span(begin)));continue;
            }
            if(!after_receiver_operator_){
                if(c=='/'&&peek(1)!='='&&possible_regex()){++pos_;regex_literal(begin,'/','/');continue;}
                if(c=='%'&&percent(begin))continue;
                if(c=='<'&&heredoc(begin))continue;
            }
            constexpr std::string_view ops[]={"<=>","===","...","**=","<<=",">>=","&&=","||=","+@","-@",
                "..","==","!=","<=",">=","=~","!~","**","&&","||","<<",">>","+=","-=","*=","/=","%=",
                "&=","|=","^=","=>","::","&.","->"};
            bool match=false;
            for(auto op:ops)if(starts(op)){pos_+=op.size();token(TokenKind::Operator,begin,std::string(op));match=true;break;}
            if(match)continue;
            if(std::string_view("+-*/%<>=!&|^~?:").find(c)!=std::string_view::npos){
                ++pos_;token(TokenKind::Operator,begin,std::string(1,c));continue;
            }
            if(std::string_view("()[]{},.;").find(c)!=std::string_view::npos){
                ++pos_;token(TokenKind::Punctuation,begin,std::string(1,c));continue;
            }
            error({begin,begin+1},false,"unexpected character in Ruby source");
        }
        token(TokenKind::End,pos_,"");
        return std::move(tokens_);
    }
};
}
inline std::vector<Token> lex(std::string_view source,const std::vector<std::string>& initial={}) {
    return frontend_detail::Lexer(source,initial).run();
}
} // namespace lazuli
