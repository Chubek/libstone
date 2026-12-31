#include <archlld/embedding.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"embedding C test failed: %s (%d)\n",#x,__LINE__);return 1;}}while(0)
static void put(uint8_t *b,size_t off,unsigned width,uint64_t v){for(unsigned i=0;i<width;++i)b[off+i]=(uint8_t)(v>>(8*i));}
static void elf(uint8_t *b){
    memset(b,0,0x1010);b[0]=0x7f;b[1]='E';b[2]='L';b[3]='F';b[4]=2;b[5]=1;b[6]=1;
    put(b,16,2,2);put(b,18,2,62);put(b,20,4,1);put(b,24,8,0x2000);put(b,32,8,64);put(b,52,2,64);put(b,54,2,56);put(b,56,2,1);put(b,58,2,64);
    put(b,64,4,1);put(b,68,4,5);put(b,72,8,0x1000);put(b,80,8,0x2000);put(b,88,8,0x2000);put(b,96,8,16);put(b,104,8,0x1000);put(b,112,8,0x1000);b[0x1000]=0xc3;
}
typedef struct state {unsigned phase,aborts,commits;int fail;uint8_t bytes[4096];} state;
static int begin(void *u,const archlld_image_info *i){state *s=u;if(s->phase||!i->prepared||i->regions!=1||s->fail==1)return -1;s->phase=1;return 0;}
static int reserve(void *u,uint64_t a,uint64_t n){state *s=u;if(s->phase!=1||a!=0x2000||n!=4096||s->fail==2)return -1;memset(s->bytes,0xcc,sizeof(s->bytes));s->phase=2;return 0;}
static int write(void *u,uint64_t a,const uint8_t *data,size_t n){state *s=u;if(s->phase!=2||a!=0x2000||n!=16||s->fail==3)return -1;memcpy(s->bytes,data,n);s->phase=3;return 0;}
static int zero(void *u,uint64_t a,uint64_t n){state *s=u;if(s->phase!=3||a!=0x2010||n!=4080||s->fail==4)return -1;memset(s->bytes+16,0,4080);s->phase=4;return 0;}
static int protect(void *u,uint64_t a,uint64_t n,uint32_t flags){state *s=u;if(s->phase!=4||a!=0x2000||n!=4096||flags!=5||s->fail==5)return -1;s->phase=5;return 0;}
static int commit(void *u){state *s=u;if(s->phase!=5||s->fail==6)return -1;s->phase=0;++s->commits;return 0;}
static void abort_map(void *u){state *s=u;s->phase=0;++s->aborts;}
int main(int argc,char **argv){
    CHECK(argc==2);const archlld_embedding_api *api=archlld_get_embedding_api(1);CHECK(api&&api->struct_size==sizeof(*api)&&!archlld_get_embedding_api(999));
    CHECK(api->capabilities()&ARCHLLD_CAP_ELF_PREPARE);
    archlld_context *c=api->open(argv[1]);CHECK(c);
    uint8_t bytes[0x1010];elf(bytes);archlld_input in={"elf",bytes,sizeof(bytes)};
    archlld_prepared_image *p=NULL;archlld_prepare_options opts=archlld_default_prepare_options();
    CHECK(!api->prepare(c,&in,&opts,NULL,NULL,&p));archlld_image_info info;CHECK(!api->image_info(p,&info)&&info.prepared&&info.base==0x2000&&info.entry==0x2000&&info.proof_checked&&info.layout_proofs==1);CHECK(!archlld_prepared_image_verify(c,p));
    archlld_region_view r;CHECK(!api->region(p,0,&r)&&r.initialized[0]==0xc3&&r.size==4096&&r.initialized_size==16);CHECK(api->region(p,1,&r));
    state s={0};archlld_memory_provider ops={1,sizeof(ops),&s,begin,reserve,write,zero,protect,commit,abort_map};
    CHECK(!api->materialize(c,p,&ops));CHECK(s.commits==1&&!s.aborts&&s.bytes[0]==0xc3&&s.bytes[4095]==0);
    for(int stage=1;stage<=6;++stage){
        unsigned before=s.aborts;s.fail=stage;
        CHECK(api->materialize(c,p,&ops));CHECK(s.commits==1&&s.aborts==before+(stage!=1)&&!s.phase);
    }
    s.fail=0;
    archlld_memory_provider bad=ops;bad.struct_size=1;
    CHECK(api->materialize(c,p,&bad)&&s.commits==1&&!s.phase);
    bad=ops;bad.abort=NULL;
    CHECK(api->materialize(c,p,&bad)&&s.commits==1&&!s.phase);
    archlld_space *space=archlld_space_new();CHECK(space);archlld_plan *plan=NULL;
    archlld_space *other=archlld_space_new();CHECK(other);
    CHECK(!archlld_prepared_image_plan(c,space,p,"elf",&plan));
    CHECK(archlld_space_commit(c,other,plan)&&archlld_space_version(other)==0);
    CHECK(!archlld_space_commit(c,space,plan));archlld_plan_free(plan);archlld_space_free(other);
    archlld_lease *lease=NULL;CHECK(!archlld_space_lease(c,space,"elf",&lease));CHECK(archlld_space_unload(c,space,"elf"));
    archlld_result *rr=NULL;CHECK(!archlld_lease_read(c,lease,0x2000,1,&rr));size_t size;CHECK(*archlld_result_bytes(rr,&size)==0xc3&&size==1);archlld_result_free(rr);
    archlld_lease_free(lease);CHECK(!archlld_space_unload(c,space,"elf"));archlld_space_free(space);
    api->free_image(p);opts.mode=ARCHLLD_IMAGE_INSPECT;CHECK(!api->prepare(c,&in,&opts,NULL,NULL,&p));CHECK(api->materialize(c,p,&ops)&&s.commits==1);
    space=archlld_space_new();CHECK(space);plan=NULL;
    CHECK(!archlld_prepared_image_plan(c,space,p,"inspection",&plan));
    CHECK(!archlld_space_commit(c,space,plan));archlld_plan_free(plan);archlld_space_free(space);api->free_image(p);
    opts.struct_size=1;CHECK(api->prepare(c,&in,&opts,NULL,NULL,&p)&&!p);
    api->close(c);puts("embedding C ABI transaction, rollback, leases and version table passed");return 0;
}
