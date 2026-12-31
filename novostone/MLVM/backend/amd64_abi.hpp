#ifndef MLVM_AMD64_SYSV_ABI_HPP
#define MLVM_AMD64_SYSV_ABI_HPP

#include "detail.hpp"
#include <algorithm>
#include <array>
#include <initializer_list>
#include <set>
#include <utility>
#include <vector>

// The C ABI layout is an input contract: this classifier does not infer a C
// declaration's layout. Only the integer/SSE, non-vector SysV AMD64 profile
// is implemented. Unsupported ABI types fail closed.
namespace mlvm::bekern::detail::amd64_sysv {
constexpr size_t max_size = 1u << 20;
constexpr size_t max_args = 4096;
constexpr size_t max_nodes = 1u << 16;
enum class Kind { none, integer, sse };
inline Kind merge(Kind a, Kind b) {
    if (a == Kind::integer || b == Kind::integer) return Kind::integer;
    if (a == Kind::sse || b == Kind::sse) return Kind::sse;
    return Kind::none;
}
inline std::string_view kind_name(Kind k) {
    switch (k) {
    case Kind::none: return "NO_CLASS";
    case Kind::integer: return "INTEGER";
    case Kind::sse: return "SSE";
    }
    throw std::invalid_argument("invalid AMD64 class");
}
struct Type {
    size_t size=0, align=1, leaf_align=1;
    bool memory=false, aggregate=false, array_type=false;
    // Keep individual byte classes until the complete aggregate is built.
    // A nested 4-aligned object can start halfway through an eightbyte.
    std::array<Kind,16> bytes{};
};
inline bool kind(const mlvm_k_value *v, mlvm_k_kind k) { return v && v->kind == k; }
inline size_t number(const mlvm_k_value *v, std::string_view field, size_t max) {
    if (!kind(v,MLVM_K_INTEGER) || v->as.integer < 0 ||
        static_cast<unsigned long long>(v->as.integer) > max)
        throw std::invalid_argument("invalid AMD64 ABI " + std::string(field));
    return static_cast<size_t>(v->as.integer);
}
inline bool flag(const mlvm_k_value *v, std::string_view field) {
    if (!v) return false;
    if (!kind(v,MLVM_K_BOOL)) throw std::invalid_argument("invalid AMD64 ABI " + std::string(field));
    return v->as.boolean;
}
inline void keys(const mlvm_k_value *v, std::initializer_list<std::string_view> expected) {
    if (!kind(v,MLVM_K_OBJECT)) throw std::invalid_argument("expected AMD64 ABI layout object");
    for(size_t i=0;i<v->as.object.len;++i)
        if(std::find(expected.begin(),expected.end(),v->as.object.keys[i])==expected.end())
            throw std::invalid_argument("unexpected AMD64 ABI layout field");
}
inline size_t align_up(size_t n,size_t a) {
    return (n+a-1)&~(a-1);
}
inline Type scalar(std::string_view t) {
    Type x;
    Kind k=Kind::integer;
    if(t=="i1"||t=="i8"||t=="u8") x.size=1;
    else if(t=="i16"||t=="u16") x.size=2;
    else if(t=="i32"||t=="u32"||t=="f32") x.size=4;
    else if(t=="i64"||t=="u64"||t=="ptr"||t=="f64") x.size=8;
    else if(t=="i128"||t=="u128") x.size=16;
    else throw std::invalid_argument("unsupported AMD64 ABI scalar type");
    if(t=="f32"||t=="f64") k=Kind::sse;
    x.align=x.leaf_align=x.size;
    std::fill_n(x.bytes.begin(),x.size,k);
    return x;
}
inline void add_field(Type &dst,const Type &src,size_t off) {
    dst.leaf_align=std::max(dst.leaf_align,src.leaf_align);
    // A natural leaf may be unaligned even if its enclosing packed structure
    // has low declared alignment. Preserve the stronger leaf requirement.
    if(src.memory || off%src.leaf_align) dst.memory=true;
    if(dst.size<=16 && !dst.memory)
        for(size_t i=0;i<src.size;++i) dst.bytes[off+i]=merge(dst.bytes[off+i],src.bytes[i]);
}
inline Type parse(const mlvm_k_value *v,size_t depth,size_t &budget) {
    if(depth>32 || budget==0) throw std::invalid_argument("AMD64 ABI type complexity limit");
    --budget;
    if(kind(v,MLVM_K_STRING)) return scalar(text(v));
    if(!kind(v,MLVM_K_OBJECT)) throw std::invalid_argument("invalid AMD64 ABI type");
    const auto tag=text(get(v,"kind"));
    Type x;x.aggregate=true;
    if(tag=="array") {
        keys(v,{"kind","count","element"});
        const size_t count=number(get(v,"count"),"array count",max_size);
        auto element=parse(get(v,"element"),depth+1,budget);
        if(!count || count>max_size/element.size) throw std::invalid_argument("AMD64 ABI array size limit");
        x.size=count*element.size;x.align=element.align;x.array_type=true;x.memory=x.size>16;
        x.leaf_align=element.leaf_align;
        if(element.memory || (count>1 && element.size%element.leaf_align)) x.memory=true;
        if(!x.memory)
            for(size_t i=0;i<count;++i) add_field(x,element,i*element.size);
        return x;
    }
    if(tag!="struct"&&tag!="union") throw std::invalid_argument("unsupported AMD64 ABI aggregate kind");
    keys(v,{"kind","size","align","fields"});
    x.size=number(get(v,"size"),"aggregate size",max_size);
    x.align=number(get(v,"align"),"aggregate alignment",16);
    if(!x.size || !x.align || (x.align&(x.align-1)) || x.size%x.align)
        throw std::invalid_argument("invalid AMD64 ABI aggregate size or alignment");
    x.memory=x.size>16; // No wide vector or X87 classes in this profile.
    const auto *fields=get(v,"fields");
    if(!kind(fields,MLVM_K_ARRAY)||!fields->as.array.len||fields->as.array.len>4096)
        throw std::invalid_argument("AMD64 ABI aggregate requires bounded nonempty fields");
    std::vector<std::pair<size_t,size_t>> intervals;
    for(const auto *field:items(fields)) {
        keys(field,{"offset","type"});
        const size_t off=number(get(field,"offset"),"member offset",x.size);
        const auto child=parse(get(field,"type"),depth+1,budget);
        if(child.size>x.size-off || (tag=="union"&&off))
            throw std::invalid_argument("AMD64 ABI field outside aggregate");
        intervals.emplace_back(off,off+child.size);
        add_field(x,child,off);
    }
    if(tag=="struct") {
        std::sort(intervals.begin(),intervals.end());
        for(size_t i=1;i<intervals.size();++i)
            if(intervals[i].first<intervals[i-1].second)
                throw std::invalid_argument("overlapping AMD64 ABI struct fields");
    }
    return x;
}
inline std::array<Kind,2> classes(const Type &t) {
    std::array<Kind,2> result{};
    if(!t.memory)
        for(size_t i=0;i<t.size;++i) result[i/8]=merge(result[i/8],t.bytes[i]);
    return result;
}
inline Value class_record(const Type &t) {
    auto result=array();
    if(t.memory) push(result.get(),string("MEMORY"));
    else {
        const auto c=classes(t);
        for(size_t i=0;i<(t.size+7)/8;++i) push(result.get(),string(kind_name(c[i])));
    }
    return result;
}
inline Value piece(size_t i,const Type &t,Kind k,std::string_view reg) {
    auto result=object();
    put(result.get(),"offset",integer(i*8));
    put(result.get(),"size",integer(std::min<size_t>(8,t.size-i*8)));
    put(result.get(),"class",string(kind_name(k)));
    put(result.get(),"register",string(reg));
    return result;
}
inline constexpr std::string_view arg_gpr[]={"rdi","rsi","rdx","rcx","r8","r9"};
inline constexpr std::string_view arg_xmm[]={"xmm0","xmm1","xmm2","xmm3","xmm4","xmm5","xmm6","xmm7"};
inline constexpr std::string_view ret_gpr[]={"rax","rdx"};
inline constexpr std::string_view ret_xmm[]={"xmm0","xmm1"};
inline Value return_location(const mlvm_k_value *v,size_t &budget,bool &sret) {
    auto r=object();
    if(!v || text(v)=="void") { put(r.get(),"kind",string("void")); return r; }
    const auto t=parse(v,0,budget);
    if(t.array_type) throw std::invalid_argument("AMD64 ABI return type cannot be an array");
    put(r.get(),"size",integer(t.size));put(r.get(),"alignment",integer(t.align));
    put(r.get(),"classes",class_record(t));
    if(t.memory) {
        sret=true;
        put(r.get(),"kind",string("indirect"));
        put(r.get(),"address_register",string("rdi"));
        put(r.get(),"echo_register",string("rax"));
    } else {
        put(r.get(),"kind",string("registers"));
        auto p=array();size_t gi=0,fi=0;const auto c=classes(t);
        for(size_t i=0;i<c.size();++i) if(c[i]!=Kind::none)
            push(p.get(),piece(i,t,c[i],c[i]==Kind::integer?ret_gpr[gi++]:ret_xmm[fi++]));
        put(r.get(),"pieces",std::move(p));
    }
    return r;
}
inline Value assign(const mlvm_k_value *payload) {
    const auto *args=get(payload,"args");
    if(!args) args=get(payload,"arguments");
    if(args&&(!kind(args,MLVM_K_ARRAY)||args->as.array.len>max_args))
        throw std::invalid_argument("AMD64 ABI argument list limit or type mismatch");
    const auto argc=args?args->as.array.len:0;
    const bool variadic=flag(get(payload,"variadic"),"variadic flag");
    const auto *fixed_field=get(payload,"fixed_args");
    if(!variadic&&fixed_field) throw std::invalid_argument("fixed_args requires variadic signature");
    const size_t fixed=variadic?number(fixed_field,"fixed argument count",argc):argc;
    size_t budget=max_nodes,gi=0,fi=0,stack=0,stack_args=0,index=0;
    bool sret=false;
    auto ret=return_location(get(payload,"return_type"),budget,sret);
    if(sret) ++gi;
    std::set<std::string> names;
    auto locations=object(),ordered=array();
    for(const auto *arg:items(args)) {
        const auto name=std::string(text(get(arg,"name")));
        if(name.empty()||name.size()>1024||!names.insert(name).second)
            throw std::invalid_argument("AMD64 ABI argument names must be nonempty and unique");
        const auto *desc=get(arg,"type");
        const auto t=parse(desc,0,budget);
        if(t.array_type) throw std::invalid_argument("top-level array argument must be adjusted to pointer");
        if(variadic&&index>=fixed&&!t.aggregate&&(text(desc)=="f32"||t.size<4))
            throw std::invalid_argument("AMD64 ABI unnamed scalar requires C default argument promotion");
        ++index;
        const auto c=classes(t);
        const size_t ni=std::count(c.begin(),c.end(),Kind::integer),
                     nf=std::count(c.begin(),c.end(),Kind::sse);
        Value location;
        if(!t.memory && gi+ni<=std::size(arg_gpr) && fi+nf<=std::size(arg_xmm)) {
            if(!t.aggregate&&t.size<=8)
                location=string(ni?arg_gpr[gi++]:arg_xmm[fi++]);
            else {
                location=object();auto pieces=array();
                for(size_t i=0;i<c.size();++i) if(c[i]!=Kind::none)
                    push(pieces.get(),piece(i,t,c[i],c[i]==Kind::integer?arg_gpr[gi++]:arg_xmm[fi++]));
                put(location.get(),"pieces",std::move(pieces));
            }
        } else {
            // Reserve registers only after checking BOTH banks; spilling a
            // split value never partially exhausts the other argument bank.
            const size_t alignment=std::max<size_t>(8,t.align);
            stack=align_up(stack,alignment);
            location=object();put(location.get(),"stack_offset",integer(stack));
            if(t.aggregate||t.size>8) {
                put(location.get(),"size",integer(t.size));
                put(location.get(),"alignment",integer(alignment));
            }
            stack+=align_up(t.size,8);++stack_args;
            if(stack>64u*max_size) throw std::invalid_argument("AMD64 ABI outgoing stack size limit");
        }
        auto record=object();
        put(record.get(),"name",string(name));put(record.get(),"location",clone(location.get()));
        put(record.get(),"classes",class_record(t));put(record.get(),"size",integer(t.size));
        put(record.get(),"alignment",integer(t.align));push(ordered.get(),std::move(record));
        put(locations.get(),name,std::move(location));
    }
    auto r=object();
    put(r.get(),"locations",std::move(locations));put(r.get(),"arguments",std::move(ordered));
    put(r.get(),"integer_registers_used",integer(gi));put(r.get(),"vector_registers_used",integer(fi));
    put(r.get(),"registers_used",integer(gi+fi));put(r.get(),"stack_args",integer(stack_args));
    put(r.get(),"stack_size",integer(stack));put(r.get(),"stack_alignment",integer(16));
    put(r.get(),"stack_allocation",integer(align_up(stack,16)));
    put(r.get(),"return_location",std::move(ret));put(r.get(),"variadic",boolean(variadic));
    if(variadic) put(r.get(),"al",integer(fi));
    return r;
}
} // namespace mlvm::bekern::detail::amd64_sysv
#endif
