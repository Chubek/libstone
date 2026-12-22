#include "../regexppc.h"

#include <cassert>
#include <stdexcept>
#include <string>

namespace regexppc {
void run_lua(const std::string&, spec&, bool) {
    throw std::runtime_error("unexpected Lua invocation");
}
}

int main() {
    const std::string source = R"flex(%{
const char *marker = "%%";
%%
%}
name [a-z]+
  %%
"%%" { puts("%%"); }
{name} { puts(yytext); }
  %%  
int trailer = 1;
)flex";
    auto cfg = regexppc::parse_flex(source);
    assert(cfg.preamble.find("const char *marker = \"%%\";") != std::string::npos);
    assert(cfg.preamble.find("\n%%\n") != std::string::npos);
    assert(cfg.rules.size() == 2);
    assert(cfg.rules[0].pattern == "(%%)");
    assert(cfg.rules[0].action.find("%%") != std::string::npos);
    assert(cfg.rules[1].pattern == "(?:[a-z]+)");
    assert(cfg.trailer.find("int trailer = 1;") != std::string::npos);

    auto no_trailer = regexppc::parse_flex("%%\n\"%%\" { }\n");
    assert(no_trailer.rules.size() == 1);
    assert(no_trailer.trailer.empty());

    bool rejected = false;
    try {
        regexppc::parse_flex("%{\n%%\n");
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    assert(rejected);
}
