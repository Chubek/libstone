#include <ged/adapters.h>
#include <assert.h>
#include <string.h>
int main(int argc,char** argv){
    assert(argc==2);ged_error error;
    ged_import_options o;ged_import_options_init(&o);
    ged_import *p=ged_import_file(GED_SIMPLE_ISA,argv[1],&o,&error);assert(p&&ged_import_codec_count(p)>0);
    size_t n;const char *json=ged_import_json(p,&n);assert(json&&n>0);
    ged_runtime *r=ged_runtime_create(0,&error);assert(r);
    assert(ged_load_json(r,json,n,0,0,&error)==GED_OK);
    ged_session *s=ged_open(r,ged_import_name(p),0,&error);assert(s);
    ged_import_destroy(p);ged_runtime_destroy(r);
    uint64_t args[]={1,2,3};ged_result *b=ged_encode(s,"add",args,3,&error);assert(b&&ged_result_status(b)==GED_OK);
    const uint8_t *bytes=ged_result_bytes(b,&n);assert(n==4&&bytes[0]==0xb3);
    ged_result_destroy(b);ged_session_destroy(s);
}
