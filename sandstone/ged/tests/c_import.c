#include <ged/adapters.h>
#include "../../dsymspec/DSymspec.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check_dsymspec(const ged_import_options *options){
    const dsymspec_decl decl={DSYMSPEC_DECL_FORM,"example",0,0};
    const dsymspec_target target={"ged-c-catalog",1,&decl};
    ged_error error;
    ged_import *catalog=ged_import_dsymspec(&target,options,&error);
    assert(catalog&&!error.message[0]);
    assert(!strcmp(ged_import_name(catalog),"ged-c-catalog"));
    assert(ged_import_metadata_count(catalog)==1&&ged_import_codec_count(catalog)==0);
    assert(ged_import_note_count(catalog)>0);
    size_t n;
    const char *source=ged_import_source_metadata(catalog,&n);
    assert(source&&n==strlen(source)&&strstr(source,"example\n"));
    ged_import_destroy(catalog);
}

int main(int argc,char** argv){
    assert(argc==2);ged_error error;
    ged_import_options o;ged_import_options_init(&o);
    o.preserve_archml_source_order=1;
    ged_import_options limited=o;limited.max_source_bytes=1;
    assert(!ged_import_file(GED_SIMPLE_ISA,argv[1],&limited,&error)&&error.message[0]);
    ged_import *p=ged_import_file(GED_SIMPLE_ISA,argv[1],&o,&error);
    assert(p&&ged_import_codec_count(p)>0&&!error.message[0]);
    size_t source_size;
    const char *source=ged_import_source_metadata(p,&source_size);
    FILE *input=fopen(argv[1],"rb");assert(input&&source);
    char chunk[1024];
    size_t offset=0,read_size;
    while((read_size=fread(chunk,1,sizeof chunk,input))!=0){
        assert(read_size<=source_size-offset&&!memcmp(source+offset,chunk,read_size));
        offset+=read_size;
    }
    assert(!ferror(input)&&source_size==offset&&source[offset]=='\0');
    fclose(input);
    size_t n;const char *json=ged_import_json(p,&n);assert(json&&n>0);
    ged_runtime *r=ged_runtime_create(0,&error);assert(r);
    assert(ged_load_json(r,json,n,0,0,&error)==GED_OK);
    ged_session *s=ged_open(r,ged_import_name(p),0,&error);assert(s);
    ged_import_destroy(p);ged_runtime_destroy(r);
    uint64_t args[]={1,2,3};ged_result *b=ged_encode(s,"add",args,3,&error);assert(b&&ged_result_status(b)==GED_OK);
    const uint8_t *bytes=ged_result_bytes(b,&n);assert(n==4&&bytes[0]==0xb3);
    ged_result_destroy(b);ged_session_destroy(s);
    check_dsymspec(&o);
    assert(!ged_import_source_metadata(0,&n)&&n==0);
}
