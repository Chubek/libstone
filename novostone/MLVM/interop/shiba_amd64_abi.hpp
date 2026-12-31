#ifndef MLVM_SHIBA_AMD64_ABI_HPP
#define MLVM_SHIBA_AMD64_ABI_HPP
// Optional C23 frontend adapter. Use with the Shiba30 semantic SDK that
// supplies the sh_c23_type_* graph. No dependency is introduced into BEKERN
// itself; the caller explicitly links Shiba30::shiba30 if using this header.
#include "../kernel.h"
#include <shiba30_semantic.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace mlvm::interop::shiba_amd64 {
struct Deleter { void operator()(mlvm_k_value *v) const noexcept { mlvm_k_free(v); } };
using Value=std::unique_ptr<mlvm_k_value,Deleter>;
inline Value owned(mlvm_k_value *v) { if(!v)throw std::bad_alloc();return Value(v); }
inline Value object(){return owned(mlvm_k_new(MLVM_K_OBJECT));}
inline Value array(){return owned(mlvm_k_new(MLVM_K_ARRAY));}
inline Value text(std::string_view s){return owned(mlvm_k_string(std::string(s).c_str()));}
inline Value integer(size_t n){return owned(mlvm_k_integer(static_cast<long long>(n)));}
inline void put(mlvm_k_value *o,const char *k,Value v) {
    if(!mlvm_k_object_set(o,k,v.get()))throw std::bad_alloc();
    v.release();
}
inline void push(mlvm_k_value *a,Value v) {
    if(!mlvm_k_array_append(a,v.get()))throw std::bad_alloc();
    v.release();
}
inline void require(bool b,const char *why){if(!b)throw std::invalid_argument(why);}

// Configure a new context for SysV AMD64, not the host C ABI. Reanalyze
// previously parsed input after changing the target. Leave the caller in
// control of the syntax profile and source/pipeline configuration.
inline void configure_target(sh_context *ctx,int signed_char=1) {
    require(ctx && (signed_char==0||signed_char==1),"invalid Shiba30 target context");
    const sh_semantic_target t{8,16,32,64,64,64,signed_char};
    const sh_semantic_alignments a{1,2,4,8,8,8,8,4,8,16};
    const sh_c23_representations r{1,4,8,16,8,SH_C23_SIZE_T_ULONG,SH_C23_RECORD_NATURAL};
    require(sh_semantic_set_target(ctx,&t)&&sh_semantic_set_alignments(ctx,&a)&&
            sh_c23_set_representations(ctx,&r),"cannot configure Shiba30 AMD64 target");
}
inline void checked_target(const sh_context *ctx) {
    require(ctx&&sh_semantic_status(ctx)==SH_SEMANTIC_CHECKED,
            "AMD64 ABI adapter requires current checked Shiba30 semantic facts");
    sh_semantic_target t{};sh_semantic_alignments a{};sh_c23_representations r{};
    require(sh_semantic_get_target(ctx,&t)&&sh_semantic_get_alignments(ctx,&a)&&
            sh_c23_get_representations(ctx,&r),"missing Shiba30 target policy");
    require(t.char_bits==8&&t.short_bits==16&&t.int_bits==32&&t.long_bits==64&&
            t.long_long_bits==64&&t.pointer_bits==64&&a.bool_alignment==1&&
            a.short_alignment==2&&a.int_alignment==4&&a.long_alignment==8&&
            a.long_long_alignment==8&&a.data_pointer_alignment==8&&
            a.function_pointer_alignment==8&&a.float_alignment==4&&a.double_alignment==8&&
            a.long_double_alignment==16&&r.bool_size==1&&r.float_size==4&&
            r.double_size==8&&r.long_double_size==16&&r.function_pointer_size==8&&
            r.size_t_rank==SH_C23_SIZE_T_ULONG&&r.record_policy==SH_C23_RECORD_NATURAL,
            "Shiba30 target is not the supported SysV AMD64 LP64 layout");
}
inline sh_c23_type_info info(const sh_context *ctx,sh_c23_type_id id) {
    sh_c23_type_info t{};
    require(id!=SH_C23_TYPE_NONE&&sh_c23_type_at(ctx,id,&t),"missing Shiba30 C23 type");
    return t;
}
inline void known_layout(const sh_c23_type_info &t) {
    require(t.complete&&t.layout.has_size&&t.layout.has_alignment&&t.layout.size&&
            t.layout.size<=(1u<<20)&&t.layout.alignment&&t.layout.alignment<=16&&
            !(t.layout.alignment&(t.layout.alignment-1))&&t.layout.size%t.layout.alignment==0,
            "unsupported or incomplete Shiba30 layout");
}
inline Value convert(const sh_context *ctx,sh_c23_type_id id,size_t depth,size_t &budget,bool allow_void) {
    require(depth<=32&&budget,"Shiba30 ABI type complexity limit");--budget;
    const auto t=info(ctx,id);
    require(!(t.qualifiers&SH_C23_ATOMIC),"atomic representation ABI is outside this profile");
    if(t.kind==SH_C23_VOID) {
        require(allow_void,"void is not an AMD64 argument type");return text("void");
    }
    known_layout(t);
    const auto size=t.layout.size,align=t.layout.alignment;
    switch(t.kind) {
    case SH_C23_INTEGER:
        require(size==align,"unsupported scalar integer alignment");
        if(t.integer_bits==1&&size==1)return text("i1");
        require(t.signedness_known&&t.integer_bits==size*8&&
                (size==1||size==2||size==4||size==8||size==16),
                "unsupported integer width or representation");
        return text(std::string(t.is_unsigned?"u":"i")+std::to_string(size*8));
    case SH_C23_ENUM: {
        const auto base=info(ctx,t.inner);known_layout(base);
        require(base.kind==SH_C23_INTEGER&&base.layout.size==size&&base.layout.alignment==align,
                "enum lacks explicit matching integer representation");
        return convert(ctx,t.inner,depth+1,budget,false);
    }
    case SH_C23_POINTER:case SH_C23_NULLPTR:
        require(size==8&&align==8,"unsupported pointer representation");
        return text("ptr"); // Do not traverse pointees: recursive records are legal.
    case SH_C23_FLOATING: {
        const std::string_view spelling=t.spelling?t.spelling:"";
        if(spelling=="float"&&size==4&&align==4)return text("f32");
        if(spelling=="double"&&size==8&&align==8)return text("f64");
        throw std::invalid_argument("extended, decimal or complex floating ABI is unsupported");
    }
    case SH_C23_ARRAY: {
        require(t.has_extent&&t.extent>0&&t.extent<=(1u<<20),"unproved or flexible C array");
        const auto element=info(ctx,t.inner);known_layout(element);
        require(t.extent<=size/element.layout.size&&size==t.extent*element.layout.size&&
                align==element.layout.alignment,"inconsistent C array layout");
        auto a=object();put(a.get(),"kind",text("array"));put(a.get(),"count",integer(t.extent));
        put(a.get(),"element",convert(ctx,t.inner,depth+1,budget,false));return a;
    }
    case SH_C23_STRUCT:case SH_C23_UNION: {
        require(t.members&&t.members<=4096,"unsupported empty or oversized C record");
        auto result=object(),fields=array();
        put(result.get(),"kind",text(t.kind==SH_C23_STRUCT?"struct":"union"));
        put(result.get(),"size",integer(size));put(result.get(),"align",integer(align));
        for(size_t i=0;i<t.members;++i) {
            sh_c23_member_info m{};
            require(sh_c23_type_member(ctx,id,i,&m)&&m.bit_width==SH_NONE&&m.has_offset,
                    "bitfield or unproved C member offset");
            const auto member_type=info(ctx,m.type);known_layout(member_type);
            require(m.offset<=size&&member_type.layout.size<=size-m.offset,
                    "C member lies outside record layout");
            auto f=object();put(f.get(),"offset",integer(m.offset));
            put(f.get(),"type",convert(ctx,m.type,depth+1,budget,false));push(fields.get(),std::move(f));
        }
        put(result.get(),"fields",std::move(fields));return result;
    }
    default:throw std::invalid_argument("unsupported C23 ABI type constructor");
    }
}
// Owned MLVM descriptor; the context must not be reanalyzed during this call.
inline Value type_descriptor(const sh_context *ctx,sh_c23_type_id id) {
    checked_target(ctx);size_t budget=1u<<16;return convert(ctx,id,0,budget,false);
}
inline Value argument(std::string_view name,Value type) {
    require(!name.empty()&&name.size()<=1024&&name.find('\0')==name.npos,"invalid ABI argument name");
    auto a=object();put(a.get(),"name",text(name));put(a.get(),"type",std::move(type));return a;
}
// Produce the exact payload accepted by BEKERN assign_args. Parameter labels
// are stable synthetic arg0, arg1, ... (the type graph is not a symbol table).
// The caller may append variadic actuals after applying default promotions.
inline Value signature(const sh_context *ctx,sh_c23_type_id id) {
    checked_target(ctx);
    const auto t=info(ctx,id);
    require(t.kind==SH_C23_FUNCTION&&t.parameters<=4096,"expected checked C function signature");
    size_t budget=1u<<16;
    auto p=object(),args=array();put(p.get(),"abi",text("amd64-sysv"));
    put(p.get(),"return_type",convert(ctx,t.inner,0,budget,true));
    for(size_t i=0;i<t.parameters;++i) {
        const auto type=sh_c23_type_parameter(ctx,id,i);
        require(info(ctx,type).kind!=SH_C23_ARRAY,"C array parameter was not adjusted");
        push(args.get(),argument("arg"+std::to_string(i),convert(ctx,type,0,budget,false)));
    }
    put(p.get(),"args",std::move(args));
    if(t.variadic){put(p.get(),"variadic",owned(mlvm_k_bool(1)));put(p.get(),"fixed_args",integer(t.parameters));}
    return p;
}
inline Value signature_for_node(const sh_context *ctx,sh_id node) {
    checked_target(ctx);return signature(ctx,sh_c23_type_for_node(ctx,node));
}
} // namespace mlvm::interop::shiba_amd64
#endif
