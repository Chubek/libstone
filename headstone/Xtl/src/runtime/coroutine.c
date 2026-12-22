/* Stackful, same-thread coroutines: switch native stacks, not Tcl continuations.
 * The interpreter's execution-local frame/namespace state follows the stack.
 * Commands, global variables, package state and the notifier remain shared. */
#include "scope.h"
#include <stdint.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <ucontext.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#define STACK_BYTES (8u * 1024u * 1024u)
typedef struct {
    CallFrame *frame;
    Namespace *ns;
    Xtl_Obj *script;
    int depth, exceptions, varError;
} Execution;

typedef struct Xtl_Coroutine {
    Xtl_Interp *ip;
    struct Xtl_Coroutine *next, *parent;
    CommandEntry *command;
    Execution saved, caller;
    int argc, started, running, done, cancelled, code;
    int busy, awaitList, tailArgc;
    Xtl_Obj **argv, **tailArgs;
#ifdef _WIN32
    LPVOID fiber, callerFiber;
#else
    ucontext_t context, callerContext;
    void *mapping;
    size_t mappingSize;
#endif
} Coroutine;

static Execution capture(Xtl_Interp *ip) {
    return (Execution){ip->frame,ip->curNs,ip->scriptFile,
                       ip->evalDepth,ip->allowExceptions,ip->varErrKind};
}
static void restore(Xtl_Interp *ip, Execution s) {
    ip->frame=s.frame; ip->curNs=s.ns; ip->scriptFile=s.script;
    ip->evalDepth=s.depth; ip->allowExceptions=s.exceptions; ip->varErrKind=s.varError;
}
static void switch_back(Coroutine *c) {
    c->saved=capture(c->ip);
    restore(c->ip,c->caller);
    c->ip->coroutine=c->parent;
    c->running=0;
#ifdef _WIN32
    SwitchToFiber(c->callerFiber);
#else
    if (swapcontext(&c->context,&c->callerContext)!=0) abort();
#endif
}
static void release_args(Coroutine *c) {
    for (int i=0;i<c->argc;++i) Xtl_DecrRefCount(c->argv[i]);
    dt_free(c->argv); c->argv=NULL; c->argc=0;
}
static void body(Coroutine *c) {
    c->started=1;
    c->code=Xtl_InvokeObjv(c->ip,c->argc,c->argv);
    release_args(c);
    /* There must be no live procedure frames after the initial invocation. */
    while(c->ip->frame) Xtl_PopFrame(c->ip);
    Xtl_DecrRefCount(c->ip->scriptFile);
    c->ip->scriptFile=NULL;
    if (c->code==XTL_RETURN) c->code=Xtl_ConsumeReturn(c->ip);
    if(c->code==XTL_BREAK || c->code==XTL_CONTINUE)
        c->code=Xtl_SetError(c->ip,"unexpected loop control at coroutine boundary");
    c->done=1;
    switch_back(c);
    abort(); /* A completed stack must never be resumed. */
}
#ifdef _WIN32
static VOID WINAPI start_fiber(LPVOID arg) { body((Coroutine*)arg); }
static int setup(Coroutine *c) {
    c->fiber=CreateFiberEx(0,STACK_BYTES,FIBER_FLAG_FLOAT_SWITCH,start_fiber,c);
    return c->fiber!=NULL;
}
#else
/* makecontext's variadic pointer arguments are not portable. The bootstrap
 * pointer is thread-local and consumed before the first Tcl instruction. */
static _Thread_local Coroutine *bootstrap;
static void start_context(void) {
    Coroutine *c=bootstrap; bootstrap=NULL; body(c);
}
static int setup(Coroutine *c) {
    long page=sysconf(_SC_PAGESIZE);
    if(page<=0) return 0;
    c->mappingSize=STACK_BYTES+2*(size_t)page;
    c->mapping=mmap(NULL,c->mappingSize,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(c->mapping==MAP_FAILED) {c->mapping=NULL; return 0;}
    void *stack=(char*)c->mapping+page;
    if(mprotect(stack,STACK_BYTES,PROT_READ|PROT_WRITE)!=0 || getcontext(&c->context)!=0) {
        munmap(c->mapping,c->mappingSize); c->mapping=NULL; return 0;
    }
    c->context.uc_stack.ss_sp=stack;
    c->context.uc_stack.ss_size=STACK_BYTES;
    c->context.uc_stack.ss_flags=0;
    c->context.uc_link=NULL;
    makecontext(&c->context,start_context,0);
    return 1;
}
#endif
static void free_coro(Coroutine *c) {
    Coroutine **p=&c->ip->coroutines;
    while (*p && *p!=c) p=&(*p)->next;
    if (*p) *p=c->next;
    release_args(c);
    for(int i=0;i<c->tailArgc;i++)Xtl_DecrRefCount(c->tailArgs[i]);
    dt_free(c->tailArgs);
#ifdef _WIN32
    if(c->fiber) DeleteFiber(c->fiber);
#else
    if(c->mapping) munmap(c->mapping,c->mappingSize);
#endif
    dt_free(c);
}

/* Resume preserves the caller's execution fields but intentionally transfers
 * the result and completion code from the coroutine to its command caller. */
static int resume(Coroutine *c) {
    Xtl_Interp *ip=c->ip;
    if(c->running || c->done) return Xtl_SetError(ip,"cannot resume an active or completed coroutine");
#ifdef _WIN32
    BOOL converted=FALSE;
    if(!IsThreadAFiber()) {
        c->callerFiber=ConvertThreadToFiberEx(NULL,FIBER_FLAG_FLOAT_SWITCH);
        if(!c->callerFiber) return Xtl_SetError(ip,"cannot convert thread to fiber");
        converted=TRUE;
    } else c->callerFiber=GetCurrentFiber();
#else
    if(!c->started) bootstrap=c;
#endif
    c->parent=ip->coroutine;
    c->caller=capture(ip);
    restore(ip,c->saved);
    ip->coroutine=c;
    c->running=1;
#ifdef _WIN32
    SwitchToFiber(c->fiber);
    if(converted) ConvertFiberToThread();
#else
    if(swapcontext(&c->callerContext,&c->context)!=0) {
        restore(ip,c->caller); ip->coroutine=c->parent; c->running=0;
        if(!c->started) bootstrap=NULL;
        return Xtl_SetError(ip,"coroutine context switch failed");
    }
#endif
    if(c->tailArgs) {
        /* yieldto evaluates on the caller's stack. It may resume or delete
         * this coroutine reentrantly; the active invocation holds it alive. */
        Xtl_Obj **args=c->tailArgs;int n=c->tailArgc;
        c->tailArgs=NULL;c->tailArgc=0;
        int rc=Tcl_EvalObjv(ip,n,args,0);
        for(int i=0;i<n;i++)Xtl_DecrRefCount(args[i]);
        dt_free(args);
        return rc;
    }
    return c->code;
}
static void maybe_free(Coroutine *c) {
    if(!c->command && !c->running && !c->busy && (!c->started || c->done))free_coro(c);
}
static void deleted(void *data) {
    Coroutine *c=data;
    c->command=NULL;
    c->cancelled=1;
    if(c->running) return; /* active invocation owns the stack */
    if(c->started && !c->done) {
        /* Resume a suspended yield with cancellation so C/Tcl frames can
         * release owned values. Do not execute arbitrary new commands. */
        Tcl_InterpState caller=Tcl_SaveInterpState(c->ip,TCL_OK);
        c->busy++;
        resume(c);
        c->busy--;
        if(caller) Tcl_RestoreInterpState(c->ip,caller);
        if(!c->done) return; /* retain on OS context-switch failure */
    }
    maybe_free(c);
}
int Xtl_CoroutineCancelled(Xtl_Interp *ip) {
    return ip->coroutine && ip->coroutine->cancelled;
}
int Xtl_CoroutineInfo(Xtl_Interp *ip) {
    Coroutine *c=ip->coroutine;
    if(!c || !c->command) Xtl_ResetResult(ip);
    else {
        Namespace *ns=c->command->ns;
        Xtl_Obj *name=Xtl_ObjPrintf("%s%s%s",ns->publicInfo.fullName,
                                  ns->parent?"::":"",c->command->name);
        if(!name) return Xtl_SetError(ip,"out of memory");
        Xtl_SetObjResult(ip,name); Xtl_DecrRefCount(name);
    }
    return XTL_OK;
}
void Xtl_CoroutineShutdown(Xtl_Interp *ip) {
    /* Active stacks unwind naturally; delete suspended commands now, before
     * Tcl_EventuallyFree waits on their outstanding evaluation preserves. */
    for (;;) {
        Coroutine *p=ip->coroutines;
        while(p && (p->running || !p->command)) p=p->next;
        if(!p) break;
        Xtl_DeleteCommandEntry(ip,p->command);
    }
}
static int invoke(void *data,Xtl_Interp *ip,int argc,Xtl_Obj *const *argv) {
    Coroutine *c=data;
    if(c->running) return Xtl_SetError(ip,"cannot resume an active coroutine");
    if(c->awaitList) {
        Xtl_Obj *list=Xtl_ListFromObjs(argc-1,argv+1);
        if(!list)return Xtl_SetError(ip,"out of memory");
        Xtl_SetObjResult(ip,list);Xtl_DecrRefCount(list);
    } else {
        if(argc>2) return Xtl_WrongArgs(ip,"coroutineName ?value?");
        if(argc==2) Xtl_SetObjResult(ip,argv[1]); else Xtl_ResetResult(ip);
    }
    c->busy++;
    int rc=resume(c);
    if(c->done && c->command)Xtl_DeleteCommandEntry(ip,c->command);
    c->busy--;
    maybe_free(c);
    return rc;
}
static int yield_cmd(void *data,Xtl_Interp *ip,int argc,Xtl_Obj *const *argv) {
    (void)data;
    if(argc>2) return Xtl_WrongArgs(ip,"yield ?value?");
    Coroutine *c=ip->coroutine;
    if(!c) return Xtl_SetError(ip,"yield can only be called in a coroutine");
    if(c->cancelled) return Xtl_SetError(ip,"coroutine cancelled");
    if(argc==2) Xtl_SetObjResult(ip,argv[1]); else Xtl_ResetResult(ip);
    c->awaitList=0;
    c->code=XTL_OK;
    switch_back(c);
    if(c->cancelled || ip->deleted) return Xtl_SetError(ip,"coroutine cancelled");
    return XTL_OK; /* result is the argument of the resuming invocation */
}
static int yieldto_cmd(void *data,Xtl_Interp *ip,int argc,Xtl_Obj *const *argv) {
    (void)data;
    if(argc<2)return Xtl_WrongArgs(ip,"yieldto command ?arg ...?");
    Coroutine *c=ip->coroutine;
    if(!c)return Xtl_SetError(ip,"yieldto can only be called in a coroutine");
    if(c->cancelled)return Xtl_SetError(ip,"coroutine cancelled");
    c->tailArgc=argc-1;
    c->tailArgs=dt_calloc((size_t)c->tailArgc,sizeof(*c->tailArgs));
    if(!c->tailArgs){c->tailArgc=0;return Xtl_SetError(ip,"out of memory");}
    for(int i=0;i<c->tailArgc;i++){c->tailArgs[i]=argv[i+1];Xtl_IncrRefCount(c->tailArgs[i]);}
    c->awaitList=1;c->code=XTL_OK;
    switch_back(c);
    if(c->cancelled || ip->deleted)return Xtl_SetError(ip,"coroutine cancelled");
    return XTL_OK;
}
static int create(void *data,Xtl_Interp *ip,int argc,Xtl_Obj *const *argv) {
    (void)data;
    if(argc<3) return Xtl_WrongArgs(ip,"coroutine name command ?arg ...?");
    const char *name=Xtl_GetString(argv[1]);
    if(!*name || Tcl_FindCommand(ip,name,NULL,0)) return Xtl_SetError(ip,"coroutine command already exists or has empty name");
    Coroutine *c=dt_calloc(1,sizeof(*c));
    if(!c) return Xtl_SetError(ip,"out of memory");
    c->ip=ip;
    c->saved.ns=ip->curNs;
    c->argc=argc-2;
    c->argv=dt_calloc((size_t)c->argc,sizeof(*c->argv));
    if(!c->argv) {dt_free(c);return Xtl_SetError(ip,"out of memory");}
    for(int i=0;i<c->argc;++i) {c->argv[i]=argv[i+2];Xtl_IncrRefCount(c->argv[i]);}
    if(!setup(c)) {free_coro(c);return Xtl_SetError(ip,"cannot allocate coroutine stack");}
    c->next=ip->coroutines; ip->coroutines=c;
    c->command=Xtl_CreateCommandEntry(ip,name,invoke,c,deleted);
    if(!c->command) {free_coro(c);return Xtl_SetError(ip,"cannot create coroutine command");}
    c->busy++;
    int rc=resume(c);
    if((c->done || !c->started) && c->command)Xtl_DeleteCommandEntry(ip,c->command);
    c->busy--;
    maybe_free(c);
    return rc;
}
int Xtl_CoroutineInit(Xtl_Interp *ip) {
    if(Xtl_CreateObjCommand(ip,"::coroutine",create,NULL,NULL)!=XTL_OK) return XTL_ERROR;
    if(Xtl_CreateObjCommand(ip,"::yield",yield_cmd,NULL,NULL)!=XTL_OK)return XTL_ERROR;
    return Xtl_CreateObjCommand(ip,"::yieldto",yieldto_cmd,NULL,NULL);
}
