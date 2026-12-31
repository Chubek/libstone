#include "MLVM/backend/detail.hpp"
#include "MLVM/backend/native.h"
#include <iostream>
#include <cstdlib>
#include <initializer_list>
#include <utility>
using namespace mlvm::bekern::detail;
static unsigned checks=0;
static void check(bool b,const char *label) {
    ++checks;if(!b){std::cerr<<label<<'\n';std::exit(1);}
}
static Value aggregate(size_t size,size_t align,
                       std::initializer_list<std::pair<size_t,std::string_view>> fs) {
    auto t=object(),fields=array();
    put(t.get(),"kind",string("struct"));put(t.get(),"size",integer(size));put(t.get(),"align",integer(align));
    for(auto [offset,type]:fs){auto f=object();put(f.get(),"offset",integer(offset));put(f.get(),"type",string(type));push(fields.get(),std::move(f));}
    put(t.get(),"fields",std::move(fields));return t;
}
static Value mixed(){return aggregate(16,8,{{0,"f64"},{8,"i64"}});}
static Value wide(){return aggregate(24,8,{{0,"i64"},{8,"i64"},{16,"i64"}});}
static Value odd(){return aggregate(3,1,{{0,"u8"},{1,"u8"},{2,"u8"}});}
static Value signature(long long frame,Value ret) {
    auto p=object();put(p.get(),"abi",string("amd64-sysv"));put(p.get(),"args",array());
    put(p.get(),"frame_size",integer(frame));put(p.get(),"return_type",std::move(ret));return p;
}
static void arg(Value &p,std::string_view name,Value type,long long offset) {
    auto a=object();put(a.get(),"name",string(name));put(a.get(),"type",std::move(type));put(a.get(),"frame_offset",integer(offset));
    push(get(p.get(),"args"),std::move(a));
}
static void arg(Value &p,std::string_view name,std::string_view type,long long offset) {arg(p,name,string(type),offset);}
static Value run(const Value &p,std::string_view kernel,std::string_view op,bool ok=true) {
    auto options=object();put(options.get(),"operation",string(op));
    const auto name=std::string(kernel);
    auto env=owned(mlvm_bekern_run(name.c_str(),p.get(),options.get()));
    const auto *r=get(env.get(),"result");
    const auto status=text(get(r,"status"));
    if ((status=="ok")!=ok) {
        std::cerr<<op<<": unexpected status "<<status<<'\n';
        if(auto ds=get(r,"diagnostics");ds&&ds->kind==MLVM_K_ARRAY&&ds->as.array.len)
            std::cerr<<text(get(ds->as.array.items[0],"message"))<<'\n';
        std::exit(1);
    }
    ++checks;return clone(get(r,"value"));
}
static void emit(const Value &v) {
    const auto *xs=get(v.get(),"instructions");check(xs&&xs->kind==MLVM_K_ARRAY,"missing instructions");
    for(auto *x:items(xs)) {
        const auto line=text(get(x,"text"));check(!line.empty(),"empty instruction");
        std::cout<<"    "<<line<<'\n';
    }
}
static void begin(std::string_view name,const Value &sig) {
    std::cout<<".globl "<<name<<"\n.type "<<name<<",@function\n"<<name<<":\n";
    emit(run(sig,"bekern.codegen.emission","emit_prologue"));
}
static void call(Value &sig,std::string_view callee,long long result) {
    put(sig.get(),"target",string(callee));put(sig.get(),"result_offset",integer(result));
    emit(run(sig,"bekern.codegen.calling_convention","lower_call"));
}
static void finish(std::string_view name,Value &sig,long long result,long long sret=0) {
    put(sig.get(),"frame_offset",integer(result));
    if(sret)put(sig.get(),"sret_pointer_offset",integer(sret));
    emit(run(sig,"bekern.codegen.calling_convention","lower_return"));
    emit(run(sig,"bekern.codegen.emission","emit_epilogue"));
    std::cout<<".size "<<name<<",.-"<<name<<"\n";
}
static void bits(long long off,std::string_view value) {
    std::cout<<"    movabs r10, "<<value<<"\n    mov QWORD PTR [rbp - "<<-off<<"], r10\n";
}
int main() {
    std::cout<<".intel_syntax noprefix\n.text\n";
    auto m=signature(64,mixed());arg(m,"m",mixed(),-16);arg(m,"n","i64",-24);arg(m,"d","f64",-32);
    begin("mlvm_wrap_mix",m);
    bits(-16,"0x3ff8000000000000");bits(-8,"40");bits(-24,"2");bits(-32,"0x400a000000000000");
    call(m,"callee_mix",-48);finish("mlvm_wrap_mix",m,-48);

    auto w=signature(160,wide());for(unsigned i=0;i<6;++i)arg(w,"i"+std::to_string(i),"i64",-16-8*static_cast<long long>(i));
    arg(w,"m",mixed(),-80);arg(w,"f","f64",-88);arg(w,"tail","i64",-96);arg(w,"big","i128",-112);
    begin("mlvm_wrap_wide",w);
    std::cout<<"    mov QWORD PTR [rbp - 8], rdi\n";
    for(unsigned i=0;i<6;++i)bits(-16-8*static_cast<long long>(i),std::to_string(i+1));
    bits(-80,"0x3ff4000000000000");bits(-72,"99");bits(-88,"0x4006000000000000");bits(-96,"88");
    bits(-112,"0x8765432190abcdef");bits(-104,"0x1234567890abcdef");
    call(w,"callee_wide",-144);finish("mlvm_wrap_wide",w,-144,-8);

    auto v=signature(48,string("i64"));arg(v,"fixed","i32",-4);
    arg(v,"fp0","f64",-16);arg(v,"fp1","f64",-24);arg(v,"n","i64",-32);
    put(v.get(),"variadic",boolean(true));put(v.get(),"fixed_args",integer(1));
    begin("mlvm_wrap_var",v);std::cout<<"    mov DWORD PTR [rbp - 4], 7\n";
    bits(-16,"0x3ff8000000000000");bits(-24,"0x4004000000000000");bits(-32,"99");
    call(v,"callee_var",-40);finish("mlvm_wrap_var",v,-40);

    auto o=signature(16,odd());arg(o,"input",odd(),-3);
    begin("mlvm_wrap_odd",o);
    std::cout<<"    mov BYTE PTR [rbp - 3], 10\n    mov BYTE PTR [rbp - 2], 20\n    mov BYTE PTR [rbp - 1], 30\n";
    call(o,"callee_odd",-6);finish("mlvm_wrap_odd",o,-6);
    auto incoming=signature(64,mixed());arg(incoming,"m",mixed(),-16);
    arg(incoming,"n","i64",-24);arg(incoming,"d","f64",-32);
    begin("mlvm_wrap_entry",incoming);put(incoming.get(),"capture_entry",boolean(true));
    emit(run(incoming,"bekern.codegen.calling_convention","assign_args"));
    call(incoming,"callee_mix",-48);finish("mlvm_wrap_entry",incoming,-48);

    // Reuse the full signature with actual incoming stack arguments and an
    // independently supplied hidden return pointer rather than constants.
    begin("mlvm_wrap_entry_wide",w);put(w.get(),"capture_entry",boolean(true));
    put(w.get(),"sret_pointer_offset",integer(-8));
    emit(run(w,"bekern.codegen.calling_convention","assign_args"));
    call(w,"callee_wide",-144);finish("mlvm_wrap_entry_wide",w,-144,-8);
    std::cout<<".section .note.GNU-stack,\"\",@progbits\n";

    // Reject malformed placements and assembly injection.
    put(m.get(),"target",string("callee_mix\nret"));
    run(m,"bekern.codegen.calling_convention","lower_call",false);
    put(m.get(),"target",string("RAX"));
    run(m,"bekern.codegen.calling_convention","lower_call",false);
    put(m.get(),"target",string("callee_mix"));put(m.get(),"result_offset",integer(-4));
    run(m,"bekern.codegen.calling_convention","lower_call",false);
    put(m.get(),"result_offset",integer(-47));
    run(m,"bekern.codegen.calling_convention","lower_call",false);
    put(w.get(),"sret_pointer_offset",integer(0));
    run(w,"bekern.codegen.calling_convention","lower_return",false);
    auto bad=signature(16,string("void"));arg(bad,"x","i64",0);put(bad.get(),"target",string("callee"));
    run(bad,"bekern.codegen.calling_convention","lower_call",false);
    auto overlap=signature(16,string("void"));arg(overlap,"x","i64",-8);arg(overlap,"y","i64",-8);
    put(overlap.get(),"capture_entry",boolean(true));
    run(overlap,"bekern.codegen.calling_convention","assign_args",false);
    put(v.get(),"capture_entry",boolean(true));
    run(v,"bekern.codegen.calling_convention","assign_args",false);
    std::cerr<<"AMD64 ABI emission checks: "<<checks<<'\n';
}
