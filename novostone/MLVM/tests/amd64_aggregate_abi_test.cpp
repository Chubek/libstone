#include "MLVM/backend/detail.hpp"
#include "MLVM/backend/native.h"
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <initializer_list>
#include <utility>
using namespace mlvm::bekern::detail;

static unsigned checks=0;
static void check(bool b,const char *label) {
    ++checks;
    if(!b){std::cerr<<label<<'\n';std::exit(1);}
}
static const mlvm_k_value *member(const mlvm_k_value *x,std::string_view key) {
    auto *v=get(x,key);check(v!=nullptr,"missing field");return v;
}
static long long num(const mlvm_k_value *x,std::string_view key) {
    const auto *v=member(x,key);check(v->kind==MLVM_K_INTEGER,"integer field");return v->as.integer;
}
static std::string_view str(const mlvm_k_value *x,std::string_view key) {
    const auto *v=member(x,key);check(v->kind==MLVM_K_STRING,"string field");return text(v);
}
static Value aggregate(std::string_view kind,size_t size,size_t align,
                       std::initializer_list<std::pair<size_t,std::string_view>> fs) {
    auto t=object(),fields=array();
    put(t.get(),"kind",string(kind));put(t.get(),"size",integer(size));put(t.get(),"align",integer(align));
    for(auto [offset,type]:fs) {
        auto f=object();put(f.get(),"offset",integer(offset));put(f.get(),"type",string(type));push(fields.get(),std::move(f));
    }
    put(t.get(),"fields",std::move(fields));return t;
}
static Value argument(std::string_view name,Value type) {
    auto a=object();put(a.get(),"name",string(name));put(a.get(),"type",std::move(type));return a;
}
static Value mixed() {return aggregate("struct",16,8,{{0,"f64"},{8,"i64"}});}
static Value wide() {return aggregate("struct",24,8,{{0,"i64"},{8,"i64"},{16,"i64"}});}
static Value signature() {
    auto p=object();put(p.get(),"abi",string("amd64-sysv"));put(p.get(),"args",array());return p;
}
static void arg(Value &p,std::string_view name,Value type) {push(get(p.get(),"args"),argument(name,std::move(type)));}
static void arg(Value &p,std::string_view name,std::string_view type) {arg(p,name,string(type));}
static Value run(const Value &p,bool ok=true) {
    auto o=object();put(o.get(),"operation",string("assign_args"));
    auto env=owned(mlvm_bekern_run("bekern.codegen.calling_convention",p.get(),o.get()));
    const auto *result=member(env.get(),"result");
    const auto status=str(result,"status");
    if((status=="ok")!=ok) {
        std::cerr<<"unexpected ABI status: "<<status<<'\n';
        if(auto ds=get(result,"diagnostics");ds&&ds->kind==MLVM_K_ARRAY&&ds->as.array.len)
            std::cerr<<text(get(ds->as.array.items[0],"message"))<<'\n';
        std::exit(1);
    }
    ++checks;
    return clone(get(result,"value"));
}
static const mlvm_k_value *loc(const Value &v,std::string_view name) {
    return member(member(v.get(),"locations"),name);
}
static const mlvm_k_value *piece(const mlvm_k_value *v,size_t i) {
    auto p=member(v,"pieces");
    check(p->kind==MLVM_K_ARRAY && i<p->as.array.len,"piece index");
    return p->as.array.items[i];
}
static void expect_pieces(const mlvm_k_value *v,std::string_view a,std::string_view b) {
    check(str(piece(v,0),"register")==a,"first register");
    check(str(piece(v,1),"register")==b,"second register");
    check(num(piece(v,0),"offset")==0&&num(piece(v,1),"offset")==8,"piece offsets");
}

#if defined(__x86_64__) && defined(__linux__) && (defined(__GNUC__) || defined(__clang__))
struct Mix { double fp; std::int64_t n; };
struct Wide { std::uint64_t x,y,z; };
static_assert(sizeof(Mix)==16 && sizeof(Wide)==24);
extern "C" {
std::uint64_t abi_capture[12];
void mlvm_capture_args(std::uint64_t,std::uint64_t,std::uint64_t,std::uint64_t,
                       std::uint64_t,std::uint64_t,Mix,double,std::uint64_t,__int128);
Mix mlvm_return_mix();
Wide mlvm_return_wide(std::uint64_t);
void mlvm_capture_var(int,...);
}
asm(R"(
.text
.globl mlvm_capture_args
.type mlvm_capture_args,@function
mlvm_capture_args:
 movq %rdi, abi_capture+0(%rip)
 movq %r9, abi_capture+8(%rip)
 movq 8(%rsp), %rax
 movq %rax, abi_capture+16(%rip)
 movq 16(%rsp), %rax
 movq %rax, abi_capture+24(%rip)
 movq %xmm0, abi_capture+32(%rip)
 movq 24(%rsp), %rax
 movq %rax, abi_capture+40(%rip)
 movq 40(%rsp), %rax
 movq %rax, abi_capture+48(%rip)
 movq 48(%rsp), %rax
 movq %rax, abi_capture+56(%rip)
 ret
.size mlvm_capture_args,.-mlvm_capture_args
.globl mlvm_return_mix
.type mlvm_return_mix,@function
mlvm_return_mix:
 movabsq $0x400c000000000000, %rcx
 movq %rcx, %xmm0
 movq $42, %rax
 ret
.size mlvm_return_mix,.-mlvm_return_mix
.globl mlvm_return_wide
.type mlvm_return_wide,@function
mlvm_return_wide:
 movq %rsi,(%rdi)
 movq $11,8(%rdi)
 movq $22,16(%rdi)
 movq %rdi,%rax
 ret
.size mlvm_return_wide,.-mlvm_return_wide
.globl mlvm_capture_var
.type mlvm_capture_var,@function
mlvm_capture_var:
 movzbq %al,%rax
 movq %rax,abi_capture+64(%rip)
 movq %rsi,abi_capture+72(%rip)
 movq %xmm0,abi_capture+80(%rip)
 movq %xmm1,abi_capture+88(%rip)
 ret
.size mlvm_capture_var,.-mlvm_capture_var
)");
#endif

int main() {
    // Split SSE/INTEGER argument and return, without conflating register banks.
    auto p=signature();
    arg(p,"m",mixed());arg(p,"n","i64");arg(p,"d","f64");put(p.get(),"return_type",mixed());
    auto v=run(p);
    expect_pieces(loc(v,"m"),"xmm0","rdi");
    check(text(loc(v,"n"))=="rsi"&&text(loc(v,"d"))=="xmm1","mixed bank use");
    expect_pieces(member(v.get(),"return_location"),"xmm0","rax");

    // Register rollback, stack padding, i128 two-eightbyte alignment.
    p=signature();for(unsigned i=0;i<6;++i)arg(p,"i"+std::to_string(i),"i64");
    arg(p,"m",mixed());arg(p,"f","f64");arg(p,"tail","i64");arg(p,"big","i128");
    v=run(p);
    check(num(loc(v,"m"),"stack_offset")==0&&text(loc(v,"f"))=="xmm0","GPR exhaustion rolls back SSE");
    check(num(loc(v,"tail"),"stack_offset")==16&&num(loc(v,"big"),"stack_offset")==32,"stack padding");
    check(num(v.get(),"stack_size")==48&&num(v.get(),"stack_allocation")==48&&num(v.get(),"stack_args")==3,"stack size");
#if defined(__x86_64__) && defined(__linux__) && (defined(__GNUC__) || defined(__clang__))
    const auto high=std::uint64_t(0x1234567890abcdef),low=std::uint64_t(0x8765432190abcdef);
    const auto i128=(static_cast<__int128>(high)<<64)|low;
    mlvm_capture_args(1,2,3,4,5,6,{1.25,99},2.75,88,i128);
    check(abi_capture[0]==1&&abi_capture[1]==6,"compiler register argument witness");
    check(abi_capture[2]==std::bit_cast<std::uint64_t>(1.25)&&abi_capture[3]==99,"compiler memory aggregate witness");
    check(abi_capture[4]==std::bit_cast<std::uint64_t>(2.75)&&abi_capture[5]==88,"compiler mixed rollback witness");
    check(abi_capture[6]==low&&abi_capture[7]==high,"compiler aligned i128 witness");
    const auto m=mlvm_return_mix();check(m.fp==3.5&&m.n==42,"compiler mixed return witness");
#endif
    p=signature();for(unsigned i=0;i<8;++i)arg(p,"f"+std::to_string(i),"f64");
    arg(p,"m",mixed());arg(p,"i","i64");v=run(p);
    check(num(loc(v,"m"),"stack_offset")==0&&text(loc(v,"i"))=="rdi","SSE exhaustion rolls back GPR");

    // Nested 4-aligned member straddles the parent's eightbyte boundary.
    p=signature();
    auto inner=aggregate("struct",8,4,{{0,"i32"},{4,"f32"}});
    auto outer=aggregate("struct",12,4,{{0,"i32"}});
    auto nested=object();put(nested.get(),"offset",integer(4));put(nested.get(),"type",std::move(inner));
    push(get(outer.get(),"fields"),std::move(nested));arg(p,"nested",std::move(outer));
    arg(p,"union",aggregate("union",8,8,{{0,"f64"},{0,"i64"}}));
    v=run(p);expect_pieces(loc(v,"nested"),"rdi","xmm0");
    check(str(piece(loc(v,"union"),0),"class")=="INTEGER","union integer dominance");

    p=signature();auto vec=array();
    auto a=object();put(a.get(),"kind",string("array"));put(a.get(),"count",integer(3));put(a.get(),"element",string("f32"));
    auto f=object();put(f.get(),"offset",integer(0));put(f.get(),"type",std::move(a));push(vec.get(),std::move(f));
    auto s=object();put(s.get(),"kind",string("struct"));put(s.get(),"size",integer(12));put(s.get(),"align",integer(4));put(s.get(),"fields",std::move(vec));
    arg(p,"floats",std::move(s));
    arg(p,"packed",aggregate("struct",9,1,{{0,"i8"},{1,"f64"}}));
    v=run(p);expect_pieces(loc(v,"floats"),"xmm0","xmm1");
    check(num(loc(v,"packed"),"stack_offset")==0&&num(v.get(),"stack_allocation")==16,"packed memory aggregate");

    p=signature();put(p.get(),"return_type",wide());arg(p,"arg","i64");v=run(p);
    const auto *ret=member(v.get(),"return_location");
    check(str(ret,"kind")=="indirect"&&str(ret,"address_register")=="rdi"&&str(ret,"echo_register")=="rax","hidden sret contract");
    check(text(loc(v,"arg"))=="rsi","hidden sret consumes RDI");
#if defined(__x86_64__) && defined(__linux__) && (defined(__GNUC__) || defined(__clang__))
    auto w=mlvm_return_wide(99);check(w.x==99&&w.y==11&&w.z==22,"compiler sret witness");
#endif
    p=signature();arg(p,"fixed","i32");arg(p,"fp0","f64");arg(p,"fp1","f64");arg(p,"int","i64");
    put(p.get(),"variadic",boolean(true));put(p.get(),"fixed_args",integer(1));v=run(p);
    check(num(v.get(),"al")==2&&text(loc(v,"int"))=="rsi","variadic signature");
#if defined(__x86_64__) && defined(__linux__) && (defined(__GNUC__) || defined(__clang__))
    mlvm_capture_var(7,1.5,2.5,std::int64_t(99));
    check(abi_capture[8]>=static_cast<unsigned>(num(v.get(),"al"))&&abi_capture[8]<=8,"compiler AL upper bound");
    check(abi_capture[9]==99&&abi_capture[10]==std::bit_cast<std::uint64_t>(1.5)&&abi_capture[11]==std::bit_cast<std::uint64_t>(2.5),"compiler variadic witness");
#endif
    arg(p,"unpromoted","f32");run(p,false);
    p=signature();arg(p,"bad",aggregate("struct",8,8,{{0,"i64"},{4,"i32"}}));run(p,false);
    p=signature();arg(p,"bad",aggregate("struct",8,8,{{4,"i64"}}));run(p,false);
    p=signature();arg(p,"bad",aggregate("union",8,8,{{4,"i32"}}));run(p,false);
    p=signature();arg(p,"bad","f80");run(p,false);
    p=signature();arg(p,"bad",aggregate("struct",32,32,{{0,"i64"}}));run(p,false);
    p=signature();put(p.get(),"variadic",boolean(true));run(p,false);
    p=signature();arg(p,"x","i32");arg(p,"x","i32");run(p,false);
    std::cout<<"AMD64 ABI aggregate/variadic checks: "<<checks<<'\n';
}
