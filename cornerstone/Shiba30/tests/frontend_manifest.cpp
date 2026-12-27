#include <shiba30/frontend_manifest.hpp>
#include <shiba30_semantic.h>
#include <shiba30_diag.h>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <unistd.h>
using namespace shiba30::frontend;
namespace fs=std::filesystem;
static void write(const fs::path&p,const std::string&s){std::ofstream f(p,std::ios::binary);f<<s;assert(f);}
int main(){
    auto r=standard_registry();
    assert(r.resolve("c23").preprocess==preprocessing::c23);
    assert(r.resolve("pascal").preprocess==preprocessing::none);
    assert(r.resolve("scheme").preprocess==preprocessing::none);
    auto c=r.compile("c23","int f(void){return 1;}","a.c");assert(c.ok());
    auto pas=r.compile("pascal","program Test; var x: integer; begin x := 3 end.","a.pas");
    assert(pas.ok()&&pas.semantic_status()==SH_SEMANTIC_CHECKED);
    auto scheme=r.compile("scheme","(let ((x 1)) (+ x 2))","a.scm");assert(scheme.ok());
    char temp[]="/tmp/shiba-profile-XXXXXX";
    auto* directory=mkdtemp(temp);assert(directory);
    fs::path dir(directory);
    struct cleanup{fs::path d;~cleanup(){std::error_code e;fs::remove_all(d,e);}} guard{dir};
    write(dir/"Eqsat.yaml",R"yaml(language: SchemeEqsat
extends: scheme-eqsat
pipeline:
  stages:
    - name: report
      artifact: parsed
      engine: mull
      after: eqsat-rewrite
      source: |
        val S <- FS:Shiba;
        S:Write("rewritten");
  relinquish_after: report
)yaml");
    assert(load_manifest(r,dir/"Eqsat.yaml")=="SchemeEqsat");
    auto rewritten=r.compile("SchemeEqsat","(and (or 7))","example.scm");
    assert(rewritten.ok()&&rewritten.relinquished()&&rewritten.stage_payload("report")=="rewritten");
    sh_node program{}, first{};
    assert(sh_get(rewritten.native(),SH_AST,sh_root(rewritten.native(),SH_AST),&program)&&program.count==1);
    assert(sh_get(rewritten.native(),SH_AST,program.children[0],&first));
    assert(std::string_view(first.kind)=="scheme.integer"&&std::string_view(first.text)=="7");
    write(dir/"pair.tria","pair = word ':' word; word = [a-z]+;");
    write(dir/"model.lua",
        R"lua(local facts={}
for i=0,lshiba30.count()-1 do
 local n=lshiba30.node(i)
 if n.kind=="word" then facts[#facts+1]='{"node":'..i..',"spelling":"word"}' end
end
lshiba30.write('{"status":"checked","types":['..table.concat(facts,",")..']}')
)lua");
    write(dir/"X.yaml","language: X\nextends: ShibaCore\npreprocessing: none\nsyntax:\n  parser: tria\n  grammar: pair.tria\nsemantic:\n  file: model.lua\n");
    assert(load_manifest(r,dir/"X.yaml")=="X");
    auto x=r.compile("X","red:blue","x");assert(x.ok()&&x.semantic_status()==SH_SEMANTIC_CHECKED);
    bool has_type=false;for(sh_id i=0;i<sh_count(x.native(),SH_AST);++i){sh_semantic_type ty{};if(sh_semantic_type_at(x.native(),i,&ty)&&std::string(ty.spelling)=="word")has_type=true;}
    assert(has_type);
    options no;no.no_scripts=true;assert(!r.compile("X","red:blue","x",no).ok());
    auto bad_parse=r.compile("X","RED:blue","x");assert(!bad_parse.ok()&&sh_diag_has_errors(bad_parse.native()));
    write(dir/"Derived.yaml", "language: Derived\nextends: c23\nextensions:\n  atx:\n    - slot: statement\n      label: ret\n      keyword: return42\n      source: \"R = 'return42' ';';\"\n");
    assert(load_manifest(r,dir/"Derived.yaml")=="Derived");
    auto derived=r.compile("Derived","int f(void){return42;}","d.c");assert(derived.ok()&&derived.output().find("ret")!=std::string::npos);
    write(dir/"M.yaml","language: M\nextends: c23\nextensions:\n  token_macros:\n    - name: twice\n      template: '(({{body}})+({{body}}))'\n");
    assert(load_manifest(r,dir/"M.yaml")=="M");
    auto m=r.compile("M","int f(void){return twice!(2);}","m.c");assert(m.ok());
    assert(!m.input_is_original()); // host macros before native C preprocessing
    write(dir/"Tokens.yaml","language: Tokens\nextends: ShibaCore\nsyntax:\n  lexer:\n    - kind: integer\n      pattern: '[0-9]+'\n    - kind: plus\n      pattern: '+'\n      literal: true\n    - kind: whitespace\n      pattern: '[ ]+'\n      skip: true\n  parser: tokens\nsemantic: false\n");
    assert(load_manifest(r,dir/"Tokens.yaml")=="Tokens");
    auto tokens=r.compile("Tokens","12 + 34","tokens.x");
    assert(tokens.ok()&&tokens.output().find("integer")!=std::string::npos);
    assert(!r.compile("Tokens","12 @ 34","tokens.x").ok());
    auto old=r.profile_names();
    write(dir/"bad.yaml","language: Bad\nextends: scheme\npipeline:\n  stages:\n"
        "    - engine: eqsat\n      after: parse\n      rules:\n"
        "        - left: {kind: scheme.integer}\n          right: {var: unbound}\n");
    try{load_manifest(r,dir/"bad.yaml");assert(false);}catch(const profile_error&){}
    assert(r.profile_names()==old);
    write(dir/"bad.yaml","language: Bad\nlanguage: Duplicate\nextends: c23\n");
    try{load_manifest(r,dir/"bad.yaml");assert(false);}catch(const profile_error&){}
    assert(r.profile_names()==old);
    write(dir/"bad.yaml","language: Bad\nextends: Unknown\n");
    try{load_manifest(r,dir/"bad.yaml");assert(false);}catch(const profile_error&){}
    assert(r.profile_names()==old);
    write(dir/"bad.yaml","language: Bad\nfrontend_ir:\n  source: ''\n");
    try{load_manifest(r,dir/"bad.yaml");assert(false);}catch(const profile_error&){}
    assert(r.profile_names()==old);
    write(dir/"nul.lua",std::string("valid\0ignored",13));
    write(dir/"bad.yaml","language: Bad\nextends: c23\nextensions:\n  lua_stages:\n    - phase: analyze\n      file: nul.lua\n");
    try{load_manifest(r,dir/"bad.yaml");assert(false);}catch(const profile_error&){}
    assert(r.profile_names()==old);
    write(dir/"bad.yaml","language: Bad\nextends: c23\nfrontend_ir:\n  file: nul.lua\n  ast_contract: {}\n");
    try{load_manifest(r,dir/"bad.yaml");assert(false);}catch(const profile_error&){}
    assert(r.profile_names()==old);
}
