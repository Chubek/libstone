#pragma once
#include <shiba30.h>
#include <liblr/LexerGenerator.hpp>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
namespace shiba30::frontend {
struct lexer_rule { std::string kind,pattern; bool skip=false,literal=false; };
struct lexeme { std::string kind,text; std::size_t begin,end; };
class dfa_lexer {
    firestone::lr::Lexer lexer_;
    std::vector<std::string> kinds_;
    static int invoke(sh_context*c,const sh_request*r,void*u) noexcept {
        try {
            auto&s=*static_cast<const dfa_lexer*>(u);
            auto bytes=std::string_view(static_cast<const char*>(r->data),r->size);
            if(!r->write(r->writer,"SHIBA30-LEX/1\n",14))return 0;
            std::size_t offset=0,count=0;
            while(offset<bytes.size()) {
                auto token=s.lexer_.next(bytes,offset);
                if(token.status==firestone::lr::LexStatus::End)break;
                if(token.status!=firestone::lr::LexStatus::Token)
                    throw std::runtime_error("unrecognized lexical byte at "+std::to_string(token.offset));
                if(++count>2000000)throw std::runtime_error("lexer token limit");
                auto line=s.kinds_.at(token.token)+"\t"+std::to_string(token.offset)+"\t"+
                          std::to_string(token.offset+token.length)+"\n";
                if(!r->write(r->writer,line.data(),line.size()))return 0;
            }
            return 1;
        }catch(const std::exception&e){return sh_fail(c,e.what());}
        catch(...){return sh_fail(c,"lexer failure");}
    }
public:
    explicit dfa_lexer(const std::vector<lexer_rule>& rules,std::size_t states=4096) {
        if(rules.empty()||rules.size()>256||states==0||states>65536)
            throw std::invalid_argument("invalid lexer limits");
        std::vector<firestone::lr::LexerRule> native;
        for(const auto&r:rules) {
            if(r.kind.empty()||r.kind.size()>256||r.pattern.empty()||r.pattern.size()>4096||
               r.kind.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-")!=std::string::npos)
                throw std::invalid_argument("invalid lexer rule");
            auto id=kinds_.size();kinds_.push_back(r.kind);
            if(r.literal)native.push_back(firestone::lr::LexerRule::literal(r.pattern,id,r.skip));
            else native.emplace_back(r.pattern,id,r.skip);
        }
        lexer_=firestone::lr::make_lexer_bounded(native,states);
    }
    // Native registrations retain this address, so it must remain stable.
    dfa_lexer(const dfa_lexer&)=default;
    dfa_lexer& operator=(const dfa_lexer&)=delete;
    dfa_lexer(dfa_lexer&&)=delete;
    dfa_lexer& operator=(dfa_lexer&&)=delete;
    // Borrowed callback object; hold shared instance for the context lifetime.
    bool install(sh_context*c,const char*name="default"){
        return sh_register(c,SH_LEXER,name,invoke,this)!=0;
    }
};
inline std::vector<lexeme> tokenize_with(sh_context*c,const char*name="default") {
    std::vector<lexeme> result;
    auto visit=[](void*u,const sh_lexeme*t)->int {
        try{static_cast<std::vector<lexeme>*>(u)->push_back({t->kind,std::string(t->text,t->size),t->begin,t->end});return 1;}
        catch(...){return 0;}
    };
    if(!sh_lex(c,name,visit,&result))throw std::runtime_error(sh_error(c));
    return result;
}
// Reference token-only parser: useful for lexical tools and smoke tests.
// Real language grammars consume tokenize_with() and build their own tree.
inline int token_tree_parser(sh_context*c,const sh_request*,void*) noexcept {
    try {
        auto tokens=tokenize_with(c);
        std::size_t size{};sh_source(c,&size);
        for(auto kind:{SH_AST,SH_CST}) {
            std::vector<sh_id> children;
            for(auto& t:tokens) {
                if(t.text.find('\0')!=t.text.npos)throw std::runtime_error("AST token text contains NUL");
                sh_node n{t.kind.c_str(),t.text.c_str(),t.begin,t.end,nullptr,0};
                auto id=sh_add(c,kind,&n);if(id==SH_NONE)return 0;children.push_back(id);
            }
            sh_node root{"tokens","",0,size,children.data(),children.size()};
            if(!sh_set_root(c,kind,sh_add(c,kind,&root)))return 0;
        }
        return 1;
    }catch(const std::exception&e){return sh_fail(c,e.what());}
    catch(...){return sh_fail(c,"token parser failure");}
}
}
