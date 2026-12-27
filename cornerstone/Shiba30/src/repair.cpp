#include "internal.hpp"
#include "diagnostics.hpp"
#include "repair.hpp"
#include "tokens.hpp"
#include <librepair/RuleRepair.hpp>
#include <librepair/TypoRepair.hpp>

namespace {
namespace dg=firestone::diag;
namespace rp=firestone::repair;
constexpr size_t candidateCap=128, validationCap=512, editCap=64;
struct Running {
    sh_context &c;
    explicit Running(sh_context &c):c(c){c.running=true;}
    ~Running(){c.running=false;}
};
bool same_snapshot(const sh_context &c) {
    if (!c.repairState) return false;
    const auto &s=*c.repairState;
    const auto &current=c.diagnostics.sources();
    if(s.semanticRevision!=c.semanticRevision || s.file!=c.diagnostics.file() ||
       !current.contains(s.file) || current.files().size()!=s.snapshot.files().size()) return false;
    for(const auto &[name,file]:s.snapshot.files()) {
        if(!current.contains(name)) return false;
        const auto &now=current.file(name);
        if(now.revision()!=file.revision() || !now.matches_snapshot(file.snapshot())) return false;
    }
    return true;
}
ShibaRepairState &state(sh_context &c) {
    if (!c.repairState) c.repairState=std::make_shared<ShibaRepairState>();
    return *c.repairState;
}
sh_repair_request request(const dg::SourceManager &sources,const std::string &file,
                          const dg::Diagnostic &d) {
    const auto &f=sources.file(file);
    const bool span=d.primary && d.primary->file==file && sources.valid(*d.primary);
    return {file.c_str(),d.code.c_str(),d.message.c_str(),f.text().data(),f.text().size(),
            span?d.primary->begin:0,span?d.primary->end:0,f.revision(),span};
}
struct Emitter {
    const dg::SourceManager &sources;
    const std::string &file;
    size_t remaining;
    std::vector<dg::RepairCandidate> results;
    bool invalid=false;
};
int emit(void *data,const sh_repair_proposal *p) {
    auto &e=*static_cast<Emitter*>(data);
    try {
        if (e.results.size()>=e.remaining) return 0;
        require(p && p->id && *p->id && p->explanation && *p->explanation &&
                p->edits && p->count && p->count<=editCap &&
                p->applicability>=SH_REPAIR_UNSPECIFIED &&
                p->applicability<=SH_REPAIR_MACHINE_APPLICABLE,"invalid repair proposal");
        dg::TextEdits edits;
        size_t replacementTotal=0;
        for(size_t i=0;i<p->count;++i) {
            const auto &x=p->edits[i];
            require((x.replacement||!x.replacement_size) && x.replacement_size<=limit-replacementTotal,
                    "invalid replacement");
            replacementTotal+=x.replacement_size;
            std::string replacement(x.replacement?x.replacement:"",x.replacement_size);
            require(replacement.find('\0')==std::string::npos,"NUL in replacement");
            edits.push_back(dg::make_edit(e.sources,{e.file,x.begin,x.end},std::move(replacement)));
        }
        e.results.push_back({p->id,dg::fix(p->explanation,std::move(edits),
            static_cast<dg::Applicability>(p->applicability)),p->cost});
        return 1;
    } catch(...) {e.invalid=true;return 0;}
}
int discard(void *,const void *,size_t){return 1;}

// A parser insertion is only offered for a diagnostic physically mapped to
// its exact cursor; semantic errors never trigger punctuation guesses.
dg::RepairProvider punctuation_provider() {
    return [](const dg::SourceManager &sources,const dg::Diagnostic &d,size_t remaining){
        rp::RuleBank bank;
        if(!remaining || d.code!="shiba.parser" || !d.primary || !sources.valid(*d.primary)) return std::vector<dg::RepairCandidate>{};
        for(const auto token:{";",")","]","}"}) {
            if(d.message.find("expected '"+std::string(token)+"'")==std::string::npos) continue;
            const auto primary=*d.primary;
            bank.add({std::string("insert-")+token,
                [code=d.code](const auto&,const auto& diag){return diag.code==code;},
                [primary,token](const auto &s,const auto&)->std::optional<dg::FixIt>{
                    auto point=primary;point.end=point.begin;
                    return dg::fix(std::string("insert missing '")+token+"'",
                        {dg::make_edit(s,point,token)},dg::Applicability::MaybeIncorrect);
                },1});
        }
        rp::SearchLimits limits;limits.maximum_results=remaining;
        return bank.propose(sources,d,limits).results;
    };
}

dg::RepairProvider typo_provider(const sh_context &c){
    return [&c](const dg::SourceManager &sources,const dg::Diagnostic &d,size_t remaining){
        if(!remaining || !d.primary || !sources.valid(*d.primary) ||
           d.message.find("undeclared identifier '")==std::string::npos)
            return std::vector<dg::RepairCandidate>{};
        const auto spelling=sources.slice(*d.primary);
        if(spelling.empty() || spelling.size()>128 ||
           d.message.find("'"+std::string(spelling)+"'")==std::string::npos)
            return std::vector<dg::RepairCandidate>{};
        // A physically mapped identifier can be matched against the
        // preserved native scope facts, even after the failed AST is gone.
        std::vector<rp::VisibleName> names;
        std::set<std::string> seen;
        bool scopeKnown=false;
        for(const auto &[id,range]:c.semanticFacts.ranges) {
            if(range.first!=d.primary->begin || range.second!=d.primary->end) continue;
            const auto fact=c.semanticFacts.visibleNames.find(id);
            if(fact==c.semanticFacts.visibleNames.end())continue;
            scopeKnown=true;
            for(const auto &name:fact->second) if(name.size()<=128 && seen.insert(name).second)
                names.push_back({name,firestone::ir::Type{},0});
        }
        // Fallback when no native scope was preserved: simple typed preceding
        // declarations are hypotheses only, never treated as scope proof.
        if(!scopeKnown) {
            const auto prefix=std::string_view(sources.file(d.primary->file).text()).substr(0,d.primary->begin);
            if(prefix.size()>1048576) return std::vector<dg::RepairCandidate>{};
            auto tokens=tokenize(prefix);
            for(size_t i=1;i<tokens.size() && names.size()<4096;++i) {
                if(tokens[i].kind!=ident || tokens[i].s.size()>128 ||
                   !one(tokens[i-1].s,{"int","char","long","short","float","double","bool","_Bool"}) ||
                   !seen.insert(tokens[i].s).second) continue;
                names.push_back({tokens[i].s,firestone::ir::Type{},1});
            }
        }
        rp::SearchLimits limits;limits.maximum_results=remaining;
        auto found=rp::repair_typo(sources,*d.primary,names,{},limits).results;
        for(auto &item:found) item.proposal.explanation=
            std::string(scopeKnown?"visible name: ":"possible preceding declaration: ")+
            item.proposal.edits.front().replacement;
        return found;
    };
}

// No user pipeline, hook, resolver, desugaring pass, or custom semantic
// provider is run from repair. If those participated, replay is unavailable.
// Include/pragma directives also require a reproducible resource snapshot.
dg::ValidationEvidence validate_frontend(const sh_context &c,const dg::SourceManager &before,
                                         const dg::SourceManager &after,const dg::Diagnostic &target,
                                         const std::string &file) {
    const bool customHook=std::any_of(c.hooks.begin(),c.hooks.end(),[](const auto &entry){
        const auto &[key,handler]=entry;
        return handler.fn || !handler.script.empty() || key.first!=SH_BLOCK ||
               !one(key.second,{"Lua","Tcl"});
    });
    const bool customPass=std::any_of(c.passes.begin(),c.passes.end(),[](const auto &entry){
        return !entry.second.empty();
    });
    if(c.language!="c23" || !c.pipeline.empty() || !c.pipelineStages.empty() ||
       !c.pipelineStop.empty() || (c.preparer!="c23"&&!c.no_pp&&!c.repairRawMode) || customHook || customPass ||
       !c.shards.empty() || !c.luaStages.empty() || !c.luaPlugins.empty() || !c.atx.empty() ||
       c.semanticProvider!="c23" || !c.semanticRules.empty() || !c.semanticStages.empty())
        return {dg::ValidationStatus::Unknown,"custom frontend configuration cannot be faithfully replayed without callbacks"};
    const auto &old=before.file(file).text(), &next=after.file(file).text();
    if(next.size()>limit || old.find('#')!=std::string::npos || next.find('#')!=std::string::npos ||
       old.find("%:")!=std::string::npos || next.find("%:")!=std::string::npos)
        return {dg::ValidationStatus::Unknown,"preprocessing resource/directive state is not snapshotted"};
    std::unique_ptr<sh_context,decltype(&sh_free)> fresh(sh_new(),sh_free);
    if(!fresh) return {dg::ValidationStatus::Unknown,"fresh frontend unavailable"};
    fresh->language=c.language; fresh->semanticAnalysis=c.semanticAnalysis;
    fresh->semanticTarget=c.semanticTarget;
    fresh->semanticFacts.abiAlignments=c.semanticFacts.abiAlignments;
    if(!sh_set_policy(fresh.get(),&c.policy))
        return {dg::ValidationStatus::Unknown,"fresh frontend cannot reproduce resource policy"};
    fresh->includes=c.includes;fresh->defines=c.defines;
    fresh->contracts=c.contracts;fresh->childContracts=c.childContracts;
    sh_set_streams(fresh.get(),discard,nullptr,discard,nullptr);
    auto run=[&](const std::string &text){
        if(c.repairRawMode) return sh_parse_c(fresh.get(),text.data(),text.size(),file.c_str());
        // Replay only the built-in frontend up through semantic analysis.
        sh_options opt{};opt.target="ast";opt.format="json";opt.sink="memory";
        opt.no_preprocess=c.no_pp;opt.allow_import=c.imports;
        opt.no_system_includes=c.no_system;opt.no_scripts=1;
        return sh_compile(fresh.get(),text.data(),text.size(),file.c_str(),&opt);
    };
    (void)run(old);
    auto baseline=fresh->diagnostics.engine().diagnostics();
    if(std::none_of(baseline.begin(),baseline.end(),[&](const auto &d){
        if(d.code!=target.code || d.message!=target.message || bool(d.primary)!=bool(target.primary)) return false;
        return !d.primary || (d.primary->file==target.primary->file &&
            d.primary->begin==target.primary->begin && d.primary->end==target.primary->end);
    }))
        return {dg::ValidationStatus::Unknown,"original diagnostic was not reproduced"};
    const auto ok=run(next);
    const auto &current=fresh->diagnostics.engine().diagnostics();
    if(!ok || std::any_of(current.begin(),current.end(),[&](const auto &d){
        return d.severity>=dg::Severity::Error || (d.code==target.code && d.message==target.message);}))
        return {dg::ValidationStatus::Fail,"recompiled candidate still has errors or target diagnostic"};
    if(c.semanticAnalysis && sh_semantic_status(fresh.get())!=SH_SEMANTIC_CHECKED)
        return {dg::ValidationStatus::Unknown,"fresh semantic analysis did not finish"};
    return {dg::ValidationStatus::Pass,"fresh native frontend accepted candidate; not a behavioral proof"};
}
} // namespace

extern "C" {
int sh_repair_add_provider(sh_context *c,const char *name,sh_repair_provider callback,void *user) {
    if(!c||c->running||!name||!*name||!callback)return 0;
    try{return state(*c).providers.emplace(name,ShibaRepairState::Provider{callback,user}).second;}catch(...){return 0;}
}
int sh_repair_add_validator(sh_context *c,const char *name,sh_repair_validator callback,void *user) {
    if(!c||c->running||!name||!*name||!callback)return 0;
    try{return state(*c).validators.emplace(name,ShibaRepairState::Validator{callback,user}).second;}catch(...){return 0;}
}
void sh_repair_clear_results(sh_context *c) {
    if(!c||!c->repairState||c->repairState->generating)return;
    auto &s=*c->repairState;s.report={};s.snapshot={};s.file.clear();s.preview.clear();
}
int sh_repair_generate(sh_context *c,size_t index,const sh_repair_limits *limits,sh_repair_summary *summary) {
    if(!c||c->running||c->diagnostics.notifying())return 0;
    try {
        Running guard(*c);
        auto &s=state(*c);sh_repair_clear_results(c);
        const auto &reports=c->diagnostics.engine().diagnostics();
        if(index>=reports.size())return 0;
        s.snapshot=c->diagnostics.sources();s.file=c->diagnostics.file();
        s.semanticRevision=c->semanticRevision;
        if(!s.snapshot.contains(s.file))return 0;
        const auto diagnostic=reports[index];
        dg::RepairEngine engine;
        // The C API exposes offsets and previews for the translation's main
        // file only; never return a transaction touching any other file.
        auto main_file_only=[&s](dg::RepairProvider provider) -> dg::RepairProvider {
            return [provider=std::move(provider),&s](const auto &sources,const auto &d,size_t remaining) {
                auto candidates=provider(sources,d,remaining);
                std::erase_if(candidates,[&s](const auto &candidate) {
                    return std::any_of(candidate.proposal.edits.begin(),candidate.proposal.edits.end(),
                        [&s](const auto &edit){return edit.span.file!=s.file;});
                });
                return candidates;
            };
        };
        engine.add_provider("builtin-fix",main_file_only(dg::diagnostic_fix_provider()));
        // These guesses depend on C syntax and names. Other profiles attach
        // their own source edits and providers to the common repair engine.
        if (c->language == "c23") {
            engine.add_provider("builtin-punctuation",main_file_only(punctuation_provider()));
            engine.add_provider("builtin-typo",main_file_only(typo_provider(*c)));
        }
        for(auto [name,provider]:s.providers)engine.add_provider("custom:"+name,
            [provider,&s](const auto &sources,const auto &d,size_t remaining){
                auto req=request(sources,s.file,d);Emitter emitter{sources,s.file,remaining,{},false};
                if(!provider.callback(provider.user,&req,remaining,emit,&emitter)||emitter.invalid)
                    throw std::runtime_error("repair provider failed or emitted malformed proposal");
                return std::move(emitter.results);
            });
        const bool extra_passes=std::any_of(c->passes.begin(),c->passes.end(),[](const auto& entry) {
            return entry.first!=SH_ADAPT && !entry.second.empty();
        });
        // An explicitly registered language reference validator may validate
        // raw non-C input. For additional preparation/analysis/rewrites keep
        // conservative unknown native replay evidence.
        if(c->language=="c23" || s.validators.empty() || !c->no_pp ||
           !c->pipeline.empty() || extra_passes || !c->semanticRules.empty() ||
           !c->shards.empty() || !c->luaStages.empty() || !c->luaPlugins.empty())
            engine.add_validator("native-frontend",[&](const auto &before,const auto &after,const auto &d,const auto&){
                return validate_frontend(*c,before,after,d,s.file);
            });
        for(auto [name,validator]:s.validators)engine.add_validator("custom:"+name,
            [validator,&s](const auto &before,const auto &after,const auto &d,const auto&){
                auto req=request(before,s.file,d);const auto &text=after.file(s.file).text();
                auto result=validator.callback(validator.user,&req,text.data(),text.size());
                return dg::ValidationEvidence{
                    result==SH_REPAIR_PASS?dg::ValidationStatus::Pass:result==SH_REPAIR_FAIL?
                    dg::ValidationStatus::Fail:dg::ValidationStatus::Unknown,"custom validator"};
            });
        dg::RepairLimits bound;
        if(limits){bound.maximum_candidates=std::min(limits->max_candidates,candidateCap);
            bound.maximum_validation_calls=std::min(limits->max_validation_calls,validationCap);}
        struct ReportGuard {
            ShibaRepairState &state;
            explicit ReportGuard(ShibaRepairState &s):state(s){state.generating=true;}
            ~ReportGuard(){state.generating=false;}
        } reportGuard(s);
        s.report=engine.repair(s.snapshot,diagnostic,bound);
        if(summary)*summary={s.report.candidates.size(),s.report.validation_calls,s.report.provider_issues.size(),
            s.report.candidate_limit_reached,s.report.validation_limit_reached};
        return 1;
    }catch(...){sh_repair_clear_results(c);return 0;}
}
size_t sh_repair_count(const sh_context *c){return c&&same_snapshot(*c)?c->repairState->report.candidates.size():0;}
int sh_repair_get(const sh_context *c,size_t index,sh_repair_view *view){
    if(!view||index>=sh_repair_count(c))return 0;
    const auto &e=c->repairState->report.candidates[index];
    *view={e.candidate.id.c_str(),e.provider.c_str(),e.candidate.proposal.explanation.c_str(),
        static_cast<sh_repair_state>(e.state),static_cast<sh_repair_applicability>(e.candidate.proposal.applicability),
        e.candidate.cost,e.candidate.proposal.edits.size(),e.validation.size()};return 1;
}
int sh_repair_edit_at(const sh_context *c,size_t index,size_t edit,sh_repair_edit *view){
    if(!view||index>=sh_repair_count(c))return 0;
    const auto &edits=c->repairState->report.candidates[index].candidate.proposal.edits;
    if(edit>=edits.size())return 0;
    const auto &e=edits[edit];*view={e.span.begin,e.span.end,e.replacement.data(),e.replacement.size()};return 1;
}
int sh_repair_evidence_at(const sh_context *c,size_t index,size_t evidence,sh_repair_evidence *view){
    if(!view||index>=sh_repair_count(c))return 0;
    const auto &steps=c->repairState->report.candidates[index].validation;
    if(evidence>=steps.size())return 0;
    const auto &step=steps[evidence];*view={step.name.c_str(),step.evidence.explanation.c_str(),
        static_cast<sh_repair_verdict>(step.evidence.status)};return 1;
}
int sh_repair_issue_at(const sh_context *c,size_t index,const char **provider,const char **message){
    if(!c||!provider||!message||!same_snapshot(*c)||index>=c->repairState->report.provider_issues.size())return 0;
    const auto &issue=c->repairState->report.provider_issues[index];*provider=issue.provider.c_str();*message=issue.message.c_str();return 1;
}
const char *sh_repair_preview(sh_context *c,size_t index,size_t *size){
    if(size)*size=0;
    if(!c||c->running||index>=sh_repair_count(c))return nullptr;
    try{
        auto &s=*c->repairState;
        const auto &proposal=s.report.candidates[index].candidate.proposal;
        auto edited=dg::preview_fix(c->diagnostics.sources(),proposal);
        if(!edited||proposal.applicability==dg::Applicability::HasPlaceholders)return nullptr;
        s.preview=edited.sources->file(s.file).text();if(size)*size=s.preview.size();return s.preview.c_str();
    }catch(...){return nullptr;}
}
}
