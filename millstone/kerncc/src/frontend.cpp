#include <kerncc/kerncc.hpp>
#include <shiba30.h>
#include <shiba30_semantic.h>
#include <shiba30_policy.h>
#include <algorithm>
#include <map>
#include <optional>
#include <memory>
#include <set>
#include <sstream>

namespace millstone::kerncc {
namespace {
using am8::kernir::Node; using am8::kernir::Export; using am8::kernir::Parameter;
using am8::kernir::source;
using Context=std::unique_ptr<sh_context,decltype(&sh_free)>;
Json type(const sh_context* c,sh_id id) {
    sh_semantic_type t{};
    if(!sh_semantic_type_at(c,id,&t))return nullptr;
    return {{"spelling",t.spelling?t.spelling:""},{"pointers",t.pointers},
            {"unsigned",bool(t.is_unsigned)},{"readonly",bool(t.read_only)},
            {"has_extent",bool(t.has_extent)},{"extent",t.extent}};
}
void check(sh_context* c,int ok) { if(!ok)throw Error(std::string("Shiba30: ")+sh_error(c)); }
std::string trim(std::string_view x) {
    auto a=x.find_first_not_of(" \t\r\n"); if(a==x.npos)return {};
    return std::string(x.substr(a,x.find_last_not_of(" \t\r\n")-a+1));
}
struct Capture {
    const sh_context* ctx;
    Module& m;
    const Parameters& p;
    std::map<sh_id,std::uint32_t> ids;
    std::vector<std::pair<std::uint32_t,sh_id>> bindings;
    std::vector<std::string> physical;
    std::size_t edges=0;
    std::uint32_t visit(sh_id id,std::size_t depth=1) {
        if(auto it=ids.find(id);it!=ids.end())return it->second;
        if(depth>p.limits.depth || ids.size()>=p.limits.nodes)
            throw Error("KernIR extraction budget exceeded");
        sh_node sn{}; if(!sh_get(ctx,SH_AST,id,&sn))throw Error("missing Shiba AST node");
        if(sn.count>p.limits.edges-edges)throw Error("KernIR extraction edge budget exceeded");
        edges+=sn.count;
        Node n; n.kind=sn.kind; n.text=sn.text?sn.text:"";
        n.origin.begin=sn.begin; n.origin.end=sn.end;
        const char* filename=nullptr; size_t line=0;
        if(sh_location(ctx,sn.begin,&filename,&line)&&filename)n.origin.file=filename;
        n.origin.line=line; n.type=type(ctx,id);
        for(std::size_t i=0;i<sn.count;i++)n.children.push_back(visit(sn.children[i],depth+1));
        auto index=static_cast<std::uint32_t>(m.nodes.size());
        if(index>=p.limits.nodes||index==UINT32_MAX)throw Error("KernIR node budget exceeded");
        m.nodes.push_back(std::move(n));
        const char* physical_file=nullptr;
        if(!sh_physical_file(ctx,sn.begin,&physical_file)||!physical_file)
            throw Error("missing Shiba physical source location");
        physical.emplace_back(physical_file);
        ids[id]=index; bindings.emplace_back(index,sh_semantic_declaration(ctx,id));
        return index;
    }
    void finish() {
        for(auto [index,decl]:bindings)
            if(auto it=ids.find(decl);it!=ids.end())m.nodes[index].declaration=it->second;
    }
};
const Node* child(const Module& m,const Node& n,std::string_view kind) {
    for(auto id:n.children)if(m.nodes[id].kind==kind)return &m.nodes[id];
    return nullptr;
}
bool flag(const Module& m,const Node& n,std::string_view token) {
    for(auto i:n.children)if(m.nodes[i].kind=="specifier"&&m.nodes[i].text==token)return true;
    return false;
}
bool same_file(std::string_view a,std::string_view b) {
    if(a==b)return true;
    std::error_code ec;
    auto pa=std::filesystem::absolute(std::filesystem::path(a),ec).lexically_normal();
    if(ec)return false;
    auto pb=std::filesystem::absolute(std::filesystem::path(b),ec).lexically_normal();
    return !ec&&pa==pb;
}
// Only direct function declarators are automatically exposed. Function-pointer
// objects and complex declarators remain in the full AST, not as false callables.
void make_export(Module& m,const Parameters& p,std::uint32_t id,const Node& enclosing,
                 const Node& specs,const Node& decl,bool def,const std::vector<std::string>& physical,
                 bool facts_only=false) {
    auto& node=m.nodes[id];
    auto params=child(m,decl,"parameters");
    if(!params || child(m,decl,"declarator") || child(m,decl,"array") || node.text.empty())return;
    auto old=std::find_if(m.exports.begin(),m.exports.end(),[&](const Export& v){return v.name==node.text;});
    if(facts_only && old==m.exports.end())return;
    if(!p.exports.empty()&&std::find(p.exports.begin(),p.exports.end(),node.text)==p.exports.end())return;
    auto local=flag(m,specs,"static"), inl=flag(m,specs,"inline");
    if(!facts_only&&local&&(!inl||!p.export_static_inline)&&p.exports.empty())return;
    if(!facts_only&&!same_file(physical[id],m.filename)&&p.exports.empty())return;
    if(child(m,node,"asm-name") || (&node!=&enclosing && child(m,enclosing,"asm-name")))
        throw Error("unsupported assembler symbol name on function export: "+node.text);
    Export e; e.name=node.text; e.node=id; e.definition=def; e.local=local;
    e.symbol=local?"krn_export_"+e.name:e.name;
    e.call_abi="c-default";
    auto unsafe=[&](auto&& self,const Node& n)->bool {
        if(n.kind.find("attribute")!=std::string::npos||n.kind=="asm-name")return true;
        for(auto c:n.children)if(self(self,m.nodes[c]))return true;
        return false;
    };
    auto direct_attribute=[&](const Node& n) {
        for(auto c:n.children)if(m.nodes[c].kind.find("attribute")!=std::string::npos)return true;
        return false;
    };
    if(unsafe(unsafe,specs)||unsafe(unsafe,decl)||direct_attribute(node)||direct_attribute(enclosing))
        e.call_abi="unknown";
    e.result="";
    for(auto i:specs.children) {
        const auto& s=m.nodes[i];
        if(s.kind=="specifier"&&(s.text=="static"||s.text=="extern"||s.text=="inline"||s.text=="_Noreturn"))continue;
        if(!e.result.empty())e.result+=" ";
        e.result+=trim(source(m,s));
    }
    for(auto i:decl.children)if(m.nodes[i].kind=="pointer")e.result+=" "+trim(source(m,m.nodes[i]));
    e.declaration=trim(source(m,specs))+" "+trim(source(m,decl));
    for(auto i:params->children) {
        const auto& n=m.nodes[i];
        if(n.kind=="variadic"){e.variadic=true;continue;}
        if(n.kind!="parameter")continue;
        auto spelling=trim(source(m,n));
        if(spelling=="void"&&n.text.empty()&&params->children.size()==1)continue;
        e.parameters.push_back(Parameter{n.text,spelling,n.type});
    }
    if(params->children.empty()) e.variadic=true; // old-style non-prototype, not a checked FFI signature
    if(old==m.exports.end())m.exports.push_back(std::move(e));
    else {
        // A calling convention attribute on any redeclaration can affect the
        // function even when the chosen definition does not repeat it.
        bool unknown=old->call_abi=="unknown"||e.call_abi=="unknown";
        bool internal=old->local||e.local;
        if(!facts_only&&def&&!old->definition)*old=std::move(e);
        if(unknown)old->call_abi="unknown";
        if(internal) { old->local=true; old->symbol="krn_export_"+old->name; }
    }
}
void extract(Module& m,const Parameters& p,const std::vector<std::string>& physical) {
    std::set<std::string> inline_in_input;
    auto scan=[&](bool facts_only) {
      for(auto i:m.nodes[m.root].children) {
        const auto& n=m.nodes[i]; auto spec=child(m,n,"specifiers");
        if(!spec)continue;
        if(!facts_only&&flag(m,*spec,"inline")&&same_file(physical[i],m.filename)) {
            if(n.kind=="function")inline_in_input.insert(n.text);
            else if(n.kind=="declaration")
                for(auto b:n.children)if(m.nodes[b].kind=="binding")inline_in_input.insert(m.nodes[b].text);
        }
        if(n.kind=="function") {
            if(auto d=child(m,n,"declarator"))make_export(m,p,i,n,*spec,*d,true,physical,facts_only);
        } else if(n.kind=="declaration") {
            for(auto b:n.children)if(m.nodes[b].kind=="binding")
                if(auto d=child(m,m.nodes[b],"declarator"))make_export(m,p,b,n,*spec,*d,false,physical,facts_only);
        }
      }
    };
    scan(false);
    // Included declarations are not automatic exports, but their ABI attributes,
    // assembler names and linkage still apply to a selected redeclaration.
    scan(true);
    if(p.exports.empty())
        std::erase_if(m.exports,[&](const Export& e) {
            return e.local&&(!p.export_static_inline||!inline_in_input.contains(e.name));
        });
    for(const auto& name:p.exports)if(std::none_of(m.exports.begin(),m.exports.end(),[&](const Export& e){return e.name==name;}))
        throw Error("requested function export not found: "+name);
}
// Retain the checked C23 signature graph for the dynamic ABI. The old
// flattened type facts remain unchanged for existing KernIR consumers.
std::string pointee_key(const sh_context* c,sh_c23_type_id id,unsigned depth=0) {
    sh_c23_type_info t{};
    if(depth>24||!sh_c23_type_at(c,id,&t))return "unknown";
    std::string key;
    if(t.kind==SH_C23_POINTER)key="pointer("+pointee_key(c,t.inner,depth+1)+")";
    else if(t.kind==SH_C23_ARRAY)key="array("+std::to_string(t.extent)+","+pointee_key(c,t.inner,depth+1)+")";
    else {
        key=std::string(t.spelling?t.spelling:"")+" "+(t.tag?t.tag:"");
        if(t.kind==SH_C23_STRUCT||t.kind==SH_C23_UNION)key+="#"+std::to_string(t.nominal_origin);
    }
    // Top-level pointee constness is handled separately by the bridge;
    // nested qualifiers are part of pointer compatibility.
    if(depth&&t.qualifiers)key+=" qualifiers="+std::to_string(t.qualifiers);
    return key;
}
std::optional<Json> abi_type(const sh_context* c, sh_c23_type_id id, unsigned depth=0) {
    if(depth>24 || id==SH_C23_TYPE_NONE)return {};
    sh_c23_type_info t{};
    if(!sh_c23_type_at(c,id,&t)||(t.qualifiers&SH_C23_ATOMIC))return {};
    std::string spelling=t.spelling?t.spelling:"", tag=t.tag?t.tag:"";
    Json out={{"name",spelling},{"tag",tag}};
    if(t.kind==SH_C23_VOID) { out["kind"]="void"; return out; }
    if(!t.layout.has_size||!t.layout.has_alignment||!t.layout.size||
       t.layout.size>1024*1024||!t.layout.alignment||t.layout.alignment>alignof(std::max_align_t))return {};
    out["size"]=t.layout.size;out["align"]=t.layout.alignment;
    switch(t.kind) {
    case SH_C23_INTEGER:
        if(!t.signedness_known || (t.integer_bits!=8&&t.integer_bits!=16&&
           t.integer_bits!=32&&t.integer_bits!=64&&spelling!="_Bool"&&spelling!="bool"))return {};
        out["kind"]="integer";out["unsigned"]=bool(t.is_unsigned);
        out["boolean"]=spelling=="_Bool"||spelling=="bool";
        return out;
    case SH_C23_FLOATING:
        if(spelling!="float"&&spelling!="double"&&spelling!="long double")return {};
        out["kind"]="real";return out;
    case SH_C23_POINTER: {
        sh_c23_type_info inner{};
        if(!sh_c23_type_at(c,t.inner,&inner)||inner.kind==SH_C23_FUNCTION)return {};
        out["kind"]="pointer";
        // Pointers are represented as session handles, not raw Lua addresses.
        // Do not recursively expand pointees (recursive records are legal).
        out["pointee"]=pointee_key(c,t.inner);
        out["const_pointee"]=bool(inner.qualifiers&SH_C23_CONST);
        return out;
    }
    case SH_C23_STRUCT: case SH_C23_UNION: {
        if(!t.complete||!t.members||t.members>256)return {};
        out["kind"]=t.kind==SH_C23_STRUCT?"struct":"union";
        out["nominal_origin"]=t.nominal_origin;
        out["fields"]=Json::array();
        for(size_t i=0;i<t.members;++i) {
            sh_c23_member_info member{};
            if(!sh_c23_type_member(c,id,i,&member)||!member.name||
               !am8::kernir::identifier(member.name)||!member.has_offset||
               member.bit_width!=SH_NONE)return {};
            auto field=abi_type(c,member.type,depth+1);
            if(!field||field->at("kind")=="void"||member.offset>t.layout.size||
               field->at("size").get<size_t>()>t.layout.size-member.offset)return {};
            out["fields"].push_back({{"name",member.name},{"offset",member.offset},{"type",*field}});
        }
        return out;
    }
    case SH_C23_ARRAY: {
        if(!t.has_extent||!t.extent||t.extent>65536)return {};
        auto elem=abi_type(c,t.inner,depth+1);
        if(!elem||elem->at("kind")=="void"||
           elem->at("size").get<size_t>()*t.extent!=t.layout.size)return {};
        out["kind"]="array";out["extent"]=t.extent;out["element"]=*elem;return out;
    }
    default:return {};
    }
}
void capture_abi(const sh_context* c, Module& m, const Capture& cap) {
    std::vector<sh_id> reverse(m.nodes.size(),SH_NONE);
    for(const auto& [id,index]:cap.ids)reverse[index]=id;
    for(auto& e:m.exports) {
        if(!e.definition||e.variadic||e.call_abi!="c-default"||e.parameters.size()>8)continue;
        const auto fn=sh_c23_type_for_node(c,reverse[e.node]);
        sh_c23_type_info t{};
        if(!sh_c23_type_at(c,fn,&t)||t.kind!=SH_C23_FUNCTION||
           t.parameters!=e.parameters.size()||t.variadic)continue;
        auto ret=abi_type(c,t.inner);
        if(!ret||ret->at("kind")=="array")continue;
        std::vector<Json> args;
        for(size_t i=0;i<e.parameters.size();++i) {
            auto a=abi_type(c,sh_c23_type_parameter(c,fn,i));
            // The bridge typedefs normalized checked parameter declarations.
            // Single array parameters undergo C's pointer adjustment.
            const auto& p=e.parameters[i];
            if(!a||a->at("kind")=="void"||a->at("kind")=="array"||
               am8::kernir::bridge_parameter_declaration(p).empty())break;
            args.push_back(std::move(*a));
        }
        if(args.size()!=e.parameters.size())continue;
        if(!m.nodes[e.node].type.is_object())m.nodes[e.node].type=Json::object();
        m.nodes[e.node].type["abi"]=std::move(*ret);
        for(size_t i=0;i<args.size();++i) {
            if(!e.parameters[i].type.is_object())e.parameters[i].type=Json::object();
            e.parameters[i].type["abi"]=std::move(args[i]);
        }
    }
}
void analyze(Module& m) {
    Json calls=Json::array(),bindings=Json::array(),counts=Json::object();
    for(std::size_t i=0;i<m.nodes.size();i++) {
        const auto& n=m.nodes[i];
        auto& count=counts[n.kind]; if(count.is_null())count=0;
        count=count.get<std::size_t>()+1;
        if(n.kind=="call"&&!n.children.empty()) {
            const auto& callee=m.nodes[n.children[0]];
            calls.push_back({{"node",i},{"callee",callee.kind=="identifier"?Json(callee.text):Json(nullptr)},
                             {"binding",callee.declaration}});
        }
        if(n.declaration>=0)bindings.push_back({i,n.declaration});
    }
    m.evidence["analysis"]={{"node_kinds",counts},{"calls",calls},{"bindings",bindings},
                            {"effects","unknown"},{"ownership","unknown"},{"wcet","unknown"}};
}
} // namespace
Module Compiler::compile(Input input) const {
    const auto& p=parameters_;
    if(!p.limits.bytes||!p.limits.nodes||!p.limits.edges||!p.limits.depth||p.native_optimization>3)
        throw Error("invalid translation parameters");
    auto f=apply_filters(std::move(input),p,filters_);
    Context ctx(sh_new(),sh_free); if(!ctx)throw Error("cannot create Shiba context");
    auto c=ctx.get(); auto pol=sh_default_policy();
    pol.permissions=SH_ALLOW_IMPORTS; // no scripts, native plugins or process providers
    pol.input_bytes=std::min(pol.input_bytes,p.limits.bytes);
    pol.tree_nodes=std::min(pol.tree_nodes,p.limits.nodes);
    check(c,sh_set_policy(c,&pol));
    check(c,sh_set_c_standard(c,201112));
    check(c,sh_set_semantic_analysis(c,1));
    for(auto& d:p.includes)check(c,sh_include(c,d.c_str()));
    for(auto& d:p.defines)check(c,sh_define(c,d.c_str()));
    check(c,sh_pipeline_relinquish_after(c,"analyze",nullptr,nullptr));
    sh_options o{}; o.target="ast"; o.no_scripts=1; o.no_system_includes=!p.allow_system_includes;
    check(c,sh_compile(c,f.input.bytes.data(),f.input.bytes.size(),f.input.filename.c_str(),&o));
    auto status=sh_semantic_status(c);
    if(status!=SH_SEMANTIC_CHECKED && !(p.allow_incomplete_semantics&&status==SH_SEMANTIC_INCOMPLETE))
        throw Error("Shiba30 did not produce checked semantics");
    if(!sh_pipeline_relinquished(c)||sh_pipeline_artifact(c)!=SH_ARTIFACT_ANALYZED)
        throw Error("missing analyzed AST handoff");
    Module m; m.name=f.input.name; m.filename=f.input.filename; m.original=f.input.bytes;
    size_t bytes=0; auto s=sh_source(c,&bytes); if(!s||bytes>p.limits.bytes)throw Error("invalid prepared source");
    m.prepared.assign(s,bytes);
    m.options={{"preset",p.preset==Preset::OneAndDone?"One-and-Done":"Ever-Lasting"},
        {"native_optimization",p.native_optimization},{"defines",p.defines},
        {"include_paths",p.includes},{"collect_analysis",p.collect_analysis},
        {"system_includes",p.allow_system_includes}};
    sh_semantic_target t{}; sh_semantic_alignments a{};
    check(c,sh_semantic_get_target(c,&t)); check(c,sh_semantic_get_alignments(c,&a));
    m.target={{"char_bits",t.char_bits},{"short_bits",t.short_bits},{"int_bits",t.int_bits},
        {"long_bits",t.long_bits},{"long_long_bits",t.long_long_bits},{"pointer_bits",t.pointer_bits},
        {"char_signed",bool(t.char_is_signed)},{"int_alignment",a.int_alignment},
        {"pointer_alignment",a.data_pointer_alignment},{"float_alignment",a.float_alignment},
        {"double_alignment",a.double_alignment}};
    m.evidence={{"frontend","Shiba30"},{"semantic_status",status==SH_SEMANTIC_CHECKED?"checked":"incomplete"},
        {"c_standard",201112},{"prepared_sha256",am8::kernir::sha256(m.prepared)},
        {"filter_chain",std::move(f.history)}};
    m.evidence["filtered_sha256"]=am8::kernir::sha256(f.input.bytes);
    Capture cap{c,m,p,{}, {},{},0}; m.root=cap.visit(sh_root(c,SH_AST)); cap.finish();
    std::set<std::string> files;
    for(size_t i=0;i<sh_included_file_count(c);++i) {
        const char* file=sh_included_file(c,i);
        if(file&&*file&&!same_file(file,m.filename))files.insert(file);
    }
    m.dependencies.assign(files.begin(),files.end());
    extract(m,p,cap.physical);
    capture_abi(c,m,cap);
    if(p.collect_analysis) {
        analyze(m); Json digests=Json::object();
        for(const auto& dependency:m.dependencies) {
            std::error_code ec;
            if(std::filesystem::is_regular_file(dependency,ec))
                digests[dependency]=am8::kernir::sha256(read_file(dependency,p.limits.bytes));
        }
        m.evidence["observed_dependency_sha256"]=std::move(digests);
    }
    am8::kernir::verify(m,p.limits); return m;
}
Module Compiler::compile_file(const std::filesystem::path& path,std::string name) const {
    if(name.empty())name=path.stem().string();
    auto abs=std::filesystem::absolute(path).lexically_normal();
    return compile({std::move(name),abs.string(),read_file(abs,parameters_.limits.bytes)});
}
} // namespace millstone::kerncc
