#pragma once
#include <libproof/Core.hpp>
#include <string_view>
#include <cctype>
namespace henpeck {
struct SourceLocation { std::size_t offset, line, column; };
struct SourceError : std::runtime_error {
    SourceLocation location;
    SourceError(SourceLocation p, const std::string& message,
                Firestone::proof::Status status=Firestone::proof::Status::Error)
        : std::runtime_error(std::to_string(p.line)+":"+std::to_string(p.column)+": "+message),
          location(p),status_(status){}
    Firestone::proof::Status status() const noexcept {return status_;}
private:
    Firestone::proof::Status status_;
};
enum class TokenKind { Name, Number, Punctuation, End };
struct Token { TokenKind kind; std::string text; SourceLocation location; };
class Lexer {
    std::string_view input_;
    std::size_t pos_=0,line_=1,column_=1;
    char peek(std::size_t n=0) const { return n<input_.size()-pos_?input_[pos_+n]:'\0'; }
    void advance() {
        if(input_[pos_++]=='\n'){++line_;column_=1;}else ++column_;
    }
    static bool alpha(char c) { return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'; }
    static bool digit(char c) { return c>='0'&&c<='9'; }
    SourceLocation here() const { return {pos_,line_,column_}; }
public:
    explicit Lexer(std::string_view input):input_(input){}
    Token next() {
        for(;;) {
            if(pos_==input_.size())return {TokenKind::End,"",here()};
            if(peek()==' '||peek()=='\t'||peek()=='\r'||peek()=='\n'){advance();continue;}
            if(peek()=='/'&&peek(1)=='/'){
                while(pos_<input_.size()&&peek()!='\n')advance();
                continue;
            }
            if(peek()=='/'&&peek(1)=='*'){
                auto start=here();advance();advance();
                while(pos_<input_.size()&&!(peek()=='*'&&peek(1)=='/'))advance();
                if(pos_==input_.size())throw SourceError(start,"unterminated comment");
                advance();advance();continue;
            }
            break;
        }
        auto start=here();
        TokenKind kind=TokenKind::Punctuation;
        if(alpha(peek())){
            kind=TokenKind::Name;advance();
            while(alpha(peek())||digit(peek())||peek()=='\'')advance();
        }else if(digit(peek())){
            kind=TokenKind::Number;advance();while(digit(peek()))advance();
        }else{
            const std::string_view two=input_.substr(pos_,2);
            if(two=="->"||two=="=>"||two=="<="||two==">="||two=="!="||two=="=="||two=="&&"||two=="||"||two=="/\\"||two=="\\/"){advance();advance();}
            else if(std::string_view("{}();:,.=+-*<>!").find(peek())!=std::string_view::npos)advance();
            else throw SourceError(start,"unexpected byte");
        }
        if(pos_-start.offset>4096)throw SourceError(start,"token length limit");
        return {kind,std::string(input_.substr(start.offset,pos_-start.offset)),start};
    }
};
}
