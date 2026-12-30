#include <lazuli/repl.hpp>
#include <cassert>
#include <iostream>

int main(){
    lazuli::ReplLanguage lang;
    auto analysis=lang.analyze("if true\n  [1, (2 + 3)]\nend");
    assert(analysis.state==replgen::ParseState::complete);
    assert(!analysis.nodes.empty());
    assert(analysis.pairs.size()>=2);
    assert(lang.analyze("def f(x)\n").state==replgen::ParseState::incomplete);
    assert(lang.analyze(") ]").state==replgen::ParseState::invalid);
    auto strings=lang.analyze("puts '(' # [");
    assert(strings.pairs.empty());
    bool comment=false;for(auto h:strings.highlights)if(h.role==replgen::Role::comment)comment=true;
    assert(comment);
    std::atomic_bool cancelled{false};std::string writes;
    replgen::Execution ctx{[&](std::string_view text){writes+=text;},cancelled};
    assert(lang.evaluate("score = 40",ctx).ok);
    auto v=lang.evaluate("score + 2",ctx);assert(v.ok&&v.text=="42");
    auto names=lang.complete("sco",3);
    assert(std::any_of(names.begin(),names.end(),[](auto& c){return c.text=="score"&&c.replace.begin==0&&c.replace.end==3;}));
    assert(lang.evaluate("puts score",ctx).ok);
    assert(writes=="40\n");
    cancelled=true;
    assert(!lang.evaluate("1 + 2",ctx).ok);
    assert(replgen::valid_directive_prefix("@:")&&!replgen::valid_directive_prefix("letters"));
    std::cout<<"Ruby REPL adapter: parser spans, persistent state, completion and cancellation passed\n";
}
