#include <shiba30/interop.hpp>
#include <shiba30_policy.h>
#include <dynload.hpp>
#include <dyninvoke.hpp>

#include <array>
#include <cstring>
#include <set>
#include <sstream>

namespace shiba30::interop {
namespace {
using tourchstone::dynload::Library;
using tourchstone::dyninvoke::Signature;

bool ident(std::string_view s) {
    auto alpha=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    return !s.empty() && s.size()<=256 && alpha(s.front()) &&
           std::all_of(s.begin()+1,s.end(),[&](char c){return alpha(c)||(c>='0'&&c<='9');});
}
[[noreturn]] void reject(std::string message) {throw interop_error(std::move(message));}
std::string checked_text(std::string_view s,size_t limit=4096) {
    if (s.empty() || s.size()>limit || s.find('\0')!=s.npos) reject("invalid interoperability text");
    return std::string(s);
}
const dinv_type_t* native_type(value_kind k) {
    switch(k) {
    case value_kind::void_: return &dinv_type_void;
    case value_kind::boolean: return &dinv_type_bool;
    case value_kind::i8: return &dinv_type_i8;
    case value_kind::u8: return &dinv_type_u8;
    case value_kind::i16: return &dinv_type_i16;
    case value_kind::u16: return &dinv_type_u16;
    case value_kind::i32: return &dinv_type_i32;
    case value_kind::u32: return &dinv_type_u32;
    case value_kind::i64: return &dinv_type_i64;
    case value_kind::u64: return &dinv_type_u64;
    case value_kind::f32: return &dinv_type_f32;
    case value_kind::f64: return &dinv_type_f64;
    }
    reject("invalid interoperability scalar type");
}
dinv_abi_t resolve_abi(const std::string& n) {
    if (n=="host" || n=="auto") {
        auto abi=dinv_abi_host();
        if (abi==DINV_ABI_AUTO) reject("unsupported host ABI");
        return abi;
    }
    checked_text(n,128);
    dinv_abi_t abi=DINV_ABI_AUTO;
    tourchstone::dyninvoke::check(dinv_abi_for_name(n.c_str(),&abi));
    if (abi==DINV_ABI_AUTO) reject("unknown ABI");
    return abi;
}
std::vector<const dinv_type_t*> native_arguments(const signature& s) {
    if (s.parameters.size()>64) reject("foreign function parameter limit");
    std::vector<const dinv_type_t*> a;
    for (auto v:s.parameters) {
        if (v==value_kind::void_) reject("void parameter in foreign signature");
        a.push_back(native_type(v));
    }
    (void)native_type(s.result);
    return a;
}
void validate_signature(const signature& s) {
    (void)native_arguments(s);
    // Inspect-only configuration must be usable on hosts whose ABI has no
    // execution trampoline. Host resolution occurs only at layout/call.
    checked_text(s.abi,128);
    if (s.abi!="host" && s.abi!="auto") (void)resolve_abi(s.abi);
}
void validate_declarations(const module_spec& s) {
    if (!ident(s.name) || s.exports.size()>4096 || s.exports.empty())
        reject("invalid or oversized module declaration");
    checked_text(s.language,128);
    std::set<std::string> names;
    for (const auto& spec:s.exports) {
        if (!ident(spec.symbol) || !names.insert(spec.symbol).second)
            reject("invalid or duplicate foreign symbol declaration");
        switch(spec.kind) {
            case export_kind::scalar:validate_signature(spec.scalar_signature);break;
            case export_kind::handler:case export_kind::pass:case export_kind::semantic:
                if (spec.scalar_signature.result!=value_kind::void_ ||
                    !spec.scalar_signature.parameters.empty() ||
                    spec.scalar_signature.abi!="host")
                    reject("native frontend callbacks use their fixed Shiba30 C ABI, not scalar signatures");
                break;
            default:reject("unknown foreign export kind");
        }
    }
}
const export_spec& declaration(const module_spec& s,std::string_view name,export_kind kind) {
    auto it=std::find_if(s.exports.begin(),s.exports.end(),
                         [&](const auto& e){return e.symbol==name;});
    if (it==s.exports.end() || it->kind!=kind)
        reject("foreign symbol not declared with requested ABI: "+std::string(name));
    return *it;
}
void check_path(const module_spec& s) {
    std::error_code ec;
    auto real=std::filesystem::canonical(s.library,ec);
    if (ec || real!=s.library || !std::filesystem::is_regular_file(real,ec) || ec)
        reject("foreign library is no longer the declared canonical file");
}
bool defined_function(const Library& lib,const std::string& symbol) {
    // Refuse ambiguous raw symbol names, hidden/data/undefined entries,
    // aliases in dependencies, and resolver/indirect symbols.
    size_t matches=0;
    for (const auto& n:lib.symbols(TDYN_SYMBOL_TABLE_DYNAMIC)) {
        if (n.name && symbol==n.name && !n.undefined && n.exported && !n.hidden &&
            n.kind==TDYN_SYMBOL_FUNCTION) ++matches;
    }
    return matches==1;
}
module_inspection inspect_module(const module_spec& s) {
    check_path(s);
    const auto path=s.library.string();
    auto lib=Library::open(path,TDYN_OPEN_LOCAL|TDYN_OPEN_INSPECT_ONLY|TDYN_OPEN_REQUIRE_INSPECT);
    if (!lib.inspected() || lib.nativeLoaded()) reject("expected inspect-only Tourchstone handle");
    auto str=[](const char* p){return p?std::string(p):std::string();};
    module_inspection out;
    out.path=path;out.format=str(tdyn_library_format_name(lib.get()));
    out.architecture=str(tdyn_library_arch_name(lib.get()));
    out.abi=str(tdyn_library_abi_name(lib.get()));
    out.native_compatible=lib.nativeCompatibility()==TDYN_NATIVE_COMPAT_COMPATIBLE;
    for (const auto& spec:s.exports)
        out.function_matches[spec.symbol]=defined_function(lib,spec.symbol);
    return out;
}
struct loaded_symbol {
    Library library;
    void* address=nullptr;
};
loaded_symbol load_symbol(const module_spec& s,const export_spec& spec,bool scalar) {
    if (!s.allow_execution) reject("native execution not opted in for module "+s.name);
    auto info=inspect_module(s);
    if (!info.native_compatible || !info.function_matches.at(spec.symbol))
        reject("foreign module incompatible or symbol not a defined export: "+spec.symbol);
    auto path=s.library.string();
    dinv_abi_t object=DINV_ABI_AUTO;
    tourchstone::dyninvoke::check(dinv_abi_for_object(path.c_str(),&object));
    const auto host=resolve_abi("host");
    if (host!=object) reject("foreign image ABI does not match the host");
    if (scalar) {
        if (resolve_abi(spec.scalar_signature.abi)!=object)
            reject("declared call ABI does not match the image ABI");
        if (!dinv_abi_can_execute(object)) reject("dyninvoke has no execution trampoline for this ABI");
    }
    check_path(s);
    // This is the first point at which constructors/dependencies may run.
    // The host explicitly trusted this module and controls its filesystem.
    auto lib=Library::open(path,TDYN_OPEN_NOW|TDYN_OPEN_LOCAL|TDYN_OPEN_REQUIRE_INSPECT);
    if (!lib.nativeLoaded() || !defined_function(lib,spec.symbol))
        reject("foreign symbol changed before load");
    void* address=lib.symbolRaw(spec.symbol);
    if (!address) reject("foreign symbol has no callable address");
    return {std::move(lib),address};
}
abi_slot copy_slot(const dinv_slot_t& slot) {
    const char* loc="void";
    switch (slot.where) {
    case DINV_LOC_GPR:loc="gpr";break;
    case DINV_LOC_FPR:loc="fpr";break;
    case DINV_LOC_STACK:loc="stack";break;
    default:break;
    }
    return {loc,slot.reg,slot.stack_offset,slot.size,slot.field_offset};
}
call_layout layout_of(dinv_cif_t* cif) {
    call_layout out;
    const auto abi=dinv_cif_abi(cif);
    out.abi=dinv_abi_name(abi);
    out.native_execution=dinv_abi_can_execute(abi)!=0;
    out.stack_bytes=dinv_cif_stack_bytes(cif);out.gpr_used=dinv_cif_gpr_used(cif);
    out.fpr_used=dinv_cif_fpr_used(cif);
    auto collect=[](auto query) {
        size_t n=0;
        tourchstone::dyninvoke::check(query(static_cast<dinv_slot_t*>(nullptr),&n));
        if (n>1024) reject("foreign ABI layout slot limit");
        std::vector<dinv_slot_t> raw(n);
        if(n)tourchstone::dyninvoke::check(query(raw.data(),&n));
        std::vector<abi_slot> slots;
        for(size_t j=0;j<n;++j)slots.push_back(copy_slot(raw[j]));
        return slots;
    };
    for(size_t i=0;i<dinv_cif_nargs(cif);++i)
        out.arguments.push_back(collect([&](auto* p,auto* n){return dinv_cif_arg_slots(cif,i,p,n);}));
    out.result=collect([&](auto* p,auto* n){return dinv_cif_return_slots(cif,p,n);});
    return out;
}
struct alignas(8) bytes {std::array<unsigned char,8> data{};};
template<class T> void write_bytes(bytes& b,T v) {
    static_assert(sizeof(T)<=8);
    std::memcpy(b.data.data(),&v,sizeof v);
}
template<class T> T read_bytes(const bytes& b) {
    static_assert(sizeof(T)<=8);
    T v{};
    std::memcpy(&v,b.data.data(),sizeof v);return v;
}
value read_value(value_kind k,const bytes& b) {
    switch(k) {
    case value_kind::void_:return std::monostate{};
    case value_kind::boolean: {
        auto raw=read_bytes<uint8_t>(b);
        if (raw>1) reject("invalid foreign Boolean result");
        return raw!=0;
    }
    case value_kind::i8:return read_bytes<int8_t>(b);
    case value_kind::u8:return read_bytes<uint8_t>(b);
    case value_kind::i16:return read_bytes<int16_t>(b);
    case value_kind::u16:return read_bytes<uint16_t>(b);
    case value_kind::i32:return read_bytes<int32_t>(b);
    case value_kind::u32:return read_bytes<uint32_t>(b);
    case value_kind::i64:return read_bytes<int64_t>(b);
    case value_kind::u64:return read_bytes<uint64_t>(b);
    case value_kind::f32:return read_bytes<float>(b);
    case value_kind::f64:return read_bytes<double>(b);
    }
    reject("invalid return type");
}
bool allowed(sh_context* ctx) {return sh_policy_allows(ctx,SH_ALLOW_NATIVE)!=0;}
struct callback_state {loaded_symbol symbol;};
int foreign_hook(sh_context* c,const sh_request* r,void* raw) noexcept {
    try {
        if(!allowed(c))return sh_fail(c,"native interoperability denied by frontend policy");
        auto fn=reinterpret_cast<sh_handler>(static_cast<callback_state*>(raw)->symbol.address);
        return fn(c,r,nullptr)==1;
    } catch (const std::exception& e){return sh_fail(c,e.what());}
    catch(...){return sh_fail(c,"foreign handler raised an exception");}
}
int foreign_pass(sh_context* c,void* raw) noexcept {
    try {
        if(!allowed(c))return sh_fail(c,"native interoperability denied by frontend policy");
        auto fn=reinterpret_cast<sh_pass>(static_cast<callback_state*>(raw)->symbol.address);
        return fn(c,nullptr)==1;
    } catch (const std::exception& e){return sh_fail(c,e.what());}
    catch(...){return sh_fail(c,"foreign pass raised an exception");}
}
sh_semantic_state foreign_semantic(sh_context* c,void* raw) noexcept {
    try {
        if (!allowed(c)) {sh_fail(c,"native interoperability denied by frontend policy");return SH_SEMANTIC_INVALID;}
        auto fn=reinterpret_cast<sh_semantic_provider>(static_cast<callback_state*>(raw)->symbol.address);
        return fn(c,nullptr);
    } catch(const std::exception& e){sh_fail(c,e.what());}
    catch(...){sh_fail(c,"foreign semantic provider raised an exception");}
    return SH_SEMANTIC_INVALID;
}
const char* c_type(value_kind kind) {
    switch(kind) {
    case value_kind::void_:return "void";
    case value_kind::boolean:return "bool";
    case value_kind::i8:return "int8_t";
    case value_kind::u8:return "uint8_t";
    case value_kind::i16:return "int16_t";
    case value_kind::u16:return "uint16_t";
    case value_kind::i32:return "int32_t";
    case value_kind::u32:return "uint32_t";
    case value_kind::i64:return "int64_t";
    case value_kind::u64:return "uint64_t";
    case value_kind::f32:return "float";
    case value_kind::f64:return "double";
    }
    reject("invalid C type");
}
const char* idl_type(value_kind k) {
    switch(k) {
    case value_kind::boolean:return "bool";
    case value_kind::i32:case value_kind::u32:case value_kind::i64:case value_kind::u64:
    case value_kind::f32:case value_kind::f64:return type_name(k);
    default:reject("Tourchstone dynidl subset cannot represent this scalar type exactly");
    }
}
} // namespace

value_kind type_of(const value& v) noexcept {return static_cast<value_kind>(v.index());}
const char* type_name(value_kind k) {
    switch(k) {
    case value_kind::void_:return "void";
    case value_kind::boolean:return "bool";
    case value_kind::i8:return "i8";
    case value_kind::u8:return "u8";
    case value_kind::i16:return "i16";
    case value_kind::u16:return "u16";
    case value_kind::i32:return "i32";
    case value_kind::u32:return "u32";
    case value_kind::i64:return "i64";
    case value_kind::u64:return "u64";
    case value_kind::f32:return "f32";
    case value_kind::f64:return "f64";
    }
    reject("invalid interoperability type");
}
value_kind parse_type(std::string_view name) {
    for(int i=0;i<=static_cast<int>(value_kind::f64);++i)
        if(name==type_name(static_cast<value_kind>(i)))return static_cast<value_kind>(i);
    reject("unsupported interoperability type: "+std::string(name));
}
call_layout inspect_layout(const signature& sig) {
    Signature s(resolve_abi(sig.abi),native_type(sig.result),native_arguments(sig));
    return layout_of(s.get());
}
struct foreign_function::impl {
    signature sig;
    loaded_symbol symbol;
    Signature cif;
    impl(signature s,loaded_symbol loaded):sig(std::move(s)),symbol(std::move(loaded)),
        cif(resolve_abi(sig.abi),native_type(sig.result),native_arguments(sig)) {}
};
const signature& foreign_function::declaration() const {
    if (!data_) reject("moved-from foreign function");
    return data_->sig;
}
call_layout foreign_function::layout() const {
    if (!data_) reject("moved-from foreign function");
    return layout_of(data_->cif.get());
}
value foreign_function::invoke(const std::vector<value>& args) const {
    const auto& sig=declaration();
    if (args.size()!=sig.parameters.size())reject("foreign argument count mismatch");
    std::vector<bytes> storage(args.size());
    std::vector<void*> raw;
    raw.reserve(args.size());
    for(size_t i=0;i<args.size();++i) {
        if (type_of(args[i])!=sig.parameters[i])reject("foreign argument type mismatch");
        std::visit([&](auto v){
            using T=decltype(v);
            if constexpr(std::is_same_v<T,bool>)write_bytes(storage[i],uint8_t(v));
            else if constexpr(!std::is_same_v<T,std::monostate>)write_bytes(storage[i],v);
        },args[i]);
        raw.push_back(storage[i].data.data());
    }
    bytes result;
    data_->cif.call(data_->symbol.address,
        sig.result==value_kind::void_?nullptr:result.data.data(),std::move(raw));
    return read_value(sig.result,result);
}
std::shared_ptr<const module_spec> registry::find(std::string_view name) const {
    auto it=modules_.find(std::string(name));
    if (it==modules_.end())reject("unknown foreign module: "+std::string(name));
    return it->second;
}
void registry::trust_module(module_spec s) {
    validate_declarations(s);
    checked_text(s.library.string());
    std::error_code ec;
    if (!s.library.is_absolute())reject("foreign library path must be absolute");
    auto real=std::filesystem::canonical(s.library,ec);
    if (ec || !std::filesystem::is_regular_file(real,ec) || ec)
        reject("foreign library path is not a regular file");
    s.library=std::move(real);
    auto name=s.name;
    if (modules_.size()>=1024 || modules_.contains(name))
        reject("duplicate module or module registry limit");
    modules_.emplace(std::move(name),std::make_shared<const module_spec>(std::move(s)));
}
module_inspection registry::inspect(std::string_view module) const {return inspect_module(*find(module));}
foreign_function registry::bind(std::string_view module,std::string_view symbol) const {
    auto s=find(module);
    auto& spec=declaration(*s,symbol,export_kind::scalar);
    // Validate CIF before native load so malformed/unavailable call layouts
    // do not execute constructors.
    auto layout=inspect_layout(spec.scalar_signature);
    if(!layout.native_execution)reject("native scalar calls unavailable for declared ABI");
    return foreign_function(std::make_shared<foreign_function::impl>(
        spec.scalar_signature,load_symbol(*s,spec,true)));
}
frontend::service registry::hook_service(std::string name,std::string_view module,
        std::string_view symbol,sh_hook hook,std::string hook_name,
        std::vector<std::string> deps) const {
    auto s=find(module);
    auto spec=declaration(*s,symbol,export_kind::handler);
    checked_text(hook_name,256);
    frontend::role role;
    switch(hook) {
    case SH_LANGUAGE:role=frontend::role::parser;break;
    case SH_PREPARE:role=frontend::role::preprocessor;break;
    case SH_LEXER:role=frontend::role::lexer;break;
    case SH_DIRECTIVE:case SH_BLOCK:case SH_PRAGMA:case SH_FORMAT:case SH_SINK:
        role=frontend::role::extension;break;
    default:reject("unknown foreign hook ABI");
    }
    frontend::service service{std::move(name),role,std::move(deps)};
    service.required_capabilities={"native.plugins"};
    service.required_permissions=SH_ALLOW_NATIVE;
    service.install_scoped=[s,spec,hook,hook_name=std::move(hook_name)](sh_context* c,frontend::lifetime& life) {
        if (!allowed(c))return sh_fail(c,"native interoperability denied by frontend policy");
        auto* state=life.make<callback_state>(callback_state{load_symbol(*s,spec,false)});
        if (!sh_register(c,hook,hook_name.c_str(),foreign_hook,state))return 0;
        if (hook==SH_LANGUAGE)return sh_set_language(c,hook_name.c_str());
        if (hook==SH_PREPARE)return sh_set_preparer(c,hook_name.c_str());
        return 1;
    };
    return service;
}
frontend::service registry::pass_service(std::string name,std::string_view module,
        std::string_view symbol,sh_phase phase,std::vector<std::string> deps) const {
    auto s=find(module);auto spec=declaration(*s,symbol,export_kind::pass);
    frontend::role role;
    switch(phase) {
    case SH_ANALYZE:role=frontend::role::analyze;break;
    case SH_TRANSFORM:role=frontend::role::transform;break;
    case SH_DESUGAR:role=frontend::role::ppx;break;
    case SH_ADAPT:role=frontend::role::lowering;break;
    default:reject("unknown foreign pass phase");
    }
    frontend::service service{std::move(name),role,std::move(deps)};
    service.required_capabilities={"native.plugins"};
    service.required_permissions=SH_ALLOW_NATIVE;
    service.install_scoped=[s,spec,phase](sh_context* c,frontend::lifetime& life){
        if(!allowed(c))return sh_fail(c,"native interoperability denied by frontend policy");
        auto* state=life.make<callback_state>(callback_state{load_symbol(*s,spec,false)});
        return sh_add_pass(c,phase,foreign_pass,state);
    };
    return service;
}
frontend::service registry::semantic_service(std::string name,std::string_view module,
        std::string_view symbol,std::string model,std::vector<std::string> deps) const {
    auto s=find(module);auto spec=declaration(*s,symbol,export_kind::semantic);
    checked_text(model,256);
    frontend::service service{std::move(name),frontend::role::semantic,std::move(deps)};
    service.required_capabilities={"native.plugins"};
    service.required_permissions=SH_ALLOW_NATIVE;
    service.install_scoped=[s,spec,model=std::move(model)](sh_context* c,frontend::lifetime& life) -> int {
        if (!allowed(c))return sh_fail(c,"native interoperability denied by frontend policy");
        auto* state=life.make<callback_state>(callback_state{load_symbol(*s,spec,false)});
        return sh_semantic_register(c,model.c_str(),foreign_semantic,state)&&
               sh_semantic_select(c,model.c_str());
    };
    return service;
}
frontend::service registry::stage_service(std::string name,std::string_view module,
        std::string_view symbol,std::string stage_name,frontend::artifact_level level,
        std::string anchor,bool after,std::vector<std::string> deps) const {
    auto s=find(module);auto spec=declaration(*s,symbol,export_kind::pass);
    if (!frontend::pipeline_name_ok(stage_name) || !frontend::pipeline_name_ok(anchor) ||
        frontend::artifact_name(level).empty())
        reject("invalid foreign pipeline stage declaration");
    frontend::service service{std::move(name),frontend::role::extension,std::move(deps)};
    service.required_capabilities={"native.plugins"};
    service.required_permissions=SH_ALLOW_NATIVE;
    service.install_scoped=[s,spec,stage_name=std::move(stage_name),level,
                            anchor=std::move(anchor),after](sh_context* c,frontend::lifetime& life) {
        if (!allowed(c))return sh_fail(c,"native interoperability denied by frontend policy");
        auto* state=life.make<callback_state>(callback_state{load_symbol(*s,spec,false)});
        sh_pipeline_stage stage{stage_name.c_str(), static_cast<sh_artifact_level>(level),foreign_pass,state};
        if (!sh_pipeline_add_stage(c,&stage))return 0;
        return sh_pipeline_place(c,anchor.c_str(),stage_name.c_str(),after?1:0);
    };
    return service;
}
std::string xbind_spec(const module_spec& m,std::vector<std::string> headers,
                       std::vector<std::string> targets) {
    validate_declarations(m);
    if(headers.empty()||headers.size()>64||targets.empty()||targets.size()>13)
        reject("XBind requires explicit headers and targets");
    std::ostringstream s;
    s<<"local xbind = require(\"lxbind\")\nreturn xbind.library {\n"
      <<"  name = \""<<m.name<<"\",\n  version = \"1.0.0\",\n"
      <<"  features = { \"c-signatures\", \"explicit-ownership\" },\n  headers = { ";
    for(size_t i=0;i<headers.size();++i) {
        const auto& h=headers[i];
        if (h.empty() || h.size()>4096 || !std::all_of(h.begin(),h.end(),[](char c){
                return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
                       c=='/'||c=='_'||c=='.'||c=='-';
            }))reject("unsupported XBind header spelling");
        if(i)s<<", ";
        s<<'"'<<h<<'"';
    }
    s<<" },\n  stdlib = { \"typedef\", \"sexp\", \"json\" },\n  targets = {\n";
    std::set<std::string> seen;
    const std::set<std::string> known{"D","Go","Java","Lua","NodeJS","OCaml","Python","Ruby","Rust","SMLNJ","Crystal","Pascal","Tcl"};
    for (const auto& t:targets) {
        if(!known.contains(t)||!seen.insert(t).second)reject("unknown or duplicate XBind target");
        s<<"    xbind.target(\""<<t<<"\", {}),\n";
    }
    s<<"  },\n  functions = {\n";
    for (const auto& e:m.exports) {
        if(e.kind!=export_kind::scalar)reject("XBind scalar export cannot represent native frontend callbacks");
        s<<"    xbind.func(\""<<e.symbol<<"\", { returns = \""<<c_type(e.scalar_signature.result)<<"\", params = {\n";
        size_t i=0;
        for(auto t:e.scalar_signature.parameters)
            s<<"      xbind.param(\"arg"<<i++<<"\", \""<<c_type(t)<<"\"),\n";
        s<<"    }}),\n";
    }
    s<<"  }\n}\n";return s.str();
}
std::string dynidl_spec(const module_spec& m) {
    validate_declarations(m);
    std::ostringstream s;s<<"module "<<m.name<<";\n\n";
    for(const auto& e:m.exports) {
        if(e.kind!=export_kind::scalar)reject("dynidl cannot represent native frontend callbacks");
        s<<"fn "<<e.symbol<<"(";
        for(size_t i=0;i<e.scalar_signature.parameters.size();++i) {
            if(i)s<<", ";
            s<<"arg"<<i<<": "<<idl_type(e.scalar_signature.parameters[i]);
        }
        s<<"): "<<idl_type(e.scalar_signature.result)<<";\n";
    }
    return s.str();
}
} // namespace shiba30::interop
