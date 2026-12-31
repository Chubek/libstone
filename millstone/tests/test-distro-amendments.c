#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_ARCHIVE
#define MULIB_IMPL_VFS
#define MULIB_IMPL_ROOTFS
#define MULIB_IMPL_ROOTFS_BUILDSPEC
#define MULIB_IMPL_ROOTFSBUILDER
#define MULIB_IMPL_CODEC_CORE
#define MULIB_IMPL_ZSTD
#define MULIB_IMPL_SEMVER
#define MULIB_IMPL_CPIO
#define MULIB_IMPL_SAT
#include "mulib-cpio.h"
#include "mulib-initramfs.h"
#include "mulib-archive.h"
#include "mulib-rootfs.h"
#include "mulib-rootfsbuilder.h"
#include "mulib-rootfs-buildspec.h"
#include "mulib-pkgplan.h"
#include "mulib-sat.h"
#include "mulib-buildgraph.h"
#include "mulib-buildstate.h"
#include "mulib-initsys.h"
#include "mulib-bootvm.h"
#include "mulib-bootmgr.h"
#include "mulib-vfs.h"
#include "mulib-zstd.h"
#include "mulib-contentstore.h"
#include <assert.h>
static int append(void *ctx,const void *p,size_t n){return mulib_buffer_append((mulib_buffer_t *)ctx,p,n)?0:-1;}
static int payload(void *ctx,const mulib_fstree_node *node,const void **p,size_t *n){(void)node;*p=ctx;*n=1;return 0;}
int main(void){
 mulib_semver_full_t a,b;assert(mulib_semver_parse_full("1.2.3-rc.2+build",&a));
 assert(mulib_semver_parse_full("1.2.3-rc.10",&b));assert(mulib_semver_compare_full(a,b)<0);
 assert(!mulib_semver_parse_full("1.2.3-01",&b));
 mulib_cpio_entry_t e[2]={{0}};e[0].name="a";e[0].name_bytes=1;e[0].mode=MULIB_CPIO_REGULAR|0644;e[0].ino=1;e[0].nlink=2;
 e[1]=e[0];e[1].name="b";e[1].data="x";e[1].size=1;
 size_t z;unsigned char buf[1024];assert(!mulib_cpio_validate_links(e,2,&z));assert(!mulib_initramfs_member(e,2,buf,sizeof buf,&z));
 size_t at=0;mulib_cpio_entry_t v;assert(!mulib_cpio_next(buf,z,&at,&v)&&v.nlink==2);
 assert(!mulib_cpio_next(buf,z,&at,&v)&&v.size==1);assert(mulib_cpio_next(buf,z,&at,&v)==MULIB_CPIO_TRAILER);
 mulib_sat_t *s=mulib_sat_create(2,100);int clause[]={1},assume[]={-1,2},core[2];assert(s&&mulib_sat_add_clause(s,clause,1)==1);assert(!mulib_sat_unsat_core(s,assume,2,core,&z)&&z==1&&core[0]==-1);mulib_sat_destroy(s);
 mulib_bootvm_watch w;size_t pref[8];assert(mulib_bootvm_watch_init(&w,"READY",pref,8,100));assert(!mulib_bootvm_watch_feed(&w,"RE",2,1));assert(mulib_bootvm_watch_feed(&w,"ADY",3,2)==1);
 mulib_pkgplan_item_t items[]={{"root",{1,0,0}},{"provider",{1,0,0}},{"provider",{2,0,0}}};
 size_t options[]={1,2},root[]={0};mulib_pkgplan_group g={0,options,2};mulib_pkgplan_pair conflict={0,1};uint64_t selection;
 assert(!mulib_pkgplan_alternatives(items,3,&g,1,&conflict,1,root,1,8,&selection)&&selection==5);

 mulib_buffer_t frames,plain;mulib_buffer_init(&frames);mulib_buffer_init(&plain);
 assert(!mulib_zstd_stream_write("ab",2,append,&frames));
 assert(!mulib_zstd_stream_write("cd",2,append,&frames));
 size_t remaining=4;assert(!mulib_zstd_stream_read(frames.data,frames.length,&remaining,append,&plain));
 assert(!remaining&&plain.length==4&&!memcmp(plain.data,"abcd",4));
 mulib_buffer_free(&frames);mulib_buffer_free(&plain);
 mulib_archive_writer_t aw;mulib_archive_writer_init(&aw);
 assert(!mulib_archive_add_extended(&aw,"link",'2',"target",0777,0,0,NULL,0));
 assert(aw.bytes.length==512&&aw.bytes.data[156]=='2');mulib_archive_writer_free(&aw);
 mulib_rootfs_t fs;assert(!mulib_rootfs_init(&fs,8,64));
 mulib_fstree_node nodes[2]={{0}};nodes[0].path="etc";nodes[0].mode=0040755;
 nodes[1].path="etc/x";nodes[1].mode=0100644;nodes[1].size=1;
 assert(!mulib_rootfs_import_fstree(&fs,nodes,2,payload,(void *)"x"));
 char byte;size_t got;assert(!mulib_rootfs_read(&fs,"/etc/x",0,&byte,1,&got)&&got==1&&byte=='x');
 mulib_rootfs_free(&fs);
 return 0;
}
