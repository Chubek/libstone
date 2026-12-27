#include <shiba30/frontend_manifest.hpp>
#include <shiba30/frontend_providers.hpp>
#include <shiba30/frontend_extensions.hpp>
#include <shiba30/frontend_lexer.hpp>
#include <shiba30/frontend_ir.hpp>
#include <cassert>
int main() {
    using namespace shiba30::frontend;
    auto registry=standard_registry();
    auto pas=registry.compile("pascal","program Test; var x:integer; begin x:=2 end.","test.pas");
    if(!pas.ok() || pas.semantic_status()!=SH_SEMANTIC_CHECKED)return 1;
    auto scheme=registry.compile("scheme","(+ 1 2)","test.scm");
    if(!scheme.ok())return 2;
    registry.add_service({"pair.parser",role::parser,{},tria_parser("pair","pair = word ':' word; word = [a-z]+;")});
    profile p;p.name="pair";p.base="ShibaCore";p.services[role::parser]="pair.parser";p.semantic_default=false;registry.add_profile(p);
    auto pair=registry.compile("pair","foo:bar","pair");if(!pair.ok())return 3;
    shiba30::frontend_ir::front::Contract contract{{"pair",{2,2}},{"word",{0,0}}};
    auto tree=shiba30::frontend_ir::export_ast(pair.native(),contract,"pair.prepared");
    if(tree.root().kind!="pair")return 4;
    shiba30::frontend_ir::dialect_registry dialects;
    auto module=shiba30::frontend_ir::export_mlvm(dialects,
        {{"shiba.i64_const",{"%x"},{},{"2"},shiba30::frontend_ir::origin::from(sh_root(pair.native(),SH_AST))},
         {"shiba.ret_i64",{},{"%x"},{},shiba30::frontend_ir::origin::synthetic("return")}},tree.source());
    if(module.operations().size()!=2)return 5;
    dfa_lexer lexer({{"integer","[0-9]+"}});
    return 0;
}
