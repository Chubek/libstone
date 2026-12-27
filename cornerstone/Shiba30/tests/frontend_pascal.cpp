#include <shiba30/pascal.hpp>
#include <cassert>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using shiba30::frontend::install_pascal;
using shiba30::frontend::compile_pascal;

namespace {
using Context=std::unique_ptr<sh_context,decltype(&sh_free)>;
Context context() {
    Context c(sh_new(),sh_free);
    assert(c);
    assert(install_pascal(c.get()));
    return c;
}
std::vector<sh_id> find(const sh_context *c,const char *kind,const char *text=nullptr) {
    std::vector<sh_id> result;
    for (sh_id i=0;i<sh_count(c,SH_AST);++i) {
        sh_node n{};assert(sh_get(c,SH_AST,i,&n));
        if (!std::strcmp(n.kind,kind)&&(!text||!std::strcmp(n.text,text))) result.push_back(i);
    }
    return result;
}
bool diagnostic(const sh_context *c,const char *code) {
    for (size_t i=0;i<sh_diag_count(c);++i) {
        sh_diag_record d{};assert(sh_diag_at(c,i,&d));
        if (!std::strcmp(d.code,code)) {
            assert(d.severity==SH_DIAG_ERROR);
            assert(d.has_span && d.file && d.line>=1 && d.begin<=d.end);
            return true;
        }
    }
    return false;
}
void rejected(sh_context *c,std::string_view program,const char *code) {
    assert(!compile_pascal(c,program,"negative.pas"));
    if (!diagnostic(c,code)) {
        std::cerr<<"Missing diagnostic "<<code<<": "<<sh_error(c)<<"\n";
        for(size_t i=0;i<sh_diag_count(c);++i){
            sh_diag_record d{};sh_diag_at(c,i,&d);std::cerr<<d.code<<": "<<d.message<<"\n";
        }
        assert(false);
    }
}
}
int main() {
    constexpr std::string_view program=R"pas(
{ independent parser: comments remain in the CST }
PrOgRaM Statistics;
const Limit = 5 * 2; Banner = 'it''s Pascal';
type Count = Integer;
var Total, I: Count; Mean: Real; Ready: Boolean; Title: String;
function Square(N: Count): Count;
begin
  Square := N * n
end;
procedure Accumulate(var Sum: Count; Upper: Count);
var Counter: Count;
  procedure Step;
  begin
    sum := Sum + Square(Counter)
  end;
begin
  for Counter := 1 to Upper do Step
end;
begin
  Total := 0;
  Accumulate(Total, limit);
  Mean := Total / Limit;
  Ready := Mean > 0.0;
  Title := Banner;
  I := 1;
  while I <= 2 do I := I + 1;
  repeat I := I - 1 until I = 0;
  for I := 2 downto 1 do writeln(I);
  if Ready then writeln(Title, Mean) else writeln('empty')
end.
)pas";
    auto c=context();
    assert(std::string(sh_semantic_selected(c.get()))=="pascal");
    sh_options options{};options.target="graph";options.format="json";options.sink="memory";
    if(!compile_pascal(c.get(),program,"statistics.pas",options)){
        std::cerr<<sh_error(c.get())<<"\n";
        return 1;
    }
    assert(sh_semantic_status(c.get())==SH_SEMANTIC_CHECKED);
    assert(!sh_diag_has_errors(c.get()));
    assert(find(c.get(),"pascal.program").size()==1);
    assert(find(c.get(),"pascal.procedure").size()==2);
    assert(find(c.get(),"pascal.function").size()==1);
    assert(find(c.get(),"pascal.for").size()==2);
    assert(find(c.get(),"pascal.repeat").size()==1);
    assert(find(c.get(),"pascal.if").size()==1);
    assert(find(c.get(),"pascal.while").size()==1);
    auto references=find(c.get(),"pascal.identifier","n");
    assert(references.size()==1);
    sh_id declaration=sh_semantic_declaration(c.get(),references.front());
    assert(declaration!=SH_NONE);
    sh_node d{};assert(sh_get(c.get(),SH_AST,declaration,&d));
    assert(std::string(d.text)=="N");
    sh_semantic_type fact{};
    assert(sh_semantic_type_at(c.get(),references.front(),&fact));
    assert(std::string(fact.spelling)=="integer");
    assert(sh_semantic_visible_count(c.get(),references.front())>=4);
    // CST contains every original byte, trivia and comments included.
    sh_node cst{};assert(sh_get(c.get(),SH_CST,sh_root(c.get(),SH_CST),&cst));
    assert(std::string(cst.kind)=="pascal.cst");
    std::string reconstructed;
    size_t cursor=0;
    for(size_t i=0;i<cst.count;++i){
        sh_node token{};assert(sh_get(c.get(),SH_CST,cst.children[i],&token));
        assert(token.begin==cursor && token.end>=token.begin);
        reconstructed+=token.text;cursor=token.end;
    }
    assert(reconstructed==program && cursor==program.size());
    assert(sh_instruction_count(c.get())>10);
    bool binding_edge=false;
    for(size_t i=0;i<sh_edge_count(c.get());++i){
        sh_edge e{};assert(sh_edge_at(c.get(),i,&e));
        if(std::string(e.relation)=="binding")binding_edge=true;
    }
    assert(binding_edge);
    size_t size=0;const char *bytes=static_cast<const char*>(sh_output(c.get(),&size));
    assert(std::string(bytes,size).find("pascal.assignment")!=std::string::npos);

    // Independent context and translated-state reset.
    auto other=context();
    assert(compile_pascal(other.get(),"program P; begin end.","empty.pas"));
    assert(sh_semantic_status(other.get())==SH_SEMANTIC_CHECKED);
    assert(find(c.get(),"pascal.procedure").size()==2);

    rejected(c.get(),"program P; var x: integer; begin X := true end.","pascal.semantic.type");
    rejected(c.get(),"program P; var x, X: integer; begin end.","pascal.semantic.duplicate");
    rejected(c.get(),"program P; var x: integer; begin if x then x := 1 end.","pascal.semantic.type");
    rejected(c.get(),"program P; var x: integer; procedure f(var y: integer); begin end; begin f(1) end.","pascal.semantic.type");
    rejected(c.get(),"program P; procedure f(y: integer); begin end; begin f() end.","pascal.semantic.type");
    rejected(c.get(),"program P; var x: integer; begin for x := 0 to 4 do x := 3 end.","pascal.semantic.control");
    rejected(c.get(),"program P; const x = 1 div 0; begin end.","pascal.semantic.constant");
    rejected(c.get(),"program P; const x = 9223372036854775807 + 1; begin end.","pascal.semantic.constant");
    rejected(c.get(),"program P; const x = writeln(1); begin end.","pascal.semantic.type");
    rejected(c.get(),"program P; type X = Missing; begin end.","pascal.semantic.unresolved");
    rejected(c.get(),"program P; var a: array[1..3] of integer; begin end.","pascal.parser.expected");
    rejected(c.get(),"program P; begin writeln('broken) end.","pascal.lexical");
    rejected(c.get(),"program P; {$mode objfpc} begin end.","pascal.unsupported");
    assert(compile_pascal(c.get(),"program P; begin if true then else writeln; while false do end.","empty-statements.pas"));
    assert(find(c.get(),"pascal.empty").size()==2);

    // Guarded syntax repair offers an actual semicolon insertion.
    constexpr std::string_view missing="program P var x: integer; begin x := 1 end.";
    rejected(c.get(),missing,"pascal.parser.expected");
    sh_repair_summary summary{};
    assert(sh_repair_generate(c.get(),0,nullptr,&summary));
    assert(summary.candidates>0);
    bool inserted=false,validator=false;
    for(size_t i=0;i<sh_repair_count(c.get());++i){
        size_t length=0;const char *preview=sh_repair_preview(c.get(),i,&length);
        if(preview&&std::string(preview,length)=="program P ;var x: integer; begin x := 1 end."){
            inserted=true;
            sh_repair_view view{};assert(sh_repair_get(c.get(),i,&view));
            for(size_t j=0;j<view.validation_count;++j){
                sh_repair_evidence evidence{};assert(sh_repair_evidence_at(c.get(),i,j,&evidence));
                if(std::string(evidence.name)=="custom:pascal-profile"&&evidence.verdict==SH_REPAIR_PASS)validator=true;
            }
        }
    }
    if(!inserted||!validator) std::cerr<<"syntax repair candidates="<<summary.candidates<<" inserted="<<inserted<<" validator="<<validator<<"\n";
    assert(inserted&&validator);

    // A name repair needs an unambiguous in-scope declaration.
    constexpr std::string_view typo="program P; var count: integer; begin coutn := 1 end.";
    rejected(c.get(),typo,"pascal.semantic.unresolved");
    assert(sh_repair_generate(c.get(),0,nullptr,&summary));
    bool repaired=false;
    for(size_t i=0;i<sh_repair_count(c.get());++i){
        size_t length=0;const char *preview=sh_repair_preview(c.get(),i,&length);
        if(preview&&std::string(preview,length)=="program P; var count: integer; begin count := 1 end.") repaired=true;
    }
    assert(repaired);
    assert(compile_pascal(c.get(),"program P; const z = -9223372036854775808; begin writeln(z) end.","again.pas"));
    assert(sh_semantic_status(c.get())==SH_SEMANTIC_CHECKED&&sh_diag_count(c.get())==0);
    std::cout<<"Independent Pascal parse, CST, types, bindings, IR and guarded repair passed\n";
}
