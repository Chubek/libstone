#include "internal.hpp"
#include "config.hpp"
#include "shiba30_features.h"
#include "shiba30_ir.h"
#include "pipeline_eqsat.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <nlohmann/json.hpp>
#define LIBDSL_FIRESTONE 1
#include "libdsl/LibDSL.hpp"

namespace {
const char *stageName(sh_context::Stage stage) {
    switch (stage) {
        case sh_context::idle: return "idle";
        case sh_context::input: return "input";
        case sh_context::prepared: return "prepared";
        case sh_context::parsed: return "parsed";
        case sh_context::transformed: return "transformed";
        case sh_context::adapted: return "adapted";
        case sh_context::rendered: return "serialized";
        case sh_context::done: return "delivery requested";
    }
    return "unknown";
}
constexpr std::array builtinStages{
    sh_stage_record{"input",SH_ARTIFACT_INPUT,1},
    sh_stage_record{"prepare",SH_ARTIFACT_PREPARED,1},
    sh_stage_record{"parse",SH_ARTIFACT_PARSED,1},
    sh_stage_record{"analyze",SH_ARTIFACT_ANALYZED,1},
    sh_stage_record{"transform",SH_ARTIFACT_TRANSFORMED,1},
    sh_stage_record{"adapt",SH_ARTIFACT_ADAPTED,1},
    sh_stage_record{"serialize",SH_ARTIFACT_SERIALIZED,1},
    sh_stage_record{"deliver",SH_ARTIFACT_DELIVERED,1}
};
constexpr size_t stageLimit = 1024;
bool validLevel(sh_artifact_level level) {
    std::underlying_type_t<sh_artifact_level> raw;
    std::memcpy(&raw, &level, sizeof raw);
    return raw >= SH_ARTIFACT_INPUT && raw <= SH_ARTIFACT_DELIVERED;
}
bool validName(string_view name) {
    return !name.empty() && name.size() <= 128 &&
           std::all_of(name.begin(),name.end(),[](unsigned char ch) {
               return (ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||
                      (ch>='0'&&ch<='9')||ch=='_'||ch=='-'||ch=='.'||ch==':';
           });
}
bool builtin(string_view name) {
    return std::any_of(builtinStages.begin(),builtinStages.end(),
                       [&](const auto& s){return name==s.name;});
}
bool known(const sh_context& c, const string& name) {
    return builtin(name)||c.pipelineStages.contains(name);
}
template<class F> int configurePipeline(sh_context* c,F f) {
    return c&&c->protect([&]{
        require(!c->running && !c->diagnostics.notifying(),"pipeline configuration locked");
        c->error.clear();
        f();
    });
}
void appendBounded(string& s,string_view part,size_t cap) {
    require(s.size()<=cap&&part.size()<=cap-s.size(),"handoff snapshot exceeds policy output limit");
    s.append(part);
}
// A bounded, side-effect-free inspector's representation. This is not a
// serialization stage; do not invoke format, sink or other provider callbacks.
string snapshot(const sh_context& c,const string& name) {
    using J=nlohmann::json;
    auto header=J{{"stage",name},{"artifact",c.pipelineArtifact==SH_ARTIFACT_ADAPTED?"graph":"ast"},
                  {"semantic_status",sh_semantic_state_name(c.semanticState)},{"file",c.file}};
    const char* contract=sh_ir_verification(&c);
    if(c.pipelineArtifact!=SH_ARTIFACT_ADAPTED) header["root"]=c.trees[SH_AST].root;
    else header["ir_verification"]={{"structural",contract!=nullptr},
        {"contract",contract?J(contract):J(nullptr)},{"semantic_checked",c.semanticState==SH_SEMANTIC_CHECKED}};
    header["semantic_revision"]=std::to_string(c.semanticRevision);
    string out=header.dump();out.pop_back();
    const auto cap=c.policy.output_bytes;
    auto append=[&](string_view bytes){appendBounded(out,bytes,cap);};
    auto seq=[&](const char* key,const auto& values,auto convert) {
        append(",\"");append(key);append("\":[");
        bool first=true;size_t id=0;
        for(const auto& item:values) {
            if(!first)append(",");
            append(convert(item,id++).dump());first=false;
        }
        append("]");
    };
    if(c.pipelineArtifact==SH_ARTIFACT_ADAPTED) {
        seq("instructions",c.ir,[&](const Insn& n,size_t i) {
            J row{{"id",i},{"op",n.op},{"text",n.text},{"origin",n.origin}};
            if(contract)row["effects"]=c.irEffects[i];
            if(n.origin==SH_NONE) {
                row["provenance"]={{"kind","synthetic-or-unspecified"}};
                if(contract)row["provenance"]={{"kind","synthetic"},{"reason",c.irSyntheticOrigins[i]}};
            } else if(n.origin<c.trees[SH_AST].nodes.size()) {
                const auto& node=c.trees[SH_AST].nodes[n.origin];
                J provenance={{"kind","ast-node"},{"node",n.origin},{"prepared_file",c.file},
                              {"begin",node.begin},{"end",node.end}};
                const char* logical=nullptr;size_t line=0,begin=0,end=0;
                if(sh_location(&c,node.begin,&logical,&line)&&logical) {
                    provenance["logical_file"]=logical;provenance["logical_line"]=line;
                }
                if(sh_source_span(&c,node.begin,node.end,&begin,&end)) {
                    provenance["original_input_begin"]=begin;provenance["original_input_end"]=end;
                }
                row["provenance"]=std::move(provenance);
            }
            return row;
        });
        seq("edges",c.edges,[](const Edge& e,size_t) {
            return J{{"from",e.from},{"to",e.to},{"relation",e.relation}};
        });
    } else {
        seq("nodes",c.trees[SH_AST].nodes,[](const Node& n,size_t i) {
            return J{{"id",i},{"kind",n.kind},{"text",n.text},{"begin",n.begin},{"end",n.end},{"children",n.children}};
        });
    }
    append("}\n");return out;
}
// Deliberately not derived from std::exception: MuLL annotates ordinary errors,
// but a successful relinquishment is a control transfer, not a program error.
struct Relinquished {};
struct CallbackGuard {
    sh_context& c;
    explicit CallbackGuard(sh_context& ctx,const string& name):c(ctx) {
        c.pipelineActive=name;c.pipelineCallback=true;
    }
    ~CallbackGuard(){c.pipelineActive.clear();c.pipelineCallback=false;}
};
struct HandoffGuard {
    sh_context& c;
    explicit HandoffGuard(sh_context& ctx):c(ctx){c.pipelineHandoffRunning=true;}
    ~HandoffGuard(){c.pipelineHandoffRunning=false;}
};

int stageWriter(void* target,const void* bytes,size_t size) noexcept {
    return sh_pipeline_write(static_cast<sh_context*>(target),bytes,size);
}

void scriptStage(sh_context& c,const sh_context::PipelineStage& s) {
    require(!c.no_scripts&&sh_policy_allows(&c,SH_ALLOW_SCRIPTS),"pipeline script stages disabled");
    const auto& input = c.pipelineArtifact==SH_ARTIFACT_INPUT ? c.original : c.source;
    auto artifact=[&]() -> string {
        if(c.pipelineArtifact<=SH_ARTIFACT_PREPARED)return input;
        if(c.pipelineArtifact<=SH_ARTIFACT_ADAPTED)return snapshot(c,s.name);
        if(c.pipelineArtifact==SH_ARTIFACT_DELIVERED&&c.sink=="memory")return c.output;
        return c.payload;
    };
    if(s.engine=="mull") {
        using V=mull::Value;
        mull::Runtime vm(vector<std::filesystem::path>{});
        vm.stdoutSink=[&](string_view bytes){
            c.check(sh_pipeline_write(&c,bytes.data(),bytes.size()),"stage output failed");
        };
        V::Object api;
        auto bind=[&](const string& key,size_t count,auto fn) {
            api[key]=V(V::Native([count,fn](const V::List& args){
                mull::arity(args,count);return fn(args);
            }));
        };
        bind("Source",0,[&](const auto&){return V(input);});
        bind("StageName",0,[&](const auto&){return V(s.name);});
        bind("Artifact",0,[&](const auto&){auto bytes=artifact();require(bytes.size()<=c.policy.output_bytes,"stage artifact snapshot exceeds policy limit");return V(std::move(bytes));});
        bind("StagePayload",1,[&](const V::List& args){
            auto it=c.pipelinePayloads.find(args[0].string());
            require(it!=c.pipelinePayloads.end(),"no payload from stage");
            return V(it->second);
        });
        bind("InstructionCount",0,[&](const auto&){return V(double(c.ir.size()));});
        bind("Instruction",1,[&](const V::List& args){
            auto index=args[0].number();
            require(index>=0&&index<c.ir.size()&&std::floor(index)==index,"invalid instruction ID");
            const auto& n=c.ir[static_cast<size_t>(index)];
            return V(V::Object{{"op",n.op},{"text",n.text},{"origin",double(n.origin)}});
        });
        bind("EdgeCount",0,[&](const auto&){return V(double(c.edges.size()));});
        bind("Edge",1,[&](const V::List& args){
            auto index=args[0].number();
            require(index>=0&&index<c.edges.size()&&std::floor(index)==index,"invalid edge index");
            const auto& e=c.edges[static_cast<size_t>(index)];
            return V(V::Object{{"from",double(e.from)},{"to",double(e.to)},{"relation",e.relation}});
        });
        bind("Count",0,[&](const auto&){return V(double(c.trees[SH_AST].nodes.size()));});
        bind("Root",0,[&](const auto&){
            require(c.trees[SH_AST].root!=SH_NONE,"no AST at this stage");
            return V(double(c.trees[SH_AST].root));
        });
        bind("Node",1,[&](const V::List& args){
            auto index=args[0].number();
            require(index>=0&&index<c.trees[SH_AST].nodes.size()&&std::floor(index)==index,"invalid AST node ID");
            const auto& n=c.trees[SH_AST].nodes[static_cast<size_t>(index)];
            V::List children;for(auto id:n.children)children.emplace_back(double(id));
            return V(V::Object{{"kind",n.kind},{"text",n.text},{"begin",double(n.begin)},
                               {"end",double(n.end)},{"children",std::move(children)}});
        });
        bind("Write",1,[&](const V::List& args) {
            const auto& data=args[0].string();
            c.check(sh_pipeline_write(&c,data.data(),data.size()),"stage output failed");return V{};
        });
        bind("SemanticStatus",0,[&](const auto&){return V(string(sh_semantic_state_name(c.semanticState)));});
        vm.extendFirestone({{"Shiba", std::move(api)}});
        vm.run(s.source,s.filename);return;
    }
    auto bytes=artifact();
    require(bytes.size()<=c.policy.output_bytes,"stage artifact snapshot exceeds policy limit");
    sh_script_data data{s.filename.c_str(),input.c_str(),s.name.c_str(),1,&c,bytes.data(),bytes.size()};
    char error[1024]{};
    auto fn=s.engine=="lua"?sh_lua:sh_tcl;
    c.check(fn(s.source.c_str(),&data,stageWriter,&c,error,sizeof error),
            s.engine+" pipeline stage failed: "+error);
}
} // namespace

int sh_pipeline_add_stage(sh_context* c,const sh_pipeline_stage* stage) {
    return configurePipeline(c,[&]{
        require(stage&&stage->name&&validName(stage->name)&&stage->run&&validLevel(stage->level),"invalid pipeline stage");
        require(!known(*c,stage->name)&&c->pipelineStages.size()<stageLimit,"duplicate pipeline stage or stage limit exceeded");
        c->pipelineStages.emplace(stage->name,sh_context::PipelineStage{stage->name,stage->level,stage->run,stage->user,{},{},{}});
    });
}
int sh_pipeline_add_script(sh_context* c,const char* name,sh_artifact_level level,
                           const char* engine,const char* source,const char* filename) {
    return configurePipeline(c,[&]{
        require(name&&validName(name)&&validLevel(level)&&engine&&source,"invalid pipeline script stage");
        require(sh_policy_allows(c,SH_ALLOW_SCRIPTS),"pipeline script stages denied by trust policy");
        require(string_view(engine)=="lua"||string_view(engine)=="tcl"||string_view(engine)=="mull","unknown pipeline script engine");
        require(string_view(engine)=="mull"||sh_has_capability(string_view(engine)=="lua"?"script.lua":"script.tcl"),"pipeline script engine unavailable");
        require(string_view(source).size()<=4u*1024u*1024u,"pipeline script exceeds 4 MiB");
        require(!known(*c,name)&&c->pipelineStages.size()<stageLimit,"duplicate pipeline stage or stage limit exceeded");
        c->pipelineStages.emplace(name,sh_context::PipelineStage{name,level,nullptr,nullptr,engine,source,filename&&*filename?filename:name});
    });
}
int sh_pipeline_add_eqsat(sh_context* c,const char* name,sh_artifact_level level,
                          const sh_eqsat_rule* rules,size_t count) {
    return configurePipeline(c,[&]{
        if(!name||!*name)name="eqsat-rewrite";
        require(validName(name)&&validLevel(level)&&level>=SH_ARTIFACT_PARSED&&level<=SH_ARTIFACT_TRANSFORMED,
                "Eqsat pipeline stage requires a parsed, analyzed or transformed AST");
        require(!known(*c,name)&&c->pipelineStages.size()<stageLimit,"duplicate pipeline stage or stage limit exceeded");
        auto owned=std::make_shared<shiba_eqsat::Rules>(shiba_eqsat::copyRules(rules,count));
        c->pipelineStages.emplace(name,sh_context::PipelineStage{name,level,shiba_eqsat::run,owned.get(),{},{},{},owned});
    });
}
int sh_pipeline_place(sh_context* c,const char* anchor,const char* name,int after) {
    return configurePipeline(c,[&]{
        require(anchor&&name&&known(*c,anchor)&&c->pipelineStages.contains(name),"unknown pipeline anchor or stage");
        require(!c->pipelineAnchors.contains(name),"pipeline stage already placed");
        string parent=anchor;
        size_t depth=0;
        for(;;) {
            require(parent!=name,"pipeline placement cycle");
            require(depth++<128,"pipeline placement depth exceeds 128");
            auto it=c->pipelineAnchors.find(parent);
            if(it==c->pipelineAnchors.end())break;
            parent=it->second;
        }
        // Copy both maps before publishing so allocation failures preserve plan.
        auto placements=after?c->pipelineAfter:c->pipelineBefore;
        auto anchors=c->pipelineAnchors;
        placements[anchor].emplace_back(name);anchors.emplace(name,anchor);
        if(after)c->pipelineAfter.swap(placements);
        else c->pipelineBefore.swap(placements);
        c->pipelineAnchors.swap(anchors);
    });
}
int sh_pipeline_relinquish_after(sh_context* c,const char* name,sh_pipeline_handoff fn,void* user) {
    return configurePipeline(c,[&]{
        require(!name||!*name||known(*c,name),"unknown pipeline relinquishment stage");
        c->pipelineStop=name?name:"";c->pipelineHandoffFn=fn;c->pipelineHandoffUser=user;
        if(c->pipelineStop.empty()){c->pipelineHandoffFn=nullptr;c->pipelineHandoffUser=nullptr;}
    });
}
int sh_pipeline_reset(sh_context* c) {
    return configurePipeline(c,[&]{
        c->pipeline.clear();c->pipelineStages.clear();c->pipelineBefore.clear();c->pipelineAfter.clear();
        c->pipelineAnchors.clear();c->pipelineStop.clear();c->pipelineHandoffFn=nullptr;c->pipelineHandoffUser=nullptr;
    });
}
void sh_context::resetPipelineResult() noexcept {
    pipelineTrace.clear();pipelinePayloads.clear();pipelineExecuted.clear();pipelineHandoff.clear();
    pipelineSnapshot.clear();pipelineActive.clear();pipelineArtifact=SH_ARTIFACT_INPUT;
    pipelinePayloadBytes=0;pipelineCallback=false;pipelineHandoffRunning=false;
}
const char* sh_pipeline_relinquished(const sh_context* c) {
    return c&&!c->pipelineHandoff.empty()?c->pipelineHandoff.c_str():nullptr;
}
sh_artifact_level sh_pipeline_artifact(const sh_context* c) {return c?c->pipelineArtifact:SH_ARTIFACT_INPUT;}
const char* sh_pipeline_original(const sh_context* c,size_t* n) {
    if(n)*n=c?c->original.size():0;
    return c?c->original.data():nullptr;
}
const void* sh_pipeline_handoff_bytes(const sh_context* c,size_t* n) {
    if(n)*n=0;
    if(!c||c->pipelineHandoff.empty())return nullptr;
    const string* bytes=nullptr;
    switch(c->pipelineArtifact) {
        case SH_ARTIFACT_INPUT:bytes=&c->original;break;
        case SH_ARTIFACT_PREPARED:bytes=&c->source;break;
        case SH_ARTIFACT_SERIALIZED:bytes=&c->payload;break;
        case SH_ARTIFACT_DELIVERED:bytes=c->sink=="memory"?&c->output:&c->payload;break;
        default:if(!c->pipelineSnapshot.empty())bytes=&c->pipelineSnapshot;break;
    }
    if(!bytes||bytes->size()>c->policy.output_bytes)return nullptr;
    if(n)*n=bytes->size();return bytes->data();
}
size_t sh_pipeline_trace_count(const sh_context* c){return c?c->pipelineTrace.size():0;}
int sh_pipeline_trace_at(const sh_context* c,size_t i,sh_stage_record* out) {
    if(!c||!out||i>=c->pipelineTrace.size())return 0;
    const auto& s=c->pipelineTrace[i];*out={s.name.c_str(),s.level,s.builtin?1:0};return 1;
}
size_t sh_pipeline_stage_count(const sh_context* c) {return c?builtinStages.size()+c->pipelineStages.size():0;}
int sh_pipeline_stage_at(const sh_context* c,size_t i,sh_stage_record* out) {
    if(!c||!out||i>=sh_pipeline_stage_count(c))return 0;
    if(i<builtinStages.size())*out=builtinStages[i];
    else{
        auto it=c->pipelineStages.begin();std::advance(it,i-builtinStages.size());
        *out={it->first.c_str(),it->second.level,0};
    }
    return 1;
}
int sh_pipeline_write(sh_context* c,const void* data,size_t n) {
    return c&&c->protect([&]{
        require(c->pipelineCallback&&!c->pipelineActive.empty(),"pipeline output outside custom stage");
        require((data||!n)&&c->pipelinePayloadBytes<=c->policy.output_bytes&&n<=c->policy.output_bytes-c->pipelinePayloadBytes,"pipeline output exceeds policy limit");
        auto& payload=c->pipelinePayloads[c->pipelineActive];
        if(n)payload.append(static_cast<const char*>(data),n);
        c->pipelinePayloadBytes+=n;
    });
}
const void* sh_pipeline_payload(const sh_context* c,const char* name,size_t* n) {
    if(n)*n=0;
    if(!c||!name)return nullptr;
    try {
        auto it=c->pipelinePayloads.find(name);if(it==c->pipelinePayloads.end())return nullptr;
        if(n)*n=it->second.size();return it->second.data();
    }catch(...){return nullptr;}
}

void sh_context::run() {
    using V = mull::Value;
    mull::Runtime vm(vector<std::filesystem::path>{});
    size_t mullOutputBytes=0;
    vm.stdoutSink = [&](string_view text) {
        require(mullOutputBytes<=policy.output_bytes&&text.size()<=policy.output_bytes-mullOutputBytes,
                "MuLL output exceeds policy limit");
        if(stdoutWriter)check(stdoutWriter(stdoutUser,text.data(),text.size()),"stdout write failed");
        else require(std::fwrite(text.data(),1,text.size(),stdout)==text.size(),"stdout write failed");
        mullOutputBytes+=text.size();
    };
    V::Object api;
    auto bindArgs = [&](const string &name, size_t arity, auto fn) {
        api[name] = V(V::Native([name, arity, fn](const V::List &args) {
            try {
                mull::arity(args, arity);
                return fn(args);
            } catch (const std::exception &e) {
                throw mull::Error("FS:Shiba:" + name + ": " + e.what());
            }
        }));
    };
    auto bind = [&](const string &name, auto fn) {
        bindArgs(name, 0, [fn](const V::List &) { return fn(); });
    };
    auto needStage = [&](bool allowed, const char *prerequisite) {
        if (!allowed)
            throw mull::Error(string(prerequisite) + " (current stage: " + stageName(stage) + ")");
    };
    const auto &ast = trees[SH_AST];
    auto handoff = [&](const string& name,bool configured) {
        require(!diagnostics.has_errors(),diagnostics.last_error());
        // Explicit MuLL Rewrite may have occurred since the last trace
        // record. Refuse an invalid syntax artifact without running a later
        // semantic stage: stale semantic facts remain marked stale.
        if(pipelineArtifact>=SH_ARTIFACT_PARSED&&pipelineArtifact<=SH_ARTIFACT_TRANSFORMED)validate();
        pipelineHandoff=name;
        if(pipelineArtifact>=SH_ARTIFACT_PARSED&&pipelineArtifact<=SH_ARTIFACT_ADAPTED) {
            // Materializing an inspection snapshot is optional; the owning
            // context and callback still retain the entire artifact if a
            // byte encoding cannot fit the bounded export or invalid UTF-8.
            try { pipelineSnapshot=snapshot(*this,name); }
            catch(...) { pipelineSnapshot.clear(); }
        }
        if(configured&&pipelineHandoffFn) {
            HandoffGuard guard(*this);
            check(pipelineHandoffFn(this,name.c_str(),pipelineArtifact,pipelineHandoffUser)==1,
                  "pipeline handoff callback failed");
            require(!diagnostics.has_errors(),diagnostics.last_error());
        }
        throw Relinquished{};
    };
    auto complete = [&](const string& name,bool standard) {
        check(true,"pipeline stage failed");
        require(!diagnostics.has_errors(),diagnostics.last_error());
        require(pipelineTrace.size()<4096,"pipeline trace exceeds stage execution limit");
        pipelineTrace.push_back({name,pipelineArtifact,standard});
        if(pipelineStop==name)handoff(name,true);
    };
    std::function<void(const string&,size_t)> custom;
    auto placed = [&](const string& anchor,bool after,size_t depth) {
        const auto& placements=after?pipelineAfter:pipelineBefore;
        auto it=placements.find(anchor);
        if(it!=placements.end())for(const auto& name:it->second)custom(name,depth+1);
    };
    custom = [&](const string& name,size_t depth) {
        require(depth<=128,"pipeline placement depth exceeds 128");
        auto it=pipelineStages.find(name);
        require(it!=pipelineStages.end(),"unknown pipeline stage: "+name);
        const auto& entry=it->second;
        require(!pipelineExecuted.contains(name),"custom pipeline stage executed more than once: "+name);
        require(entry.level==pipelineArtifact,"pipeline artifact contract mismatch: "+name);
        placed(name,false,depth);
        require(pipelineExecuted.insert(name).second,"pipeline stage executed more than once: "+name);
        {
            CallbackGuard guard(*this,name);
            if(entry.callback)check(entry.callback(this,entry.user)==1,"pipeline stage failed: "+name);
            else scriptStage(*this,entry);
        }
        if(pipelineArtifact>=SH_ARTIFACT_PARSED&&pipelineArtifact<=SH_ARTIFACT_TRANSFORMED) {
            validate();
            if(pipelineArtifact>=SH_ARTIFACT_ANALYZED&&semanticAnalysis)analyzeSelected();
        }
        complete(name,false);
        placed(name,true,depth);
    };
    auto execute = [&](const string& name,sh_artifact_level artifact,auto fn) {
        placed(name,false,0);
        fn();
        pipelineArtifact=artifact;
        complete(name,true);
        placed(name,true,0);
    };
    bindArgs("Stage",1,[&](const V::List& args){
        needStage(stage!=done,"call Stage before Deliver");
        custom(args[0].string(),0);return V{};
    });
    bindArgs("StagePayload",1,[&](const V::List& args){
        auto it=pipelinePayloads.find(args[0].string());
        require(it!=pipelinePayloads.end(),"no payload from stage");
        return V(it->second);
    });
    bind("Relinquish",[&]{
        needStage(stage!=done,"call Relinquish before Deliver");
        require(!pipelineTrace.empty(),"no completed pipeline stage");
        require(pipelineStop.empty(),"explicit MuLL handoff conflicts with configured relinquishment stage");
        handoff(pipelineTrace.back().name,false);return V{};
    });
    bind("ArtifactLevel",[&]{return V(double(pipelineArtifact));});
    bind("Preprocessing", [&] { return V(!no_pp); });
    bind("Target", [&] { return V(target); });
    bind("Source", [&] { return V(stage == input ? original : source); });
    bind("Count", [&] { return V(double(ast.nodes.size())); });
    bind("Root", [&] {
        needStage(ast.root != SH_NONE, "no AST; call Parse first");
        return V(double(ast.root));
    });
    bind("Extensions", [&] {
        V::List result;
        sh_atx_spec spec{};
        for (size_t i = 0; sh_atx_at(this, i, &spec); ++i) {
            result.emplace_back(V::Object{
                {"slot", string(atx_slot_name(spec.slot))}, {"label", string(spec.label)},
                {"ebnf", string(spec.ebnf)}, {"keyword", string(spec.keyword ? spec.keyword : "")},
                {"priority", double(spec.priority)}, {"max_tokens", double(spec.max_tokens)}});
        }
        return V(std::move(result));
    });
    bind("Pragmas", [&] {
        V::List result;
        for (auto &p : pragmas)
            result.emplace_back(
                V::Object{{"name", p.name}, {"argument", p.arg}, {"line", double(p.line)}});
        return V(std::move(result));
    });
    auto index = [&](const V &arg) {
        needStage(ast.root != SH_NONE, "no AST; call Parse first");
        double i = arg.number();
        require(i >= 0 && i < ast.nodes.size() && std::floor(i) == i,
                "invalid AST node ID; expected an integer in [0, Count())");
        return sh_id(i);
    };
    bindArgs("Node", 1, [&](const V::List &args) {
        const auto &n = ast.nodes[index(args[0])];
        V::List children;
        for (auto id : n.children)
            children.emplace_back(double(id));
        return V(V::Object{{"kind", n.kind},
                           {"text", n.text},
                           {"begin", double(n.begin)},
                           {"end", double(n.end)},
                           {"children", std::move(children)}});
    });
    bindArgs("Rewrite", 3, [&](const V::List &args) {
        needStage(stage == parsed, "call after Parse and before Transform");
        auto id = index(args[0]);
        const auto &kind = args[1].string();
        const auto &text = args[2].string();
        require(kind.find('\0') == string::npos && text.find('\0') == string::npos,
                "node kind and text cannot contain NUL bytes");
        check(sh_rewrite(this, id, kind.c_str(), text.c_str()), "rewrite failed");
        return V{};
    });
    bind("Preprocess", [&] {
        needStage(stage == input, "call before input preparation");
        require(!no_pp, "preprocessing is disabled; call UseInput");
        execute("prepare",SH_ARTIFACT_PREPARED,[&]{preprocess();require(source.size()<=policy.input_bytes,"prepared source exceeds policy input limit");stage=prepared;});
        return V{};
    });
    bind("UseInput", [&] {
        needStage(stage == input, "call before input preparation");
        require(no_pp, "preprocessing is enabled; call Preprocess");
        execute("prepare",SH_ARTIFACT_PREPARED,[&]{source=original;stage=prepared;});
        return V{};
    });
    bind("Parse", [&] {
        needStage(stage == prepared, "call after Preprocess or UseInput");
        execute("parse",SH_ARTIFACT_PARSED,[&]{
            // Parsing produces a validated syntax artifact, not semantic facts.
            // A handoff here must not execute a selected semantic provider.
            parse();stage=parsed;
        });
        return V{};
    });
    bind("Analyze", [&] {
        needStage(stage == parsed || stage == transformed,
                  "call after Parse or Transform, before Adapt or Serialize");
        execute("analyze",stage==transformed?SH_ARTIFACT_TRANSFORMED:SH_ARTIFACT_ANALYZED,[&]{
            // MuLL may have changed node kinds after Parse validated the tree.
            validate();
            if(semanticAnalysis)analyzeSelected();
            passesFor(SH_ANALYZE);
            if(semanticAnalysis)analyzeSelected();
        });
        return V{};
    });
    bind("Transform", [&] {
        needStage(stage == parsed, "call after Parse and before Adapt or Serialize");
        execute("transform",SH_ARTIFACT_TRANSFORMED,[&]{
            validate();
            if(semanticAnalysis)analyzeSelected();
            passesFor(SH_TRANSFORM);
            if(semanticAnalysis)analyzeSelected();
            stage=transformed;
        });
        return V{};
    });
    bind("Adapt", [&] {
        needStage(stage == transformed, "call after Transform and before Serialize");
        execute("adapt",SH_ARTIFACT_ADAPTED,[&]{
            if(semanticAnalysis)analyzeSelected();
            adapt();stage=adapted;
        });
        return V{};
    });
    bind("Serialize", [&] {
        if (target == "source")
            needStage(stage == prepared,
                      "source target requires Preprocess or UseInput, without Parse");
        else if (target == "graph" || target == "linear")
            needStage(stage == adapted, "graph and linear targets require Adapt");
        else
            needStage(stage == transformed, "syntax targets require Transform, without Adapt");
        execute("serialize",SH_ARTIFACT_SERIALIZED,[&]{
            if(semanticAnalysis&&target!="source")analyzeSelected();
            render();stage=rendered;
        });
        return V{};
    });
    // Call the selected sink only after the entire MuLL program succeeds.
    bind("Deliver", [&] {
        needStage(stage == rendered, "call once after Serialize");
        placed("deliver",false,0);
        stage = done;
        return V{};
    });
    vm.extendFirestone({{"Shiba", std::move(api)}});
    try {
        execute("input",SH_ARTIFACT_INPUT,[]{});
        require(pipeline.empty()||(!no_scripts&&sh_policy_allows(this,SH_ALLOW_SCRIPTS)),"custom MuLL pipeline disabled");
        vm.run(pipeline.empty()?string_view(shiba_pipeline):string_view(pipeline),"pipeline.mull");
        check(stage==done,string("pipeline.mull: program finished at stage '")+stageName(stage)+
                 "' without calling FS:Shiba:Deliver()");
        require(!diagnostics.has_errors(),diagnostics.last_error());
        // A requested stop that this target/script skipped is an error, not
        // silent successful delivery. Stops after the delivery stage itself
        // may only happen after its documented sink side effect.
        if(!pipelineStop.empty()&&pipelineStop!="deliver") {
            string ancestor=pipelineStop;
            auto next=pipelineAnchors.find(ancestor);
            while(next!=pipelineAnchors.end()&&next->second!="deliver") {
                ancestor=next->second;next=pipelineAnchors.find(ancestor);
            }
            auto post=pipelineAfter.find("deliver");
            require(next!=pipelineAnchors.end()&&post!=pipelineAfter.end()&&
                    std::find(post->second.begin(),post->second.end(),ancestor)!=post->second.end(),
                    "requested pipeline relinquishment stage was not reached: "+pipelineStop);
        }
        deliver();
        pipelineArtifact=SH_ARTIFACT_DELIVERED;
        complete("deliver",true);
        placed("deliver",true,0);
        require(pipelineStop.empty(),"requested pipeline relinquishment stage was not reached: "+pipelineStop);
    } catch(const Relinquished&) {
        require(!pipelineHandoff.empty(),"invalid relinquishment");
        require(!diagnostics.has_errors(),diagnostics.last_error());
        return;
    }
}
