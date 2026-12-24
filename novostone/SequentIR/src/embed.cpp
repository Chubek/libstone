#include "sequentir/embed.h"
#include "sequentir/extension.h"
#include "sequentir/interop.h"
#include "sequentir/ir.hpp"
#include "firestone/libmemory/Alloc.hpp"
#include <ffi.h>
#include <algorithm>
#include <climits>
#include <cstring>
#include <iterator>
#include <list>
#include <sstream>
#include <utility>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {
using namespace sequentir;

class SharedLibrary {
#ifdef _WIN32
    HMODULE handle_ = nullptr;
#else
    void* handle_ = nullptr;
#endif
public:
    SharedLibrary() = default;
    explicit SharedLibrary(const char* path) {
        if(!path || !*path)throw Error("missing shared library path");
#ifdef _WIN32
        const auto size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
        if(!size)throw Error("invalid UTF-8 shared library path");
        std::wstring wide_path(static_cast<std::size_t>(size), L'\0');
        if(!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide_path.data(), size))
            throw Error("cannot decode UTF-8 shared library path");
        handle_ = LoadLibraryW(wide_path.c_str());
        if(!handle_){
            const auto code = GetLastError();
            throw Error("cannot load shared library " + std::string(path) +
                        " (Windows error " + std::to_string(code) + ")");
        }
#else
        handle_ = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if(!handle_){
            const char* error = dlerror();
            throw Error("cannot load shared library " + std::string(path) +
                        (error ? ": " + std::string(error) : ""));
        }
#endif
    }
    SharedLibrary(SharedLibrary&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
    SharedLibrary(const SharedLibrary&) = delete;
    SharedLibrary& operator=(const SharedLibrary&) = delete;
    ~SharedLibrary() {
        if(!handle_)return;
#ifdef _WIN32
        FreeLibrary(handle_);
#else
        dlclose(handle_);
#endif
    }
    template<typename Function>
    Function find(const char* name) const {
#ifdef _WIN32
        auto address = GetProcAddress(handle_, name);
        if(!address){
            const auto code = GetLastError();
            throw Error("missing shared library symbol " + std::string(name) +
                        " (Windows error " + std::to_string(code) + ")");
        }
#else
        dlerror();
        auto address = dlsym(handle_, name);
        const char* error = dlerror();
        if(error || !address)
            throw Error("missing shared library symbol " + std::string(name) +
                        (error ? ": " + std::string(error) : ""));
#endif
        return reinterpret_cast<Function>(address);
    }
};

struct Extension {
    SharedLibrary library;
    std::string name;
    void (*finalize)(void*) = nullptr;
    void* state = nullptr;

    Extension(SharedLibrary handle, const char* id) : library(std::move(handle)), name(id) {}
    ~Extension() { finish(); }
    bool finish() noexcept {
        auto cleanup = std::exchange(finalize, nullptr);
        if(!cleanup)return true;
        try { cleanup(state); return true; }
        catch(...) { return false; }
    }
};

struct NativeEntry {
    seq_native legacy = nullptr;
    seq_extension_native_v1 invoke = nullptr;
    Extension* extension = nullptr;
};

ffi_type* ffi_scalar(seq_ffi_type type) {
    switch(type) {
    case SEQ_FFI_U32: return &ffi_type_uint32;
    case SEQ_FFI_BOOL: return &ffi_type_uint8;
    }
    throw Error("unsupported native foreign type");
}

class NativeForeign {
    SharedLibrary library_;
    void (*function_)();
    std::string symbol_;
    ffi_type* result_;
    std::vector<ffi_type*> arguments_;
    ffi_cif cif_{};

    static ffi_type* scalar(const Type& type) {
        return ffi_scalar(type.boolean() ? SEQ_FFI_BOOL : SEQ_FFI_U32);
    }
public:
    NativeForeign(SharedLibrary library, const char* symbol, ffi_type* result,
                  std::vector<ffi_type*> arguments)
        : library_(std::move(library)), function_(library_.find<void (*)()>(symbol)),
          symbol_(symbol), result_(result), arguments_(std::move(arguments)) {
        if(ffi_prep_cif(&cif_, FFI_DEFAULT_ABI, static_cast<unsigned>(arguments_.size()),
                        result_, arguments_.data()) != FFI_OK)
            throw Error("cannot prepare native foreign signature for " + symbol_);
    }
    void invoke(void* result, void** arguments) {
        ffi_call(&cif_, function_, result, arguments);
    }
    std::uint32_t call(const External& ext, const std::vector<std::uint32_t>& operands) {
        if(ext.c_symbol != symbol_ || scalar(ext.result) != result_ ||
           ext.args.size() != arguments_.size() || operands.size() != arguments_.size())
            throw Error("native foreign signature or C symbol mismatch: " + ext.name);
        union Argument { std::uint8_t boolean; std::uint32_t word; };
        std::vector<Argument> values(operands.size());
        std::vector<void*> addresses(operands.size());
        for(std::size_t i = 0; i < operands.size(); ++i) {
            if(scalar(ext.args[i]) != arguments_[i])
                throw Error("native foreign argument type mismatch: " + ext.name);
            if(arguments_[i] == &ffi_type_uint8) {
                if(operands[i] > 1)throw Error("invalid native foreign bool argument: " + ext.name);
                values[i].boolean = static_cast<std::uint8_t>(operands[i]);
                addresses[i] = &values[i].boolean;
            } else {
                values[i].word = operands[i];
                addresses[i] = &values[i].word;
            }
        }
        // libffi widens integral returns smaller than a machine register.
        ffi_arg result = 0;
        invoke(&result, addresses.data());
        if(result_ == &ffi_type_uint8 && result > 1)
            throw Error("native foreign call returned invalid bool: " + ext.name);
        return static_cast<std::uint32_t>(result);
    }
};

ffi_type* ffi_host_scalar(seq_ffi_type kind) {
    switch(kind) {
    case SEQ_FFI_U32:
    case SEQ_FFI_BOOL: return ffi_scalar(kind);
    case SEQ_FFI_U8: return &ffi_type_uint8;
    case SEQ_FFI_U64: return &ffi_type_uint64;
    case SEQ_FFI_FLOAT: return &ffi_type_float;
    case SEQ_FFI_DOUBLE: return &ffi_type_double;
    case SEQ_FFI_VOID: return &ffi_type_void;
    }
    return nullptr;
}

// Bound both recursion and the expanded signature, including repeated uses of
// a layout. libffi may place by-value arguments in temporary stack storage.
constexpr std::size_t ffi_max_nesting = 32;
constexpr std::size_t ffi_max_types = 4096;

class NativeValueType {
    seq_ffi_type kind_;
    ffi_type record_{};
    ffi_type* abi_ = nullptr;
    std::vector<std::unique_ptr<NativeValueType>> fields_;
    std::vector<ffi_type*> elements_;
    std::vector<std::size_t> offsets_;

    template<typename Integer>
    static void narrow_return(void* bytes) {
        if constexpr(sizeof(Integer) < sizeof(ffi_arg)) {
            ffi_arg wide;
            std::memcpy(&wide, bytes, sizeof(wide));
            const auto narrowed = static_cast<Integer>(wide);
            std::memcpy(bytes, &narrowed, sizeof(narrowed));
        }
    }

public:
    // The prepared ffi_cif can point into members of this object.
    NativeValueType(const NativeValueType&) = delete;
    NativeValueType& operator=(const NativeValueType&) = delete;

    NativeValueType(const seq_ffi_value_type& description, bool allow_void,
                    const std::string& location, std::size_t& remaining,
                    std::vector<const seq_ffi_struct*>& parents)
        : kind_(description.kind) {
        if(!remaining)throw Error("typed native signature has too many types");
        --remaining;
        if(kind_ != SEQ_FFI_STRUCT) {
            if(description.layout)throw Error(location + ": unexpected struct layout on a scalar type");
            if(kind_ == SEQ_FFI_VOID && !allow_void)throw Error(location + ": void is only valid as a result");
            abi_ = ffi_host_scalar(kind_);
            if(!abi_)throw Error(location + ": unsupported typed native type tag");
            return;
        }

        const auto* layout = description.layout;
        if(!layout || !layout->field_count || !layout->fields)
            throw Error(location + ": missing or empty struct layout");
        if(std::find(parents.begin(), parents.end(), layout) != parents.end())
            throw Error(location + ": recursive struct layout");
        if(parents.size() == ffi_max_nesting)throw Error(location + ": struct nesting is too deep");
        if(layout->field_count > remaining)throw Error(location + ": too many typed native fields");

        parents.push_back(layout);
        fields_.reserve(layout->field_count);
        elements_.reserve(layout->field_count + 1);
        offsets_.resize(layout->field_count);
        for(std::size_t i = 0; i < layout->field_count; ++i) {
            const auto field_location = location + " field " + std::to_string(i + 1);
            fields_.push_back(std::make_unique<NativeValueType>(layout->fields[i].type, false,
                                                               field_location, remaining, parents));
            elements_.push_back(fields_.back()->abi());
        }
        parents.pop_back();
        elements_.push_back(nullptr);
        record_.type = FFI_TYPE_STRUCT;
        record_.elements = elements_.data();
        if(ffi_get_struct_offsets(FFI_DEFAULT_ABI, &record_, offsets_.data()) != FFI_OK)
            throw Error(location + ": libffi cannot lay out struct");
        if(record_.size != layout->size || record_.alignment != layout->alignment)
            throw Error(location + ": struct size or alignment mismatch (ABI expects size " +
                        std::to_string(record_.size) + ", alignment " + std::to_string(record_.alignment) + ")");
        for(std::size_t i = 0; i < offsets_.size(); ++i)
            if(offsets_[i] != layout->fields[i].offset)
                throw Error(location + " field " + std::to_string(i + 1) +
                            ": struct offset mismatch (ABI expects " + std::to_string(offsets_[i]) + ")");
        abi_ = &record_;
    }

    ffi_type* abi() const { return abi_; }
    std::size_t size() const { return kind_ == SEQ_FFI_VOID ? 0 : abi_->size; }

    void normalize_return(void* bytes) const {
        switch(kind_) {
        case SEQ_FFI_BOOL:
        case SEQ_FFI_U8: narrow_return<std::uint8_t>(bytes); break;
        case SEQ_FFI_U32: narrow_return<std::uint32_t>(bytes); break;
        case SEQ_FFI_U64: narrow_return<std::uint64_t>(bytes); break;
        }
    }

    // Both representations use native offsets. Copy only fields so that
    // uninitialized input/return padding never crosses the embedding boundary.
    bool copy_fields(unsigned char* destination, const unsigned char* source) const {
        if(kind_ == SEQ_FFI_STRUCT) {
            for(std::size_t i = 0; i < fields_.size(); ++i)
                if(!fields_[i]->copy_fields(destination + offsets_[i], source + offsets_[i]))return false;
            return true;
        }
        if(kind_ == SEQ_FFI_BOOL && *source > 1)return false;
        std::memcpy(destination, source, size());
        return true;
    }
};

struct NativeSignature {
    std::unique_ptr<NativeValueType> result;
    std::vector<std::unique_ptr<NativeValueType>> arguments;

    NativeSignature(const seq_ffi_value_type& result_type,
                    const seq_ffi_value_type* argument_types, std::size_t count) {
        if(count >= ffi_max_types)throw Error("typed native signature has too many arguments");
        std::size_t remaining = ffi_max_types;
        std::vector<const seq_ffi_struct*> parents;
        result = std::make_unique<NativeValueType>(result_type, true, "result", remaining, parents);
        arguments.reserve(count);
        for(std::size_t i = 0; i < count; ++i)
            arguments.push_back(std::make_unique<NativeValueType>(argument_types[i], false,
                "argument " + std::to_string(i + 1), remaining, parents));
    }

    std::vector<ffi_type*> ffi_arguments() const {
        std::vector<ffi_type*> types;
        types.reserve(arguments.size());
        for(const auto& argument : arguments)types.push_back(argument->abi());
        return types;
    }
};

class TypedNativeForeign {
    NativeSignature signature_;
    NativeForeign function_;

public:
    TypedNativeForeign(const char* path, const char* symbol, const seq_ffi_value_type& result,
                       const seq_ffi_value_type* arguments, std::size_t count)
        : signature_(result, arguments, count),
          function_(SharedLibrary(path), symbol, signature_.result->abi(), signature_.ffi_arguments()) {}

    void call(const seq_ffi_argument* args, std::size_t count, void* output, std::size_t output_size) {
        if(count != signature_.arguments.size())throw Error("typed native argument count mismatch");
        const auto& result = *signature_.result;
        if(output_size != result.size() || bool(output) != (output_size != 0))
            throw Error("typed native result buffer size or pointer mismatch");

        std::vector<firestone::memory::Allocation> values;
        std::vector<void*> addresses;
        values.reserve(count);
        addresses.reserve(count);
        for(std::size_t i = 0; i < count; ++i) {
            const auto& type = *signature_.arguments[i];
            if(!args[i].data || args[i].size != type.size())
                throw Error("typed native argument " + std::to_string(i + 1) + " buffer size or pointer mismatch");
            auto& storage = values.emplace_back(type.size(), type.abi()->alignment);
            std::memset(storage.data(), 0, storage.size());
            if(!type.copy_fields(static_cast<unsigned char*>(storage.data()),
                                 static_cast<const unsigned char*>(args[i].data)))
                throw Error("invalid bool in typed native argument " + std::to_string(i + 1));
            addresses.push_back(storage.data());
        }

        if(!output_size) {
            function_.invoke(nullptr, addresses.data());
            return;
        }

        // libffi needs a register-sized (or larger) return buffer. Stage the
        // checked representation separately so a rejected result leaves output intact.
        firestone::memory::Allocation native_result(std::max(output_size, sizeof(ffi_arg)),
            std::max<std::size_t>(result.abi()->alignment, alignof(ffi_arg)));
        std::vector<unsigned char> checked_result(output_size, 0);
        std::memset(native_result.data(), 0, native_result.size());
        function_.invoke(native_result.data(), addresses.data());
        result.normalize_return(native_result.data());
        if(!result.copy_fields(checked_result.data(), static_cast<const unsigned char*>(native_result.data())))
            throw Error("invalid bool in typed native result");
        std::memcpy(output, checked_result.data(), output_size);
    }
};

struct ForeignEntry {
    seq_foreign callback = nullptr;
    void* user = nullptr;
    std::unique_ptr<NativeForeign> native;
    std::unique_ptr<TypedNativeForeign> typed;

    std::uint32_t call(const External& ext, const std::vector<std::uint32_t>& operands) const {
        if(typed)throw Error("typed native binding is host-only: " + ext.name);
        if(native)return native->call(ext, operands);
        std::uint32_t result = 0;
        if(callback(user, operands.data(), operands.size(), &result))
            throw Error("foreign call failed: " + ext.name);
        return result;
    }
};
}

struct seq_context {
    std::map<std::string,NativeEntry> natives;
    std::map<std::string,ForeignEntry> foreign;
    std::list<Extension> extensions;
    std::string error;
    seq_sink sink=nullptr;void* user=nullptr;
    sequentir::Memory memory;
    std::size_t active_calls = 0;
    bool changing_libraries = false;
};
namespace {
struct ActiveCall {
    seq_context& context;
    explicit ActiveCall(seq_context& c) : context(c) {
        if(context.changing_libraries)throw Error("cannot invoke callbacks during a library lifecycle hook");
        ++context.active_calls;
    }
    ~ActiveCall() { --context.active_calls; }
};

struct LibraryChange {
    seq_context& context;
    explicit LibraryChange(seq_context& c) : context(c) {
        if(context.active_calls || context.changing_libraries)
            throw Error("cannot change libraries during a callback or library lifecycle hook");
        context.changing_libraries = true;
    }
    ~LibraryChange() { context.changing_libraries = false; }
};

constexpr seq_extension_host_v1 extension_host{
    SEQ_EXTENSION_ABI_VERSION, sizeof(seq_extension_host_v1), seq_error, seq_invoke,
    seq_core, seq_send, seq_memory_write, seq_memory_read, seq_memory_copy
};

void register_extension(seq_context& c, const seq_extension_v1* descriptor, SharedLibrary library = {}) {
    if(!descriptor || descriptor->abi_version != SEQ_EXTENSION_ABI_VERSION ||
       descriptor->struct_size < sizeof(seq_extension_v1))
        throw Error("incompatible extension descriptor ABI version or size");
    if(!descriptor->name || !*descriptor->name || (descriptor->export_count && !descriptor->exports))
        throw Error("invalid extension descriptor");
    for(const auto& registered : c.extensions)
        if(registered.name == descriptor->name)
            throw Error("duplicate extension " + registered.name);

    // Prepare all allocations and validate every export before calling user code.
    // The prepared list node and map nodes can be transferred without allocation.
    std::list<Extension> pending;
    auto& extension = pending.emplace_back(std::move(library), descriptor->name);
    std::map<std::string,NativeEntry> exports;
    for(std::size_t i = 0; i < descriptor->export_count; ++i) {
        const auto& entry = descriptor->exports[i];
        if(!entry.name || !*entry.name || !entry.invoke)
            throw Error("invalid extension export");
        if(c.natives.count(entry.name) ||
           !exports.emplace(entry.name, NativeEntry{nullptr, entry.invoke, &extension}).second)
            throw Error("duplicate native registration: " + std::string(entry.name));
    }

    extension.finalize = descriptor->finalize;
    if(descriptor->initialize) {
        int status;
        try { status = descriptor->initialize(&extension.state); }
        catch(...) { throw Error("extension initializer threw: " + extension.name); }
        if(status)throw Error("extension initialization failed: " + extension.name +
                              " (status " + std::to_string(status) + ")");
    }
    c.extensions.splice(c.extensions.end(), pending);
    c.natives.merge(exports);
}

bool remove_extension(seq_context& c, std::list<Extension>::iterator extension) {
    for(auto it = c.natives.begin(); it != c.natives.end();) {
        if(it->second.extension == &*extension)it = c.natives.erase(it);
        else ++it;
    }
    const bool success = extension->finish();
    c.extensions.erase(extension);
    return success;
}

// Error reporting must itself never allow an allocation failure to escape a C ABI.
void set_error(seq_context* c,const char* message) noexcept {
    try { c->error=message; } catch (...) { c->error.clear(); }
}
int emit(seq_sink sink,void* user,const std::string& s){if(!sink||sink(user,s.data(),s.size()))throw Error("output sink rejected data");return 0;}
std::pair<std::string,std::string> split(const std::string& s){auto n=s.find('\n');if(n==std::string::npos)throw Error("expected first line followed by input");return {s.substr(0,n),s.substr(n+1)};}
std::uint64_t number(const std::string& s){std::size_t n=0;if(s.empty()||s.find_first_not_of("0123456789")!=std::string::npos)throw Error("expected unsigned integer");auto v=std::stoull(s,&n);if(n!=s.size())throw Error("invalid number");return v;}
std::size_t byte_count(const std::string& s) {
    auto value = number(s);
    if(value > SIZE_MAX)throw Error("byte count overflow");
    return static_cast<std::size_t>(value);
}
void copy_memory(seq_context& c, uint64_t destination, size_t destination_offset,
                 uint64_t source, size_t source_offset, size_t length) {
    c.memory.write(destination, destination_offset, c.memory.read(source, source_offset, length));
}
std::string core(seq_context& ctx,const std::string& op,const std::string& input){
    if(op=="version")return "1";
    if(op=="libraries"){std::string out;for(const auto& kv:ctx.natives)out+=kv.first+"\n";return out;}
    if(op=="layout"){auto l=layout(Type::parse(input));return std::to_string(l.size)+" "+std::to_string(l.alignment);}
    if(op=="memory.allocate"){auto n=number(input);if(n>SIZE_MAX)throw Error("allocation size overflow");return std::to_string(ctx.memory.allocate(static_cast<std::size_t>(n)));}
    if(op=="memory.release"){ctx.memory.release(number(input));return "released";}
    if(op=="memory.used")return std::to_string(ctx.memory.used());
    if(op=="memory.copy"){
        std::istringstream is(input);
        std::string destination, destination_offset, source, source_offset, count, extra;
        if(!(is>>destination>>destination_offset>>source>>source_offset>>count) || is>>extra)
            throw Error("expected destination offset source offset length");
        copy_memory(ctx, number(destination), byte_count(destination_offset),
                    number(source), byte_count(source_offset), byte_count(count));
        return "copied";
    }
    if(op=="memory.align_up"){
        std::istringstream is(input);
        std::string offset, alignment, extra;
        if(!(is>>offset>>alignment) || is>>extra)throw Error("expected offset alignment");
        return std::to_string(firestone::memory::align_up(byte_count(offset), byte_count(alignment)));
    }
    if(op=="memory.read"||op=="memory.write"){
        auto parts=split(input);std::istringstream is(parts.first);std::string id,off,extra;is>>id>>off;if(is>>extra)throw Error("expected region offset");auto n=number(off);if(n>SIZE_MAX)throw Error("offset overflow");
        if(op=="memory.write"){ctx.memory.write(number(id),static_cast<std::size_t>(n),{parts.second.begin(),parts.second.end()});return "written";}
        auto count=number(parts.second);if(count>SIZE_MAX)throw Error("read overflow");auto bytes=ctx.memory.read(number(id),static_cast<std::size_t>(n),static_cast<std::size_t>(count));return {bytes.begin(),bytes.end()};
    }
    if(op=="function"){
        auto parts=split(input);auto p=parse(parts.second);auto canonical=serialize(p);
        if(parts.first.empty())throw Error("missing function name");
        std::istringstream in(canonical);std::string line, result;bool active=false;
        while(std::getline(in,line)){
            if(line.rfind("func ",0)==0){std::istringstream fields(line);std::string keyword,name;fields>>keyword>>name;active=name==parts.first;}
            if(active)result+=line+"\n";
            if(line=="end"&&active)return result;
        }
        throw Error("unknown function "+parts.first);
    }
    if(op=="compile"||op=="schedule"||op=="run"){
        auto parts=split(input);auto p=parse(parts.second);
        if(op=="run"){std::istringstream is(parts.first);std::string fn,arg;is>>fn;std::vector<std::uint32_t> args;while(is>>arg)args.push_back(Operand{arg}.number());return std::to_string(evaluate(p,fn,args,1000000,[&](const External& ext,const std::vector<std::uint32_t>& operands){
                auto it=ctx.foreign.find(ext.name);if(it==ctx.foreign.end())throw Error("unbound external "+ext.name);
                return it->second.call(ext,operands);
            }));}
        auto t=target(parts.first);auto b=backend(parts.first);
        if(op=="compile")return compile(p,*t,*b);
        auto s=schedule(p,*t);b->allocate(p,s);std::ostringstream o;
        for(const auto& f:s)for(const auto& j:f.second){o<<f.first<<'/'<<j.first<<" slots="<<j.second.slot_count<<':';for(auto i:j.second.order)o<<' '<<i;o<<'\n';}
        return o.str();
    }
    auto p=parse(input);
    if(op=="verify")return "verified";
    if(op=="serialize")return serialize(p);
    if(op=="analyze")return analyze(p).json();
    if(op=="rewrite"){fold_constants(p);return serialize(p);}
    if(op=="symbols"){std::string s;for(const auto& f:p.functions)s+=f.name+"\n";return s;}
    if(op=="externals"){std::string s;for(const auto& e:p.externals)s+=e.name+" "+e.c_symbol+" "+e.python_module+"."+e.python_symbol+"\n";return s;}
    if(op=="cfg"){std::string s;for(const auto& f:p.functions)for(const auto& j:f.joins){s+=f.name+"/"+j.name;if(j.exit.kind!=Transfer::Kind::ret)s+=" -> "+j.exit.yes.target;if(j.exit.kind==Transfer::Kind::branch)s+=" | "+j.exit.no.target;s+="\n";}return s;}
    if(op=="resources"){auto a=analyze(p);return std::to_string(a.linear)+" linear, "+std::to_string(a.affine)+" affine";}
    throw Error("unknown core operation "+op);
}
}
extern "C" {
unsigned seq_version(void){return SEQ_ABI_VERSION;}
seq_context* seq_create(void){try{auto c=std::make_unique<seq_context>();if(seq_register_stdlib(c.get()))return nullptr;return c.release();}catch(...){return nullptr;}}
void seq_destroy(seq_context* c){
    if(!c)return;
    if(c->active_calls || c->changing_libraries){
        set_error(c,"cannot destroy context during a callback or library lifecycle hook");
        return;
    }
    c->changing_libraries = true;
    while(!c->extensions.empty())remove_extension(*c, std::prev(c->extensions.end()));
    c->foreign.clear();
    delete c;
}
const char* seq_error(const seq_context* c){return c?c->error.c_str():"null context";}
int seq_register(seq_context* c,const char* n,seq_native fn){
    if(!c)return 1;
    try{
        c->error.clear();
        if(c->changing_libraries)throw Error("cannot register during a library lifecycle hook");
        if(!n||!*n||!fn||!c->natives.emplace(n,NativeEntry{fn}).second)
            throw Error("invalid or duplicate native registration");
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"native registration exception");return 1;}
}
int seq_register_extension(seq_context* c, const seq_extension_v1* descriptor) {
    if(!c)return 1;
    try {
        c->error.clear();
        LibraryChange change(*c);
        register_extension(*c, descriptor);
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"extension registration exception");return 1;}
}
int seq_load_extension(seq_context* c, const char* path) {
    if(!c)return 1;
    try {
        c->error.clear();
        LibraryChange change(*c);
        SharedLibrary library(path);
        auto query = library.find<seq_extension_query_v1_fn>(SEQ_EXTENSION_ENTRY_V1);
        const seq_extension_v1* descriptor;
        try { descriptor = query(); }
        catch(...) { throw Error("extension descriptor query threw"); }
        register_extension(*c, descriptor, std::move(library));
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"extension loading exception");return 1;}
}
int seq_unload_extension(seq_context* c, const char* name) {
    if(!c)return 1;
    try {
        c->error.clear();
        LibraryChange change(*c);
        if(!name||!*name)throw Error("missing extension name");
        auto it = std::find_if(c->extensions.begin(), c->extensions.end(),
                               [name](const Extension& entry){ return entry.name == name; });
        if(it == c->extensions.end())throw Error("unknown extension " + std::string(name));
        if(!remove_extension(*c, it))throw Error("extension finalizer threw");
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"extension unloading exception");return 1;}
}
int seq_bind_foreign(seq_context* c,const char* name,seq_foreign fn,void* user){
    if(!c)return 1;
    try{
        c->error.clear();
        if(c->changing_libraries)throw Error("cannot bind during a library lifecycle hook");
        if(!name||!*name||!fn||!c->foreign.emplace(name,ForeignEntry{fn,user,nullptr,nullptr}).second)
            throw Error("invalid or duplicate foreign binding");
        return 0;
    }
    catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"foreign binding exception");return 1;}
}
int seq_bind_native_foreign(seq_context* c, const char* name, const char* path,
                            const char* symbol, seq_ffi_type result,
                            const seq_ffi_type* arguments, size_t count) {
    if(!c)return 1;
    try {
        c->error.clear();
        LibraryChange change(*c);
        if(!name || !*name || !symbol || !*symbol || (count && !arguments) || count > UINT_MAX)
            throw Error("invalid native foreign binding");
        if(c->foreign.count(name))throw Error("duplicate foreign binding: " + std::string(name));
        auto return_type = ffi_scalar(result);
        std::vector<ffi_type*> argument_types;
        argument_types.reserve(count);
        for(std::size_t i = 0; i < count; ++i)argument_types.push_back(ffi_scalar(arguments[i]));
        auto native = std::make_unique<NativeForeign>(SharedLibrary(path), symbol, return_type,
                                                      std::move(argument_types));
        c->foreign.emplace(name, ForeignEntry{nullptr, nullptr, std::move(native), nullptr});
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"native foreign binding exception");return 1;}
}
int seq_bind_typed_native_foreign(seq_context* c, const char* name, const char* path,
                                  const char* symbol, const seq_ffi_value_type* result,
                                  const seq_ffi_value_type* arguments, size_t count) {
    if(!c)return 1;
    try {
        c->error.clear();
        LibraryChange change(*c);
        if(!name || !*name || !symbol || !*symbol || !result || (count && !arguments))
            throw Error("invalid typed native foreign binding");
        if(c->foreign.count(name))throw Error("duplicate foreign binding: " + std::string(name));
        auto typed = std::make_unique<TypedNativeForeign>(path, symbol, *result, arguments, count);
        c->foreign.emplace(name, ForeignEntry{nullptr, nullptr, nullptr, std::move(typed)});
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"typed native foreign binding exception");return 1;}
}
int seq_call_typed_native_foreign(seq_context* c, const char* name,
                                  const seq_ffi_argument* arguments, size_t count,
                                  void* result, size_t result_size) {
    if(!c)return 1;
    try {
        c->error.clear();
        ActiveCall call(*c);
        if(!name || !*name || (count && !arguments))throw Error("invalid typed native foreign call");
        auto it = c->foreign.find(name);
        if(it == c->foreign.end() || !it->second.typed)
            throw Error("unknown typed native binding: " + std::string(name));
        it->second.typed->call(arguments, count, result, result_size);
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"typed native foreign call exception");return 1;}
}
int seq_invoke(seq_context* c,const char* n,const char* input,seq_sink sink,void* user){
    if(!c)return 1;
    try{
        c->error.clear();
        ActiveCall call(*c);
        if(!n||!input||!sink)throw Error("invalid invocation");
        auto it = c->natives.find(n);
        if(it==c->natives.end())throw Error("unknown native "+std::string(n));
        const auto& entry = it->second;
        int status = entry.extension ? entry.invoke(entry.extension->state,&extension_host,c,input,sink,user)
                                     : entry.legacy(c,input,sink,user);
        if(status&&c->error.empty())c->error="native extension failed";
        return status;
    }
    catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"native exception");return 1;}
}
int seq_core(seq_context* c,const char* op,const char* input,seq_sink sink,void* user){
    if(!c)return 1;
    try{
        c->error.clear();
        ActiveCall call(*c);
        if(!op||!input||!sink)throw Error("invalid core request");
        return emit(sink,user,core(*c,op,input));
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"core exception");return 1;}
}
int seq_memory_write(seq_context* c,uint64_t region,size_t offset,const void* bytes,size_t length){
    if(!c)return 1;
    try{
        c->error.clear();
        if(!bytes&&length)throw Error("invalid memory write bytes");
        if(length>c->memory.used())throw Error("out of bounds write");
        std::vector<unsigned char> data;
        if(length){auto p=static_cast<const unsigned char*>(bytes);data.assign(p,p+length);}
        c->memory.write(region,offset,data);
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"memory write exception");return 1;}
}
int seq_memory_read(seq_context* c,uint64_t region,size_t offset,size_t length,seq_sink sink,void* user){
    if(!c)return 1;
    try{
        c->error.clear();
        ActiveCall call(*c);
        if(!sink)throw Error("invalid memory read sink");
        auto bytes=c->memory.read(region,offset,length);
        const char* data=bytes.empty()?"":reinterpret_cast<const char*>(bytes.data());
        if(sink(user,data,bytes.size()))throw Error("output sink rejected data");
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"memory read exception");return 1;}
}
int seq_memory_copy(seq_context* c, uint64_t destination, size_t destination_offset,
                    uint64_t source, size_t source_offset, size_t length) {
    if(!c)return 1;
    try {
        c->error.clear();
        copy_memory(*c, destination, destination_offset, source, source_offset, length);
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"memory copy exception");return 1;}
}
void seq_set_sink(seq_context* c,seq_sink sink,void* user){if(c){c->sink=sink;c->user=user;}}
int seq_send(seq_context* c,const char* s,size_t n){
    if(!c)return 1;
    c->error.clear();
    if(!c->sink||(!s&&n)){set_error(c,"no configured sink or invalid bytes");return 1;}
    try{
        ActiveCall call(*c);
        // A zero-length send still supplies a valid pointer to the callback.
        int status=c->sink(c->user,s?s:"",n);
        if(status&&c->error.empty())set_error(c,"output sink rejected data");
        return status;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"sink exception");return 1;}
}
}
