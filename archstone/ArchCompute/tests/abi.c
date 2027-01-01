#include <archcompute/compute.h>
#include <stdio.h>
#include <string.h>
#define CHECK(v) do { if(!(v)){fprintf(stderr,"line %d %s\n",__LINE__,ac_last_error());return 1;} } while(0)
static int released=0;
static void release(void *user){(void)user;++released;}
static int work(void *u, ac_type type, ac_op op, size_t n,const uint32_t *a,const uint32_t *b,uint32_t *out,char *err,size_t cap){
    (void)u;(void)err;(void)cap;
    if(type!=AC_U32||op!=AC_ADD)return 1;
    for(size_t i=0;i<n;++i)out[i]=a[i]+b[i];
    return 0;
}
static int choose(void *u,size_t node,size_t offset,ac_type t,ac_op op,const ac_placement_candidate *c,size_t n){
    (void)u;(void)node;(void)offset;(void)t;(void)op;
    for(size_t i=0;i<n;++i)if(!strcmp(c[i].resource,"device.test"))return (int)i;
    return -1;
}
int main(void){
    const ac_api *api=ac_get_api(AC_ABI_VERSION);CHECK(api&&api->struct_size>=sizeof(*api)&&api->abi_version==AC_ABI_VERSION&&!ac_get_api(0)&&!ac_get_api(999));
    CHECK(api==ac_get_api(AC_ABI_VERSION));
    ac_engine *e=api->create();CHECK(e);
    CHECK(api->cuda_available()==ac_cuda_available());
    if(!api->cuda_available()){
        size_t cuda_count=99;
        CHECK(api->discover_cuda(e,&cuda_count)!=0&&cuda_count==0&&strstr(api->error(),"CUDA support not built"));
        CHECK(api->resource_count(e)==0);
    }
    ac_provider prov={sizeof(prov),AC_ABI_VERSION,{sizeof(ac_resource),AC_ABI_VERSION,"device.test","device.test","C provider",AC_OTHER,AC_USER_DRIVER,
        AC_TYPE_BIT(AC_U32),AC_OP_BIT(AC_ADD),4096,100,10,1,1},NULL,work,release};
    prov.struct_size=sizeof(prov)-1;CHECK(api->register_provider(e,&prov)!=0);CHECK(released==0);
    prov.struct_size=sizeof(prov);prov.resource.abi_version=999;CHECK(api->register_provider(e,&prov)!=0);CHECK(released==0);
    prov.resource.abi_version=AC_ABI_VERSION;
    CHECK(api->register_provider(e,&prov)==0);CHECK(api->register_provider(e,&prov)!=0);CHECK(released==0);
    CHECK(api->add_cpu(e,0)==0);CHECK(api->resource_count(e)==2);
    ac_resource desc;CHECK(api->resource(e,0,&desc)==0&&!strcmp(desc.id,"device.test"));
    const char *src="computeir 1\ninput a u32 33\ninput b u32 33\nlet c add a b\noutput c\n";
    ac_program *p=api->parse(src,strlen(src));CHECK(p);
    ac_options o;api->options_init(&o);o.tile_words=9;o.choose=choose;o.integer_proofs=1;
    o.abi_version=999;CHECK(!api->plan(e,p,&o));o.abi_version=AC_ABI_VERSION;
    o.struct_size=sizeof(o)-1;CHECK(!api->plan(e,p,&o));o.struct_size=sizeof(o);
    ac_plan *plan=api->plan(e,p,&o);CHECK(plan&&api->tile_count(plan)==4);CHECK(api->verify_plan(e,p,plan,&o)==0);
    ac_tile t;CHECK(api->tile(plan,0,&t)==0&&t.count==9&&!strcmp(t.resource,"device.test"));
    CHECK(api->tile_proof(plan,0)&&strlen(api->tile_proof(plan,0))>0);
    uint32_t a[33],b[33];for(unsigned i=0;i<33;++i){a[i]=i;b[i]=UINT32_MAX;}
    ac_binding bindings[]={{"a",a,33},{"b",b,33}};
    ac_result *r=api->run(e,p,plan,bindings,2,&o);CHECK(r&&api->result_count(r)==1);
    size_t count;ac_type type;const uint32_t *out=api->result_words(r,0,&count,&type);CHECK(out&&count==33&&type==AC_U32);
    for(unsigned i=0;i<33;++i)CHECK(out[i]==i-1);
    CHECK(api->sample_count(r)==4);ac_sample sample;CHECK(api->sample(r,0,&sample)==0&&sample.elapsed_ns>0);
    CHECK(!api->run(e,p,plan,bindings,1,&o));CHECK(strlen(api->error())>0);
    api->free_result(r);api->free_plan(plan);api->free_program(p);api->destroy(e);CHECK(released==1);
    puts("C ABI consumer passed");return 0;
}
