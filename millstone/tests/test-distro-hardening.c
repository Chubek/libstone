#define _POSIX_C_SOURCE 200809L
#define MULIB_IMPL_SHA
#define MULIB_IMPL_ARCHIVE
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_PROCESS
#define MULIB_BOOTVM_POSIX
#define MULIB_PKGTX_POSIX
#define MULIB_REPOTRUST_OPENSSL
#define MULIB_REPOTRUST_POSIX
#include "mulib-cdcl.h"
#include "mulib-rootfsbuilder.h"
#include "mulib-archive.h"
#include "mulib-deb.h"
#include "mulib-rpm.h"
#include "mulib-ext4.h"
#include "mulib-erofs.h"
#include "mulib-squashfs.h"
#include "mulib-repotrust.h"
#include "mulib-pkgtransaction.h"
#include "mulib-bootvm.h"
#include <assert.h>
typedef struct {unsigned char p[16384];size_t n;int fail;unsigned applied;} buffer;
static int sink(void *ctx,const void *p,size_t n){
 buffer *b=(buffer *)ctx;if(n>sizeof(b->p)-b->n)return 0;memcpy(b->p+b->n,p,n);b->n+=n;return 1;
}
static int apply(void *ctx,uint64_t id){buffer *b=(buffer *)ctx;b->applied|=1u<<id;return id!=(uint64_t)b->fail;}
static int undo(void *ctx,uint64_t id){buffer *b=(buffer *)ctx;b->applied&=~(1u<<id);return 1;}
static int save(void *ctx,uint32_t role,uint64_t ver,const unsigned char digest[32]){
 (void)digest;if(role!=1)return 0;*(uint64_t *)ctx=ver;return 1;
}
static int brute(const mulib_cdcl_clause *cs,size_t m,size_t n){
 for(unsigned k=0;k<(1u<<n);k++){
  int good=1;for(size_t i=0;i<m;i++){int sat=0;for(size_t j=0;j<cs[i].n;j++){int l=cs[i].lits[j];size_t v=(size_t)(l<0?-l:l)-1;sat|=((k>>v)&1u)==(unsigned)(l>0);}good&=sat;}
  if(good)return 1;
 }return 0;
}
static void sat_test(void){
 unsigned seed=17;for(unsigned trial=0;trial<1000;trial++){
  int lits[12][3];mulib_cdcl_clause cs[12];
  for(size_t i=0;i<12;i++){
   for(size_t j=0;j<3;j++){seed=seed*1664525u+1013904223u;lits[i][j]=(int)(1+(seed>>16)%5);if(seed&256)lits[i][j]=-lits[i][j];}
   cs[i].lits=lits[i];cs[i].n=3;
  }
  int8_t a[5];mulib_cdcl_stats stats;int r=mulib_cdcl_solve_ex(cs,12,5,1000,1000,a,&stats);assert(r==brute(cs,12,5));
  if(r==1)for(size_t i=0;i<12;i++){int sat=0;for(size_t j=0;j<3;j++){int l=lits[i][j];sat|=(a[mulib_cdcl_var_(l)]>0)==(l>0);}assert(sat);}
 }
 int l[4][2]={{1,2},{1,-2},{-1,2},{-1,-2}};mulib_cdcl_clause c[4]={{l[0],2},{l[1],2},{l[2],2},{l[3],2}};int8_t a[2];mulib_cdcl_stats stats;
 assert(mulib_cdcl_solve_ex(c,4,2,100,100,a,&stats)==0&&stats.learned>0);
}
static void packages(void){
 buffer b={0};mulib_deb_package pkg={{(const unsigned char *)"abc",3},{(const unsigned char *)"xyz",3},MULIB_DEB_GZIP,MULIB_DEB_XZ},read;
 assert(mulib_deb_write(sink,&b,&pkg)&&mulib_deb_open(b.p,b.n,&read));
 assert(read.control.n==3&&read.data_codec==MULIB_DEB_XZ);b.p[b.n-1]=0;assert(!mulib_deb_open(b.p,b.n,&read));
 unsigned char signature[16],header[512],lead[96]={0};memcpy(lead,"\xed\xab\xee\xdb",4);lead[4]=3;
 unsigned char name[]="test",word[]={0,0,0,42};mulib_rpm_tag tags[]={{1000,6,1,{name,sizeof name}},{1009,4,1,{word,4}}};
 size_t sl,hl;assert(mulib_rpm_header_write(NULL,0,signature,sizeof signature,&sl));
 assert(mulib_rpm_header_write(tags,2,header,sizeof header,&hl));b.n=0;
 mulib_distro_view s={signature,sl},h={header,hl},p={(const unsigned char *)"payload",7};
 assert(mulib_rpm_write(sink,&b,lead,s,h,p));mulib_rpm_package rpm;mulib_rpm_tag tag;
 assert(mulib_rpm_open(b.p,b.n,&rpm)&&rpm.payload.n==7&&mulib_rpm_find(&rpm.header,1000,&tag)&&!strcmp((const char *)tag.data.p,"test"));
 assert(mulib_rpm_find(&rpm.header,1009,&tag)&&mulib_distro_be(tag.data.p,4)==42);
}
static void deb_fixture(const char *prefix){
 if(!prefix)return;
 mulib_archive_writer_t c,d;mulib_archive_writer_init(&c);mulib_archive_writer_init(&d);
 const char control[]="Package: millstone-test\nVersion: 1.0-1\nArchitecture: all\nMaintainer: Millstone <test@example.invalid>\nDescription: Millstone test package\n";
 assert(!mulib_archive_add(&c,"control",control,strlen(control),0644,0));
 assert(!mulib_archive_add_directory(&d,"usr",0755,0));
 assert(!mulib_archive_add(&d,"usr/hello","hello",5,0644,0));
 assert(!mulib_archive_finish(&c)&&!mulib_archive_finish(&d));
 mulib_deb_package pkg={{c.bytes.data,c.bytes.length},{d.bytes.data,d.bytes.length},MULIB_DEB_TAR,MULIB_DEB_TAR};
 buffer b={0};assert(mulib_deb_write(sink,&b,&pkg));
 char path[512];snprintf(path,sizeof path,"%s.deb",prefix);
 FILE *f=fopen(path,"wb");assert(f&&fwrite(b.p,1,b.n,f)==b.n&&!fclose(f));
 mulib_archive_writer_free(&c);mulib_archive_writer_free(&d);
}
static void image_tests(const char *prefix){
 mulib_image_node a[]={{"",NULL,0,0040755,0,0,123},{"etc",NULL,0,0040755,0,0,123},
 {"etc/hello","hello",5,0100644,123,456,123},{"link","etc/hello",9,0120777,0,0,123}};
 for(int type=0;type<3;type++){
  size_t n;assert(type==0?mulib_ext4_write(a,4,NULL,0,&n,NULL):type==1?mulib_erofs_write(a,4,NULL,0,&n,NULL):mulib_squashfs_write(a,4,NULL,0,&n));
  unsigned char *p=malloc(n);assert(p);
  assert(type==0?mulib_ext4_write(a,4,p,n,&n,NULL):type==1?mulib_erofs_write(a,4,p,n,&n,NULL):mulib_squashfs_write(a,4,p,n,&n));
  if(type==0){
   assert(mulib_ext4(p,n));const unsigned char *root=p+16384+128;assert(mulib_distro_le(root+40,2)==0xf30a);
   size_t start=(size_t)mulib_distro_le(root+60,4);assert(!memcmp(p+4096*start+8,".",1));
   const unsigned char *file=p+16384+11*128;assert(mulib_distro_le(file+4,4)==5);
   start=(size_t)mulib_distro_le(file+60,4);assert(!memcmp(p+4096*start,"hello",5));
  }else if(type==1){
   assert(mulib_erofs(p,n));const unsigned char *file=p+4096+3*64;
   assert(mulib_distro_le(file+8,8)==5&&!memcmp(p+4096*mulib_distro_le(file+16,4),"hello",5));
  }else{
   assert(mulib_squashfs(p,n));size_t off=(size_t)mulib_distro_le(p+64,8);const unsigned char *file=p+off+2+64;
   assert(mulib_distro_le(file,2)==2&&mulib_distro_le(file+28,4)==5&&!memcmp(p+mulib_distro_le(file+16,4),"hello",5));
  }
  if(prefix){char path[512];snprintf(path,sizeof path,"%s.%s",prefix,type==0?"ext4":type==1?"erofs":"squashfs");FILE *f=fopen(path,"wb");assert(f&&fwrite(p,1,n,f)==n&&!fclose(f));}
  free(p);
 }
}
static void trust_test(void){
 mulib_repotrust_manifest m={1,2,100,3,{0}};assert(mulib_sha256("abc",3,m.digest));
 unsigned char priv[32]={1},msg[76];mulib_repotrust_key key={7,{0}};mulib_repotrust_signature sig={7,{0}};
 EVP_PKEY *p=EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519,NULL,priv,32);assert(p);
 size_t n=32;assert(EVP_PKEY_get_raw_public_key(p,key.key,&n)==1&&n==32);
 mulib_repotrust_message(&m,msg);EVP_MD_CTX *ctx=EVP_MD_CTX_new();assert(ctx&&EVP_DigestSignInit(ctx,NULL,NULL,NULL,p)==1);
 n=64;assert(EVP_DigestSign(ctx,sig.signature,&n,msg,sizeof msg)==1&&n==64);
 EVP_MD_CTX_free(ctx);EVP_PKEY_free(p);uint64_t version=0;
 assert(mulib_repotrust_accept(&m,1,1,0,NULL,&key,1,1,&sig,1,"abc",3,mulib_repotrust_ed25519,NULL,save,&version)&&version==2);
 assert(!mulib_repotrust_accept(&m,1,1,0,NULL,&key,1,1,&sig,1,"abd",3,mulib_repotrust_ed25519,NULL,save,&version));
 char dir[]="/tmp/mulib-repo-XXXXXX";assert(mkdtemp(dir));int fd=open(dir,O_RDONLY|O_DIRECTORY);assert(fd>=0);
 mulib_repotrust_state state;assert(!mulib_repotrust_state_load(fd,1,&state));
 assert(mulib_repotrust_state_save(&fd,1,2,m.digest)&&mulib_repotrust_state_load(fd,1,&state)==1&&state.version==2);
 assert(!mulib_repotrust_state_save(&fd,1,1,m.digest));assert(!unlinkat(fd,"role-00000001",0)&&!close(fd)&&!rmdir(dir));
 sig.signature[0]^=1;assert(!mulib_repotrust_accept(&m,1,1,0,NULL,&key,1,1,&sig,1,"abc",3,mulib_repotrust_ed25519,NULL,save,&version));
}
typedef struct {int fd;buffer state;} disk_tx;
static int disk_append(void *ctx,const void *p,size_t n){disk_tx *d=(disk_tx *)ctx;return mulib_pkgtx_append_sync(&d->fd,p,n);}
static int disk_apply(void *ctx,uint64_t id){return apply(&((disk_tx *)ctx)->state,id);}
static int disk_undo(void *ctx,uint64_t id){return undo(&((disk_tx *)ctx)->state,id);}
static void transaction_test(void){
 buffer b={0};b.fail=2;mulib_pkgtx_backend k={sink,apply,undo,&b};uint64_t ops[]={1,2},scratch[2];size_t valid;
 assert(!mulib_pkgtx_execute(&k,9,ops,2)&&b.applied==6);
 assert(mulib_pkgtx_recover(&k,b.p,b.n,scratch,2,&valid)==1&&!b.applied);
 assert(mulib_pkgtx_recover(&k,b.p,b.n,scratch,2,&valid)==1);
 b.p[10]^=1;assert(!mulib_pkgtx_recover(&k,b.p,b.n,scratch,2,&valid));
 char path[]="/tmp/mulib-pkgtx-XXXXXX";int fd=mkstemp(path);assert(fd>=0);assert(!unlink(path));
 int flags=fcntl(fd,F_GETFL);assert(flags>=0&&!fcntl(fd,F_SETFL,flags|O_APPEND));
 disk_tx dt={0};dt.fd=fd;dt.state.fail=2;mulib_pkgtx_backend db={disk_append,disk_apply,disk_undo,&dt};
 assert(!mulib_pkgtx_execute(&db,10,ops,2)&&dt.state.applied==6);
 assert(write(fd,"torn",4)==4&&!fsync(fd));
 assert(mulib_pkgtx_recover_fd(fd,&db,4096,scratch,2)==1&&!dt.state.applied);
 assert(mulib_pkgtx_recover_fd(fd,&db,4096,scratch,2)==1&&!close(fd));
}
static void boot_test(void){
 const char *args[]={"/bin/echo","READY"};mulib_bootvm_result r;buffer b={0};
 assert(mulib_bootvm_run_argv(args,2,"READY",1000,1024,sink,&b,&r)==1&&r.milestone);
 const char *slow[]={"/bin/sleep","2"};
 assert(mulib_bootvm_run_argv(slow,2,"READY",30,1024,NULL,NULL,&r)==-2&&r.timed_out);
}
int main(int argc,char **argv){sat_test();packages();deb_fixture(argc>1?argv[1]:NULL);image_tests(argc>1?argv[1]:NULL);trust_test();transaction_test();boot_test();return 0;}
