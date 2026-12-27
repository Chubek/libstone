#pragma once
#include <shiba30.h>
#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace shiba30::frontend {

enum class artifact_level : int {
    input = SH_ARTIFACT_INPUT, prepared = SH_ARTIFACT_PREPARED,
    parsed = SH_ARTIFACT_PARSED, analyzed = SH_ARTIFACT_ANALYZED,
    transformed = SH_ARTIFACT_TRANSFORMED, adapted = SH_ARTIFACT_ADAPTED,
    serialized = SH_ARTIFACT_SERIALIZED, delivered = SH_ARTIFACT_DELIVERED
};
inline constexpr std::string_view artifact_name(artifact_level level) noexcept {
    switch(level) {
    case artifact_level::input: return "input";
    case artifact_level::prepared: return "prepared";
    case artifact_level::parsed: return "parsed";
    case artifact_level::analyzed: return "analyzed";
    case artifact_level::transformed: return "transformed";
    case artifact_level::adapted: return "adapted";
    case artifact_level::serialized: return "serialized";
    case artifact_level::delivered: return "delivered";
    }
    return {};
}
inline artifact_level parse_artifact_level(std::string_view name) {
    for(auto level:{artifact_level::input,artifact_level::prepared,artifact_level::parsed,
                    artifact_level::analyzed,artifact_level::transformed,artifact_level::adapted,
                    artifact_level::serialized,artifact_level::delivered})
        if(artifact_name(level)==name)return level;
    throw std::invalid_argument("unknown pipeline artifact level: "+std::string(name));
}
struct stage_record {
    std::string name;
    artifact_level level;
    bool builtin;
};
struct stage_definition {
    std::string name;
    artifact_level level;
    std::function<int(sh_context*)> run;
    // A native stage receives a borrowed context. Input/prepared and
    // serialized/delivered artifacts are read-only; AST stages can transform
    // the tree, adapted stages can transform the graph, never the old AST.
};
struct script_stage {
    std::string name;
    artifact_level level;
    std::string engine, source, filename;
};
struct rewrite_term {
    std::string kind, text, variable;
    std::vector<rewrite_term> children;

    static rewrite_term node(std::string kind,std::string text={},
                             std::vector<rewrite_term> children={}){
        return {std::move(kind),std::move(text),{},std::move(children)};
    }
    static rewrite_term var(std::string name){return {{},{},std::move(name),{}};}
};
struct rewrite_rule { rewrite_term left, right; };
struct eqsat_stage {
    std::string name;
    artifact_level level;
    std::vector<rewrite_rule> rules;
};

// A copyable stage definition. The plan owns the stage and its configuration.
class Stage {
    std::variant<stage_definition,script_stage,eqsat_stage> definition_;
    friend class pipeline_plan;
public:
    Stage(stage_definition definition):definition_(std::move(definition)){}
    Stage(std::string name,artifact_level level,std::function<int(sh_context*)> run)
        :Stage(stage_definition{std::move(name),level,std::move(run)}){}
    static Stage script(std::string name,artifact_level level,std::string engine,
                        std::string source,std::string filename={}){
        return Stage(script_stage{std::move(name),level,std::move(engine),
                                  std::move(source),std::move(filename)});
    }
    static Stage eqsat(std::vector<rewrite_rule> rules={},std::string name="eqsat-rewrite",
                       artifact_level level=artifact_level::parsed){
        return Stage(eqsat_stage{std::move(name),level,std::move(rules)});
    }
    const std::string& name()const noexcept{
        return std::visit([](const auto& stage)->const std::string&{return stage.name;},definition_);
    }
    artifact_level level()const noexcept{
        return std::visit([](const auto& stage){return stage.level;},definition_);
    }
private:
    explicit Stage(script_stage definition):definition_(std::move(definition)){}
    explicit Stage(eqsat_stage definition):definition_(std::move(definition)){}
};
struct stage_placement {
    std::string anchor, name;
    bool after;
};
using handoff_callback = std::function<int(const sh_context*,std::string_view,artifact_level)>;

inline void check_pipeline(int ok,const sh_context* c,std::string_view operation) {
    if(ok==1)return;
    const auto* error=sh_error(c);
    throw std::runtime_error(std::string(operation)+": "+(error&&*error?error:"pipeline failed"));
}
inline bool pipeline_name_ok(std::string_view n) {
    if(n.empty()||n.size()>128)return false;
    for(unsigned char ch:n)
        if(!((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||
             ch=='_'||ch=='-'||ch=='.'||ch==':'))return false;
    return true;
}
inline void write_stage_payload(sh_context* c,std::string_view data) {
    check_pipeline(sh_pipeline_write(c,data.data(),data.size()),c,"stage output");
}
inline std::string stage_payload(const sh_context* c,const std::string& stage) {
    size_t n{};auto p=static_cast<const char*>(sh_pipeline_payload(c,stage.c_str(),&n));
    return p?std::string(p,n):std::string{};
}
inline std::vector<stage_record> pipeline_trace(const sh_context* c) {
    std::vector<stage_record> result;
    for(size_t i=0;i<sh_pipeline_trace_count(c);++i){
        sh_stage_record record{};
        check_pipeline(sh_pipeline_trace_at(c,i,&record),c,"stage trace");
        result.push_back({record.name,static_cast<artifact_level>(record.level),record.builtin!=0});
    }
    return result;
}
inline std::vector<stage_record> pipeline_stages(const sh_context* c) {
    std::vector<stage_record> result;
    for(size_t i=0;i<sh_pipeline_stage_count(c);++i){
        sh_stage_record record{};
        check_pipeline(sh_pipeline_stage_at(c,i,&record),c,"stage catalog");
        result.push_back({record.name,static_cast<artifact_level>(record.level),record.builtin!=0});
    }
    return result;
}

// A value-like plan. Copies can derive a profile's standard pipeline without
// mutating its parent. Bind to a fresh context with a keeper that retains
// per-translation native callback objects (frontend::lifetime).
class pipeline_plan {
    std::vector<stage_definition> native_;
    std::vector<script_stage> scripts_;
    std::vector<eqsat_stage> rewrites_;
    std::vector<stage_placement> placements_;
    std::optional<std::string> mull_;
    std::optional<std::string> stop_;
    handoff_callback handoff_;
    static constexpr std::array<std::string_view,8> builtins_{
        "input","prepare","parse","analyze","transform","adapt","serialize","deliver"};
    bool builtin(std::string_view name)const{
        return std::find(builtins_.begin(),builtins_.end(),name)!=builtins_.end();
    }
    bool custom(std::string_view name)const{
        return std::any_of(native_.begin(),native_.end(),[&](const auto& s){return s.name==name;})||
               std::any_of(scripts_.begin(),scripts_.end(),[&](const auto& s){return s.name==name;})||
               std::any_of(rewrites_.begin(),rewrites_.end(),[&](const auto& s){return s.name==name;});
    }
    void add_check(std::string_view name,artifact_level level)const{
        if(!pipeline_name_ok(name)||artifact_name(level).empty()||builtin(name)||custom(name)||
           native_.size()+scripts_.size()+rewrites_.size()>=1024)
            throw std::invalid_argument("invalid, duplicate or excessive pipeline stage: "+std::string(name));
    }
    pipeline_plan& place(std::string anchor,std::string name,bool after){
        if(!contains(anchor)||!custom(name))
            throw std::invalid_argument("unknown pipeline anchor or stage");
        if(std::any_of(placements_.begin(),placements_.end(),[&](const auto& p){return p.name==name;}))
            throw std::invalid_argument("pipeline stage already placed");
        auto parent=anchor;
        size_t depth=0;
        for(;;){
            if(parent==name||depth++>=128)throw std::invalid_argument("pipeline placement cycle or depth limit");
            auto it=std::find_if(placements_.begin(),placements_.end(),[&](const auto& p){return p.name==parent;});
            if(it==placements_.end())break;
            parent=it->anchor;
        }
        placements_.push_back({std::move(anchor),std::move(name),after});return *this;
    }
    static int invoke(sh_context* c,void* raw) noexcept {
        try {
            return (*static_cast<const std::function<int(sh_context*)>*>(raw))(c);
        }catch(const std::exception& e){return sh_fail(c,e.what());}
        catch(...){return sh_fail(c,"native pipeline stage threw");}
    }
    static int invoke_handoff(const sh_context* c,const char* stage,sh_artifact_level level,void* raw) noexcept {
        try {
            return (*static_cast<const handoff_callback*>(raw))(c,stage,static_cast<artifact_level>(level));
        }catch(const std::exception& e){return sh_fail(const_cast<sh_context*>(c),e.what());}
        catch(...){return sh_fail(const_cast<sh_context*>(c),"pipeline handoff callback threw");}
    }
    static sh_eqsat_term term_view(const rewrite_term& term,
                                   std::deque<std::vector<sh_eqsat_term>>& storage,size_t depth,
                                   size_t& remaining){
        if(depth>=128||!remaining||term.children.size()>=remaining)
            throw std::invalid_argument("Eqsat rule exceeds term limit");
        --remaining;
        if(term.kind.find('\0')!=term.kind.npos||term.text.find('\0')!=term.text.npos||
           term.variable.find('\0')!=term.variable.npos)
            throw std::invalid_argument("Eqsat terms cannot contain NUL bytes");
        auto& children=storage.emplace_back();
        children.reserve(term.children.size());
        for(const auto& child:term.children)children.push_back(term_view(child,storage,depth+1,remaining));
        return {term.kind.empty()?nullptr:term.kind.c_str(),term.text.empty()?nullptr:term.text.c_str(),
                term.variable.empty()?nullptr:term.variable.c_str(),children.data(),children.size()};
    }
public:
    static pipeline_plan standard(){return {};}
    bool contains(std::string_view name)const{return builtin(name)||custom(name);}
    const auto& native_stages()const noexcept{return native_;}
    const auto& script_stages()const noexcept{return scripts_;}
    const auto& eqsat_stages()const noexcept{return rewrites_;}
    const auto& placements()const noexcept{return placements_;}
    const auto& mull_source()const noexcept{return mull_;}
    const auto& stop_stage()const noexcept{return stop_;}
    pipeline_plan& add(Stage stage){
        add_check(stage.name(),stage.level());
        if(auto* native=std::get_if<stage_definition>(&stage.definition_)){
            if(!native->run)throw std::invalid_argument("missing native pipeline stage callback");
            native_.push_back(std::move(*native));
        }else if(auto* script=std::get_if<script_stage>(&stage.definition_)){
            if(script->engine!="lua"&&script->engine!="tcl"&&script->engine!="mull")
                throw std::invalid_argument("unknown pipeline script engine");
            if(script->source.size()>4u*1024u*1024u||script->source.find('\0')!=script->source.npos||
               script->filename.find('\0')!=script->filename.npos)
                throw std::invalid_argument("invalid pipeline script source or filename");
            scripts_.push_back(std::move(*script));
        }else{
            auto& rewrite=std::get<eqsat_stage>(stage.definition_);
            if(rewrite.level<artifact_level::parsed||rewrite.level>artifact_level::transformed||
               rewrite.rules.size()>128)
                throw std::invalid_argument("invalid Eqsat stage artifact or rule count");
            rewrites_.push_back(std::move(rewrite));
        }
        return *this;
    }
    pipeline_plan& add_script(std::string name,artifact_level level,std::string engine,
                              std::string source,std::string filename={}){
        return add(Stage::script(std::move(name),level,std::move(engine),std::move(source),std::move(filename)));
    }
    pipeline_plan& before(std::string anchor,std::string name){return place(std::move(anchor),std::move(name),false);}
    pipeline_plan& after(std::string anchor,std::string name){return place(std::move(anchor),std::move(name),true);}
    pipeline_plan& before(std::string anchor,const Stage& stage){return before(std::move(anchor),stage.name());}
    pipeline_plan& after(std::string anchor,const Stage& stage){return after(std::move(anchor),stage.name());}
    pipeline_plan& before(const Stage& anchor,const Stage& stage){return before(anchor.name(),stage.name());}
    pipeline_plan& after(const Stage& anchor,const Stage& stage){return after(anchor.name(),stage.name());}
    // Passing an empty source restores the host's default MuLL program.
    pipeline_plan& mull(std::string source){
        if(source.size()>4u*1024u*1024u||source.find('\0')!=source.npos)
            throw std::invalid_argument("invalid MuLL pipeline program");
        mull_=std::move(source);return *this;
    }
    // Passing an empty name clears an inherited stop. Configured callbacks
    // run after the selected stage and before any after-stages.
    pipeline_plan& relinquish_after(std::string name,handoff_callback callback={}){
        if(!name.empty()&&!contains(name))throw std::invalid_argument("unknown pipeline relinquishment stage: "+name);
        stop_=std::move(name);handoff_=std::move(callback);return *this;
    }
    pipeline_plan& relinquish_after(const Stage& stage,handoff_callback callback={}){
        return relinquish_after(stage.name(),std::move(callback));
    }
    template<class Keeper> void install(sh_context* c,Keeper& keeper)const{
        if(mull_)check_pipeline(sh_set_pipeline(c,mull_->c_str()),c,"MuLL pipeline");
        for(const auto& stage:native_){
            auto run=keeper.hold(std::make_shared<std::function<int(sh_context*)>>(stage.run));
            sh_pipeline_stage raw{stage.name.c_str(),static_cast<sh_artifact_level>(stage.level),invoke,run};
            check_pipeline(sh_pipeline_add_stage(c,&raw),c,stage.name);
        }
        for(const auto& stage:scripts_)
            check_pipeline(sh_pipeline_add_script(c,stage.name.c_str(),static_cast<sh_artifact_level>(stage.level),
                            stage.engine.c_str(),stage.source.c_str(),stage.filename.c_str()),c,stage.name);
        for(const auto& stage:rewrites_){
            std::deque<std::vector<sh_eqsat_term>> storage;
            std::vector<sh_eqsat_rule> rules;
            size_t remaining=4096;
            for(const auto& rule:stage.rules)
                rules.push_back({term_view(rule.left,storage,0,remaining),
                                 term_view(rule.right,storage,0,remaining)});
            check_pipeline(sh_pipeline_add_eqsat(c,stage.name.c_str(),static_cast<sh_artifact_level>(stage.level),
                           rules.data(),rules.size()),c,stage.name);
        }
        for(const auto& place:placements_)
            check_pipeline(sh_pipeline_place(c,place.anchor.c_str(),place.name.c_str(),place.after?1:0),c,place.name);
        if(stop_){
            auto callback=handoff_&&!stop_->empty()?keeper.hold(std::make_shared<handoff_callback>(handoff_)):nullptr;
            check_pipeline(sh_pipeline_relinquish_after(c,stop_->c_str(),callback?invoke_handoff:nullptr,callback),
                           c,"pipeline handoff");
        }
    }
};
} // namespace shiba30::frontend
