#include "semantic.hpp"
#include "shiba30_features.h"
#include "tokens.hpp"
#include <cstdio>

namespace {
bool available(const sh_context *c) {
    return c && c->trees[SH_AST].root != SH_NONE &&
        (c->semanticPublishing || c->semanticState == SH_SEMANTIC_CHECKED ||
         c->semanticState == SH_SEMANTIC_INCOMPLETE || c->semanticState == SH_SEMANTIC_INVALID);
}
template<typename F> int configureSemantic(sh_context *c, F f) {
    return c && c->protect([&]{
        require(!c->running && !c->diagnostics.notifying(), "semantic configuration locked");
        c->error.clear();
        f();
        c->invalidateSemantics();
    });
}
struct PublishingGuard {
    sh_context &c;
    explicit PublishingGuard(sh_context& ctx):c(ctx) { c.semanticPublishing=true; }
    ~PublishingGuard() { c.semanticPublishing=false; }
};
bool valid_state(sh_semantic_state v) {
    return v == SH_SEMANTIC_CHECKED || v == SH_SEMANTIC_INVALID || v == SH_SEMANTIC_INCOMPLETE;
}
}

void sh_context::resetSemantics() {
    invalidateIRVerification();
    auto alignmentPolicy = semanticFacts.abiAlignments;
    auto representations = semanticFacts.representations;
    semanticFacts = {};
    semanticFacts.target = semanticTarget;
    semanticFacts.abiAlignments = alignmentPolicy;
    semanticFacts.representations = representations;
    semanticState = SH_SEMANTIC_NOT_RUN;
    semanticHardError = semanticPublishing = semanticDesugared = false;
    ++semanticRevision;
}
void sh_context::reportFailure() noexcept {
    try {
        if (diagnostics.has_errors()) return;
        const char* code = stage == idle || stage == input ?
            (stage == input && !no_pp ? "shiba.preprocess" : "shiba.input") :
            stage == prepared ? "shiba.parser" :
            (semanticState == SH_SEMANTIC_INVALID ? "shiba.semantic" : "shiba.pipeline");
        diagnostics.report(code, SH_DIAG_ERROR, error.empty() ? "translation failed" : error);
    } catch (...) {}
}
// A byte-identical input is trivially mapped. Otherwise accept only an
// identity token sequence with no directives, macro definitions or line
// splicing. Never guess a physical range for included/generated tokens.
std::optional<ShibaDiagnostics::Span> sh_context::originalSpan(size_t begin,size_t end) const {
    if(begin>end || end>source.size())return {};
    if(source==original)return std::pair{begin,end};
    if(customPrepared)return preparedSpan(begin,end);
    if(language!="c23")return {};
    if(!defines.empty() || original.find('#')!=string::npos ||
       original.find('\\')!=string::npos)return {};
    try {
        auto prepared=tokenize(source), physical=tokenize(original);
        if(prepared.size()!=physical.size())return {};
        for(size_t i=0;i<prepared.size();++i)
            if(prepared[i].s!=physical[i].s || prepared[i].kind!=physical[i].kind)return {};
        if(begin==end && begin==source.size())return std::pair{original.size(),original.size()};
        std::optional<size_t> first,last;
        for(size_t i=0;i<prepared.size();++i) {
            if(prepared[i].begin==begin)first=physical[i].begin;
            if(prepared[i].end==end)last=physical[i].end;
        }
        if(begin==end && first)return std::pair{*first,*first};
        if(first&&last&&*first<=*last)return std::pair{*first,*last};
    }catch(...){}
    return {};
}
void sh_context::emitSemantic(sh_id id, const char *code, const char *message, bool warning) {
    std::optional<ShibaDiagnostics::Span> span;
    const char *name = file.c_str();
    size_t line = 0;
    if (id != SH_NONE) {
        const auto &n = trees[SH_AST].nodes.at(id);
        sh_location(this, n.begin, &name, &line);
        span=originalSpan(n.begin,n.end);
        if(span) semanticFacts.ranges[id]=*span;
    }
    if (!warning) semanticHardError=true;
    require(diagnostics.report(code, warning ? SH_DIAG_WARNING : SH_DIAG_ERROR, message,
                                span,name,line,true), "diagnostic reporting failed");
    if (warning) {
        auto text = string(name) + ":" + std::to_string(line) + ": warning: " + message + "\n";
        if (stderrWriter)
            check(stderrWriter(stderrUser, text.data(), text.size()), "stderr write failed");
        else std::fwrite(text.data(), 1, text.size(), stderr);
    }
}
void sh_context::analyzeC23() {
    const auto &tree = trees[SH_AST];
    auto constraint = [&](sh_id id, string_view message) {
        const auto text=string(message);
        const char* code = "shiba.semantic";
        if (message.find("undeclared identifier") != string_view::npos ||
            message.find("unresolved identifier") != string_view::npos)
            code = "shiba.semantic.unresolved";
        emitSemantic(id, code, text.c_str(), false);
        throw std::runtime_error(diagnostics.last_error());
    };
    auto warning = [&](sh_id id, string_view message) {
        emitSemantic(id,"shiba.semantic.warning",string(message).c_str(),true);
    };
    auto service = [&](sh_semantic_stage slot, auto builtin) {
        auto it=semanticStages.find(slot);
        if(it==semanticStages.end())builtin();
        else {
            auto result=it->second.fn(this,it->second.user);
            require(valid_state(result),"semantic service returned invalid status");
            check(error.empty(),"semantic service failed");
            if(result==SH_SEMANTIC_INCOMPLETE)semanticFacts.incomplete=true;
            if(result==SH_SEMANTIC_INVALID && !diagnostics.has_errors())
                emitSemantic(SH_NONE,"shiba.semantic","semantic service rejected translation",false);
        }
        require(!semanticHardError && !diagnostics.has_errors(),diagnostics.last_error());
    };
    service(SH_SEMANTIC_BIND_TYPES,[&]{sh_semantic_types(tree,constraint,warning,semanticFacts);});
    service(SH_SEMANTIC_CONTROL,[&]{sh_semantic_control(tree,constraint,semanticFacts);});
    service(SH_SEMANTIC_CONSTANTS,[&]{sh_semantic_constants(tree,constraint,semanticFacts);});
    service(SH_SEMANTIC_FLOW,[&]{sh_semantic_flow(tree,warning,semanticFacts);});
}
void sh_context::analyzeSelected() {
    require(semanticProvider != "none", "no semantic model selected");
    require(semanticProvider != "c23" || sh_has_capability("language.c23"), "C23 semantic model unavailable");
    if (semanticState == SH_SEMANTIC_CHECKED || semanticState == SH_SEMANTIC_INCOMPLETE) {
        if (semanticHardError || diagnostics.has_errors()) {
            semanticState=SH_SEMANTIC_INVALID;
            throw std::runtime_error(diagnostics.last_error());
        }
        return;
    }
    require(trees[SH_AST].root != SH_NONE, "no AST to analyze");
    if (semanticProvider == "c23") {
        require(language == "c23", "C23 semantic analysis requires the built-in C23 parser");
        // Run extension desugaring only once per translation; revalidation
        // after a transformation checks the resulting tree, not the hooks again.
        if (!semanticDesugared) { desugar(); semanticDesugared=true; }
        else checkDesugared();
    } else if (!semanticDesugared) {
        // Non-C providers also participate in the language-neutral desugar
        // phase, but must not be checked against C23 node conventions.
        passesFor(SH_DESUGAR);
        semanticDesugared=true;
    }
    validate();
    auto alignmentPolicy = semanticFacts.abiAlignments;
    auto representations = semanticFacts.representations;
    semanticFacts = {};
    semanticFacts.target = semanticTarget;
    semanticFacts.abiAlignments = alignmentPolicy;
    semanticFacts.representations = representations;
    for (sh_id i=0; i<trees[SH_AST].nodes.size(); ++i) {
        const auto& n = trees[SH_AST].nodes[i];
        semanticFacts.ranges.emplace(i,std::pair{n.begin,n.end});
    }
    semanticHardError=false;
    // A report from an earlier AST revision may no longer be valid. The
    // diagnostic engine handles removal of semantic reports on reanalysis.
    if (semanticState == SH_SEMANTIC_STALE || semanticState == SH_SEMANTIC_INVALID) diagnostics.clear_semantic_reports();
    semanticState = SH_SEMANTIC_NOT_RUN;
    try {
        PublishingGuard guard(*this);
        sh_semantic_state result = SH_SEMANTIC_CHECKED;
        if (semanticProvider == "c23") { analyzeC23(); if(semanticFacts.incomplete)result=SH_SEMANTIC_INCOMPLETE; }
        else {
            const auto &provider=semanticProviders.at(semanticProvider);
            result=provider.fn(this,provider.user);
            require(valid_state(result), "semantic provider returned invalid status");
        }
        check(error.empty(), "semantic provider failed");
        for (const auto& entry:semanticRules) {
            if (result == SH_SEMANTIC_INVALID || semanticHardError) break;
            auto next=entry.second.fn(this,entry.second.user);
            require(valid_state(next), "semantic rule returned invalid status: "+entry.first);
            check(error.empty(), "semantic rule failed");
            if(next==SH_SEMANTIC_INVALID || (next==SH_SEMANTIC_INCOMPLETE && result==SH_SEMANTIC_CHECKED))
                result=next;
        }
        if (semanticHardError || diagnostics.has_errors() || result == SH_SEMANTIC_INVALID) {
            if (!diagnostics.has_errors())
                emitSemantic(SH_NONE,"shiba.semantic","semantic provider rejected the translation",false);
            throw std::runtime_error(diagnostics.last_error());
        }
        semanticState=result;
    } catch (...) { semanticState=SH_SEMANTIC_INVALID; throw; }
}

extern "C" {
int sh_semantic_set_target(sh_context *c,const sh_semantic_target *t) {
    return configureSemantic(c,[&]{
        require(t && t->char_bits >= 8 && t->char_bits <= 64 &&
                t->short_bits >= t->char_bits && t->int_bits >= t->short_bits &&
                t->long_bits >= t->int_bits && t->long_long_bits >= t->long_bits &&
                t->long_long_bits <= 64 && t->pointer_bits >= t->char_bits &&
                t->pointer_bits <= 64 && (t->char_is_signed==0 || t->char_is_signed==1) &&
                t->short_bits%t->char_bits==0 && t->int_bits%t->char_bits==0 &&
                t->long_bits%t->char_bits==0 && t->long_long_bits%t->char_bits==0 &&
                t->pointer_bits%t->char_bits==0,"invalid semantic target profile");
        c->semanticTarget=*t;
        c->semanticFacts.abiAlignments={};
        c->semanticFacts.representations={};
    });
}
int sh_semantic_get_target(const sh_context *c,sh_semantic_target *t) {
    if(!c||!t)return 0; *t=c->semanticTarget;return 1;
}
int sh_semantic_set_alignments(sh_context *c,const sh_semantic_alignments *a) {
    return configureSemantic(c,[&]{
        require(a,"missing semantic alignment policy");
        const size_t values[]={a->bool_alignment,a->short_alignment,a->int_alignment,
            a->long_alignment,a->long_long_alignment,a->data_pointer_alignment,
            a->function_pointer_alignment,a->float_alignment,a->double_alignment,a->long_double_alignment};
        for(auto n:values) require(!n || (n&(n-1))==0,"alignment must be zero or a power of two");
        c->semanticFacts.abiAlignments=*a;
    });
}
int sh_semantic_get_alignments(const sh_context *c,sh_semantic_alignments *a) {
    if(!c||!a)return 0; *a=c->semanticFacts.abiAlignments;return 1;
}
int sh_c23_set_representations(sh_context *c,const sh_c23_representations *p) {
    return configureSemantic(c,[&]{
        require(p && p->size_t_rank>=SH_C23_SIZE_T_UNKNOWN &&
                p->size_t_rank<=SH_C23_SIZE_T_ULLONG &&
                p->record_policy>=SH_C23_RECORD_UNKNOWN && p->record_policy<=SH_C23_RECORD_NATURAL,
                "invalid C23 representation policy");
        c->semanticFacts.representations=*p;
    });
}
int sh_c23_get_representations(const sh_context *c,sh_c23_representations *p) {
    if(!c||!p)return 0; *p=c->semanticFacts.representations;return 1;
}
sh_c23_type_id sh_c23_type_for_node(const sh_context *c,sh_id id) {
    if(!available(c)) return SH_C23_TYPE_NONE;
    auto it=c->semanticFacts.c23NodeTypes.find(id);
    return it==c->semanticFacts.c23NodeTypes.end()?SH_C23_TYPE_NONE:it->second;
}
size_t sh_c23_type_count(const sh_context *c) {
    return available(c)?c->semanticFacts.c23Types.size():0;
}
int sh_c23_type_at(const sh_context *c,sh_c23_type_id id,sh_c23_type_info *out) {
    if(!available(c)||!out||id>=c->semanticFacts.c23Types.size())return 0;
    const auto &t=c->semanticFacts.c23Types[id];
    *out=t.info;out->spelling=t.spelling.c_str();out->tag=t.tag.c_str();return 1;
}
sh_c23_type_id sh_c23_type_parameter(const sh_context *c,sh_c23_type_id id,size_t index) {
    if(!available(c)||id>=c->semanticFacts.c23Types.size())return SH_C23_TYPE_NONE;
    const auto &t=c->semanticFacts.c23Types[id];
    return index<t.parameters.size()?t.parameters[index]:SH_C23_TYPE_NONE;
}
int sh_c23_type_member(const sh_context *c,sh_c23_type_id id,size_t index,sh_c23_member_info *out) {
    if(!available(c)||!out||id>=c->semanticFacts.c23Types.size())return 0;
    const auto &t=c->semanticFacts.c23Types[id];
    if(index>=t.members.size())return 0;
    *out=t.members[index].info;out->name=t.members[index].name.c_str();return 1;
}
int sh_c23_layout_at(const sh_context *c,sh_id id,sh_c23_layout *out) {
    if(!available(c)||!out)return 0;
    const auto it=c->semanticFacts.c23Layouts.find(id);
    if(it==c->semanticFacts.c23Layouts.end())return 0;
    *out=it->second;return 1;
}
sh_c23_value_category sh_c23_value_at(const sh_context *c,sh_id id,int *bitField) {
    if(bitField)*bitField=0;
    if(!available(c))return SH_C23_LVALUE_UNKNOWN;
    const auto it=c->semanticFacts.c23Values.find(id);
    if(it==c->semanticFacts.c23Values.end())return SH_C23_LVALUE_UNKNOWN;
    if(bitField)*bitField=it->second.second;
    return it->second.first;
}
int sh_c23_declaration_at(const sh_context *c,sh_id id,sh_c23_declaration_info *out) {
    if(!available(c)||!out)return 0;
    const auto it=c->semanticFacts.c23Declarations.find(id);
    if(it==c->semanticFacts.c23Declarations.end())return 0;
    *out=it->second;return 1;
}
int sh_semantic_register(sh_context *c,const char *name,sh_semantic_provider fn,void *user) {
    return configureSemantic(c,[&]{
        require(name && *name && string_view(name)!="c23" && string_view(name)!="none" && fn,"invalid semantic model");
        require(c->semanticProviders.emplace(name,SemRegistration{fn,user}).second,"duplicate semantic model");
    });
}
int sh_semantic_select(sh_context *c,const char *name) {
    return configureSemantic(c,[&]{
        require(name && (string_view(name)=="c23" || string_view(name)=="none" ||
                         c->semanticProviders.contains(name)),"unknown semantic model");
        require(string_view(name)!="c23" || sh_has_capability("language.c23"),"C23 semantic model unavailable");
        c->semanticProvider=name; c->semanticAnalysis=string_view(name)!="none";
    });
}
const char *sh_semantic_selected(const sh_context *c) {return c?c->semanticProvider.c_str():nullptr;}
int sh_semantic_add_rule(sh_context *c,const char *name,sh_semantic_provider fn,void *user) {
    return configureSemantic(c,[&]{
        require(name&&*name&&fn,"invalid semantic rule");
        require(std::none_of(c->semanticRules.begin(),c->semanticRules.end(),[&](auto &e){return e.first==name;}),"duplicate semantic rule");
        c->semanticRules.emplace_back(name,SemRegistration{fn,user});
    });
}
int sh_semantic_remove_rule(sh_context *c,const char *name) {
    return configureSemantic(c,[&]{
        require(name,"invalid semantic rule");
        auto it=std::find_if(c->semanticRules.begin(),c->semanticRules.end(),[&](auto &e){return e.first==name;});
        require(it!=c->semanticRules.end(),"unknown semantic rule");c->semanticRules.erase(it);
    });
}
int sh_semantic_set_stage(sh_context *c,sh_semantic_stage stage,sh_semantic_provider fn,void *user) {
    return configureSemantic(c,[&]{
        require(stage==SH_SEMANTIC_BIND_TYPES || stage==SH_SEMANTIC_CONTROL ||
            stage==SH_SEMANTIC_CONSTANTS || stage==SH_SEMANTIC_FLOW,"invalid semantic stage");
        if(fn)c->semanticStages.insert_or_assign(stage,SemRegistration{fn,user});
        else c->semanticStages.erase(stage);
    });
}
int sh_semantic_analyze(sh_context *c) {
    if(!c||c->running||c->diagnostics.notifying())return 0;
    c->running=true;
    c->error.clear();
    int ok=c->protect([&]{c->analyzeSelected();});
    if(!ok)c->reportFailure();
    c->running=false;
    return ok;
}
sh_semantic_state sh_semantic_status(const sh_context *c){return c?c->semanticState:SH_SEMANTIC_NOT_RUN;}
uint64_t sh_semantic_revision(const sh_context *c){return c?c->semanticRevision:0;}
int sh_semantic_type_at(const sh_context *c,sh_id id,sh_semantic_type *t) {
    if(!available(c)||!t)return 0;
    auto it=c->semanticFacts.types.find(id);
    if(it==c->semanticFacts.types.end())return 0;
    const auto& x=it->second;
    *t={x.spelling.c_str(),x.pointers,x.isUnsigned,x.readOnly,x.extent.has_value(),x.extent.value_or(0)};
    return 1;
}
sh_id sh_semantic_declaration(const sh_context *c,sh_id id) {
    if(!available(c))return SH_NONE;
    auto it=c->semanticFacts.declarations.find(id);
    return it==c->semanticFacts.declarations.end()?SH_NONE:it->second;
}
size_t sh_semantic_visible_count(const sh_context *c,sh_id id) {
    if(!available(c))return 0;
    auto it=c->semanticFacts.visibleNames.find(id);return it==c->semanticFacts.visibleNames.end()?0:it->second.size();
}
const char* sh_semantic_visible_at(const sh_context *c,sh_id id,size_t index) {
    if(!available(c))return nullptr;
    auto it=c->semanticFacts.visibleNames.find(id);
    return it==c->semanticFacts.visibleNames.end()||index>=it->second.size()?nullptr:it->second[index].c_str();
}
int sh_semantic_publish_type(sh_context *c,sh_id id,const sh_semantic_type *t) {
    return c&&c->protect([&]{
        require(c->semanticPublishing && id<sh_count(c,SH_AST)&&t&&t->spelling&&*t->spelling,"invalid semantic type publication");
        c->semanticFacts.types[id]={t->spelling,t->pointers,t->is_unsigned!=0,t->read_only!=0,
                                    t->has_extent?std::optional<size_t>(t->extent):std::nullopt};
    });
}
int sh_semantic_publish_declaration(sh_context *c,sh_id id,sh_id declaration) {
    return c&&c->protect([&]{
        require(c->semanticPublishing && id<sh_count(c,SH_AST)&&declaration<sh_count(c,SH_AST),"invalid semantic binding publication");
        c->semanticFacts.declarations[id]=declaration;
    });
}
int sh_semantic_publish_visible(sh_context *c,sh_id id,const char *name) {
    return c&&c->protect([&]{
        require(c->semanticPublishing && id<sh_count(c,SH_AST)&&name&&*name,"invalid visible name");
        auto& names=c->semanticFacts.visibleNames[id];
        if(std::find(names.begin(),names.end(),name)==names.end())names.emplace_back(name);
    });
}
int sh_semantic_emit(sh_context *c,sh_id id,const char *code,const char *msg,int warning) {
    return c&&c->protect([&]{
        require(c->running && !c->diagnostics.notifying() && c->trees[SH_AST].root!=SH_NONE &&
            (id==SH_NONE || id<sh_count(c,SH_AST)) && code&&*code&&msg,"invalid semantic diagnostic");
        c->emitSemantic(id,code,msg,warning!=0);
    });
}
}
