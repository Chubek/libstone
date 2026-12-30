#include <archbfo/archbfo.h>
#include <assert.h>
#include <string.h>
static const char src[]="format tiny { address_width 32; probe { size==4; } record Byte 1 { v:u8@0; } table bytes Byte at 0 count 1 stride 4 as section { offset=0; size=size; } }";
static abfo_status provider(void* ctx,const uint8_t** bytes,size_t* n,int* binary){
    (void)ctx;*bytes=(const uint8_t*)src;*n=strlen(src);*binary=0;return ABFO_OK;
}
int main(void){
    assert(abfo_abi_version()==1);abfo_registry* r=abfo_registry_create();assert(r);
    abfo_provider_v1 plug={1,sizeof(plug),0,provider};assert(abfo_install_provider(r,&plug)==ABFO_OK);
    uint8_t bytes[]={1,2,3,4};abfo_object* o=0;assert(abfo_open(r,bytes,4,0,&o)==ABFO_OK);
    abfo_registry_destroy(r);bytes[0]=255;assert(!strcmp(abfo_object_format(o),"tiny"));
    assert(abfo_entity_count(o,ABFO_SECTION)==1);
    uint64_t size=0;assert(abfo_entity_uint(o,ABFO_SECTION,0,"size",&size)==ABFO_OK&&size==4);
    const uint8_t* result=0;size_t n=0;assert(abfo_entity_bytes(o,ABFO_SECTION,0,&result,&n)==ABFO_OK&&n==4&&result[0]==1);
    assert(abfo_entity_uint(o,ABFO_SECTION,1,"size",&size)==ABFO_ERROR);
    abfo_object_destroy(o);return 0;
}
