#include <shiba30/frontend_lexer.hpp>
#include <cassert>
#include <memory>
#include <string_view>
#include <type_traits>
using namespace shiba30::frontend;
static_assert(std::is_copy_constructible_v<dfa_lexer>);
static_assert(!std::is_copy_assignable_v<dfa_lexer>);
static_assert(!std::is_move_constructible_v<dfa_lexer>);
static_assert(!std::is_move_assignable_v<dfa_lexer>);
static unsigned visits;
static int visit(void*,const sh_lexeme*){++visits;return 1;}
static int invalid(sh_context*,const sh_request*r,void*) {
    constexpr std::string_view wire="SHIBA30-LEX/1\nfirst\t0\t1\nsecond\t0\t1\n";
    return r->write(r->writer,wire.data(),wire.size());
}
static int bad_parser(sh_context*c,const sh_request*,void*) {return sh_lex(c,"bad",visit,nullptr);}
int main(){
    dfa_lexer lexer({{"integer","[0-9]+"},{"plus","+",false,true},{"space","[ ]+",true}});
    std::unique_ptr<sh_context,decltype(&sh_free)> c(sh_new(),sh_free);
    assert(lexer.install(c.get()));
    assert(sh_register(c.get(),SH_LANGUAGE,"tokens",token_tree_parser,nullptr));
    assert(sh_set_language(c.get(),"tokens"));
    sh_options o{};o.no_preprocess=1;o.sink="memory";
    assert(sh_compile(c.get(),"12 + 34",7,"input",&o));
    auto tokens=tokenize_with(c.get());
    assert(tokens.size()==3&&tokens[0].kind=="integer"&&tokens[0].text=="12"&&tokens[0].begin==0&&tokens[0].end==2);
    assert(tokens[1].kind=="plus"&&tokens[1].begin==3&&tokens[2].text=="34");
    assert(sh_compile(c.get(),"   ",3,"input",&o));
    assert(tokenize_with(c.get()).empty());
    assert(sh_compile(c.get(),"",0,"input",&o));
    assert(tokenize_with(c.get()).empty());
    assert(!sh_compile(c.get(),"12 @ 34",7,"input",&o));
    assert(sh_register(c.get(),SH_LEXER,"bad",invalid,nullptr));
    assert(sh_register(c.get(),SH_LANGUAGE,"bad-parser",bad_parser,nullptr));
    assert(sh_set_language(c.get(),"bad-parser"));
    visits=0;assert(!sh_compile(c.get(),"x",1,"input",&o)&&visits==0);
    bool threw=false;
    try{dfa_lexer nullable({{"nil","a*"}});}catch(...){threw=true;}assert(threw);
}
