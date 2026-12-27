#include "fixture.h"
#include <shiba30.h>
#include <shiba30_semantic.h>
#include <stdio.h>
#include <stdlib.h>

int32_t fixture_add(int32_t x,int32_t y){return x+y;}
double fixture_scale(double x,double y){return x*y;}
uint64_t fixture_echo(uint64_t x){return x;}
int8_t fixture_narrow(int8_t x){return x;}
bool fixture_flip(bool x){return !x;}
int fixture_data = 123;

#if defined(__GNUC__) && !defined(_WIN32)
/* Sole purpose: prove that inspection and denied binding do not load this
 * trusted test module. The marker is scoped to the test process. */
__attribute__((constructor))
static void mark_load(void) {
    const char* path=getenv("SHIBA30_INTEROP_TEST_MARKER");
    if(path) {
        FILE* f=fopen(path,"a");
        if(f) {fputs("loaded\n",f);fclose(f);}
    }
}
#endif
int fixture_parse(sh_context* c,const sh_request* req,void* unused) {
    (void)unused;
    if(req->size!=1 || !req->data ||
       *(const char*)req->data<'0' || *(const char*)req->data>'9')
        return sh_fail(c,"foreign parser expects a decimal digit");
    char text[2]={*(const char*)req->data,0};
    sh_node node={"foreign.digit",text,0,1,NULL,0};
    sh_id id=sh_add(c,SH_AST,&node);
    return id!=SH_NONE&&sh_set_root(c,SH_AST,id);
}
sh_semantic_state fixture_semantic(sh_context* c,void* unused) {
    (void)unused;
    sh_id root=sh_root(c,SH_AST);
    sh_semantic_type type={"foreign.integer",0,0,0,0,0};
    return sh_semantic_publish_type(c,root,&type)?SH_SEMANTIC_CHECKED:SH_SEMANTIC_INVALID;
}
int fixture_pass(sh_context* c,void* unused) {
    (void)unused;
    return sh_rewrite(c,sh_root(c,SH_AST),"foreign.digit","rewritten-by-foreign-pass");
}

int fixture_stage(sh_context* c,void* unused) {
    (void)unused;
    static const char payload[]="foreign-stage";
    return sh_pipeline_write(c,payload,sizeof(payload)-1);
}
