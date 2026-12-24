#include "som_jit.h"
#include <LibDSL.hpp>
#include <sys/mman.h>
#include <cstring>
#include <memory>
#if !defined(__linux__) || !defined(__x86_64__)
#error SOM JIT needs Linux AMD64
#endif

struct som_jit_code {
    void *page=MAP_FAILED;
    size_t bytes=0,arity=0,tiles=0;
    ~som_jit_code(){if(page!=MAP_FAILED) munmap(page,bytes);}
};
namespace {
using namespace dsl;
using namespace std;
void check(bool valid,const char *why){
    if(!valid) throw runtime_error(why);
}
// System V: RDI = arguments, RSI = private spills, RDX = result.
// Overflow exits before committing a result.
struct Encoder {
    vector<unsigned char> bytes{0xf3,0x0f,0x1e,0xfa}; // endbr64
    void word(uint64_t n,unsigned count){
        while(count--){bytes.push_back(n&255);n>>=8;}
    }
    void emit(initializer_list<unsigned char> seq){
        bytes.insert(bytes.end(),seq);
    }
    void load(size_t slot,bool right=false){
        emit({0x48,0x8b,static_cast<unsigned char>(right?0x8e:0x86)});
        word(slot*8,4);
    }
    void save(size_t slot){emit({0x48,0x89,0x86});word(slot*8,4);}
    void tile(const isa::Operation &op){
        string line;
        for(auto &part:op.parts){
            check(part.view.empty(),"unsupported operand view");
            line+=part.literal;
            if(part.role=="suffix")line+="q";
            else if(part.role=="rs2")line+="%rcx";
            else if(part.role=="rd")line+="%rax";
            else check(part.role.empty(),"unsupported operand");
        }
        if(line=="addq %rcx, %rax")emit({0x48,0x01,0xc8});
        else if(line=="subq %rcx, %rax")emit({0x48,0x29,0xc8});
        else if(line=="imulq %rcx, %rax")emit({0x48,0x0f,0xaf,0xc1});
        else throw runtime_error("unsupported ISA template");
        emit({0x71,0x03,0x31,0xc0,0xc3}); // jno success; xor eax,eax; ret
    }
};
som_jit_code *compile_method(const som_ir_module *m,size_t id){
    auto report=som_ir_verify(m);
    check(!report.error,report.error?report.error:"IR");
    check(id<m->nf,"bad function");
    const auto &f=m->funcs[id];
    check(!f.captured && f.end-f.entry<=128,"unsupported frame");
    static const auto catalog=isa::load("amd64",getenv("LIBDSL_ISA_DIR")?getenv("LIBDSL_ISA_DIR"):SOM_ISA_DIR);
    EGraph graph;
    Encoder out;
    vector<EClassId> inputs;
    unordered_map<EClassId,size_t> slots;
    vector<string> stack;
    for(size_t pc=f.entry;pc<f.end;pc++){
        auto &x=m->code[pc];
        if(x.op==SOM_IR_RETURN){
            check(pc+1==f.end && stack.size()==1,"non-expression return");
            break;
        }
        if(x.op==SOM_IR_LOAD || x.op==SOM_IR_INT){
            bool arg=x.op==SOM_IR_LOAD;
            check(!arg || (x.a<f.arity && x.a<128),"unbound argument");
            string atom=arg?"v"+to_string(x.a):to_string(x.integer);
            auto key=graph.add(parse_sexpr(atom));
            stack.push_back(atom);
            if(slots.count(key))continue;
            if(arg){out.emit({0x48,0x8b,0x87});out.word(x.a*8,4);}
            else {out.emit({0x48,0xb8});out.word(x.integer,8);}
            inputs.push_back(key);
            size_t slot=slots.size();
            slots.emplace(key,slot);
            out.save(slot);
            continue;
        }
        string op=x.op==SOM_IR_ADD?"add":x.op==SOM_IR_SUB?"sub":x.op==SOM_IR_MUL?"mul":"";
        check(!op.empty() && stack.size()>=2,"unsupported IR operation");
        string rhs=stack.back();stack.pop_back();
        stack.back()="("+op+" "+stack.back()+" "+rhs+")";
    }
    check(stack.size()==1 && m->code[f.end-1].op==SOM_IR_RETURN,"missing return");
    auto root=graph.add(parse_sexpr(stack.back()));
    vector<ERewriteRule> rules;
    // Keep every potentially overflowing subtree live.
    for(string pattern:{"(add ?x 0)","(add 0 ?x)","(sub ?x 0)","(mul ?x 1)","(mul 1 ?x)"})
        rules.push_back({pattern,parse_sexpr(pattern),parse_sexpr("?x")});
    check(graph.saturate(rules,{16,512,4096}).saturated(),"rewrite limit");
    vector<isa::SelectionRule> tiles;
    for(string op:{"add","sub","mul"})
        tiles.push_back({"("+op+" ?a ?b)",op,{"?a","?b"},1});
    auto plan=isa::selectInstructions(catalog,graph,root,"l",inputs,tiles);
    size_t next=inputs.size();
    for(auto key:inputs)slots[graph.find(key)]=slots.at(key);
    for(auto &ins:plan.instructions){
        check(next<128,"spill limit");
        out.load(slots.at(ins.sources.at(0)));
        out.load(slots.at(ins.sources.at(1)),true);
        out.tile(catalog.operations.at(ins.operation));
        slots[ins.result]=next;
        out.save(next++);
    }
    out.load(slots.at(plan.root));
    out.emit({0x48,0x89,0x02,0xb8,1,0,0,0,0xc3});
    auto code=make_unique<som_jit_code>();
    code->arity=f.arity;
    code->tiles=plan.instructions.size();
    code->bytes=out.bytes.size();
    code->page=mmap(nullptr,code->bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    check(code->page!=MAP_FAILED,"JIT allocation failed");
    memcpy(code->page,out.bytes.data(),code->bytes);
    check(!mprotect(code->page,code->bytes,PROT_READ|PROT_EXEC),"JIT executable memory denied");
    return code.release();
}
}
som_jit_code *som_jit_compile(const som_ir_module *m,size_t id,char *err,size_t cap){
    try{return compile_method(m,id);}
    catch(const std::exception &e){if(err && cap)std::snprintf(err,cap,"%s",e.what());}
    catch(...){if(err && cap)std::snprintf(err,cap,"JIT failure");}
    return nullptr;
}
int som_jit_call(const som_jit_code *code,const int64_t *args,size_t n,int64_t *result){
    if(!code || !result || n!=code->arity || (n && !args))return 0;
    int64_t spills[128];
    using Entry=int (*)(const int64_t *,int64_t *,int64_t *);
    return reinterpret_cast<Entry>(code->page)(args,spills,result);
}
size_t som_jit_tiles(const som_jit_code *code){return code?code->tiles:0;}
void som_jit_free(som_jit_code *code){delete code;}
