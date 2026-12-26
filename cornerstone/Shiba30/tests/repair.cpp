#include "shiba30_repair.h"
#include "shiba30_diag.h"
#include "shiba30_semantic.h"
#include <shiba30/repair_engine.hpp>
#include <cassert>
#include <cstring>
#include <string>

namespace {
int proposer(void *user,const sh_repair_request *request,size_t remaining,sh_repair_emit emit,void *emitter) {
    ++*static_cast<int*>(user);
    if(!remaining || !request->has_span)return 1;
    const sh_repair_edit edit{request->begin,request->end,"count",5};
    const sh_repair_proposal proposal{"replace","custom replacement",&edit,1,1,SH_REPAIR_MAYBE_INCORRECT};
    return emit(emitter,&proposal);
}
sh_repair_verdict unknown(void *,const sh_repair_request *,const char *,size_t){return SH_REPAIR_UNKNOWN;}
int fixed_typo(void *user,const sh_repair_request *,size_t,sh_repair_emit emit,void *emitter) {
    const auto offset=*static_cast<size_t*>(user);
    const sh_repair_edit edit{offset,offset+5,"count",5};
    const sh_repair_proposal proposal{"fixed","replace identifier",&edit,1,1,SH_REPAIR_MAYBE_INCORRECT};
    return emit(emitter,&proposal);
}
int malformed(void *,const sh_repair_request *,size_t,sh_repair_emit emit,void *emitter) {
    const sh_repair_edit edit{0,0,nullptr,1};
    const sh_repair_proposal proposal{"bad","bad replacement",&edit,1,1,SH_REPAIR_MAYBE_INCORRECT};
    (void)emit(emitter,&proposal);
    return 1;
}
size_t find_diagnostic(sh_context *c,const char *message){
    for(size_t i=0;i<sh_diag_count(c);++i){
        sh_diag_record r{};assert(sh_diag_at(c,i,&r));
        if(std::strstr(r.message,message))return i;
    }
    assert(false && "missing diagnostic");return 0;
}
}

int main(){
    shiba30::session owner;
    auto *c=owner.native();owner.semantics();
    shiba30::repair_engine engine(owner);
    int calls=0;
    engine.provider("test",proposer,&calls);
    const std::string source="int main(void) { int count=1; return coutn; }";
    assert(!sh_parse_c(c,source.data(),source.size(),"repair.c"));
    const auto index=find_diagnostic(c,"undeclared identifier");
    const auto original_error=std::string(sh_error(c));
    auto report=engine.generate(index);
    assert(calls==1);
    assert(std::string(sh_error(c))==original_error);
    assert(find_diagnostic(c,"undeclared identifier")==index);
    bool typo=false,custom=false;
    for(size_t i=0;i<report.candidates.size();++i){
        const auto &r=report.candidates[i];
        if(r.provider=="builtin-typo" || r.provider=="custom:test"){
            const auto preview=engine.preview(i);
            assert(preview=="int main(void) { int count=1; return count; }");
            assert(r.state==SH_REPAIR_VALIDATED);
            assert(r.applicability==SH_REPAIR_MAYBE_INCORRECT);
            typo|=r.provider=="builtin-typo";custom|=r.provider=="custom:test";
        }
    }
    assert(typo&&custom);
    engine.validator("proof",unknown);
    report=engine.generate(index);
    assert(!report.candidates.empty());
    for(const auto &candidate:report.candidates)
        assert(candidate.state!=SH_REPAIR_VALIDATED);
    const sh_repair_limits capped{0,0};
    assert(engine.generate(index,&capped).candidates.empty());
    assert(sh_repair_count(c)==0);
    report=engine.generate(index);
    assert(!report.candidates.empty());
    const std::string okay="int main(void){return 0;}";
    assert(sh_parse_c(c,okay.data(),okay.size(),"repair.c"));
    assert(sh_repair_count(c)==0);
    assert(sh_repair_preview(c,0,nullptr)==nullptr);
    assert(!sh_parse_c(c,source.data(),source.size(),"repair.c"));
    assert(!engine.generate(find_diagnostic(c,"undeclared identifier")).candidates.empty());
    assert(calls>=3); // registration persisted across translations

    // A built-in rule derives a conservative punctuation insertion from the
    // mapped parser cursor. It is not labelled machine-applicable.
    shiba30::session syntax;
    shiba30::repair_engine syntax_engine(syntax);
    const std::string missing="int main(void){return 0}";
    assert(!sh_parse_c(syntax.native(),missing.data(),missing.size(),"syntax.c"));
    auto fixes=syntax_engine.generate(find_diagnostic(syntax.native(),"expected ';'"));
    bool punctuation=false;
    for(size_t i=0;i<fixes.candidates.size();++i)
        if(fixes.candidates[i].provider=="builtin-punctuation"){
            assert(syntax_engine.preview(i)=="int main(void){return 0;}");
            assert(fixes.candidates[i].state==SH_REPAIR_VALIDATED);
            punctuation=true;
        }
    assert(punctuation);

    // Normal compilation preprocesses whitespace. Physical token mapping
    // must still select the original misspelling rather than a prepared offset.
    shiba30::session normal;
    normal.semantics();
    const std::string spaced="int main(void) { int   count=1;  return   coutn; }";
    assert(!sh_compile(normal.native(),spaced.data(),spaced.size(),"normal.c",nullptr));
    shiba30::repair_engine normal_engine(normal);
    auto suggestions=normal_engine.generate(find_diagnostic(normal.native(),"undeclared identifier"));
    bool normal_typo=false;
    for(size_t i=0;i<suggestions.candidates.size();++i)
        if(suggestions.candidates[i].provider=="builtin-typo") {
            assert(normal_engine.preview(i)=="int main(void) { int   count=1;  return   count; }");
            assert(suggestions.candidates[i].state==SH_REPAIR_VALIDATED);
            normal_typo=true;
        }
    assert(normal_typo);
    sh_semantic_target machine{};
    assert(sh_semantic_get_target(normal.native(),&machine));
    assert(sh_semantic_set_target(normal.native(),&machine));
    assert(sh_repair_count(normal.native())==0);
    assert(sh_repair_preview(normal.native(),0,nullptr)==nullptr);

    // Reproducing the same message at a different location is not evidence
    // that the selected diagnostic was reproduced.
    shiba30::session duplicate;
    duplicate.semantics();
    assert(!sh_parse_c(duplicate.native(),source.data(),source.size(),"duplicate.c"));
    sh_diag_record actual{};
    assert(sh_diag_at(duplicate.native(),find_diagnostic(duplicate.native(),"undeclared identifier"),&actual));
    const std::string code=actual.code, message=actual.message;
    const auto wrong_index=sh_diag_count(duplicate.native());
    assert(sh_diag_report(duplicate.native(),code.c_str(),message.c_str(),1,0,3,nullptr,0));
    size_t typo_offset=source.find("coutn");
    shiba30::repair_engine duplicate_engine(duplicate);
    duplicate_engine.provider("fixed",fixed_typo,&typo_offset);
    duplicate_engine.provider("malformed",malformed);
    auto duplicate_report=duplicate_engine.generate(wrong_index);
    assert(duplicate_report.summary.provider_issues==1);
    bool checked=false;
    for(const auto &candidate:duplicate_report.candidates)
        if(candidate.provider=="custom:fixed") {
            assert(candidate.state==SH_REPAIR_INCONCLUSIVE);
            assert(!candidate.evidence.empty());
            assert(candidate.evidence.front().verdict==SH_REPAIR_UNKNOWN);
            checked=true;
        }
    assert(checked);
}
