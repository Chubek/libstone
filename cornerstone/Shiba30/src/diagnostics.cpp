#include "internal.hpp"
#include "diagnostics.hpp"
#include <firestone/libdiag/DiagnosticRenderer.hpp>
#include <firestone/libdiag/JsonRenderer.hpp>
#include <cstring>
#include <iterator>
#include <type_traits>

namespace {
namespace diag = firestone::diag;
std::optional<diag::Severity> severity(sh_diag_severity s) {
    std::underlying_type_t<sh_diag_severity> raw;
    std::memcpy(&raw,&s,sizeof raw);
    if(raw<SH_DIAG_INFO || raw>SH_DIAG_FATAL) return {};
    return static_cast<diag::Severity>(raw);
}
sh_diag_descriptor descriptor_view(const diag::DiagnosticDescriptor& d) {
    return {d.code.c_str(),d.title.c_str(),d.category.c_str(),d.documentation.c_str(),static_cast<sh_diag_severity>(d.default_severity)};
}
const sh_diag_descriptor builtin[] = {
    {"shiba.input", "Invalid input", "frontend", "Input or translation setup failed", SH_DIAG_ERROR},
    {"shiba.preprocess", "Preprocessing failed", "preprocessor", "The source could not be prepared", SH_DIAG_ERROR},
    {"shiba.preprocess.warning", "Preprocessor warning", "preprocessor", "Warning during preprocessing", SH_DIAG_WARNING},
    {"shiba.parser", "Parsing failed", "parser", "The source does not match the grammar", SH_DIAG_ERROR},
    {"shiba.semantic", "C23 constraint violation", "semantics", "A semantic constraint was violated", SH_DIAG_ERROR},
    {"shiba.semantic.unresolved", "Unresolved identifier", "semantics", "An identifier could not be resolved in its scope", SH_DIAG_ERROR},
    {"shiba.semantic.warning", "Static analysis warning", "semantics", "A potential defect was identified", SH_DIAG_WARNING},
    {"shiba.pipeline", "Pipeline failed", "pipeline", "A compilation stage failed", SH_DIAG_ERROR},
    {"shiba.callback", "Callback failed", "extension", "An extension reported a failure", SH_DIAG_ERROR},
    {"shiba.internal", "Internal compiler error", "compiler", "An unexpected compiler failure occurred", SH_DIAG_FATAL}
};
bool semantic_code(const std::string& code) {
    return code=="shiba.semantic" || code.rfind("shiba.semantic.",0)==0;
}
// With args==nullptr only validate the placeholder grammar.
std::optional<std::string> substitute(const std::string& input,const std::vector<std::string>* args) {
    std::string out;
    for(size_t i=0;i<input.size();) {
        char c=input[i++];
        if(c!='{'&&c!='}') {if(args){if(out.size()==65536)return {};out+=c;}continue;}
        if(i<input.size()&&input[i]==c){++i;if(args){if(out.size()==65536)return {};out+=c;}continue;}
        if(c=='}'||i==input.size()||input[i]<'0'||input[i]>'9')return {};
        size_t index=0;
        while(i<input.size()&&input[i]>='0'&&input[i]<='9') {
            index=index*10+size_t(input[i++]-'0');if(index>=64)return {};
        }
        if(i==input.size()||input[i++]!='}')return {};
        if(args){if(index>=args->size()||(*args)[index].size()>65536-out.size())return {};out+=(*args)[index];}
        if(out.size()>65536)return {};
    }
    if(out.size()>65536)return {};
    return out;
}
// Copy and verify all structured detail before a diagnostic is emitted.
// Aggregate budgets bound untrusted host-provided arrays/replacement sizes.
struct DetailBuilder {
    const diag::SourceManager& sources;
    const std::string& file;
    size_t items=0, bytes=0;
    bool budget(size_t count,const void* data) {
        if(count>128-items || (count&&!data))return false;
        items+=count;return true;
    }
    std::string text(const char* value) {
        if(!value||!*value)throw std::invalid_argument("empty diagnostic detail");
        size_t n=std::strlen(value);if(n>1048576-bytes)throw std::invalid_argument("diagnostic detail budget");
        bytes+=n;return std::string(value,n);
    }
    diag::SourceSpan span(size_t begin,size_t end) {
        diag::SourceSpan result{file,begin,end};if(!sources.valid(result))throw std::invalid_argument("invalid detail span");return result;
    }
    diag::FixIt fix(const sh_diag_fix& f) {
        std::underlying_type_t<sh_diag_applicability> raw;
        std::memcpy(&raw,&f.applicability,sizeof raw);
        if(raw<SH_DIAG_UNSPECIFIED||raw>SH_DIAG_MACHINE_APPLICABLE||!f.edit_count||!budget(f.edit_count,f.edits))
            throw std::invalid_argument("invalid fix descriptor");
        auto explanation=text(f.explanation);diag::TextEdits edits;
        for(size_t i=0;i<f.edit_count;++i){const auto& e=f.edits[i];
            if((e.replacement_size&&!e.replacement)||e.replacement_size>1048576-bytes)throw std::invalid_argument("invalid replacement");
            bytes+=e.replacement_size;
            edits.push_back(diag::make_edit(sources,span(e.begin,e.end),std::string(e.replacement?e.replacement:"",e.replacement_size)));
        }
        auto result=diag::fix(std::move(explanation),std::move(edits),static_cast<diag::Applicability>(raw));
        if(!diag::preview_fix(sources,result))throw std::invalid_argument("invalid or conflicting edit set");
        return result;
    }
    void attach(diag::Diagnostic& d,const sh_diag_details& detail) {
        if(!budget(detail.information_count,detail.information)||!budget(detail.label_count,detail.labels)||
           !budget(detail.fix_count,detail.fixes)||!budget(detail.suggestion_count,detail.suggestions))throw std::invalid_argument("invalid detail array");
        for(size_t i=0;i<detail.information_count;++i){const auto& x=detail.information[i];
            if(x.has_span!=0&&x.has_span!=1)throw std::invalid_argument("invalid detail span flag");
            auto location=x.has_span?std::optional<diag::SourceSpan>{span(x.begin,x.end)}:std::nullopt;
            d.info(diag::info(text(x.message),std::move(location)));}
        for(size_t i=0;i<detail.label_count;++i){const auto& x=detail.labels[i];d.label(span(x.begin,x.end),text(x.message));}
        for(size_t i=0;i<detail.fix_count;++i)d.fix(fix(detail.fixes[i]));
        for(size_t i=0;i<detail.suggestion_count;++i){const auto& x=detail.suggestions[i];
            if(!budget(x.alternative_count,x.alternatives))throw std::invalid_argument("invalid alternatives");
            std::vector<diag::FixIt> alternatives;
            for(size_t j=0;j<x.alternative_count;++j)alternatives.push_back(fix(x.alternatives[j]));
            d.suggest(diag::suggest(text(x.explanation),std::move(alternatives)));}
    }
};
struct Guard { bool& locked; bool old; explicit Guard(bool& l):locked(l),old(std::exchange(l,true)){} ~Guard(){locked=old;} };
}
ShibaDiagnostics::ShibaDiagnostics() { for (const auto& d:builtin) register_descriptor(d); }
void ShibaDiagnostics::clear_reports() noexcept {
    if (notifying_) return;
    engine_.clear(); logical_.clear(); last_error_.clear(); hard_errors_.clear(); error_sequence_=0; hard_error_=false;
}
void ShibaDiagnostics::clear_semantic_reports() {
    if(notifying_)return;
    auto fresh=engine_;fresh.clear();std::vector<Logical> kept;
    // Existing entries have already passed policy. Keep them unchanged even
    // if a client modified policy since their publication.
    diag::DiagnosticPolicy unfiltered;unfiltered.deduplicate=false;
    unfiltered.maximum_reports=engine_.diagnostics().size();fresh.set_policy(unfiltered);
    kept.reserve(logical_.size());
    for(size_t i=0;i<engine_.diagnostics().size();++i) if(!logical_.at(i).semantic) {
        if(fresh.emit(engine_.diagnostics()[i])==diag::EmitResult::Accepted)kept.push_back(logical_.at(i));
    }
    fresh.set_policy(engine_.policy());engine_=std::move(fresh);logical_=std::move(kept);
    for(auto i=hard_errors_.begin();i!=hard_errors_.end();)if(i->first.second)i=hard_errors_.erase(i);else ++i;
    hard_error_=!hard_errors_.empty();last_error_.clear();size_t latest=0;
    for(const auto& item:hard_errors_)if(item.second.first>=latest){latest=item.second.first;last_error_=item.second.second;}
}
void ShibaDiagnostics::reset(std::string file,std::string original) {
    if(notifying_) throw std::logic_error("diagnostics locked during consumer callback");
    if(file.empty()) file="<input>";
    diag::SourceManager fresh;
    fresh.add(file,std::move(original));
    sources_.swap(fresh); file_=std::move(file); clear_reports();
}
bool ShibaDiagnostics::report(const std::string& code,sh_diag_severity level,const std::string& message,
                             std::optional<Span> span,std::string logical_file,size_t logical_line,bool semantic,const sh_diag_details* details) noexcept {
    if(notifying_) return false;
    auto kind=severity(level); if(!kind || code.empty()) return false;
    semantic=semantic || semantic_code(code);
    if(*kind>=diag::Severity::Error && !details) hard_error_=true;
    try {
        std::optional<diag::SourceSpan> physical;
        if(span && !file_.empty()) {
            diag::SourceSpan candidate{file_,span->first,span->second};
            if(sources_.valid(candidate)) physical=std::move(candidate);
        }
        auto desc=engine_.registry().find(code);
        auto text=message.empty()?expand_message(code,{}).value_or(desc?desc->title:code):message;
        diag::Diagnostic record(code,*kind,text,physical);
        if(details) DetailBuilder{sources_,file_}.attach(record,*details);
        if(!logical_file.empty()||logical_line) record.origin({"logical-source",{logical_file+(logical_line?":"+std::to_string(logical_line):""),{}}});
        // Classification normally applies the minimum-severity filter as well.
        // Determine the effective severity before that filter so a promoted
        // warning remains an error even when presentation suppresses it.
        auto error_policy=engine_.policy();
        error_policy.minimum=diag::Severity::Info;
        auto classified=error_policy.classify(record);
        if(*kind>=diag::Severity::Error || (classified&&*classified>=diag::Severity::Error)) {
            hard_error_=true;
            last_error_=logical_file.empty()?std::string{}:logical_file+(logical_line?":"+std::to_string(logical_line):"")+": ";
            if(last_error_.empty() && physical) last_error_=diag::render_location(sources_,*physical)+": ";
            last_error_+=((*kind==diag::Severity::Fatal || (classified && *classified==diag::Severity::Fatal))?"fatal: ":"error: ");
            last_error_+=text;
            hard_errors_[{code,semantic}]={++error_sequence_,last_error_};
        }
        // Preallocate parallel metadata before emitting; accepted reports and
        // logical locations remain index-aligned even on allocation failures.
        logical_.reserve(logical_.size()+1);
        Logical logical{std::move(logical_file),logical_line,semantic};
        auto result=engine_.emit(std::move(record));
        if(result!=diag::EmitResult::Accepted) return true;
        logical_.push_back(std::move(logical));
        if(consumer_) {
            sh_diag_record view{};
            if(at(logical_.size()-1,view)) {
                Guard lock(notifying_);
                try { consumer_(user_,&view); } catch(...) { /* observer cannot change compiler outcome */ }
            }
        }
        return true;
    } catch(...) { return false; }
}
bool ShibaDiagnostics::at(size_t index,sh_diag_record& out) const {
    if(index>=engine_.diagnostics().size() || index>=logical_.size()) return false;
    const auto& d=engine_.diagnostics()[index];const auto& l=logical_[index];
    out={};out.code=d.code.c_str();out.message=d.message.c_str();out.severity=static_cast<sh_diag_severity>(d.severity);
    out.logical_file=l.file.empty()?nullptr:l.file.c_str();out.logical_line=l.line;
    if(d.primary && sources_.valid(*d.primary)) {
        auto loc=sources_.locate(*d.primary);out.has_span=1;out.file=d.primary->file.c_str();
        out.begin=d.primary->begin;out.end=d.primary->end;out.line=loc.line;out.byte_column=loc.byte_column;
    }
    return true;
}
bool ShibaDiagnostics::render(size_t i,sh_diag_format format,std::string& out) const {
    if(i>=engine_.diagnostics().size()) return false;
    if(format==SH_DIAG_TEXT) out=diag::render_text(engine_.diagnostics()[i],sources_);
    else if(format==SH_DIAG_JSON) out=diag::render_json(engine_.diagnostics()[i],sources_);
    else return false;
    return true;
}
bool ShibaDiagnostics::register_descriptor(const sh_diag_descriptor& d) {
    auto kind=severity(d.severity);
    if(notifying_||!kind||!d.code||!*d.code||!d.title||!*d.title||catalog_.count(d.code)) return false;
    diag::DiagnosticDescriptor entry{d.code,*kind,d.title,d.category?d.category:"",d.documentation?d.documentation:""};
    auto key=entry.code;
    auto it=catalog_.emplace(key,entry).first;
    try { engine_.registry().add(std::move(entry)); }
    catch(...) { catalog_.erase(it);throw; }
    return true;
}
bool ShibaDiagnostics::catalog_at(size_t i,sh_diag_descriptor& out) const {
    if(i>=catalog_.size()) return false;
    out=descriptor_view(std::next(catalog_.begin(),i)->second);return true;
}
bool ShibaDiagnostics::catalog_find(const std::string& key,sh_diag_descriptor& out) const {
    auto it=catalog_.find(key);if(it==catalog_.end()) return false;out=descriptor_view(it->second);return true;
}
bool ShibaDiagnostics::set_consumer(sh_diag_consumer fn,void* user) noexcept {
    if(notifying_) return false;
    consumer_=fn;user_=user;return true;
}
bool ShibaDiagnostics::register_message(std::string locale,std::string code,std::string text){
    if(notifying_||locale.empty()||locale.size()>64||!catalog_.count(code)||text.empty()||text.size()>65536||!substitute(text,nullptr))return false;
    messages_.insert_or_assign({std::move(locale),std::move(code)},std::move(text));return true;
}
bool ShibaDiagnostics::set_locale(std::string locale){if(notifying_||locale.empty()||locale.size()>64)return false;locale_=std::move(locale);return true;}
std::optional<std::string> ShibaDiagnostics::expand_message(const std::string& code,const std::vector<std::string>& arguments) const{
    auto found=messages_.find({locale_,code});if(found==messages_.end())found=messages_.find({"en",code});
    if(found!=messages_.end())return substitute(found->second,&arguments);
    auto d=catalog_.find(code);if(d==catalog_.end()||!arguments.empty())return {};return d->second.title;
}
bool ShibaDiagnostics::set_policy(const sh_diag_policy& p){
    auto level=severity(p.minimum);
    if(notifying_||!level||p.maximum_reports>100000||(p.warnings_as_errors!=0&&p.warnings_as_errors!=1)||(p.deduplicate!=0&&p.deduplicate!=1))return false;
    auto result=engine_.policy();result.minimum=*level;result.warnings_as_errors=p.warnings_as_errors!=0;
    result.deduplicate=p.deduplicate!=0;result.maximum_reports=p.maximum_reports;engine_.set_policy(std::move(result));return true;
}
sh_diag_policy ShibaDiagnostics::policy() const {
    const auto& p=engine_.policy();return {static_cast<sh_diag_severity>(p.minimum),p.warnings_as_errors,p.deduplicate,p.maximum_reports};
}
extern "C" {
size_t sh_diag_count(const sh_context* c){return c?c->diagnostics.engine().diagnostics().size():0;}
int sh_diag_has_errors(const sh_context* c){return c&&c->diagnostics.has_errors();}
int sh_diag_at(const sh_context* c,size_t i,sh_diag_record* out){try{return c&&out&&c->diagnostics.at(i,*out);}catch(...){return 0;}}
int sh_diag_render(const sh_context* c,size_t i,sh_diag_format format,sh_write write,void* user){
    try {if(!c||!write)return 0;std::string text;if(!c->diagnostics.render(i,format,text))return 0;
        Guard lock(const_cast<sh_context*>(c)->running);return write(user,text.data(),text.size())==1;}catch(...){return 0;}
}
int sh_diag_register(sh_context* c,const sh_diag_descriptor* d){try{return c&&d&&!c->running&&c->diagnostics.register_descriptor(*d);}catch(...){return 0;}}
size_t sh_diag_catalog_count(const sh_context* c){return c?c->diagnostics.catalog_count():0;}
int sh_diag_catalog_at(const sh_context* c,size_t i,sh_diag_descriptor* out){try{return c&&out&&c->diagnostics.catalog_at(i,*out);}catch(...){return 0;}}
int sh_diag_catalog_find(const sh_context* c,const char* code,sh_diag_descriptor* out){try{return c&&code&&out&&c->diagnostics.catalog_find(code,*out);}catch(...){return 0;}}
int sh_diag_set_consumer(sh_context* c,sh_diag_consumer fn,void* user){return c&&!c->running&&c->diagnostics.set_consumer(fn,user);}
int sh_diag_report(sh_context* c,const char* code,const char* message,int has_span,size_t begin,size_t end,const char* logical,size_t line){
    return sh_diag_report_details(c,code,message,has_span,begin,end,logical,line,nullptr);
}
int sh_diag_report_details(sh_context* c,const char* code,const char* message,int has_span,size_t begin,size_t end,const char* logical,size_t line,const sh_diag_details* details){
    try {
        if(!c||!code||c->diagnostics.notifying()||(has_span!=0&&has_span!=1))return 0;
        sh_diag_descriptor desc{};if(!c->diagnostics.catalog_find(code,desc))return 0;
        std::optional<ShibaDiagnostics::Span> span;
        if(has_span){if(!c->diagnostics.sources().valid({c->diagnostics.file(),begin,end}))return 0;span={{begin,end}};}
        Guard lock(c->running);
        return c->diagnostics.report(code,desc.severity,message?message:"",span,logical?logical:"",line,c->semanticPublishing,details);
    }catch(...){return 0;}
}
int sh_diag_message(sh_context* c,const char* locale,const char* code,const char* text){try{return c&&!c->running&&code&&text&&c->diagnostics.register_message(locale?locale:"en",code,text);}catch(...){return 0;}}
int sh_diag_set_locale(sh_context* c,const char* locale){try{return c&&!c->running&&c->diagnostics.set_locale(locale?locale:"en");}catch(...){return 0;}}
int sh_diag_set_policy(sh_context* c,const sh_diag_policy* p){try{return c&&!c->running&&p&&c->diagnostics.set_policy(*p);}catch(...){return 0;}}
int sh_diag_get_policy(const sh_context* c,sh_diag_policy* p){if(!c||!p)return 0;*p=c->diagnostics.policy();return 1;}
int sh_diag_report_message(sh_context* c,const char* code,const char*const* args,size_t count,int has_span,size_t begin,size_t end,const char* logical,size_t line){
    try{
        if(!c||!code||count>64||(count&&!args))return 0;
        std::vector<std::string> arguments;size_t total=0;
        for(size_t i=0;i<count;++i){if(!args[i])return 0;size_t n=std::strlen(args[i]);if(n>65536-total)return 0;total+=n;arguments.emplace_back(args[i],n);}
        auto message=c->diagnostics.expand_message(code,arguments);if(!message||message->empty())return 0;
        return sh_diag_report(c,code,message->c_str(),has_span,begin,end,logical,line);
    }catch(...){return 0;}
}

}
