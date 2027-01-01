#include "TypedTACBackend.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TY(k,w) ir_type((k), (w), 0)
#define VOID TY(IR_TYPE_VOID,0)
#define BOOL TY(IR_TYPE_BOOL,1)
#define I32 TY(IR_TYPE_SINT,32)
#define I16 TY(IR_TYPE_SINT,16)
#define U32 TY(IR_TYPE_UINT,32)
#define U8 TY(IR_TYPE_UINT,8)
#define WORD TY(IR_TYPE_UINT,64)
#define PTR TY(IR_TYPE_ADDRESS,64)
#define EFFECT TY(IR_TYPE_EFFECT,0)
#define F32 TY(IR_TYPE_FLOAT,32)
#define F64 TY(IR_TYPE_FLOAT,64)
#define NONE IR_TEMP_NONE

static IR_Block entry(IR_Program *p) { ir_program_init(p); return ir_add_block(p, "entry"); }
static IR_Temp cv(IR_Program *p, IR_Block b, IR_Type ty, IR_Temp v)
{ return ir_build_unary(p,b,IR_OP_CONVERT,ty,v); }
static IR_Temp bin(IR_Program *p, IR_Block b, enum IR_OpKind op, IR_Type ty, IR_Temp a, IR_Temp v)
{ return ir_build_binary(p,b,op,ty,a,v); }
static IR_Operation *def(IR_Program *p, IR_Temp v) { return &p->operations[p->temporaries[v].defining_operation]; }
static void reject(IR_Program *p, const ArchMLTACEnvironment *env, const char *why)
{
    ArchMLBackendArtifact a = {0}; ArchMLBackendDiagnostic d;
    assert(ir_verify(p,NULL));
    assert(archml_typed_tac_backend_compile_c_scalar(p,"bad",env,NULL,0,&a,&d) != ARCHML_BACKEND_OK);
    if (!strstr(d.message,why)) fprintf(stderr,"expected '%s', got '%s'\n",why,d.message);
    assert(strstr(d.message,why)); assert(a.data == NULL && a.size == 0);
}
static void output(IR_Program *p, const char *name, const ArchMLTACEnvironment *env, unsigned flags)
{
    ArchMLBackendArtifact a = {0}; ArchMLBackendDiagnostic d;
    assert(ir_verify(p,NULL));
    if (archml_typed_tac_backend_compile_c_scalar(p,name,env,NULL,flags,&a,&d) != ARCHML_BACKEND_OK) {
        fprintf(stderr,"%s (%zu,%zu)\n",d.message,d.block,d.instruction); exit(2);
    }
    assert(fwrite(a.data,1,a.size,stdout) == a.size);
    archml_backend_artifact_destroy(&a); ir_program_destroy(p);
}

static void probe(unsigned flags)
{
    IR_Program p;
    IR_Block b=entry(&p), yes=ir_add_block(&p,"yes"), no=ir_add_block(&p,"no"), join=ir_add_block(&p,"join");
    IR_Temp a=ir_add_parameter(&p,I32,"a"), n=ir_add_parameter(&p,U32,"n");
    IR_Temp ptr=ir_add_parameter(&p,PTR,"p"), pred=ir_add_parameter(&p,BOOL,"select");
    IR_Temp one=ir_build_constant(&p,b,I32,1), addr=bin(&p,b,IR_OP_PTR_ADD,PTR,ptr,one);
    IR_Temp et=ir_build_effect_start(&p,b,0), after, old, yphi, nphi, nv, yv, yt, nt, chosen, jt, call, result;
    IR_Type args[] = { I32, I32 };
    ArchMLTACImport imp = { "c_scalar_helper", I32, args, 2 };
    ArchMLTACEnvironment env = { .imports=&imp, .import_count=1 };
    IR_PhiInput incoming[2];
    IR_Temp vals[2];
    old=ir_build_effect_op(&p,b,IR_OP_LOAD,U8,&addr,1,et,0,&after);
    assert(ir_build_cond_branch(&p,b,pred,yes,no,after));
    incoming[0]=(IR_PhiInput){b,after};
    yphi=ir_build_phi(&p,yes,EFFECT,incoming,1);
    yv=bin(&p,yes,IR_OP_ADD,U8,old,ir_build_constant(&p,yes,U8,17));
    vals[0]=addr; vals[1]=yv;
    (void)ir_build_effect_op(&p,yes,IR_OP_STORE,VOID,vals,2,yphi,0,&yt);
    yv=cv(&p,yes,I32,yv);
    assert(ir_build_branch(&p,yes,join,yt));
    nphi=ir_build_phi(&p,no,EFFECT,incoming,1);
    nv=cv(&p,no,U8,n); vals[1]=nv;
    (void)ir_build_effect_op(&p,no,IR_OP_STORE,VOID,vals,2,nphi,0,&nt);
    nv=cv(&p,no,I32,n);
    assert(ir_build_branch(&p,no,join,nt));
    incoming[0]=(IR_PhiInput){yes,yv}; incoming[1]=(IR_PhiInput){no,nv};
    chosen=ir_build_phi(&p,join,I32,incoming,2);
    incoming[0].value=yt; incoming[1].value=nt;
    jt=ir_build_phi(&p,join,EFFECT,incoming,2);
    vals[0]=a; vals[1]=chosen;
    call=ir_build_call(&p,join,"c_scalar_helper",I32,vals,2,jt,0,&et);
    result=bin(&p,join,IR_OP_XOR,I32,call,cv(&p,join,I32,old));
    assert(ir_build_return(&p,join,result,et));
    reject(&p,NULL,"no declared");
    args[1]=U32; reject(&p,&env,"type mismatch"); args[1]=I32;
    def(&p,call)->effect_in=yt; reject(&p,&env,"stale"); def(&p,call)->effect_in=jt;
    p.inputs[def(&p,jt)->first_input].temp=after; reject(&p,&env,"predecessor's final");
    p.inputs[def(&p,jt)->first_input].temp=yt;
    output(&p,"c_scalar_probe",&env,flags);
}

static void storage(unsigned flags)
{
    IR_Program p; IR_Block b=entry(&p);
    ArchMLMIRLocal local={32,8}; uint64_t init=UINT64_C(0x1020304050607080);
    ArchMLMIRGlobal global={"c_scalar_global", &init, 1};
    ArchMLTACEnvironment env={ .locals=&local,.local_count=1,.globals=&global,.global_count=1 };
    IR_Temp x=ir_add_parameter(&p,I16,"n"), tok=ir_build_effect_start(&p,b,0), next;
    IR_Temp gp=ir_build_global_addr(&p,b,"c_scalar_global"), lp=ir_build_frame_addr(&p,b,0);
    IR_Temp load, vals[]={lp,x};
    (void)ir_build_effect_op(&p,b,IR_OP_STORE,VOID,vals,2,tok,0,&next); tok=next;
    load=ir_build_effect_op(&p,b,IR_OP_LOAD,I16,&lp,1,tok,0,&next); tok=next;
    vals[0]=gp; vals[1]=cv(&p,b,WORD,load);
    (void)ir_build_effect_op(&p,b,IR_OP_STORE,VOID,vals,2,tok,0,&next); tok=next;
    load=ir_build_effect_op(&p,b,IR_OP_LOAD,WORD,&gp,1,tok,0,&next);
    assert(ir_build_return(&p,b,load,next));
    output(&p,"c_scalar_storage",&env,flags);
}

static void arithmetic(unsigned flags)
{
    IR_Program p; IR_Block b=entry(&p);
    IR_Temp x=ir_add_parameter(&p,I32,"a"),y=ir_add_parameter(&p,I32,"b");
    IR_Temp q=bin(&p,b,IR_OP_DIV,I32,x,y),r=bin(&p,b,IR_OP_REM,I32,x,y);
    IR_Temp shift=ir_build_constant(&p,b,I32,3),s=bin(&p,b,IR_OP_ASHR,I32,x,shift);
    IR_Temp sum=bin(&p,b,IR_OP_ADD,I32,q,r),value=bin(&p,b,IR_OP_XOR,I32,sum,s);
    assert(ir_build_return(&p,b,value,NONE)); output(&p,"c_scalar_math",NULL,flags);
}

static void floating(unsigned flags)
{
    IR_Program p; IR_Block b=entry(&p);
    IR_Temp a=ir_add_parameter(&p,F64,"a"),v=ir_add_parameter(&p,F32,"b"),x=ir_add_parameter(&p,I32,"x");
    IR_Temp sum=bin(&p,b,IR_OP_ADD,F64,a,cv(&p,b,F64,v));
    IR_Temp result=bin(&p,b,IR_OP_ADD,F64,sum,cv(&p,b,F64,x));
    IR_Type add_args[]={F64,F64}, ext_args[]={F32}, fromint_args[]={TY(IR_TYPE_SINT,64)};
    ArchMLTACImport helpers[]={{"__adddf3",F64,add_args,2},{"__extendsfdf2",F64,ext_args,1},
                              {"__floatdidf",F64,fromint_args,1}};
    ArchMLTACEnvironment env={.imports=helpers,.import_count=3};
    assert(ir_build_return(&p,b,result,NONE));
    if (!strncmp(archml_backend_target(),"RISCV64",7)) {
        reject(&p,NULL,"explicitly declared runtime helper");
        ext_args[0]=F64; reject(&p,&env,"argument type mismatch"); ext_args[0]=F32;
        output(&p,"c_scalar_float",&env,flags);
    } else output(&p,"c_scalar_float",NULL,flags);
}

static void helper_mapping(void)
{
    const enum IR_OpKind arith[]={IR_OP_ADD,IR_OP_SUB,IR_OP_MUL,IR_OP_DIV};
    const char *names[2][4]={{"__addsf3","__subsf3","__mulsf3","__divsf3"},
                           {"__adddf3","__subdf3","__muldf3","__divdf3"}};
    const struct { const char *name; IR_Type arg,result,decl_arg,decl_result; } converts[]={
        {"__extendsfdf2", F32,F64,F32,F64},{"__truncdfsf2",F64,F32,F64,F32},
        {"__floatdisf", I32,F32,TY(IR_TYPE_SINT,64),F32}, {"__floatdidf",I32,F64,TY(IR_TYPE_SINT,64),F64},
        {"__floatundisf",U32,F32,WORD,F32},{"__floatundidf",U32,F64,WORD,F64},
        {"__fixsfdi",F32,I32,F32,TY(IR_TYPE_SINT,64)},{"__fixdfdi",F64,I32,F64,TY(IR_TYPE_SINT,64)},
        {"__fixunssfdi",F32,U32,F32,WORD},{"__fixunsdfdi",F64,U32,F64,WORD}
    };
    size_t i;
    if (strncmp(archml_backend_target(),"RISCV64",7)) return;
    for (i=0;i<8+sizeof converts/sizeof converts[0];++i) {
        IR_Program p; IR_Block b=entry(&p);
        IR_Type params[2], ty;
        IR_Temp a,result;
        ArchMLBackendArtifact artifact={0}; ArchMLBackendDiagnostic diagnostic;
        ArchMLTACImport imp={0}; ArchMLTACEnvironment env={.imports=&imp,.import_count=1};
        char needle[64];
        if (i<8) {
            ty=i<4?F32:F64; params[0]=params[1]=ty;
            a=ir_add_parameter(&p,ty,"a");
            result=bin(&p,b,arith[i%4],ty,a,ir_add_parameter(&p,ty,"b"));
            imp=(ArchMLTACImport){names[i/4][i%4],ty,params,2};
        } else {
            size_t j=i-8; params[0]=converts[j].decl_arg;
            a=ir_add_parameter(&p,converts[j].arg,"a"); result=cv(&p,b,converts[j].result,a);
            imp=(ArchMLTACImport){converts[j].name,converts[j].decl_result,params,1};
        }
        assert(ir_build_return(&p,b,result,NONE));
        assert(archml_typed_tac_backend_compile_c_scalar(&p,"helper_mapping",&env,NULL,0,&artifact,&diagnostic)==ARCHML_BACKEND_OK);
        snprintf(needle,sizeof needle,"\tcall %s\n",imp.name);
        assert(strstr(artifact.data,needle));
        archml_backend_artifact_destroy(&artifact); ir_program_destroy(&p);
    }
}

static void invalid(void)
{
    IR_Program p; IR_Block b=entry(&p);
    IR_Temp x=ir_add_parameter(&p,I32,"x"), t=ir_build_effect_start(&p,b,0), next;
    (void)ir_build_effect_op(&p,b,IR_OP_LOAD,U32,&x,1,t,0,&next);
    assert(ir_build_return(&p,b,x,next)); reject(&p,NULL,"expects address"); ir_program_destroy(&p);
    b=entry(&p); x=ir_add_parameter(&p,TY(IR_TYPE_UINT,7),"x");
    assert(ir_build_return(&p,b,x,NONE)); reject(&p,NULL,"outside C scalar ABI"); ir_program_destroy(&p);
    b=entry(&p); x=ir_build_constant(&p,b,TY(IR_TYPE_ADDRESS,32),0);
    assert(ir_build_return(&p,b,x,NONE)); reject(&p,NULL,"outside C scalar type profile"); ir_program_destroy(&p);
}

int main(int argc,char **argv)
{
    unsigned flags=argc==3 ? (unsigned)strtoul(argv[2],NULL,10) : 0;
    if (argc<2) return 1;
    invalid();
    helper_mapping();
    if (!strcmp(argv[1],"probe")) probe(flags);
    else if (!strcmp(argv[1],"storage")) storage(flags);
    else if (!strcmp(argv[1],"math")) arithmetic(flags);
    else if (!strcmp(argv[1],"float")) floating(flags);
    else return 1;
    return 0;
}
