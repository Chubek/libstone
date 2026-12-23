#define _XOPEN_SOURCE 700
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_VCSPACKREADER
#define MULIB_IMPL_VCSCOMMITREAD
#define MULIB_IMPL_ADLER32
#define MULIB_IMPL_CRC32
#define MULIB_IMPL_DEFLATE
#define MULIB_IMPL_SHA
#define MULIB_IMPL_FS
#define MULIB_IMPL_UNIDIFF
#define MULIB_IMPL_ATOMICFILE
#define MULIB_IMPL_DIFF3
#define MULIB_IMPL_DIRSCAN
#define MULIB_IMPL_HISTOGRAMDIFF
#define MULIB_IMPL_LOCKFILE
#define MULIB_IMPL_MYERS
#define MULIB_IMPL_PATIENCEDIFF
#define MULIB_IMPL_SIMILARITY
#define MULIB_IMPL_VCSALTERNATES
#define MULIB_IMPL_VCSATTRIBUTES
#define MULIB_IMPL_VCSBITMAP
#define MULIB_IMPL_VCSBLAME
#define MULIB_IMPL_VCSBUNDLE
#define MULIB_IMPL_VCSCACHETREE
#define MULIB_IMPL_VCSCHECKOUT
#define MULIB_IMPL_VCSCOMMITGRAPH
#define MULIB_IMPL_VCSCONFIG
#define MULIB_IMPL_VCSDELTA
#define MULIB_IMPL_VCSDISCOVER
#define MULIB_IMPL_VCSFILTER
#define MULIB_IMPL_VCSFSCK
#define MULIB_IMPL_VCSIGNORE
#define MULIB_IMPL_VCSINDEX
#define MULIB_IMPL_VCSLOOSE
#define MULIB_IMPL_VCSMERGE
#define MULIB_IMPL_VCSMERGEBASE
#define MULIB_IMPL_VCSMIDX
#define MULIB_IMPL_VCSNEGOTIATION
#define MULIB_IMPL_VCSOBJECT
#define MULIB_IMPL_VCSODB
#define MULIB_IMPL_VCSOID
#define MULIB_IMPL_VCSPACKEDREFS
#define MULIB_IMPL_VCSPACKIDX
#define MULIB_IMPL_VCSPATCH
#define MULIB_IMPL_VCSPATHSPEC
#define MULIB_IMPL_VCSPROTOCOL
#define MULIB_IMPL_VCSREFLOG
#define MULIB_IMPL_VCSREFS
#define MULIB_IMPL_VCSREFTABLE
#define MULIB_IMPL_VCSRENAME
#define MULIB_IMPL_VCSREPACK
#define MULIB_IMPL_VCSREVPARSE
#define MULIB_IMPL_VCSREVWALK
#define MULIB_IMPL_VCSSIDEBAND
#define MULIB_IMPL_VCSSMARTHTTP
#define MULIB_IMPL_VCSSPLITINDEX
#define MULIB_IMPL_VCSTAG
#define MULIB_IMPL_VCSTRANSACTION
#define MULIB_IMPL_VCSTREE
#define MULIB_IMPL_VCSWORKTREE
#define MULIB_IMPL_WILDMATCH
#define MULIB_IMPL_ZLIB
#include "mulib-atomicfile.h"
#include "mulib-vcspackreader.h"
#include "mulib-vcscommitread.h"
#include "mulib-diff3.h"
#include "mulib-dirscan.h"
#include "mulib-histogramdiff.h"
#include "mulib-lockfile.h"
#include "mulib-myers.h"
#include "mulib-patiencediff.h"
#include "mulib-similarity.h"
#include "mulib-vcsalternates.h"
#include "mulib-vcsattributes.h"
#include "mulib-vcsbitmap.h"
#include "mulib-vcsblame.h"
#include "mulib-vcsbundle.h"
#include "mulib-vcscachetree.h"
#include "mulib-vcscheckout.h"
#include "mulib-vcscommitgraph.h"
#include "mulib-vcsconfig.h"
#include "mulib-vcsdelta.h"
#include "mulib-vcsdiscover.h"
#include "mulib-vcsfilter.h"
#include "mulib-vcsfsck.h"
#include "mulib-vcsignore.h"
#include "mulib-vcsindex.h"
#include "mulib-vcsloose.h"
#include "mulib-vcsmerge.h"
#include "mulib-vcsmergebase.h"
#include "mulib-vcsmidx.h"
#include "mulib-vcsnegotiation.h"
#include "mulib-vcsobject.h"
#include "mulib-vcsodb.h"
#include "mulib-vcsoid.h"
#include "mulib-vcspackedrefs.h"
#include "mulib-vcspackidx.h"
#include "mulib-vcspatch.h"
#include "mulib-vcspathspec.h"
#include "mulib-vcsprotocol.h"
#include "mulib-vcsreflog.h"
#include "mulib-vcsrefs.h"
#include "mulib-vcsreftable.h"
#include "mulib-vcsrename.h"
#include "mulib-vcsrepack.h"
#include "mulib-vcsrevparse.h"
#include "mulib-vcsrevwalk.h"
#include "mulib-vcssideband.h"
#include "mulib-vcssmarthttp.h"
#include "mulib-vcssplitindex.h"
#include "mulib-vcstag.h"
#include "mulib-vcstransaction.h"
#include "mulib-vcstree.h"
#include "mulib-vcsworktree.h"
#include "mulib-wildmatch.h"
#include "mulib-zlib.h"
#include <assert.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

static int index_entry(void *ctx,const mulib_vcsindex_entry *e){
    size_t *count=ctx;assert(e->path_length);(*count)++;return 1;
}
static int index_extension(void *ctx,const char sig[4],const void *p,size_t n){
    (void)ctx;
    if(!memcmp(sig,"TREE",4)){size_t pos=0;mulib_vcscachetree_node node;
        while(pos<n)assert(mulib_vcscachetree_next(p,n,20,&pos,&node));}
    return 1;
}
typedef struct { size_t n;mulib_vcspackidx_entry *entries;size_t cap;} pack_ctx;
static int pack_object(void *ctx,const mulib_vcspackreader_object *o){
    pack_ctx *c=ctx;assert(c->n<c->cap);
    assert(mulib_vcsfsck_object(&o->id,o->type,o->data,o->length,NULL,NULL));
    c->entries[c->n++]=(mulib_vcspackidx_entry){o->id,o->crc,o->offset};return 1;
}
static int idx_cmp(const void *a,const void *b){
    const mulib_vcspackidx_entry *x=a,*y=b;return memcmp(x->id.bytes,y->id.bytes,x->id.length);
}
static int edit(void *ctx,unsigned op,size_t a,size_t b){
    size_t *counts=ctx;assert(op<3);(void)a;(void)b;counts[op]++;return 1;
}
static int config(void *ctx,const char *s,const char *sub,const char *k,const char *v){
    size_t *count=ctx;assert(*s&&*k&&sub&&v);(*count)++;return 1;
}
static int alternate(void *ctx,const char *p){assert(*p);(*(size_t *)ctx)++;return 1;}
static int attr(void *ctx,const char *name,int state,const char *value){
    assert(!strcmp(name,"text")&&state==1&&!value);(*(size_t *)ctx)++;return 1;
}
static int packet(void *ctx,unsigned channel,const unsigned char *p,size_t n){
    (void)p;(void)n;assert(channel<=6);(*(size_t *)ctx)++;return 1;
}
static int headers(void *ctx,const char *k,size_t kn,const char *v,size_t vn){
    assert(k&&kn&&v&&vn);(*(size_t *)ctx)++;return 1;
}
static int patch_header(void *ctx,const char *key,const char *v,size_t n){
    assert(key&&v&&n);(*(size_t *)ctx)++;return 1;
}
static int directory_entry(void *ctx,const char *name,unsigned mode,uint64_t sz){
    assert(*name&&mode);(void)sz;(*(size_t *)ctx)++;return 1;
}
static int rename_cb(void *ctx,size_t a,size_t b,unsigned score){
    assert(a==0&&b==0&&score==10000);(*(size_t *)ctx)++;return 1;
}
typedef struct { mulib_vcsoid_t ids[3]; size_t visits; } graph;
static int lookup(void *ctx,const char *p,size_t n,mulib_vcsoid_t *id){
    graph *g=ctx;if(n!=4||memcmp(p,"HEAD",4))return 0;*id=g->ids[2];return 1;
}
static size_t parents(void *ctx,const mulib_vcsoid_t *id,mulib_vcsoid_t *p,size_t n){
    graph *g=ctx;for(size_t i=0;i<3;i++)if(mulib_vcsoid_equal(id,&g->ids[i])){if(!i)return 0;if(!n)return SIZE_MAX;p[0]=g->ids[i-1];return 1;}return SIZE_MAX;
}
static int parent(void *ctx,const mulib_vcsoid_t *id,size_t i,mulib_vcsoid_t *out){
    if(i==0){*out=*id;return 1;}return i==1&&parents(ctx,id,out,1)==1;
}
static int revvisit(void *ctx,const mulib_vcsoid_t *id,size_t depth){
    graph *g=ctx;(void)depth;assert(id->length==20);g->visits++;return 1;
}
static int bundle_visit(void *ctx,int kind,const mulib_vcsoid_t *id,const char *p,size_t n){
    (void)kind;assert(id&&p&&n);(*(size_t *)ctx)++;return 1;
}
static int exchange(void *ctx,const char *method,const char *url,const char *ct,const char *accept,const char *protocol,const void *p,size_t n,mulib_buffer_t *out){
    (void)ctx;assert(!strcmp(method,"POST")&&strstr(url,"/git-upload-pack")&&ct&&accept&&protocol&&p&&n);return mulib_buffer_append(out,p,n);
}
static void unit(const char *dir){
    mulib_buffer_t a={0},b={0},z={0};mulib_vcsoid_t id,id2;char hex[65];
    const char *s="hello world\n";size_t len=strlen(s);
    assert(mulib_vcsobject_id(20,MULIB_VCS_BLOB,s,len,&id));
    assert(mulib_vcsoid_format(&id,hex)&&!strcmp(hex,"3b18e512dba79e4c8300dd08aeb37f8e728b8dad"));
    assert(mulib_vcsoid_parse(hex,40,&id2)&&mulib_vcsoid_equal(&id,&id2));
    assert(mulib_vcsobject_id(32,3,s,len,&id2)&&id2.length==32);
    assert(mulib_zlib_encode(s,len,&z)&&mulib_zlib_decode(z.data,z.length,len,&a)&&a.length==len&&!memcmp(a.data,s,len));
    z.data[z.length-1]^=1;assert(!mulib_zlib_decode(z.data,z.length,len,&a));z.length=0;a.length=0;
    assert(mulib_vcsdelta_encode(s,len,"hello there\n",12,&a)&&mulib_vcsdelta_apply(s,len,a.data,a.length,12,&b)&&b.length==12&&!memcmp(b.data,"hello there\n",12));
    assert(!mulib_vcsdelta_apply(s,len,a.data,a.length,11,&b));
    a.length=b.length=0;
    mulib_vcstree_entry e={0100644,"file",4,id},found;
    assert(mulib_vcstree_encode(&e,1,20,&a)&&mulib_vcstree_find(a.data,a.length,20,"file",&found)&&mulib_vcsoid_equal(&found.id,&id));
    assert(mulib_vcsmerge_entry(&e,&e,NULL)==MULIB_VCSMERGE_DELETE);
    mulib_vcstag_t tag={id,3,"v1","A <a@b> 0 +0000",2,15,(const unsigned char *)"msg",3},parsed;
    assert(mulib_vcstag_encode(&tag,&b)&&mulib_vcstag_parse(b.data,b.length,&parsed)&&parsed.type==3&&parsed.message_length==3);
    b.length=0;
    mulib_vcsindex_entry ie={0};ie.id=id;ie.path="file";ie.path_length=4;ie.stat[6]=0100644;size_t count=0;
    assert(mulib_vcsindex_encode(&ie,1,20,&b)&&mulib_vcsindex_read(b.data,b.length,20,index_entry,NULL,&count)&&count==1);
    b.data[b.length-1]^=1;assert(!mulib_vcsindex_read(b.data,b.length,20,index_entry,NULL,&count));b.length=0;
    assert(mulib_wildmatch("a/**/b","a/b",1,1000)==1&&mulib_wildmatch("a/*/b","a/x/y/b",1,1000)==0);
    const char *ignore="*.o\n!keep.o\n/build/\n";assert(mulib_vcsignore_match(ignore,strlen(ignore),"a/foo.o",0,1000)==1);
    assert(mulib_vcsignore_match(ignore,strlen(ignore),"keep.o",0,1000)==0);
    int ex;assert(mulib_vcspathspec_match(":(glob,exclude)src/**","src/a/b",1000,&ex)==1&&ex);
    count=0;assert(mulib_vcsattributes_visit("*.c text\n",9,"a.c",1000,attr,&count)&&count==1);
    assert(mulib_vcsfilter_eol("a\r\nb\n",5,0,1,&b)&&b.length==4&&!memcmp(b.data,"a\nb\n",4));b.length=0;
    count=0;const char *cfg="[core]\n bare = false\n[remote \"origin\"]\n url = \"https://example.test/a#b\"\n";
    assert(mulib_vcsconfig_parse(cfg,strlen(cfg),config,&count)&&count==2);
    count=0;assert(mulib_vcsalternates_visit("../objects\n",11,dir,alternate,&count)&&count==1);
    uint64_t x[]={1,2,3,4},y[]={1,3,5,4};size_t edits[3]={0};
    assert(mulib_myers_diff(x,4,y,4,10000,edit,edits)&&edits[0]==3&&edits[1]==1&&edits[2]==1);
    memset(edits,0,sizeof edits);assert(mulib_patiencediff(x,4,y,4,10000,edit,edits)&&edits[0]==3);
    memset(edits,0,sizeof edits);assert(mulib_histogramdiff(x,4,y,4,10000,edit,edits)&&edits[0]==3);
    assert(mulib_diff3_merge("abc",3,"Abc",3,"abC",3,&b)==1&&b.length==3&&!memcmp(b.data,"AbC",3));b.length=0;
    assert(mulib_diff3_merge("abc",3,"aBc",3,"aXc",3,&b)==2);b.length=0;
    assert(mulib_similarity_bytes("abc",3,"abc",3)==10000);
    mulib_vcsrename_file old={"a",s,len},next={"b",s,len};count=0;
    assert(mulib_vcsrename_detect(&old,1,&next,1,9000,10,rename_cb,&count)&&count==1);
    count=0;const char *patch="diff --git a/a b/b\nrename from a\nrename to b\n";
    assert(mulib_vcspatch_headers(patch,strlen(patch),patch_header,&count)&&count==3);
    graph g={0};for(unsigned i=0;i<3;i++)assert(mulib_vcsoid_hash(20,&i,sizeof i,g.ids+i));
    assert(mulib_vcsrevparse("HEAD~2",10,lookup,parent,&g,&id2)&&mulib_vcsoid_equal(&id2,&g.ids[0]));
    assert(mulib_vcsrevwalk(g.ids+2,1,10,2,parents,revvisit,&g)&&g.visits==3);
    g.visits=0;assert(mulib_vcsmergebase(g.ids+2,g.ids+1,10,2,parents,revvisit,&g)&&g.visits==1);
    mulib_vcsoid_t prior[4]={id,id,id,id},blame[4];
    assert(mulib_vcsblame_transfer(x,4,prior,y,4,&g.ids[0],10000,blame)&&mulib_vcsoid_equal(blame+2,&g.ids[0]));
    const char *args[]={"ref-prefix refs/heads/"};
    assert(mulib_vcsprotocol_v2_request("ls-refs",NULL,0,args,1,&b));count=0;
    assert(mulib_vcsprotocol_visit(b.data,b.length,packet,&count)&&count==4);b.length=0;
    assert(mulib_vcssideband_write(1,s,len,&b));count=0;assert(mulib_vcssideband_read(b.data,b.length,packet,&count)&&count==1);b.length=0;
    assert(mulib_vcsnegotiation_fetch(&id,1,NULL,0,0,1,&b)&&mulib_vcssmarthttp_request("https://example.test/repo",0,0,1,b.data,b.length,exchange,NULL,&z));b.length=z.length=0;
    const char *names[]={"refs/heads/main"};assert(mulib_vcsbundle_header(&id,names,1,&b)&&mulib_buffer_append(&b,"PACK",4));size_t off;count=0;
    assert(mulib_vcsbundle_parse(b.data,b.length,bundle_visit,&count,&off)&&count==1&&off==b.length-4);b.length=0;
    assert(mulib_vcsoid_format(&id,hex));char commit[256];int k=snprintf(commit,sizeof commit,"tree %s\nauthor A <a@b> 0 +0000\ngpgsig line\n continuation\n\nmsg",hex);count=0;
    assert(k>0&&mulib_vcscommitread(commit,(size_t)k,headers,&count,&off)&&count==3&&!strcmp(commit+off,"msg"));
    mulib_vcsreflog_entry log={id,id,"A <a@b> 0 +0000","msg",15,3},result;
    assert(mulib_vcsreflog_encode(&log,&b)&&mulib_vcsreflog_parse(b.data,b.length,&result)&&result.message_length==3);b.length=0;
    char *objects=mv_join(dir,"objects");assert(objects&&!mkdir(objects,0700));mulib_vcsodb_t db;assert(mulib_vcsodb_loose(&db,objects,20)&&mulib_vcsodb_write(&db,3,s,len,&id2)&&mulib_vcsoid_equal(&id,&id2));
    unsigned type;assert(mulib_vcsodb_read(&db,&id,100,&type,&b)&&type==3&&b.length==len);b.length=0;
    assert(mulib_vcsrepack(&db,&id,1,100,&b));mulib_vcspackidx_entry entry;
    pack_ctx pc={0,&entry,1};assert(mulib_vcspackreader_scan(b.data,b.length,20,2,100,100,NULL,NULL,pack_object,&pc)&&pc.n==1);b.length=0;
    char *refs=mv_join(dir,"refs");assert(refs&&!mkdir(refs,0700));char *heads=mv_join(refs,"heads");assert(heads&&!mkdir(heads,0700));free(heads);free(refs);
    assert(mulib_vcsrefs_update(dir,"refs/heads/main",NULL,&id)&&mulib_vcsrefs_symbolic(dir,"HEAD","refs/heads/main")&&mulib_vcsrefs_resolve(dir,"HEAD",&id2)&&mulib_vcsoid_equal(&id,&id2));
    assert(!mulib_vcsrefs_update(dir,"refs/heads/main",NULL,&id));
    mulib_vcstransaction_update update={"refs/heads/main",&id,g.ids[1]};assert(mulib_vcstransaction_apply(dir,&update,1,&count)&&count==1);
    assert(mulib_vcsdiscover(dir,&a,&z));a.length=z.length=0;
    assert(mulib_vcsworktree_common(dir,&a));a.length=0;
    assert(mulib_vcsworktree_path(dir,"HEAD",1,&a));a.length=0;
    int fd=open(dir,O_RDONLY|O_DIRECTORY);assert(fd>=0&&mulib_vcscheckout_file(fd,"test",0100644,s,len)&&!mulib_vcscheckout_file(fd,"../test",0100644,s,len)&&!mulib_vcscheckout_file(fd,"test",0100644,s,len));close(fd);
    count=0;assert(mulib_dirscan(dir,16,100,directory_entry,&count)&&count>0);
    free(objects);mulib_buffer_free(&a);mulib_buffer_free(&b);mulib_buffer_free(&z);
}
static void interoperable(const char *pack,const char *idx,const char *index,const char *midx,const char *graphpath,const char *outpath){
    size_t n;unsigned char *p=mulib_fs_read(pack,&n);assert(p&&n>32);
    size_t count=mv_be32(p+8);mulib_vcspackidx_entry *entries=calloc(count,sizeof *entries);assert(entries);pack_ctx ctx={0,entries,count};
    assert(mulib_vcspackreader_scan(p,n,20,count,16*1024*1024,128*1024*1024,NULL,NULL,pack_object,&ctx)&&ctx.n==count);
    mulib_vcsoid_t sum={{0},20};memcpy(sum.bytes,p+n-20,20);free(p);
    qsort(entries,count,sizeof *entries,idx_cmp);
    p=mulib_fs_read(idx,&n);mulib_vcspackidx_t view;assert(p&&mulib_vcspackidx_open(p,n,20,&view)&&view.count==count);
    for(size_t i=0;i<count;i++){mulib_vcspackidx_entry e;assert(mulib_vcspackidx_find(&view,&entries[i].id,&e)&&e.crc==entries[i].crc&&e.offset==entries[i].offset);}free(p);
    mulib_buffer_t b={0};assert(mulib_vcspackidx_encode(entries,count,&sum,&b)&&mulib_fs_write(outpath,b.data,b.length));mulib_buffer_free(&b);
    if(!strcmp(index,"-")){free(entries);return;}
    p=mulib_fs_read(index,&n);size_t ic=0;assert(p&&mulib_vcsindex_read(p,n,20,index_entry,index_extension,&ic)&&ic>0);free(p);
    p=mulib_fs_read(midx,&n);mulib_vcsmidx_t mid;assert(p&&mulib_vcsmidx_open(p,n,&mid)&&mid.count>=count);
    for(size_t i=0;i<count;i++){uint32_t pk;uint64_t off;assert(mulib_vcsmidx_find(&mid,&entries[i].id,&pk,&off)&&off==entries[i].offset);}free(p);
    p=mulib_fs_read(graphpath,&n);mulib_vcscommitgraph_t cg;assert(p&&mulib_vcscommitgraph_open(p,n,&cg)&&cg.count>0);
    mulib_vcscommitgraph_entry ge;assert(mulib_vcscommitgraph_get(&cg,0,&ge)&&ge.tree.length==20);free(p);free(entries);
}
static int reftable_ref(void *ctx,const char *name,size_t n,uint64_t update,unsigned type,const mulib_vcsoid_t *id,const mulib_vcsoid_t *peeled,const char *target,size_t tl){
    (void)update;(void)peeled;assert(name&&n&&type<=3);if(type==1||type==2)assert(id&&id->length==20);if(type==3)assert(target&&tl);(*(size_t *)ctx)++;return 1;
}
static void reftable(const char *path){
    size_t n;unsigned char *p=mulib_fs_read(path,&n);mulib_vcsreftable_t t;
    assert(p&&mulib_vcsreftable_open(p,n,&t));size_t count=0;
    assert(mulib_vcsreftable_refs(p,n,&t,t.header_size,reftable_ref,&count)&&count>0);free(p);
}
static void bitmap(const char *path){
    size_t n;unsigned char *p=mulib_fs_read(path,&n);mulib_vcsbitmap_t v;
    assert(p&&mulib_vcsbitmap_open(p,n,20,100000,&v));size_t pos=v.entries_offset;
    for(uint32_t i=0;i<v.count;i++){mulib_buffer_t b={0};uint32_t commit;unsigned xo,flags;
        assert(mulib_vcsbitmap_entry(p,n,100000,&pos,&commit,&xo,&flags,&b));mulib_buffer_free(&b);}
    free(p);
}
static int split_extension(void *ctx,const char sig[4],const void *p,size_t n){
    if(!memcmp(sig,"link",4)){mulib_buffer_t a={0},b={0};mulib_vcsoid_t id;
        assert(mulib_vcssplitindex_decode(p,n,20,100000,&id,&a,&b));mulib_buffer_free(&a);mulib_buffer_free(&b);(*(size_t *)ctx)++;}
    return 1;
}
static int split_entry(void *ctx,const mulib_vcsindex_entry *e){(void)ctx;(void)e;return 1;}
static void splitindex(const char *path){
    size_t n,count=0;unsigned char *p=mulib_fs_read(path,&n);assert(p&&mulib_vcsindex_read(p,n,20,split_entry,split_extension,&count)&&count>0);free(p);
}
int main(int argc,char **argv){
    if(argc==2)unit(argv[1]);else if(argc==7)interoperable(argv[1],argv[2],argv[3],argv[4],argv[5],argv[6]);
    else if(argc==3&&!strcmp(argv[1],"reftable"))reftable(argv[2]);
    else if(argc==3&&!strcmp(argv[1],"bitmap"))bitmap(argv[2]);
    else if(argc==3&&!strcmp(argv[1],"splitindex"))splitindex(argv[2]);
    else return 2;
    return 0;
}
