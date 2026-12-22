/* A hot-procedure baseline JIT. Dynamic Tcl calls remain dynamic: generated
 * machine code calls the prepared-command executor for each static call site.
 * Single-expression units use the existing optimizing arithmetic IL tier. */
#include "../runtime/scope.h"
#include "../il/il.h"
#include <stdint.h>
#if defined(XTL_BASELINE_JIT) && defined(__linux__) && defined(__x86_64__)
#include <sys/mman.h>
#define BASELINE_NATIVE 1
#endif

struct Xtl_ProcJit {
    Xtl_ILUnit *unit;
    void *code;
    size_t size;
    unsigned active;
};
static void destroy(struct Xtl_ProcJit *j) {
    if(!j) return;
#ifdef BASELINE_NATIVE
    if(j->code) munmap(j->code,j->size);
#endif
    Xtl_FreeUnit(j->unit);
    dt_free(j);
}
void Xtl_ProcJitFree(ProcDef *pd) {
    destroy(pd->jit);
    pd->jit=NULL;
}

#ifdef BASELINE_NATIVE
static int call_prepared(Xtl_Interp *ip,const Xtl_Command *cmd) {
    int code=Xtl_RunPreparedCommand(ip,cmd);
    /* Stop at deletion even when the last command returned normally. */
    return code==XTL_OK && ip->deleted ? 0x7fff : code;
}
static void emit64(unsigned char **out,uint64_t value) {
    for(int i=0;i<8;i++) { *(*out)++=(unsigned char)value; value>>=8; }
}
static void emit32(unsigned char *out,uint32_t value) {
    for(int i=0;i<4;i++) { out[i]=(unsigned char)value; value>>=8; }
}
static void emit_bytes(unsigned char **out,const unsigned char *p,size_t n) {
    memcpy(*out,p,n); *out+=n;
}
#define BYTES(...) do {const unsigned char b[]={__VA_ARGS__};emit_bytes(&p,b,sizeof b);}while(0)
static void native_compile(struct Xtl_ProcJit *j) {
    Xtl_ILUnit *u=j->unit;
    if(u->count<2 || u->count>32768 || u->insns[u->count-1].op!=XTL_IL_DONE) return;
    for(size_t i=0;i+1<u->count;i++)
        if(u->insns[i].op!=XTL_IL_CALL || !u->insns[i].callCmd) return;
    /* System V AMD64: preserve r12, use it for the interpreter, pass the
     * immutable AST pointer in rsi, and branch out on any completion. */
    size_t cap=16+40*u->count;
    unsigned char *mem=mmap(NULL,cap,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(mem==MAP_FAILED) return;
    unsigned char *p=mem;
    BYTES(0x41,0x54,0x49,0x89,0xfc); /* push r12; mov r12,rdi */
    size_t calls=u->count-1;
    unsigned char **fix=dt_malloc(calls*sizeof(*fix));
    if(!fix) {munmap(mem,cap);return;}
    uint64_t address=0;
    int (*function)(Xtl_Interp*,const Xtl_Command*)=call_prepared;
    _Static_assert(sizeof(function)==sizeof(address),"unexpected function pointer size");
    memcpy(&address,&function,sizeof(address));
    for(size_t i=0;i<calls;i++) {
        BYTES(0x4c,0x89,0xe7,0x48,0xbe); /* mov rdi,r12; movabs rsi,cmd */
        emit64(&p,(uint64_t)(uintptr_t)u->insns[i].callCmd);
        BYTES(0x48,0xb8); emit64(&p,address); /* movabs rax,helper */
        BYTES(0xff,0xd0,0x85,0xc0,0x0f,0x85); /* call; test eax; jne */
        fix[i]=p; p+=4;
    }
    BYTES(0x31,0xc0); /* successful fallthrough */
    unsigned char *exit=p;
    BYTES(0x41,0x5c,0xc3);
    for(size_t i=0;i<calls;i++) emit32(fix[i],(uint32_t)(exit-(fix[i]+4)));
    dt_free(fix);
    if(mprotect(mem,cap,PROT_READ|PROT_EXEC)!=0) {munmap(mem,cap);return;}
    j->code=mem; j->size=cap;
}
#undef BYTES
static int run_native(Xtl_Interp *ip,void *data) {
    struct Xtl_ProcJit *j=data;
    int (*entry)(Xtl_Interp*);
    memcpy(&entry,&j->code,sizeof entry);
    int rc=entry(ip);
    return rc==0x7fff?XTL_OK:rc;
}
#endif

int Xtl_JitProcBody(Xtl_Interp *ip,ProcDef *pd) {
    if(!ip->jitThreshold || ++pd->jitHits<ip->jitThreshold) return Xtl_Eval(ip,pd->body);
    struct Xtl_ProcJit *j=pd->jit;
    /* The baseline call sites intentionally have no speculative command
     * bindings. Optimized arithmetic units use normal Xtl epoch guards. */
    if(j && !j->code && Xtl_UnitIsStale(ip,j->unit)) {
        if(j->active) return Xtl_Eval(ip,pd->body);
        Xtl_ProcJitFree(pd); j=NULL;
    }
    if(!j) {
        j=dt_calloc(1,sizeof(*j));
        if(!j) return Xtl_Eval(ip,pd->body);
        j->unit=Xtl_CompileScript(ip,pd->body,NULL,0);
        if(!j->unit) {dt_free(j);return Xtl_Eval(ip,pd->body);}
#ifdef BASELINE_NATIVE
        native_compile(j);
#endif
        pd->jit=j; ip->jitCompiled++;
    }
    j->active++;
    int rc;
#ifdef BASELINE_NATIVE
    if(j->code) {
        ip->jitNativeRuns++;
        rc=Xtl_RunNativeBody(ip,run_native,j);
    } else
#endif
    {
        ip->jitIlRuns++;
        rc=Xtl_ExecUnit(ip,j->unit);
    }
    j->active--;
    return rc;
}
static int jit_cmd(void *data,Xtl_Interp *ip,int objc,Xtl_Obj *const *objv) {
    (void)data;
    const char *op=objc>1?Xtl_GetString(objv[1]):"";
    if(!strcmp(op,"enable") && (objc==2 || objc==3)) {
        long n=16;
        if(objc==3 && (Xtl_GetIntFromObj(ip,objv[2],&n)!=XTL_OK || n<1))
            return Xtl_SetError(ip,"JIT threshold must be positive");
        ip->jitThreshold=(unsigned long)n;
        Xtl_ResetResult(ip); return XTL_OK;
    }
    if(!strcmp(op,"disable") && objc==2) {
        ip->jitThreshold=0; Xtl_ResetResult(ip); return XTL_OK;
    }
    if(!strcmp(op,"stats") && objc==2) {
        Tcl_Obj *d=Tcl_NewDictObj();
        if(!d)return Xtl_SetError(ip,"out of memory");
        Tcl_IncrRefCount(d);
        const char *keys[]={"threshold","compiled","native-runs","il-runs"};
        unsigned long values[]={ip->jitThreshold,ip->jitCompiled,ip->jitNativeRuns,ip->jitIlRuns};
        int rc=TCL_OK;
        for(int i=0;i<4 && rc==TCL_OK;i++) {
            Tcl_Obj *k=Tcl_NewStringObj(keys[i],-1),*v=Tcl_NewWideUIntObj(values[i]);
            if(!k || !v) rc=Xtl_SetError(ip,"out of memory");
            else rc=Tcl_DictObjPut(ip,d,k,v);
            if(k)Tcl_BounceRefCount(k);
            if(v)Tcl_BounceRefCount(v);
        }
        if(rc==TCL_OK)Tcl_SetObjResult(ip,d);
        Tcl_DecrRefCount(d); return rc;
    }
    return Xtl_WrongArgs(ip,"xtl::jit enable ?threshold? | disable | stats");
}
int Xtl_ProcJitInit(Xtl_Interp *ip) {
    return Xtl_CreateObjCommand(ip,"::xtl::jit",jit_cmd,NULL,NULL);
}
