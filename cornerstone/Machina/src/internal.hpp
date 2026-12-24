#pragma once
#include <machina/machina.hpp>
#include <limits>
#include <utility>
namespace machina::detail {
struct Reader {
    std::vector<Token> tokens; std::size_t pos{};
    explicit Reader(const std::string& s):tokens(lex(s)){}
    const Token& cur() const{return tokens.at(pos);}
    bool at(const std::string& s)const{return cur().kind!=Token::String&&cur().text==s;}
    bool eat(const std::string& s){if(at(s)){++pos;return true;}return false;}
    [[noreturn]] void error(const std::string& s)const{throw Diagnostic(s+" at byte "+std::to_string(cur().offset));}
    void need(const std::string& s){if(!eat(s))error("expected '"+s+"'");}
    bool end()const{return cur().kind==Token::End;}
    std::string ident(){if(cur().kind!=Token::Word)error("expected identifier");return tokens[pos++].text;}
    Word num(){if(cur().kind!=Token::Number)error("expected unsigned integer");return number(tokens[pos++].text);}
    std::string literal(){if(cur().kind!=Token::String)error("expected quoted string");return tokens[pos++].text;}
    std::size_t count(std::size_t max=1000000){auto n=num();if(n>max)error("size limit exceeded");return static_cast<std::size_t>(n);}
};
inline void ensure(bool b,const std::string& s){if(!b)throw Diagnostic(s);}
}
