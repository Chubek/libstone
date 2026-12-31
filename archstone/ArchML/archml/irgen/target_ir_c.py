"""Portable generated target IR record API. No host toolchain delegation."""

HEADER=r'''#ifndef ARCHML_TARGET_IR_H
#define ARCHML_TARGET_IR_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *name,*direction,*kind,*cardinality,*low,*high; unsigned width; } archml_tir_operand;
typedef struct { const char *architecture,*name,*mnemonic,*encoding,*wire,*effect,*assembly; long long opcode; const archml_tir_operand *operands; size_t operand_count; } archml_tir_operation;
typedef struct { const char *architecture,*execution,*container,*control,*type_system,*register_scope,*fingerprint; } archml_tir_architecture;
typedef struct { const char *name,*value; } archml_tir_arg;
/* A record owns no interpreter/machine pointers. Strings and arg arrays are
 * caller-owned; keep them alive and unchanged until the program is discarded.
 * Arguments are in descriptor order; repeat named args for variadic operands.
 * Numeric values are canonical decimal strings (including arbitrary widths).
 */
typedef struct { const archml_tir_operation *operation; const archml_tir_arg *args; size_t argc; } archml_tir_record;
typedef struct { const archml_tir_architecture *target; archml_tir_record *records; size_t count,capacity; } archml_tir_program;
extern const archml_tir_architecture archml_tir_architectures[];
extern const size_t archml_tir_architecture_count;
extern const archml_tir_operation archml_tir_operations[];
extern const size_t archml_tir_operation_count;
const archml_tir_architecture *archml_tir_find_architecture(const char *name);
const archml_tir_operation *archml_tir_find(const char *architecture,const char *op);
int archml_tir_validate(const archml_tir_operation *op,const archml_tir_arg *args,size_t count);
int archml_tir_init(archml_tir_program *p,const char *architecture,archml_tir_record *records,size_t capacity);
int archml_tir_append(archml_tir_program *p,const char *operation,const archml_tir_arg *args,size_t count);
int archml_tir_verify(const archml_tir_program *p);
#ifdef __cplusplus
}
#endif
#endif
'''

RUNTIME=r'''
const archml_tir_architecture *archml_tir_find_architecture(const char *name) {
    size_t i;if(!name)return NULL;
    for(i=0;i<archml_tir_architecture_count;i++)if(strcmp(name,archml_tir_architectures[i].architecture)==0)return archml_tir_architectures+i;
    return NULL;
}
const archml_tir_operation *archml_tir_find(const char *arch,const char *op) {
    size_t i;if(!arch||!op)return NULL;
    for(i=0;i<archml_tir_operation_count;i++)if(strcmp(arch,archml_tir_operations[i].architecture)==0&&strcmp(op,archml_tir_operations[i].name)==0)return archml_tir_operations+i;
    return NULL;
}
static int decimal(const char *s) {
    const char *p=s;if(!p||!*p)return 0;
    if(*p=='-'){p++;if(*p=='0')return 0;}
    if(!*p||(*p=='0'&&p[1]))return 0;
    while(*p){if(*p<'0'||*p>'9')return 0;p++;}
    return 1;
}
static int compare_decimal(const char *a,const char *b) {
    int an=*a=='-',bn=*b=='-',cmp;size_t al,bl;
    if(an!=bn)return an?-1:1;
    a+=an;b+=bn;al=strlen(a);bl=strlen(b);
    cmp=al<bl?-1:al>bl?1:strcmp(a,b);cmp=(cmp>0)-(cmp<0);
    return an?-cmp:cmp;
}
static int first_symbol(unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='%'||c=='.'||c=='$';}
static int value_valid(const archml_tir_operand *arg,const char *v){
    const unsigned char *p=(const unsigned char*)v;
    if(!v||strlen(v)>65535u)return 0;
    if(arg->low)return decimal(v)&&compare_decimal(v,arg->low)>=0&&compare_decimal(v,arg->high)<=0;
    if(strcmp(arg->kind,"string")==0)return 1;
    if(strcmp(arg->kind,"register_name")==0){if(*p++!='%'||!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||*p=='_'))return 0;
        for(p++;*p;p++)if(!(first_symbol(*p)&&*p!='%')&&!(*p>='0'&&*p<='9'))return 0;
        return 1;}
    if(!first_symbol(*p))return 0;
    for(p++;*p;p++)if(!first_symbol(*p)&&!(*p>='0'&&*p<='9'))return 0;
    return 1;
}
int archml_tir_validate(const archml_tir_operation *op,const archml_tir_arg *args,size_t count){
    size_t i,j=0,n;int valid=0;
    if(!op||(!args&&count)||count>65530u)return 0;
    for(i=0;i<archml_tir_operation_count;i++)if(op==archml_tir_operations+i){valid=1;break;}
    if(!valid)return 0;
    for(i=0;i<op->operand_count;i++){
        const archml_tir_operand *a=op->operands+i;
        n=0;
        while(j<count&&args[j].name&&strcmp(args[j].name,a->name)==0){
            if(!value_valid(a,args[j].value))return 0;
            n++;j++;
        }
        if(strcmp(a->cardinality,"one")==0&&n!=1)return 0;
        if(strcmp(a->cardinality,"optional")==0&&n>1)return 0;
        if(strcmp(a->cardinality,"some")==0&&n==0)return 0;
    }
    return j==count;
}
int archml_tir_init(archml_tir_program *p,const char *arch,archml_tir_record *records,size_t capacity){
    const archml_tir_architecture *target=archml_tir_find_architecture(arch);
    if(!p||!target||(!records&&capacity)||capacity>100000u)return 0;
    p->target=target;p->records=records;p->count=0;p->capacity=capacity;return 1;
}
int archml_tir_append(archml_tir_program *p,const char *name,const archml_tir_arg *args,size_t count){
    const archml_tir_operation *op;
    if(!p||!p->target||!p->records||p->count>=p->capacity)return 0;
    op=archml_tir_find(p->target->architecture,name);
    if(!archml_tir_validate(op,args,count))return 0;
    p->records[p->count].operation=op;p->records[p->count].args=args;p->records[p->count].argc=count;p->count++;
    return 1;
}
int archml_tir_verify(const archml_tir_program *p){
    size_t i;int valid=0;
    if(!p||!p->target||p->count>p->capacity||p->capacity>100000u||(!p->records&&p->count))return 0;
    for(i=0;i<archml_tir_architecture_count;i++)if(p->target==archml_tir_architectures+i){valid=1;break;}
    if(!valid)return 0;
    for(i=0;i<p->count;i++){
        const archml_tir_record *r=p->records+i;
        if(!archml_tir_validate(r->operation,r->args,r->argc)||strcmp(r->operation->architecture,p->target->architecture)!=0)return 0;
    }
    return 1;
}
'''

def cstr(value):
    if value is None:return "NULL"
    # JSON's escaped Unicode is not a portable C string; use octal bytes.
    return '"'+''.join(chr(b) if 32<=b<127 and b not in (34,92) else "\\%03o"%b for b in str(value).encode("utf-8"))+'"'

def emit_c(catalogue):
    architectures=catalogue["architectures"]
    lines=['#include "IR.h"','#include <string.h>']
    ops=[]
    for arch in architectures:
        for op in arch["operations"]:
            idx=len(ops);args=op["operands"]
            if args:
                lines.append(f'static const archml_tir_operand args_{idx}[] = {{')
                for a in args:
                    lo,hi=a["bounds"] or (None,None)
                    fields=[a["name"],a["direction"],a["kind"],a["cardinality"],lo,hi]
                    lines.append('    {'+', '.join(cstr(x) for x in fields)+f', {a["width"] or 0}u'+'},')
                lines.append('};')
            ops.append((arch,op,idx))
    lines.append('const archml_tir_architecture archml_tir_architectures[] = {')
    for arch in architectures:
        m=arch["model"];fields=[arch["architecture"],m["execution"],m["container"],m["control"],m["type_system"],m["register_scope"],arch["fingerprint"]]
        lines.append('    {'+', '.join(cstr(x) for x in fields)+'},')
    if not architectures:lines.append('    {NULL,NULL,NULL,NULL,NULL,NULL,NULL},')
    lines+=['};',f'const size_t archml_tir_architecture_count = {len(architectures)}u;','const archml_tir_operation archml_tir_operations[] = {']
    for arch,op,idx in ops:
        fields=[arch["architecture"],op["name"],op["mnemonic"],op["encoding"],op["wire"],op["effect"],op["assembly"]]
        lines.append('    {'+', '.join(cstr(x) for x in fields)+f', {op["opcode"] if op["opcode"] is not None else -1}LL, '+(f'args_{idx}' if op["operands"] else 'NULL')+f', {len(op["operands"])}u'+'},')
    if not ops:lines.append('    {NULL,NULL,NULL,NULL,NULL,NULL,NULL,-1,NULL,0},')
    lines+=['};',f'const size_t archml_tir_operation_count = {len(ops)}u;',RUNTIME]
    return {"IR.h":HEADER,"IR.c":"\n".join(lines)}
