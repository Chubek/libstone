#pragma once
// Project snapshots and memoized frontend queries. Only immutable snapshots
// cross the compiler/callback boundary; no borrowed sh_context escapes.
#include <shiba30/frontend_core.hpp>
#include <atomic>
#include <any>
#include <istream>
#include <ostream>
#include <compare>
#include <future>
#include <limits>
#include <mutex>
#include <stop_token>
#include <shared_mutex>
#include <thread>
#include <tuple>

namespace shiba30::project {
struct source_id { std::uint64_t value=0; auto operator<=>(const source_id&) const = default; };
struct node_id { std::uint64_t value=0; auto operator<=>(const node_id&) const = default; };
using revision_t=std::uint64_t;
struct cancelled : error { cancelled():error("frontend query cancelled"){} };
inline void checkpoint(std::stop_token s) { if(s.stop_requested()) throw cancelled(); }

struct source {
    source_id id;
    revision_t revision=0;
    string path, module, profile, bytes;
    std::set<source_id> imports;
};
struct snapshot {
    revision_t revision=0;
    std::uint64_t next_source=1; // monotonic, including erased sources
    std::map<source_id,std::shared_ptr<const source>> sources;
    std::map<string,source_id,std::less<>> paths, modules;
    const source& get(source_id id) const {
        auto i=sources.find(id); if(i==sources.end()) throw error("unknown source"); return *i->second;
    }
    source_id by_path(string_view name) const {
        auto i=paths.find(name);if(i==paths.end())throw error("unknown source path");return i->second;
    }
    source_id by_module(string_view name) const {
        auto i=modules.find(name);if(i==modules.end())throw error("unresolved module");return i->second;
    }
    // Includes root itself; cycles are finite and deterministic.
    std::set<source_id> closure(source_id root) const {
        std::set<source_id> seen;
        std::vector<source_id> todo{root};
        while(!todo.empty()){
            auto id=todo.back();todo.pop_back();
            if(!seen.insert(id).second)continue;
            for(auto dep:get(id).imports)todo.push_back(dep);
        }
        return seen;
    }
    std::set<source_id> affected(const std::set<source_id>& changed) const {
        std::map<source_id,std::vector<source_id>> users;
        for(auto& [id,s]:sources)for(auto dep:s->imports)users[dep].push_back(id);
        auto result=changed;std::vector todo(changed.begin(),changed.end());
        while(!todo.empty()){auto id=todo.back();todo.pop_back();
            for(auto user:users[id])if(result.insert(user).second)todo.push_back(user);
        }
        return result;
    }
    std::vector<std::pair<source_id,revision_t>> stamp(source_id id) const {
        std::vector<std::pair<source_id,revision_t>> out;
        for(auto dep:closure(id))out.emplace_back(dep,get(dep).revision);
        return out;
    }
};
struct guarded_edit {
    source_id source;
    revision_t revision;
    size_t begin,end;
    string expected,replacement;
};
struct preview {
    snapshot before, after;
    std::set<source_id> changed;
};
// Validate a transaction against its exact immutable base. Insertion at the
// same boundary as another edit is intentionally rejected (no ordering guess).
inline preview prepare(const snapshot& before,std::vector<guarded_edit> edits) {
    if(edits.empty()||edits.size()>4096)throw error("empty/oversized edit transaction");
    if(before.revision==std::numeric_limits<revision_t>::max())throw error("revision exhausted");
    preview p{before,before,{}};
    p.after.revision++;
    std::map<source_id,std::vector<guarded_edit>> grouped;
    for(auto& e:edits)grouped[e.source].push_back(std::move(e));
    for(auto& [id,v]:grouped) {
        const auto& original=before.get(id);
        std::sort(v.begin(),v.end(),[](auto& a,auto& b){return std::tie(a.begin,a.end)<std::tie(b.begin,b.end);});
        for(size_t i=0;i<v.size();++i){
            auto& e=v[i];
            if(e.revision!=original.revision||e.begin>e.end||e.end>original.bytes.size()||
               original.bytes.compare(e.begin,e.end-e.begin,e.expected)!=0||e.expected==e.replacement)
                throw error("stale, invalid or no-op project edit");
            if(i){auto& a=v[i-1];
                if(a.end>e.begin||(a.end==e.begin&&(a.begin==a.end||e.begin==e.end)))
                    throw error("overlapping or ambiguous project edits");
            }
        }
        auto next=std::make_shared<source>(original);
        for(auto i=v.rbegin();i!=v.rend();++i){
            auto remaining=next->bytes.size()-(i->end-i->begin);
            if(remaining>64u<<20||i->replacement.size()>(64u<<20)-remaining)
                throw error("project edit exceeds source limit");
            next->bytes.replace(i->begin,i->end-i->begin,i->replacement);
        }
        next->revision=p.after.revision;p.after.sources[id]=std::move(next);p.changed.insert(id);
    }
    return p;
}

struct type_fact { string spelling; unsigned pointers=0; bool unsigned_type=false,read_only=false,has_extent=false; size_t extent=0; };
struct raw_node {
    sh_id native=SH_NONE;
    string kind,text;
    size_t begin=0,end=0; // prepared source, NOT original offsets
    std::vector<sh_id> children;
    std::optional<std::pair<size_t,size_t>> original_span;
    std::optional<type_fact> type;
    sh_id declaration=SH_NONE;
};
struct frontend_result {
    bool ok=false,physical_snapshot=false;
    sh_semantic_state semantics=SH_SEMANTIC_NOT_RUN;
    string error, output, prepared_source, original_source, original_file;
    std::vector<raw_node> nodes;
    std::vector<diagnostic_record> diagnostics;
    std::vector<string> diagnostic_json;
    // A project compiler may discover imports, but may read only already
    // declared sources. Reconcile imports through workspace::set_imports
    // and repeat the query before considering this result authoritative.
    std::optional<std::set<source_id>> discovered_imports;
    std::any incremental_state; // optional provider-owned immutable cache data
};
inline frontend_result capture(const frontend::translation& t,std::stop_token stop={}) {
    frontend_result r;
    r.ok=t.ok();r.semantics=t.semantic_status();r.error=t.error();r.output=t.output();
    r.prepared_source=t.tree().source();r.original_source=t.original_source();r.original_file=t.original_filename();
    r.physical_snapshot=t.input_is_original();
    auto d=t.diagnostics();r.diagnostics=d.records();
    if(!r.physical_snapshot)for(auto& x:r.diagnostics){
        if(x.logical_file.empty())x.logical_file=x.file;
        if(!x.logical_line)x.logical_line=x.line;
        x.file.clear();x.span.reset();x.line=x.byte_column=0;
    }
    for(size_t i=0;i<d.size();++i){checkpoint(stop);
        try{r.diagnostic_json.push_back(d.render(i,SH_DIAG_JSON));}catch(const std::exception&){r.diagnostic_json.emplace_back();}
    }
    if(t.tree().root()!=SH_NONE) {
        t.tree().walk([&](sh_id id,const node& n,size_t){
            checkpoint(stop); if(r.nodes.size()>=200000)throw error("project AST node limit");
            raw_node out{id,n.kind,n.text,n.begin,n.end,n.children,{},{},SH_NONE};
            size_t b=0,e=0;
            if(r.physical_snapshot&&sh_source_span(t.native(),n.begin,n.end,&b,&e))
                out.original_span={{b,e}};
            sh_semantic_type type{};
            if(sh_semantic_type_at(t.native(),id,&type)&&type.spelling)out.type=type_fact{type.spelling,type.pointers,bool(type.is_unsigned),bool(type.read_only),bool(type.has_extent),type.extent};
            out.declaration=sh_semantic_declaration(t.native(),id);
            r.nodes.push_back(std::move(out));
        });
    }
    return r;
}
// Compiler callbacks are deterministic for the supplied closure and dedicated
// provider generation. A fresh registry compile is a concrete default adapter.
// No filesystem preprocessing, scripts, imports or output paths are enabled;
// callers needing those must supply a snapshot-aware resource/provider adapter.
using compiler=std::function<frontend_result(const snapshot&,source_id,std::stop_token)>;
inline compiler registry_compiler(frontend::registry registry,frontend::options opts={}) {
    opts.no_preprocess=true;opts.no_scripts=true;opts.no_system_includes=true;
    opts.allow_import=false;opts.sink="memory";opts.path.clear();opts.target="ast";
    return [registry=std::move(registry),opts=std::move(opts)](const snapshot& s,source_id id,std::stop_token stop){
        checkpoint(stop);const auto& unit=s.get(id);
        auto translation=registry.compile(unit.profile,unit.bytes,unit.path,opts);
        checkpoint(stop);return capture(translation,stop);
    };
}
struct stable_node {
    node_id id;
    raw_node raw;
    std::vector<node_id> children;
    std::optional<node_id> declaration;
};
struct analysis {
    source_id source;
    revision_t source_revision=0;
    std::vector<std::pair<source_id,revision_t>> dependencies;
    std::uint64_t compiler_generation=0;
    frontend_result frontend;
    std::shared_ptr<const project::source> source_snapshot;
    std::vector<stable_node> nodes;
    bool imports_current=true;
    const stable_node& get(node_id id) const {
        for(auto& n:nodes)if(n.id==id)return n;
        throw error("unknown stable node");
    }
    std::vector<node_id> at(size_t offset) const {
        std::vector<node_id> out;
        for(auto& n:nodes)if(n.raw.original_span) {
            auto [b,e]=*n.raw.original_span;
            if((offset>=b&&offset<e)||(b==e&&offset==b))out.push_back(n.id);
        }
        return out;
    }
};

// Bounded sparse byte-location index (native logical line convention: LF).
// No full per-byte or per-line table is allocated for large inputs.
class byte_positions {
    struct entry{size_t offset,line,column;};
    string_view source_;
    std::vector<entry> entries_{{0,1,1}};
public:
    explicit byte_positions(string_view source):source_(source) {
        size_t line=1,column=1;
        for(size_t i=0;i<source.size();++i){
            if(source[i]=='\n'){++line;column=1;}else ++column;
            if((i+1)%256==0)entries_.push_back({i+1,line,column});
        }
    }
    std::pair<size_t,size_t> locate(size_t offset)const{
        if(offset>source_.size())throw error("source offset outside snapshot");
        auto base=entries_.at(offset/256);size_t line=base.line,column=base.column;
        for(auto i=base.offset;i<offset;++i){if(source_[i]=='\n'){++line;column=1;}else ++column;}
        return {line,column};
    }
};
struct source_delta {size_t begin,old_end,new_end;};
inline source_delta changed_range(string_view old_bytes,string_view new_bytes) {
    size_t prefix=0,tail=0;
    while(prefix<std::min(old_bytes.size(),new_bytes.size())&&old_bytes[prefix]==new_bytes[prefix])++prefix;
    while(tail<std::min(old_bytes.size()-prefix,new_bytes.size()-prefix)&&
          old_bytes[old_bytes.size()-tail-1]==new_bytes[new_bytes.size()-tail-1])++tail;
    return {prefix,old_bytes.size()-tail,new_bytes.size()-tail};
}
struct incremental_input {
    std::shared_ptr<const analysis> previous;
    std::optional<source_delta> delta;
    bool dependencies_changed=true;
};
using incremental_compiler=std::function<frontend_result(const snapshot&,source_id,const incremental_input&,std::stop_token)>;
inline incremental_compiler incremental_adapter(compiler c) {
    if(!c)throw error("missing project compiler");
    return [c=std::move(c)](const snapshot& s,source_id id,const incremental_input&,std::stop_token stop){return c(s,id,stop);};
}

// Portable owning workspace snapshot. The binary format uses big-endian
// unsigned 64-bit lengths/IDs/revisions and exact string bytes, no pointers,
// generated code, parser state, or untrusted executable descriptors.
namespace snapshot_io {
inline constexpr string_view magic="SHIBA30-PROJECT/1\n";
inline void number(std::ostream& out,std::uint64_t v){
    char bytes[8];for(unsigned i=0;i<8;++i)bytes[i]=static_cast<char>(v>>(56-8*i));out.write(bytes,8);
    if(!out)throw error("project snapshot write failed");
}
inline std::uint64_t number(std::istream& in){
    unsigned char bytes[8];in.read(reinterpret_cast<char*>(bytes),8);if(!in)throw error("truncated project snapshot");
    std::uint64_t v=0;for(auto b:bytes)v=(v<<8)|b;return v;
}
inline void bytes(std::ostream& out,string_view data){number(out,data.size());out.write(data.data(),static_cast<std::streamsize>(data.size()));if(!out)throw error("project snapshot write failed");}
inline string bytes(std::istream& in,size_t& remaining,size_t maximum) {
    auto n=number(in);if(n>remaining||n>maximum)throw error("project snapshot byte limit");
    remaining-=size_t(n);string s(size_t(n),'\0');in.read(s.data(),static_cast<std::streamsize>(s.size()));
    if(!in)throw error("truncated project snapshot");
    return s;
}
inline void validate(const snapshot& s) {
    if(!s.next_source||s.sources.size()>100000||s.sources.size()!=s.paths.size()||s.sources.size()!=s.modules.size())
        throw error("invalid project snapshot identities");
    for(auto& [id,p]:s.sources){
        if(!p||id.value==0||id.value>=s.next_source||p->id!=id||!p->revision||p->revision>s.revision||
           p->path.empty()||p->module.empty()||p->profile.empty()||
           p->path.find('\0')!=string::npos||p->module.find('\0')!=string::npos||p->profile.find('\0')!=string::npos||
           p->path.size()>4096||p->module.size()>4096||p->profile.size()>4096||p->bytes.size()>64u<<20||
           s.by_path(p->path)!=id||s.by_module(p->module)!=id||p->imports.size()>100000)
            throw error("invalid project snapshot source");
        for(auto dep:p->imports)(void)s.get(dep);
    }
}
inline void save(std::ostream& out,const snapshot& s) {
    validate(s);out.write(magic.data(),static_cast<std::streamsize>(magic.size()));
    number(out,s.revision);number(out,s.sources.size());number(out,s.next_source);
    for(auto& [id,p]:s.sources){
        number(out,id.value);number(out,p->revision);bytes(out,p->path);bytes(out,p->module);bytes(out,p->profile);bytes(out,p->bytes);
        number(out,p->imports.size());for(auto dep:p->imports)number(out,dep.value);
    }
}
inline snapshot load(std::istream& in,size_t byte_limit=256u<<20) {
    string header(magic.size(),'\0');in.read(header.data(),static_cast<std::streamsize>(header.size()));
    if(!in||header!=magic)throw error("unsupported project snapshot format");
    snapshot s;s.revision=number(in);auto count=number(in);s.next_source=number(in);
    if(count>100000)throw error("project snapshot node limit");
    size_t edges=0;
    for(std::uint64_t i=0;i<count;++i){
        auto p=std::make_shared<source>();p->id={number(in)};p->revision=number(in);
        p->path=bytes(in,byte_limit,4096);p->module=bytes(in,byte_limit,4096);p->profile=bytes(in,byte_limit,4096);
        p->bytes=bytes(in,byte_limit,64u<<20);
        auto imports=number(in);if(imports>100000||imports>1000000-edges)throw error("project snapshot import limit");
        edges+=size_t(imports);
        for(std::uint64_t j=0;j<imports;++j)if(!p->imports.insert({number(in)}).second)throw error("duplicate project import");
        if(!s.sources.emplace(p->id,p).second||!s.paths.emplace(p->path,p->id).second||!s.modules.emplace(p->module,p->id).second)
            throw error("duplicate project snapshot identity");
    }
    if(in.peek()!=std::char_traits<char>::eof())throw error("trailing project snapshot bytes");
    validate(s);return s;
}
} // namespace snapshot_io

namespace detail {
// Intern exact structural descriptors across the current and previous tree.
// This is collision-free (no digest-based identity) and uses O(nodes+edges)
// stored descriptors. Byte positions are not part of structural identity.
using signature=std::uint64_t;
struct canonical_key {
    string_view kind,text;
    std::vector<signature> children;
    auto operator<=>(const canonical_key&) const = default;
};
using canonical_table=std::map<canonical_key,signature>;
struct node_index {
    const std::vector<raw_node>& nodes;
    std::map<sh_id,size_t> by_id;
    std::vector<signature> sig;
    std::vector<unsigned char> mark;
    std::vector<unsigned> indegree;
    explicit node_index(const std::vector<raw_node>& n,canonical_table& table)
        :nodes(n),sig(n.size()),mark(n.size()),indegree(n.size()){
        if(n.size()>200000)throw error("project AST node limit");
        for(size_t i=0;i<n.size();++i)
            if(n[i].native==SH_NONE||!by_id.emplace(n[i].native,i).second||n[i].begin>n[i].end)
                throw error("invalid project AST node");
        for(auto& node:n)for(auto child:node.children){
            if(++indegree[at(child)]>1)throw error("shared project AST child");
        }
        if(!n.empty()){
            if(std::count(indegree.begin(),indegree.end(),0u)!=1)
                throw error("project AST must be one rooted tree");
            auto root=std::find(indegree.begin(),indegree.end(),0u)-indegree.begin();
            compute(size_t(root),0,table);
            if(std::count(mark.begin(),mark.end(),2u)!=static_cast<decltype(std::count(mark.begin(),mark.end(),2u))>(mark.size()))
                throw error("disconnected project AST");
        }
    }
    size_t at(sh_id id) const {auto i=by_id.find(id);if(i==by_id.end())throw error("unresolved project AST child");return i->second;}
    signature compute(size_t i,unsigned depth,canonical_table& table){
        if(depth>1024||mark[i]==1)throw error("project AST depth/cycle limit");
        if(mark[i]==2)return sig[i];
        mark[i]=1;
        auto& n=nodes[i];canonical_key key{n.kind,n.text,{}};
        key.children.reserve(n.children.size());
        for(auto id:n.children)key.children.push_back(compute(at(id),depth+1,table));
        auto [it,inserted]=table.try_emplace(std::move(key),table.size()+1);
        (void)inserted;sig[i]=it->second;mark[i]=2;return sig[i];
    }
};
inline std::vector<stable_node> identify(const frontend_result& result,const analysis* old,
                                         std::uint64_t& next,std::stop_token stop) {
    canonical_table table;
    node_index index(result.nodes,table);
    std::optional<node_index> previous;
    if(old)previous.emplace(old->frontend.nodes,table);
    std::map<signature,std::vector<size_t>> current_keys,old_keys;
    for(size_t i=0;i<index.sig.size();++i)current_keys[index.sig[i]].push_back(i);
    if(previous)for(size_t i=0;i<previous->sig.size();++i)old_keys[previous->sig[i]].push_back(i);
    const bool same_text=old&&old->frontend.prepared_source==result.prepared_source;
    std::vector<stable_node> out;
    for(size_t i=0;i<result.nodes.size();++i){
        checkpoint(stop);auto& raw=result.nodes[i];node_id identity{};
        if(previous){
            auto k=index.sig[i];auto& candidates=old_keys[k];
            // Exact unchanged prepared snapshot + position is also safe for
            // identical repeated siblings. Otherwise only unique matches.
            if(same_text&&i<old->nodes.size()&&
               previous->sig[i]==k&&raw.begin==previous->nodes[i].begin&&raw.end==previous->nodes[i].end) identity=old->nodes[i].id;
            else if(current_keys[k].size()==1&&candidates.size()==1)
                identity=old->nodes[candidates.front()].id;
        }
        if(!identity.value){if(next==std::numeric_limits<std::uint64_t>::max())throw error("node IDs exhausted");identity={next++};}
        out.push_back({identity,raw,{},{}});
    }
    for(auto& n:out){
        for(auto c:n.raw.children)n.children.push_back(out[index.at(c)].id);
        if(n.raw.declaration!=SH_NONE){auto i=index.by_id.find(n.raw.declaration);if(i!=index.by_id.end())n.declaration=out[i->second].id;}
    }
    return out;
}
} // namespace detail

class workspace {
    mutable std::mutex mutex_;
    mutable std::shared_mutex execution_;
    snapshot current_;
    std::uint64_t next_node_=1,compiler_generation_=1;
    incremental_compiler compile_;
    bool parallel_safe_=false;
    std::map<source_id,std::shared_ptr<const analysis>> cache_;
    std::map<source_id,std::shared_ptr<const analysis>> history_; // most recent result per live source
    revision_t advance() {
        if(current_.revision==std::numeric_limits<revision_t>::max())throw error("project revision exhausted");
        return ++current_.revision;
    }
    void invalidate(const std::set<source_id>& changed) {
        for(auto id:current_.affected(changed))cache_.erase(id);
    }
public:
    explicit workspace(compiler c,bool parallel_safe=false):workspace(incremental_adapter(std::move(c)),parallel_safe){}
    explicit workspace(incremental_compiler c,bool parallel_safe=false):compile_(std::move(c)),parallel_safe_(parallel_safe){
        if(!compile_)throw error("missing project compiler");
    }
    // Restoration is explicit and reattaches a trusted compiler. Source/module
    // IDs and revisions persist; AST IDs/cached products are session-local.
    static std::unique_ptr<workspace> restore(snapshot s,compiler c,bool parallel_safe=false) {
        snapshot_io::validate(s);auto result=std::make_unique<workspace>(std::move(c),parallel_safe);
        result->current_=std::move(s);return result;
    }
    static std::unique_ptr<workspace> restore(snapshot s,incremental_compiler c,bool parallel_safe=false) {
        snapshot_io::validate(s);auto result=std::make_unique<workspace>(std::move(c),parallel_safe);
        result->current_=std::move(s);return result;
    }
    snapshot view() const {std::lock_guard lock(mutex_);return current_;}
    std::uint64_t generation() const {std::lock_guard lock(mutex_);return compiler_generation_;}
    source_id put(string path,string module,string profile,string bytes) {
        if(path.empty()||module.empty()||profile.empty()||path.size()>4096||module.size()>4096||profile.size()>4096||bytes.size()>64u<<20||
           path.find('\0')!=string::npos||module.find('\0')!=string::npos||profile.find('\0')!=string::npos)
            throw error("invalid project source");
        std::lock_guard lock(mutex_);
        auto p=current_.paths.find(path);auto m=current_.modules.find(module);
        if(p!=current_.paths.end()) {
            auto id=p->second;auto& prior=current_.get(id);
            if(prior.module!=module)throw error("module identity cannot change in put");
            if(prior.profile==profile&&prior.bytes==bytes)return id;
            auto next=std::make_shared<source>(prior);
            next->profile=std::move(profile);next->bytes=std::move(bytes);next->revision=advance();
            current_.sources[id]=std::move(next);invalidate({id});return id;
        }
        if(m!=current_.modules.end())throw error("duplicate project module");
        if(current_.sources.size()>=100000||current_.next_source==std::numeric_limits<std::uint64_t>::max())throw error("project source limit");
        source_id id{current_.next_source++};
        auto next=std::make_shared<source>(source{id,advance(),path,module,std::move(profile),std::move(bytes),{}});
        current_.paths.emplace(std::move(path),id);current_.modules.emplace(std::move(module),id);
        current_.sources.emplace(id,std::move(next));return id;
    }
    // Names are profile-resolved module names, not an inferred filesystem path.
    void set_imports(source_id id,const std::vector<string>& modules) {
        if(modules.size()>100000)throw error("project import limit");
        std::lock_guard lock(mutex_);std::set<source_id> next;
        for(auto& m:modules)next.insert(current_.by_module(m));
        auto& before=current_.get(id);if(before.imports==next)return;
        auto unit=std::make_shared<source>(before);unit->imports=std::move(next);unit->revision=advance();
        current_.sources[id]=std::move(unit);invalidate({id});
    }
    void rename(source_id id,string path,string module) {
        if(path.empty()||module.empty()||path.size()>4096||module.size()>4096||path.find('\0')!=string::npos||module.find('\0')!=string::npos)
            throw error("invalid project identity");
        std::lock_guard lock(mutex_);
        const auto& prior=current_.get(id);
        if(prior.path==path&&prior.module==module)return;
        if(auto i=current_.paths.find(path);i!=current_.paths.end()&&i->second!=id)throw error("duplicate path");
        if(auto i=current_.modules.find(module);i!=current_.modules.end()&&i->second!=id)throw error("duplicate module");
        auto unit=std::make_shared<source>(prior);unit->path=path;unit->module=module;
        unit->revision=advance();current_.paths.erase(prior.path);current_.modules.erase(prior.module);
        current_.paths.emplace(std::move(path),id);current_.modules.emplace(std::move(module),id);
        current_.sources[id]=std::move(unit);invalidate({id});
    }
    // Apply import discovery only against the exact dependency/configuration
    // snapshot that produced it; unresolved source IDs reject the update.
    bool reconcile(const analysis& r) {
        if(!r.frontend.discovered_imports)return false;
        std::lock_guard lock(mutex_);
        if(r.compiler_generation!=compiler_generation_||!current_.sources.contains(r.source)||
           current_.stamp(r.source)!=r.dependencies)throw error("stale import discovery");
        auto& base=current_.get(r.source);auto& imports=*r.frontend.discovered_imports;
        if(base.imports==imports)return false;
        for(auto i:imports)(void)current_.get(i);
        auto unit=std::make_shared<source>(base);unit->imports=imports;unit->revision=advance();
        current_.sources[r.source]=std::move(unit);invalidate({r.source});return true;
    }
    void erase(source_id id) {
        std::lock_guard lock(mutex_);const auto& old=current_.get(id);
        for(auto& [other,s]:current_.sources)if(other!=id&&s->imports.contains(id))
            throw error("cannot remove an imported module");
        advance();current_.paths.erase(old.path);current_.modules.erase(old.module);
        current_.sources.erase(id);cache_.erase(id);history_.erase(id);
    }
    void configure(compiler c,bool parallel_safe=false) {configure(incremental_adapter(std::move(c)),parallel_safe);}
    void configure(incremental_compiler c,bool parallel_safe=false) {
        if(!c)throw error("missing project compiler");
        std::lock_guard lock(mutex_);
        if(compiler_generation_==std::numeric_limits<std::uint64_t>::max())throw error("compiler generation exhausted");
        compile_=std::move(c);parallel_safe_=parallel_safe;++compiler_generation_;cache_.clear();history_.clear();
    }
    // Compare-and-swap all edited documents; nothing is changed on stale base.
    bool commit(const preview& p,std::optional<std::uint64_t> expected_generation={}) {
        std::lock_guard lock(mutex_);
        if(current_.revision!=p.before.revision||current_.sources!=p.before.sources||
           current_.paths!=p.before.paths||current_.modules!=p.before.modules||current_.next_source!=p.before.next_source||
           (expected_generation&&*expected_generation!=compiler_generation_))return false;
        // Recompute guards from exact project records; only bytes may change.
        if(current_.revision==std::numeric_limits<revision_t>::max()||p.changed.empty()||p.after.revision!=current_.revision+1||
           p.before.paths!=p.after.paths||p.before.modules!=p.after.modules||
           p.after.sources.size()!=current_.sources.size()||p.after.next_source!=current_.next_source)throw error("invalid project preview");
        for(auto& [id,b]:current_.sources){
            auto& a=p.after.get(id);
            if(p.changed.contains(id)){
                if(a.id!=id||a.path!=b->path||a.module!=b->module||a.profile!=b->profile||
                   a.imports!=b->imports||a.revision!=p.after.revision||a.bytes==b->bytes||a.bytes.size()>64u<<20)
                    throw error("invalid edited project document");
            }else if(p.after.sources.at(id)!=b)throw error("unlisted edited project document");
        }
        for(auto id:p.changed)(void)p.after.get(id);
        auto affected=p.after.affected(p.changed);snapshot replacement=p.after;
        std::swap(current_,replacement);for(auto id:affected)cache_.erase(id);return true;
    }
    // Compile a supplied preview snapshot without publishing to the cache.
    frontend_result check(const snapshot& s,source_id id,std::stop_token stop={}) const {
        incremental_compiler c;bool safe;{std::lock_guard lock(mutex_);c=compile_;safe=parallel_safe_;}
        checkpoint(stop);(void)s.closure(id);
        return execute(c,s,id,{},safe,stop);
    }
    std::shared_ptr<const analysis> query(source_id id,std::stop_token stop={}) {
        checkpoint(stop);snapshot s;incremental_compiler c;std::uint64_t generation;bool safe;incremental_input incremental;
        {
            std::lock_guard lock(mutex_);auto found=cache_.find(id);
            if(found!=cache_.end()){checkpoint(stop);return found->second;}
            s=current_;(void)s.get(id);c=compile_;generation=compiler_generation_;safe=parallel_safe_;
            if(auto old=history_.find(id);old!=history_.end()&&old->second->source_snapshot&&
               old->second->source_snapshot->profile==s.get(id).profile)incremental.previous=old->second;
        }
        const auto stamp=s.stamp(id);
        if(incremental.previous){
            incremental.delta=changed_range(incremental.previous->source_snapshot->bytes,s.get(id).bytes);
            auto dependencies_without_root=[id](auto values){std::erase_if(values,[&](auto v){return v.first==id;});return values;};
            incremental.dependencies_changed=
                incremental.previous->source_snapshot->imports!=s.get(id).imports||
                dependencies_without_root(stamp)!=dependencies_without_root(incremental.previous->dependencies);
        }
        auto product=execute(c,s,id,incremental,safe,stop);checkpoint(stop);
        std::lock_guard lock(mutex_);checkpoint(stop);
        // An in-flight result cannot overwrite a newer revision or configuration.
        if(generation!=compiler_generation_||!current_.sources.contains(id)||current_.stamp(id)!=stamp)
            throw error("frontend query superseded by project change");
        if(auto found=cache_.find(id);found!=cache_.end())return found->second;
        auto result=std::make_shared<analysis>();result->source=id;result->source_revision=s.get(id).revision;
        result->dependencies=stamp;result->compiler_generation=generation;result->source_snapshot=s.sources.at(id);
        result->imports_current=!product.discovered_imports||*product.discovered_imports==s.get(id).imports;
        auto old=history_.find(id);
        for(auto& n:product.nodes){
            if(n.end>product.prepared_source.size()||(n.original_span&&(n.original_span->first>n.original_span->second||n.original_span->second>s.get(id).bytes.size())))
                throw error("project AST source span outside snapshot");
        }
        result->nodes=detail::identify(product,old==history_.end()?nullptr:old->second.get(),next_node_,stop);
        result->frontend=std::move(product);checkpoint(stop);
        history_[id]=result;
        if(result->imports_current)cache_[id]=result;
        return result;
    }
    // Bounded parallel queries are opt-in: services sharing external mutable
    // state may not be marked safe. Each returned result owns its snapshot facts.
    std::vector<std::shared_ptr<const analysis>> query_many(const std::vector<source_id>& ids,
                                                           size_t jobs=1,std::stop_token stop={}) {
        bool safe;revision_t start;std::uint64_t generation;{std::lock_guard lock(mutex_);safe=parallel_safe_;start=current_.revision;generation=compiler_generation_;}
        jobs=std::max<size_t>(1,std::min<size_t>(jobs,16));
        if(!safe)jobs=1;
        std::vector<std::shared_ptr<const analysis>> out(ids.size());
        for(size_t begin=0;begin<ids.size();begin+=jobs){
            checkpoint(stop);auto end=std::min(ids.size(),begin+jobs);
            if(jobs==1){out[begin]=query(ids[begin],stop);continue;}
            std::vector<std::future<std::shared_ptr<const analysis>>> tasks;
            for(size_t i=begin;i<end;++i)tasks.push_back(std::async(std::launch::async,[&,i]{return query(ids[i],stop);}));
            for(size_t i=begin;i<end;++i)out[i]=tasks[i-begin].get();
        }
        {std::lock_guard lock(mutex_);if(current_.revision!=start||compiler_generation_!=generation)throw error("project changed during bulk query");}
        return out;
    }
private:
    frontend_result execute(const incremental_compiler& c,const snapshot& s,source_id id,const incremental_input& incremental,bool safe,std::stop_token stop) const {
        if(safe){std::shared_lock gate(execution_);checkpoint(stop);auto r=c(s,id,incremental,stop);checkpoint(stop);return r;}
        std::unique_lock gate(execution_);checkpoint(stop);auto r=c(s,id,incremental,stop);checkpoint(stop);return r;
    }
};
} // namespace shiba30::project
