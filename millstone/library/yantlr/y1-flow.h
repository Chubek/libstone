/* Bounded, portable u32 control-flow machine. No dependencies outside C11.
 * Registers and memory are zero-initialized. All offsets are zero-based.
 * A jump targets an instruction, not a byte. A call uses a separate return stack;
 * registers and memory are shared. This is not an SSA or general language ABI. */
#ifndef Y1_FLOW_H
#define Y1_FLOW_H
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#define Y1F_MAX_ROWS 4096u
#define Y1F_MAX_SLOTS 4096u
#define Y1F_MAX_FUEL 1000000u
#define Y1F_MAX_CALLS 256u
#define Y1F_OPS(X) \
 X(CONST,"const",2) X(ARG,"arg",2) X(MOV,"mov",2) \
 X(ADD,"add",3) X(SUB,"sub",3) X(MUL,"mul",3) X(DIV,"div",3) X(MOD,"mod",3) \
 X(AND,"and",3) X(OR,"or",3) X(XOR,"xor",3) X(SHL,"shl",3) X(SHR,"shr",3) \
 X(EQ,"eq",3) X(LT,"lt",3) X(LOAD,"load",2) X(STORE,"store",2) \
 X(JMP,"jmp",1) X(BR,"br",3) X(CALL,"call",1) X(RET,"ret",0) X(RETURN,"return",1)
#define Y1F_ENUM(o,s,n) Y1F_##o,
typedef enum { Y1F_OPS(Y1F_ENUM) Y1F_COUNT } y1f_op;
#undef Y1F_ENUM
#define Y1F_NAME(o,s,n) s,
static const char *const y1f_names[] = { Y1F_OPS(Y1F_NAME) };
#undef Y1F_NAME
#define Y1F_ARITY(o,s,n) n,
static const unsigned y1f_arity[] = { Y1F_OPS(Y1F_ARITY) };
#undef Y1F_ARITY
typedef struct { uint32_t op,a,b,c; } y1f_ins;
typedef struct { const y1f_ins *code; size_t count, regs, mem, args; } y1f_program;
typedef enum { Y1F_OK, Y1F_BAD_PROGRAM, Y1F_BAD_ARGS, Y1F_FUEL,
 Y1F_BOUNDS, Y1F_DIVZERO, Y1F_STACK, Y1F_OOM } y1f_status;
typedef struct { y1f_status status; uint32_t value; size_t steps, pc; } y1f_result;
static inline int y1f_validate(const y1f_program *p, size_t *bad) {
 size_t i;
 if (bad) *bad=0;
 if (!p || !p->code || !p->count || p->count>Y1F_MAX_ROWS || !p->regs ||
     p->regs>Y1F_MAX_SLOTS || p->mem>Y1F_MAX_SLOTS || p->args>Y1F_MAX_SLOTS) return 0;
 for (i=0;i<p->count;i++) {
  y1f_ins x=p->code[i]; int ok=0;
  if (bad) *bad=i;
  if (x.op>=Y1F_COUNT) return 0;
  switch(x.op) {
   case Y1F_CONST: ok=x.a<p->regs; break;
   case Y1F_ARG: ok=x.a<p->regs && x.b<p->args; break;
   case Y1F_MOV: case Y1F_LOAD: case Y1F_STORE: ok=x.a<p->regs && x.b<p->regs; break;
   case Y1F_ADD: case Y1F_SUB: case Y1F_MUL: case Y1F_DIV: case Y1F_MOD:
   case Y1F_AND: case Y1F_OR: case Y1F_XOR: case Y1F_SHL: case Y1F_SHR:
   case Y1F_EQ: case Y1F_LT: ok=x.a<p->regs && x.b<p->regs && x.c<p->regs; break;
   case Y1F_JMP: case Y1F_CALL: ok=x.a<p->count; break;
   case Y1F_BR: ok=x.a<p->regs && x.b<p->count && x.c<p->count; break;
   case Y1F_RET: ok=1; break;
   case Y1F_RETURN: ok=x.a<p->regs; break;
   default: return 0;
  }
  if (!ok) return 0;
  if (i+1==p->count && x.op!=Y1F_RETURN && x.op!=Y1F_RET && x.op!=Y1F_JMP && x.op!=Y1F_BR) return 0;
 }
 return 1;
}
/* Conservative reachability: calls can reach both target and continuation. */
static inline size_t y1f_reach(const y1f_program *p, unsigned char *seen) {
 size_t todo[Y1F_MAX_ROWS],n=0,total=0;
 if (!seen || !y1f_validate(p,NULL)) return 0;
 memset(seen,0,p->count); seen[0]=1; todo[n++]=0;
 while(n) {
  size_t pc=todo[--n], next[2], k=0; y1f_ins x=p->code[pc]; ++total;
  switch(x.op) {
   case Y1F_RETURN: case Y1F_RET: break;
   case Y1F_JMP: next[k++]=x.a; break;
   case Y1F_BR: next[k++]=x.b; next[k++]=x.c; break;
   case Y1F_CALL: next[k++]=x.a; next[k++]=pc+1; break;
   default: next[k++]=pc+1; break;
  }
  while(k) { size_t t=next[--k]; if (!seen[t]) {seen[t]=1;todo[n++]=t;} }
 }
 return total;
}
static inline y1f_result y1f_run(const y1f_program *p,const uint32_t *args,size_t argc,size_t fuel) {
 y1f_result z={Y1F_BAD_PROGRAM,0,0,0}; uint32_t *r,*m; size_t stack[Y1F_MAX_CALLS],sp=0,pc=0;
 if (!y1f_validate(p,&z.pc)) return z;
 z.pc=0;
 if (argc!=p->args || (argc && !args)) {z.status=Y1F_BAD_ARGS;return z;}
 if (!fuel || fuel>Y1F_MAX_FUEL) {z.status=Y1F_FUEL;return z;}
 r=calloc(p->regs,sizeof *r);m=calloc(p->mem?p->mem:1,sizeof *m);
 if (!r || !m) {z.status=Y1F_OOM;goto done;}
 while (z.steps<fuel) {
  y1f_ins x=p->code[pc]; z.pc=pc; ++z.steps; ++pc;
  switch(x.op) {
   case Y1F_CONST:r[x.a]=x.b;break;
   case Y1F_ARG:r[x.a]=args[x.b];break;
   case Y1F_MOV:r[x.a]=r[x.b];break;
   case Y1F_ADD:r[x.a]=r[x.b]+r[x.c];break;
   case Y1F_SUB:r[x.a]=r[x.b]-r[x.c];break;
   case Y1F_MUL:r[x.a]=(uint32_t)((uint64_t)r[x.b]*r[x.c]);break;
   case Y1F_DIV:case Y1F_MOD:if(!r[x.c]){z.status=Y1F_DIVZERO;goto done;}r[x.a]=x.op==Y1F_DIV?r[x.b]/r[x.c]:r[x.b]%r[x.c];break;
   case Y1F_AND:r[x.a]=r[x.b]&r[x.c];break;
   case Y1F_OR:r[x.a]=r[x.b]|r[x.c];break;
   case Y1F_XOR:r[x.a]=r[x.b]^r[x.c];break;
   case Y1F_SHL:r[x.a]=(uint32_t)((uint64_t)r[x.b]<<(r[x.c]&31u));break;
   case Y1F_SHR:r[x.a]=r[x.b]>>(r[x.c]&31u);break;
   case Y1F_EQ:r[x.a]=r[x.b]==r[x.c];break;
   case Y1F_LT:r[x.a]=r[x.b]<r[x.c];break;
   case Y1F_LOAD:if(r[x.b]>=p->mem){z.status=Y1F_BOUNDS;goto done;}r[x.a]=m[r[x.b]];break;
   case Y1F_STORE:if(r[x.a]>=p->mem){z.status=Y1F_BOUNDS;goto done;}m[r[x.a]]=r[x.b];break;
   case Y1F_JMP:pc=x.a;break;
   case Y1F_BR:pc=r[x.a]?x.b:x.c;break;
   case Y1F_CALL:if(sp==Y1F_MAX_CALLS){z.status=Y1F_STACK;goto done;}stack[sp++]=pc;pc=x.a;break;
   case Y1F_RET:if(!sp){z.status=Y1F_STACK;goto done;}pc=stack[--sp];break;
   case Y1F_RETURN:if(sp){z.status=Y1F_STACK;goto done;}z.value=r[x.a];z.status=Y1F_OK;goto done;
   default:z.status=Y1F_BAD_PROGRAM;goto done;
  }
 }
 z.status=Y1F_FUEL;
done:free(r);free(m);return z;
}
/* Emit a separately compilable C translation unit, with the same checked ABI.
 * The generated file depends on this versioned public machine header. */
typedef int (*y1f_write)(void *,const char *,size_t);
static inline int y1f_printf(y1f_write w,void *u,const char *fmt,...) {
 char b[512];va_list ap;int n;va_start(ap,fmt);n=vsnprintf(b,sizeof b,fmt,ap);va_end(ap);
 return n>=0 && (size_t)n<sizeof b && w(u,b,(size_t)n);
}
static inline int y1f_identifier(const char *s) {
 size_t n;if(!s || !(n=strlen(s)) || n>64 || (*s>='0'&&*s<='9'))return 0;
 return strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==n;
}
static inline int y1f_emit_c(const y1f_program *p,const char *name,y1f_write w,void *u) {
 size_t i;if(!w||!y1f_identifier(name)||!y1f_validate(p,NULL))return 0;
 if(!y1f_printf(w,u,"#include \"y1-flow.h\"\n"
  "y1f_result y1_%s_flow(const uint32_t *args,size_t argc,size_t fuel){\n"
  "y1f_result z={Y1F_BAD_ARGS,0,0,0};uint32_t *r,*m;size_t stack[Y1F_MAX_CALLS],sp=0,pc=0;\n"
  "(void)stack;(void)sp;if(argc!=%zu || (argc&&!args))return z;\n"
  "if(!fuel||fuel>Y1F_MAX_FUEL){z.status=Y1F_FUEL;return z;}\n"
  "r=calloc(%zu,sizeof *r);m=calloc(%zu,sizeof *m);\n"
  "if(!r||!m){z.status=Y1F_OOM;goto done;}\n"
  "while(z.steps<fuel){z.pc=pc;++z.steps;switch(pc++){\n",name,p->args,p->regs,p->mem?p->mem:1))return 0;
 for(i=0;i<p->count;i++) {
  y1f_ins x=p->code[i];unsigned a=(unsigned)x.a,b=(unsigned)x.b,c=(unsigned)x.c;
  if(!y1f_printf(w,u,"case %zu:\n",i))return 0;
#define Y1F_EMIT(...) do{if(!y1f_printf(w,u,__VA_ARGS__))return 0;}while(0)
  switch(x.op){
   case Y1F_CONST:Y1F_EMIT("r[%u]=UINT32_C(%u);",a,b);break;
   case Y1F_ARG:Y1F_EMIT("r[%u]=args[%u];",a,b);break;
   case Y1F_MOV:Y1F_EMIT("r[%u]=r[%u];",a,b);break;
   case Y1F_ADD:Y1F_EMIT("r[%u]=r[%u]+r[%u];",a,b,c);break;
   case Y1F_SUB:Y1F_EMIT("r[%u]=r[%u]-r[%u];",a,b,c);break;
   case Y1F_MUL:Y1F_EMIT("r[%u]=(uint32_t)((uint64_t)r[%u]*r[%u]);",a,b,c);break;
   case Y1F_DIV:case Y1F_MOD:Y1F_EMIT("if(!r[%u]){z.status=Y1F_DIVZERO;goto done;}r[%u]=r[%u]%sr[%u];",c,a,b,x.op==Y1F_DIV?"/":"%",c);break;
   case Y1F_AND:Y1F_EMIT("r[%u]=r[%u]&r[%u];",a,b,c);break;
   case Y1F_OR:Y1F_EMIT("r[%u]=r[%u]|r[%u];",a,b,c);break;
   case Y1F_XOR:Y1F_EMIT("r[%u]=r[%u]^r[%u];",a,b,c);break;
   case Y1F_SHL:Y1F_EMIT("r[%u]=(uint32_t)((uint64_t)r[%u]<<(r[%u]&31u));",a,b,c);break;
   case Y1F_SHR:Y1F_EMIT("r[%u]=r[%u]>>(r[%u]&31u);",a,b,c);break;
   case Y1F_EQ:Y1F_EMIT("r[%u]=r[%u]==r[%u];",a,b,c);break;
   case Y1F_LT:Y1F_EMIT("r[%u]=r[%u]<r[%u];",a,b,c);break;
   case Y1F_LOAD:if(!p->mem){Y1F_EMIT("z.status=Y1F_BOUNDS;goto done;");break;}
    Y1F_EMIT("if(r[%u]>=%zuu){z.status=Y1F_BOUNDS;goto done;}r[%u]=m[r[%u]];",b,p->mem,a,b);break;
   case Y1F_STORE:if(!p->mem){Y1F_EMIT("z.status=Y1F_BOUNDS;goto done;");break;}
    Y1F_EMIT("if(r[%u]>=%zuu){z.status=Y1F_BOUNDS;goto done;}m[r[%u]]=r[%u];",a,p->mem,a,b);break;
   case Y1F_JMP:Y1F_EMIT("pc=%uu;",a);break;
   case Y1F_BR:Y1F_EMIT("pc=r[%u]?%uu:%uu;",a,b,c);break;
   case Y1F_CALL:Y1F_EMIT("if(sp==Y1F_MAX_CALLS){z.status=Y1F_STACK;goto done;}stack[sp++]=pc;pc=%uu;",a);break;
   case Y1F_RET:Y1F_EMIT("if(!sp){z.status=Y1F_STACK;goto done;}pc=stack[--sp];");break;
   case Y1F_RETURN:Y1F_EMIT("if(sp){z.status=Y1F_STACK;goto done;}z.value=r[%u];z.status=Y1F_OK;goto done;",a);break;
   default:return 0;
  }
  Y1F_EMIT("\nbreak;\n");
#undef Y1F_EMIT
 }
 return y1f_printf(w,u,"default:z.status=Y1F_BAD_PROGRAM;goto done;}}\nz.status=Y1F_FUEL;\ndone:free(r);free(m);return z;}\n");
}
#endif
