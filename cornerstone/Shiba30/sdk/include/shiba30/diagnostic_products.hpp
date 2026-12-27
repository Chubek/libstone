#pragma once
#include <shiba30/project.hpp>
#include <filesystem>
#include <sstream>

namespace shiba30::products {
namespace detail {
struct rune { unsigned code; size_t bytes; };
inline rune decode(string_view s,size_t at) {
    if(at>=s.size())throw error("UTF-8 position outside source");
    auto c=static_cast<unsigned char>(s[at]);
    if(c<128)return {c,1};
    size_t n=c>=0xc2&&c<=0xdf?2:c>=0xe0&&c<=0xef?3:c>=0xf0&&c<=0xf4?4:0;
    if(!n||n>s.size()-at)throw error("invalid UTF-8");
    unsigned value=c&((1u<<(7-n))-1);
    for(size_t i=1;i<n;++i){
        auto x=static_cast<unsigned char>(s[at+i]);
        if((x&0xc0)!=0x80)throw error("invalid UTF-8");
        value=(value<<6)|(x&63);
    }
    if((n==2&&value<0x80)||(n==3&&value<0x800)||(n==4&&value<0x10000)||
       (value>=0xd800&&value<=0xdfff)||value>0x10ffff)throw error("invalid UTF-8 scalar");
    return {value,n};
}
inline string quote(string_view s,bool strict=false) {
    constexpr char hex[]="0123456789abcdef";
    string out="\"";
    for(size_t i=0;i<s.size();){
        auto c=static_cast<unsigned char>(s[i]);
        if(c<128){
            if(c=='"'||c=='\\'){out+='\\';out+=char(c);}
            else if(c<32){out+="\\u00";out+=hex[c>>4];out+=hex[c&15];}
            else out+=char(c);
            ++i;continue;
        }
        try {auto u=decode(s,i);out.append(s.substr(i,u.bytes));i+=u.bytes;}
        catch(const error&){if(strict)throw;out+="\\ufffd";++i;}
    }
    return out+'"';
}
template<class Range,class Render> string array(const Range& values,Render render) {
    string out="[";bool first=true;
    for(auto& value:values){if(!first)out+=',';first=false;out+=render(value);}
    return out+"]";
}
inline string boolean(bool b){return b?"true":"false";}
inline string state(sh_semantic_state v){
    switch(v){case SH_SEMANTIC_CHECKED:return "checked";case SH_SEMANTIC_INVALID:return "invalid";
    case SH_SEMANTIC_INCOMPLETE:return "incomplete";case SH_SEMANTIC_STALE:return "stale";
    default:return "not-run";}
}
inline string severity(sh_diag_severity v){
    switch(v){case SH_DIAG_FATAL:return "fatal";case SH_DIAG_ERROR:return "error";
    case SH_DIAG_WARNING:return "warning";case SH_DIAG_NOTE:return "note";default:return "info";}
}
inline string state(sh_repair_state v) {
    switch(v){case SH_REPAIR_VALIDATED:return "validated";case SH_REPAIR_REJECTED:return "rejected";
    case SH_REPAIR_INCONCLUSIVE:return "inconclusive";default:return "unverified";}
}
inline string applicability(sh_repair_applicability v) {
    switch(v){case SH_REPAIR_MACHINE_APPLICABLE:return "machine-applicable";
    case SH_REPAIR_PLACEHOLDERS:return "placeholders";case SH_REPAIR_MAYBE_INCORRECT:return "maybe-incorrect";
    default:return "unspecified";}
}
inline string verdict(sh_repair_verdict v){return v==SH_REPAIR_PASS?"pass":v==SH_REPAIR_FAIL?"fail":"unknown";}
inline string number(size_t x){return std::to_string(x);}
inline string span(const diagnostic_record& d) {
    if(!d.span)return "null";
    return "{\"file\":"+quote(d.file)+",\"begin\":"+number(d.span->first)+",\"end\":"+number(d.span->second)+
        ",\"line\":"+number(d.line)+",\"byteColumn\":"+number(d.byte_column)+"}";
}
inline string record(const diagnostic_record& d) {
    return "{\"code\":"+quote(d.code)+",\"message\":"+quote(d.message)+",\"severity\":"+quote(severity(d.level))+
        ",\"physical\":"+span(d)+",\"logicalFile\":"+quote(d.logical_file)+",\"logicalLine\":"+number(d.logical_line)+"}";
}
inline string guarded(const project::guarded_edit& e) {
    // All byte guards are also available as hex, so invalid UTF-8 cannot be
    // silently round-tripped into a different edit.
    auto hex=[](string_view s){constexpr char digits[]="0123456789abcdef";string out;out.reserve(s.size()*2);
        for(unsigned char c:s){out+=digits[c>>4];out+=digits[c&15];}return out;};
    return "{\"source\":"+std::to_string(e.source.value)+",\"revision\":"+std::to_string(e.revision)+
        ",\"begin\":"+number(e.begin)+",\"end\":"+number(e.end)+",\"expected\":"+quote(e.expected)+
        ",\"replacement\":"+quote(e.replacement)+",\"expectedHex\":"+quote(hex(e.expected))+
        ",\"replacementHex\":"+quote(hex(e.replacement))+"}";
}
inline string evidence(const repair_evidence& e){
    return "{\"validator\":"+quote(e.name)+",\"explanation\":"+quote(e.explanation)+",\"verdict\":"+quote(verdict(e.verdict))+"}";
}
} // namespace detail

struct lsp_position {size_t line,character;}; // zero-based UTF-16 code units
struct lsp_range {lsp_position start,end;};
class utf16_index {
    struct checkpoint {size_t offset,line,units;};
    string_view source_;
    std::vector<checkpoint> starts_{{0,0,0}};
public:
    // The source snapshot must outlive the index.
    explicit utf16_index(string_view source):source_(source) {
        size_t line=0,units=0;
        for(size_t at=0;at<source_.size();){
            auto u=detail::decode(source_,at);
            if(u.code=='\r'||u.code=='\n'){
                if(u.code=='\r'&&at+1<source_.size()&&source_[at+1]=='\n')++at;
                ++line;units=0;++at;
            }else{
                at+=u.bytes;units+=u.code>0xffff?2:1;
            }
            if(at-starts_.back().offset>=256)starts_.push_back({at,line,units});
        }
    }
    lsp_position locate(size_t offset) const {
        if(offset>source_.size())throw error("LSP offset outside snapshot");
        auto p=std::upper_bound(starts_.begin(),starts_.end(),offset,[](auto x,auto& y){return x<y.offset;});
        const auto& base=*std::prev(p);size_t units=base.units,line=base.line;
        for(size_t at=base.offset;at<offset;){
            auto u=detail::decode(source_,at);
            if(u.code=='\r'||u.code=='\n'){
                auto n=(u.code=='\r'&&at+1<source_.size()&&source_[at+1]=='\n')?2u:1u;
                if(n>offset-at)throw error("LSP offset splits CRLF");
                at+=n;++line;units=0;
            }else{
                if(u.bytes>offset-at)throw error("LSP offset splits UTF-8 scalar");
                at+=u.bytes;units+=u.code>0xffff?2:1;
            }
        }
        return {line,units};
    }
    lsp_range range(size_t begin,size_t end)const{
        if(begin>end)throw error("reversed LSP range");
        return {locate(begin),locate(end)};
    }
};
inline string render(lsp_position p) {
    return "{\"line\":"+detail::number(p.line)+",\"character\":"+detail::number(p.character)+"}";
}
inline string render(lsp_range r){
    return "{\"start\":"+render(r.start)+",\"end\":"+render(r.end)+"}";
}
inline string file_uri(string_view path) {
    if(path.empty()||path.front()=='<'||path.find('\0')!=string_view::npos)return {};
    // Project paths are physical filenames. Clients using non-file URI schemes
    // should use their own URI mapper rather than converting arbitrary schemes.
    auto absolute=std::filesystem::absolute(std::filesystem::path(path)).lexically_normal().generic_string();
    string result="file://";constexpr char hex[]="0123456789ABCDEF";
    if(absolute.empty()||absolute.front()!='/')result+='/';
    for(unsigned char c:absolute){
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='/'||c=='-'||c=='_'||c=='.'||c=='~'||c==':')
            result+=char(c);
        else{result+='%';result+=hex[c>>4];result+=hex[c&15];}
    }
    return result;
}
struct action {
    repair_candidate candidate;
    size_t diagnostic=0;
    std::vector<project::guarded_edit> edits;
    std::optional<string> preview;
    // False for generated/synthetic preparation or unverifiable source spans.
    bool guarded=false;
};
struct report {
    bool ok=false,physical_snapshot=false;
    sh_semantic_state semantics=SH_SEMANTIC_NOT_RUN;
    string file,source,error;
    project::source_id id{1};
    project::revision_t revision=1;
    std::vector<diagnostic_record> diagnostics;
    std::vector<string> native_json; // native LibDiag detail objects, or empty
    std::vector<action> actions;
    std::vector<std::pair<string,string>> issues;
    bool candidate_limit_reached=false,validation_limit_reached=false;
};
// Captures owning products while the native context is still alive. Optional
// repair_index restricts generation to one native diagnostic; preview never
// commits. Global limits prevent multiplying a per-diagnostic native budget.
inline report capture(const frontend::translation& t,bool repairs=false,
                      std::optional<size_t> repair_index={},
                      project::source_id id={1},project::revision_t revision=1) {
    report r;r.ok=t.ok();r.semantics=t.semantic_status();r.file=t.original_filename();
    r.source=t.original_source();r.error=t.error();r.physical_snapshot=t.input_is_original();
    r.id=id;r.revision=revision;
    auto d=t.diagnostics();r.diagnostics=d.records();
    if(!r.physical_snapshot)for(auto& x:r.diagnostics){
        if(x.logical_file.empty())x.logical_file=x.file;
        if(!x.logical_line)x.logical_line=x.line;
        x.file.clear();x.span.reset();x.line=x.byte_column=0;
    }
    for(size_t i=0;i<d.size();++i){
        try{r.native_json.push_back(d.render(i,SH_DIAG_JSON));}
        catch(const std::exception& e){r.native_json.emplace_back();r.issues.emplace_back("libdiag-json",e.what());}
    }
    if(!repairs&&!repair_index)return r;
    if(repair_index&&*repair_index>=d.size())throw error("repair diagnostic index outside report");
    auto first=repair_index.value_or(0),last=repair_index?first+1:d.size();
    sh_repair_limits limits{32,128};
    size_t attempts=0,preview_bytes=0;constexpr size_t preview_limit=64u<<20;
    for(size_t i=first;i<last;++i){
        if(++attempts>32||r.actions.size()>=256){r.candidate_limit_reached=true;break;}
        limits.max_candidates=std::min<size_t>(32,256-r.actions.size());
        try {
            auto engine=t.repairs();auto result=engine.generate(i,&limits);
            r.candidate_limit_reached|=result.summary.candidate_limit_reached;
            r.validation_limit_reached|=result.summary.validation_limit_reached;
            r.issues.insert(r.issues.end(),result.provider_issues.begin(),result.provider_issues.end());
            for(size_t j=0;j<result.candidates.size();++j){
                action a;a.candidate=std::move(result.candidates[j]);a.diagnostic=i;
                a.guarded=r.physical_snapshot&&r.diagnostics[i].span&&r.diagnostics[i].file==r.file;
                for(auto& e:a.candidate.edits){
                    if(e.begin>e.end||e.end>r.source.size()){a.guarded=false;break;}
                    a.edits.push_back({id,revision,e.begin,e.end,r.source.substr(e.begin,e.end-e.begin),e.replacement});
                }
                if(!a.guarded)a.edits.clear();
                try{
                    auto value=engine.preview(j);
                    if(value.size()<=preview_limit-preview_bytes){preview_bytes+=value.size();a.preview=std::move(value);}
                    else r.issues.emplace_back("repair-preview","aggregate preview byte limit");
                }catch(const std::exception& e){r.issues.emplace_back("repair-preview",e.what());}
                r.actions.push_back(std::move(a));
            }
        }catch(const std::exception& e){r.issues.emplace_back("repair-engine",e.what());}
    }
    return r;
}
inline string render_json(const action& a) {
    using namespace detail;
    return "{\"diagnostic\":"+number(a.diagnostic)+",\"id\":"+quote(a.candidate.id)+
        ",\"provider\":"+quote(a.candidate.provider)+",\"explanation\":"+quote(a.candidate.explanation)+
        ",\"state\":"+quote(state(a.candidate.state))+",\"applicability\":"+quote(applicability(a.candidate.applicability))+
        ",\"cost\":"+number(a.candidate.cost)+",\"originalSourceGuarded\":"+boolean(a.guarded)+
        ",\"edits\":"+array(a.edits,guarded)+",\"evidence\":"+array(a.candidate.evidence,evidence)+
        ",\"preview\":"+(a.preview?quote(*a.preview):"null")+"}";
}
inline string render_json(const report& r) {
    using namespace detail;
    string diagnostics="[";
    for(size_t i=0;i<r.diagnostics.size();++i){
        if(i)diagnostics+=',';
        diagnostics+="{\"record\":"+record(r.diagnostics[i])+",\"native\":"+
            (i<r.native_json.size()&&!r.native_json[i].empty()?r.native_json[i]:"null")+"}";
    }
    diagnostics+=']';
    return "{\"schema\":\"shiba.frontend.diagnostics/1\",\"file\":"+quote(r.file)+
        ",\"ok\":"+boolean(r.ok)+",\"semanticStatus\":"+quote(state(r.semantics))+
        ",\"error\":"+quote(r.error)+",\"physicalSnapshot\":"+boolean(r.physical_snapshot)+
        ",\"revision\":"+std::to_string(r.revision)+",\"diagnostics\":"+diagnostics+
        ",\"actions\":"+array(r.actions,[](auto& a){return render_json(a);})+
        ",\"candidateLimitReached\":"+boolean(r.candidate_limit_reached)+
        ",\"validationLimitReached\":"+boolean(r.validation_limit_reached)+
        ",\"issues\":"+array(r.issues,[](auto& issue){return "{\"provider\":"+quote(issue.first)+",\"message\":"+quote(issue.second)+"}";})+"}";
}
// Versioned LSP documentChanges. All ranges and replacement UTF-8 are checked
// against the same immutable snapshot and edit guards. No file write occurs.
inline string lsp_workspace_edit(const project::snapshot& snapshot,const std::vector<project::guarded_edit>& edits,
                                 const std::map<project::source_id,std::int64_t>& client_versions) {
    using namespace detail;
    (void)project::prepare(snapshot,edits);
    std::map<project::source_id,std::vector<project::guarded_edit>> by_source;
    for(auto& e:edits)by_source[e.source].push_back(e);
    string result="{\"documentChanges\":[";bool first=true;
    for(auto& [id,items]:by_source){
        auto found=client_versions.find(id);
        if(found==client_versions.end()||found->second<0||found->second>2147483647)
            throw error("LSP edit requires matching client document version");
        const auto& s=snapshot.get(id);auto uri=file_uri(s.path);
        if(uri.empty())throw error("LSP edit requires physical file URI");
        utf16_index index(s.bytes);
        if(!first)result+=',';
        first=false;
        result+="{\"textDocument\":{\"uri\":"+quote(uri)+",\"version\":"+std::to_string(found->second)+"},\"edits\":"+
            array(items,[&](auto& e){return "{\"range\":"+render(index.range(e.begin,e.end))+
                ",\"newText\":"+quote(e.replacement,true)+"}";})+"}";
    }
    return result+"]}";
}
inline string render_lsp(const report& r,std::optional<std::int64_t> client_version={}) {
    using namespace detail;
    auto uri=file_uri(r.file);
    std::optional<utf16_index> index;
    if(r.physical_snapshot&&!uri.empty())try{index.emplace(r.source);}catch(const error&){}
    string diagnostics="[",unlocated="[";bool first=true,other=true;
    for(auto& d:r.diagnostics){
        bool located=false;
        if(index&&d.span&&d.file==r.file)try{
            auto range=index->range(d.span->first,d.span->second);
            auto value="{\"range\":"+render(range)+",\"severity\":"+
                std::to_string(d.level>=SH_DIAG_ERROR?1:d.level==SH_DIAG_WARNING?2:d.level==SH_DIAG_NOTE?3:4)+
                ",\"source\":\"Shiba30\",\"code\":"+quote(d.code)+",\"message\":"+quote(d.message)+"}";
            if(!first) diagnostics+=',';
            first=false;diagnostics+=value;located=true;
        }catch(const error&){}
        if(!located){if(!other)unlocated+=',';other=false;unlocated+=record(d);}
    }
    diagnostics+=']';unlocated+=']';
    string actions=array(r.actions,[&](auto& a){
        string out="{\"title\":"+quote(a.candidate.explanation.empty()?a.candidate.id:a.candidate.explanation)+
            ",\"kind\":\"quickfix\",\"data\":"+render_json(a);
        // Only a validated, machine-applicable, revision-guarded fix appears
        // as an automatic edit. Everything else remains a disabled preview.
        if(index&&client_version&&a.guarded&&a.candidate.state==SH_REPAIR_VALIDATED&&
           a.candidate.applicability==SH_REPAIR_MACHINE_APPLICABLE){
            try{
                project::snapshot s;s.revision=r.revision;s.next_source=r.id.value+1;
                s.sources.emplace(r.id,std::make_shared<project::source>(project::source{r.id,r.revision,r.file,"document","",r.source,{}}));
                s.paths.emplace(r.file,r.id);s.modules.emplace("document",r.id);
                out+=",\"edit\":"+lsp_workspace_edit(s,a.edits,{{r.id,*client_version}});
                return out+"}";
            }catch(const std::exception&){}
        }
        return out+",\"disabled\":{\"reason\":\"Preview only: unverified applicability or missing client document version\"}}";
    });
    // Envelope with actual PublishDiagnosticsParams and CodeAction[] members,
    // plus unlocated reports (LSP Diagnostic mandates a truthful range).
    string publish=uri.empty()?"null":"{\"uri\":"+quote(uri)+",\"diagnostics\":"+diagnostics+
        (client_version&&*client_version>=0&&*client_version<=2147483647?",\"version\":"+std::to_string(*client_version):"")+"}";
    return "{\"schema\":\"shiba.frontend.lsp/1\",\"positionEncoding\":\"utf-16\",\"semanticStatus\":"+
        quote(state(r.semantics))+",\"ok\":"+boolean(r.ok)+",\"error\":"+quote(r.error)+
        ",\"publishDiagnostics\":"+publish+",\"unlocated\":"+unlocated+",\"codeActions\":"+actions+
        ",\"candidateLimitReached\":"+boolean(r.candidate_limit_reached)+",\"validationLimitReached\":"+
        boolean(r.validation_limit_reached)+",\"issues\":"+array(r.issues,[](auto& issue){
            return "{\"provider\":"+quote(issue.first)+",\"message\":"+quote(issue.second)+"}";})+"}";
}

// Cross-file repair engine: providers propose guarded transactions; validators
// see immutable snapshots. Built-in validation checks every affected frontend,
// including import dependents, and requires complete semantics before admission.
struct repair_target {
    project::source_id unit;
    string code,message;
    std::optional<std::pair<size_t,size_t>> span;
};
struct project_proposal {
    string id,explanation;
    std::vector<project::guarded_edit> edits;
    size_t cost=0;
    sh_repair_applicability applicability=SH_REPAIR_UNSPECIFIED;
};
using project_validator=std::function<repair_evidence(const project::preview&,std::stop_token)>;
using project_provider=std::function<std::vector<project_proposal>(const project::snapshot&,const repair_target&,size_t,std::stop_token)>;
class evaluated_repair {
    std::optional<project::preview> preview_;
    std::uint64_t generation_=0;
    std::vector<repair_evidence> evidence_;
    sh_repair_state state_=SH_REPAIR_UNVERIFIED;
    friend class project_repair_engine;
public:
    sh_repair_state state()const{return state_;}
    const auto& evidence()const{return evidence_;}
    const auto& preview()const{return preview_;}
    // A validated frontend is evidence of acceptance, not behavior equivalence
    // or intent. Only explicit caller action can commit an in-memory edit.
    bool commit(project::workspace& owner)const{
        return state_==SH_REPAIR_VALIDATED&&preview_&&owner.commit(*preview_,generation_);
    }
};
class project_repair_engine {
    std::map<string,project_provider> providers_;
    std::map<string,project_validator> validators_;
    static bool matches(const diagnostic_record& d,const repair_target& t,bool use_span){
        return d.code==t.code&&(t.message.empty()||d.message==t.message)&&(!use_span||!t.span||d.span==t.span);
    }
public:
    void provider(string name,project_provider fn){
        if(name.empty()||!fn||!providers_.emplace(std::move(name),std::move(fn)).second)throw error("invalid or duplicate project repair provider");
    }
    void validator(string name,project_validator fn){
        if(name.empty()||!fn||!validators_.emplace(std::move(name),std::move(fn)).second)throw error("invalid or duplicate project repair validator");
    }
    std::vector<project_proposal> generate(const project::snapshot& s,const repair_target& t,size_t maximum=32,
                                            std::stop_token stop={})const{
        (void)s.get(t.unit);maximum=std::min<size_t>(maximum,256);
        std::vector<project_proposal> out;
        for(auto& [name,provider]:providers_){
            project::checkpoint(stop);if(out.size()>=maximum)break;
            auto proposed=provider(s,t,maximum-out.size(),stop);
            for(auto& p:proposed){
                if(out.size()>=maximum)break;
                if(!p.id.empty()) {p.id=name+":"+p.id;out.push_back(std::move(p));}
            }
        }
        return out;
    }
    evaluated_repair evaluate(project::workspace& owner,const project_proposal& proposal,
                               const repair_target& target,size_t max_units=128,std::stop_token stop={})const{
        using namespace project;
        evaluated_repair r;r.generation_=owner.generation();
        auto snapshot=owner.view();
        auto finish=[&]{
            bool fail=false,unknown=false;
            for(auto& e:r.evidence_){fail|=e.verdict==SH_REPAIR_FAIL;unknown|=e.verdict==SH_REPAIR_UNKNOWN;}
            if(owner.generation()!=r.generation_||owner.view().revision!=snapshot.revision)
                r.evidence_.push_back({"snapshot","project or compiler configuration changed",SH_REPAIR_UNKNOWN}),unknown=true;
            checkpoint(stop);r.state_=fail?SH_REPAIR_REJECTED:unknown?SH_REPAIR_INCONCLUSIVE:SH_REPAIR_VALIDATED;
        };
        try{
            checkpoint(stop);
            if(target.code.empty()||!max_units)throw error("missing repair target or validation budget");
            r.preview_=prepare(snapshot,proposal.edits);
            auto& p=*r.preview_;auto affected=snapshot.affected(p.changed);
            affected.insert(target.unit);
            if(affected.size()>std::min<size_t>(max_units,1024)){
                r.evidence_.push_back({"project-budget","affected module count exceeds validation limit",SH_REPAIR_UNKNOWN});finish();return r;
            }
            auto baseline=owner.check(snapshot,target.unit,stop);
            if(baseline.discovered_imports&&*baseline.discovered_imports!=snapshot.get(target.unit).imports){
                r.evidence_.push_back({"baseline","import discovery is not reconciled",SH_REPAIR_UNKNOWN});finish();return r;
            }
            if(std::none_of(baseline.diagnostics.begin(),baseline.diagnostics.end(),[&](auto& d){return matches(d,target,true);})){
                r.evidence_.push_back({"baseline","target diagnostic not reproduced",SH_REPAIR_UNKNOWN});finish();return r;
            }
            r.evidence_.push_back({"baseline","target diagnostic reproduced on unchanged project",SH_REPAIR_PASS});
            for(auto id:affected){
                checkpoint(stop);auto after=owner.check(p.after,id,stop);auto name=p.after.get(id).module;
                bool persists=id==target.unit&&std::any_of(after.diagnostics.begin(),after.diagnostics.end(),[&](auto& d){return matches(d,target,false);});
                if(persists||!after.ok||after.semantics==SH_SEMANTIC_INVALID||
                   std::any_of(after.diagnostics.begin(),after.diagnostics.end(),[](auto& d){return d.level>=SH_DIAG_ERROR;}))
                    r.evidence_.push_back({"frontend:"+name,"diagnostic remains or frontend rejected edited module",SH_REPAIR_FAIL});
                else if(after.semantics!=SH_SEMANTIC_CHECKED||
                        (after.discovered_imports&&*after.discovered_imports!=p.after.get(id).imports))
                    r.evidence_.push_back({"frontend:"+name,"semantic checking incomplete or imports changed",SH_REPAIR_UNKNOWN});
                else r.evidence_.push_back({"frontend:"+name,"frontend accepted checked edited snapshot; not behavior proof",SH_REPAIR_PASS});
            }
            for(auto& [name,validate]:validators_){
                checkpoint(stop);
                try{auto evidence=validate(p,stop);evidence.name=name;
                    if(evidence.verdict!=SH_REPAIR_PASS&&evidence.verdict!=SH_REPAIR_FAIL&&evidence.verdict!=SH_REPAIR_UNKNOWN)
                        evidence.verdict=SH_REPAIR_UNKNOWN;
                    r.evidence_.push_back(std::move(evidence));
                }catch(const cancelled&){throw;}
                catch(const std::exception& e){r.evidence_.push_back({name,e.what(),SH_REPAIR_UNKNOWN});}
            }
        }catch(const cancelled&){throw;}
        catch(const std::exception& e){
            r.evidence_.push_back({r.preview_?"validation":"edit-guards",e.what(),r.preview_?SH_REPAIR_UNKNOWN:SH_REPAIR_FAIL});
        }
        finish();return r;
    }
};

inline string render_json(const evaluated_repair& r) {
    using namespace detail;
    string transaction="null";
    if(r.preview()){
        auto& p=*r.preview();
        transaction="{\"beforeRevision\":"+std::to_string(p.before.revision)+",\"afterRevision\":"+
            std::to_string(p.after.revision)+",\"changed\":"+array(p.changed,[&](auto id){
                auto& s=p.after.get(id);
                return "{\"source\":"+std::to_string(id.value)+",\"path\":"+quote(s.path)+",\"module\":"+quote(s.module)+"}";
            })+"}";
    }
    return "{\"schema\":\"shiba.project.repair/1\",\"state\":"+quote(state(r.state()))+
        ",\"transaction\":"+transaction+",\"evidence\":"+array(r.evidence(),evidence)+"}";
}

// Error-recovery probe API. The profile supplies only syntactically independent
// fragments and compiles those using the same snapshot. Secondary diagnostics are
// remapped to original byte spans; unknown/synthetic locations remain unlocated.
// Fragment success NEVER establishes whole-file success or checked semantics.
struct fragment {size_t begin,end;};
using fragment_compiler=std::function<project::frontend_result(string_view,std::stop_token)>;
inline std::vector<diagnostic_record> recover_fragments(string_view bytes,const std::vector<fragment>& fragments,
                                                       const fragment_compiler& compile,string file,
                                                       std::stop_token stop={}) {
    if(!compile||fragments.size()>128)throw error("invalid recovery provider or budget");
    size_t previous=0;
    for(auto f:fragments){if(f.begin<previous||f.begin>=f.end||f.end>bytes.size())throw error("invalid recovery fragment boundaries");previous=f.end;}
    std::vector<diagnostic_record> out;project::byte_positions positions(bytes);
    for(auto f:fragments){
        project::checkpoint(stop);auto r=compile(bytes.substr(f.begin,f.end-f.begin),stop);
        for(auto d:r.diagnostics){
            if(r.physical_snapshot&&r.original_source==bytes.substr(f.begin,f.end-f.begin)&&
               d.file==r.original_file&&d.span&&d.span->second<=f.end-f.begin&&d.span->first<=d.span->second){
                d.span={{f.begin+d.span->first,f.begin+d.span->second}};
                d.file=file;std::tie(d.line,d.byte_column)=positions.locate(d.span->first);
            }else{d.span.reset();d.file.clear();d.line=d.byte_column=0;}
            d.code="recovery."+d.code;out.push_back(std::move(d));
            if(out.size()>=2048)return out;
        }
    }
    return out;
}
} // namespace shiba30::products
