#include <assert.h>
#include "mulib-binspan.h"
#include "mulib-bincursor.h"
#include "mulib-binview.h"
#include "mulib-binalign.h"
#include "mulib-binpatch.h"
#include "mulib-binlayout.h"
#include "mulib-binstream.h"
#include "mulib-leb128.h"
#include "mulib-bitpack.h"
#include "mulib-strtab.h"
#include "mulib-objtarget.h"
#include "mulib-objsection.h"
#include "mulib-objsegment.h"
#include "mulib-objfragment.h"
#include "mulib-objatom.h"
#include "mulib-symbinding.h"
#include "mulib-symvisibility.h"
#include "mulib-objmodel.h"
#include "mulib-symresolve.h"
#include "mulib-objvalidate.h"
#include "mulib-objmerge.h"
#include "mulib-objtransform.h"
#include "mulib-objgraph.h"
#include "mulib-symversion.h"
#include "mulib-symalias.h"
#include "mulib-symindex.h"
#include "mulib-symintern.h"
#include "mulib-symmangle.h"
#include "mulib-symdemangle.h"
#include "mulib-symexport.h"
#include "mulib-relocdesc.h"
#include "mulib-relocexpr.h"
#include "mulib-reloccheck.h"
#include "mulib-relocfield.h"
#include "mulib-relocpair.h"
#include "mulib-relocamd64.h"
#include "mulib-reloci386.h"
#include "mulib-relocaarch64.h"
#include "mulib-relocarm.h"
#include "mulib-relocriscv.h"
#include "mulib-elf32.h"
#include "mulib-elf64.h"
#include "mulib-elfphdr.h"
#include "mulib-elfdynamic.h"
#include "mulib-elfhash.h"
#include "mulib-gnuhash.h"
#include "mulib-elfversion.h"
#include "mulib-elfnote.h"
#include "mulib-elfrelr.h"
#include "mulib-elfcompress.h"
#include "mulib-coffreloc.h"
#include "mulib-coffsymbol.h"
#include "mulib-coffbigobj.h"
#include "mulib-pebuilder.h"
#include "mulib-peimports.h"
#include "mulib-peexports.h"
#include "mulib-macholoadcmd.h"
#include "mulib-machoreloc.h"
#include "mulib-machofat.h"
#include "mulib-wasmobj.h"
#include "mulib-ar.h"
#include "mulib-arthin.h"
#include "mulib-arindex.h"
#include "mulib-ranlib.h"
#include "mulib-arselect.h"
#include "mulib-libgroup.h"
#include "mulib-libresolve.h"
#include "mulib-soname.h"
#include "mulib-implib.h"
#include "mulib-libdeps.h"
#include "mulib-linklayout.h"
#include "mulib-linkregion.h"
#include "mulib-linkaddress.h"
#include "mulib-linkexpr.h"
#include "mulib-linkwildcard.h"
#include "mulib-linkorder.h"
#include "mulib-linkconstraints.h"
#include "mulib-linkoverlay.h"
#include "mulib-linkmap.h"
#include "mulib-linkassert.h"
#include "mulib-got.h"
#include "mulib-plt.h"
#include "mulib-dynsym.h"
#include "mulib-dynreloc.h"
#include "mulib-lazybind.h"
#include "mulib-linktls.h"
#include "mulib-tlsdesc.h"
#include "mulib-ifunc.h"
#include "mulib-initarray.h"
#include "mulib-relro.h"
#include "mulib-comdat.h"
#include "mulib-sectiongc.h"
#include "mulib-icf.h"
#include "mulib-constmerge.h"
#include "mulib-stringmerge.h"
#include "mulib-relax.h"
#include "mulib-branchrange.h"
#include "mulib-thunk.h"
#include "mulib-veneer.h"
#include "mulib-lto.h"
#include "mulib-dwarf.h"
#include "mulib-dwarfdie.h"
#include "mulib-dwarfabbrev.h"
#include "mulib-dwarfline.h"
#include "mulib-dwarfexpr.h"
#include "mulib-dwarfrange.h"
#include "mulib-ehframe.h"
#include "mulib-cfi.h"
#include "mulib-unwind.h"
#include "mulib-codeview.h"
#include "mulib-linkdigest.h"
#include "mulib-linkcache.h"
#include "mulib-linkdirty.h"
#include "mulib-linkslots.h"
#include "mulib-linkdelta.h"
#include "mulib-linkparallel.h"
#include "mulib-jitlink.h"
#include "mulib-jitmemory.h"
#include "mulib-jitsymbol.h"
#include "mulib-linkplugin.h"

static size_t sink(void *ctx,const unsigned char *p,size_t n){(void)p;*(size_t*)ctx+=n;return n;}
static size_t width(uint32_t t){return t==1?4:SIZE_MAX;}
static int step(void *ctx){int *n=(int*)ctx;if(!*n)return 0;--*n;return 1;}
static uintptr_t resolver(void *ctx,const char *name){(void)ctx;return !strcmp(name,"x")?42:0;}
static uintptr_t ifresolver(void *ctx){(void)ctx;return 42;}
static unsigned counter;
static void increment(void){counter++;}
static int lto_callback(void *ctx,const mulib_binview *v,size_t n,void *o){(void)ctx;(void)v;(void)n;(void)o;return 0;}
static int readframe(void *ctx,uint64_t addr,uint64_t *v){(void)ctx;if(addr==8)*v=0;else if(addr==16)*v=42;else return 0;return 1;}
static int protect(void *ctx,unsigned next){(void)ctx;return next==2;}
static int link_callback(void *ctx,const mulib_objmodel *m,void *out){(void)ctx;(void)m;(void)out;return 0;}
int main(int argc,char **argv){
    /* binspan */
    { unsigned char b[8]={1}; (void)b; assert(mulib_binspan_range(8,3,5)&&!mulib_binspan_range(8,9,0)); }
    /* bincursor */
    { unsigned char b[8]={1}; (void)b; mulib_bincursor c={b,8,0};uint64_t v;assert(mulib_bincursor_read(&c,2,0,&v)&&v==1&&c.i==2); }
    /* binview */
    { unsigned char b[8]={1}; (void)b; mulib_binview v={b,8},r;assert(mulib_binview_slice(v,2,3,&r)&&r.n==3); }
    /* binalign */
    { unsigned char b[8]={1}; (void)b; uint64_t r;assert(mulib_binalign_up(17,16,&r)&&r==32&&!mulib_binalign_up(UINT64_MAX,2,&r)); }
    /* binpatch */
    { unsigned char b[8]={1}; (void)b; unsigned char x=9;mulib_binpatch a={2,1,&x};assert(mulib_binpatch_apply(b,8,&a,1)&&b[2]==9); }
    /* binlayout */
    { unsigned char b[8]={1}; (void)b; mulib_binlayout a[]={{3,1,0},{2,4,0}};uint64_t e;assert(mulib_binlayout_plan(a,2,0,&e)&&a[1].offset==4&&e==6); }
    /* binstream */
    { unsigned char b[8]={1}; (void)b; size_t n=0;assert(mulib_binstream_write(sink,&n,b,8)&&n==8); }
    /* leb128 */
    { unsigned char b[8]={1}; (void)b; unsigned char a[10];uint64_t v;size_t n=mulib_leb128_encode(UINT64_MAX,a),z;assert(mulib_leb128_decode(a,n,&v,&z)&&v==UINT64_MAX); }
    /* bitpack */
    { unsigned char b[8]={1}; (void)b; uint64_t x=0;assert(mulib_bitpack_insert(&x,4,4,13)&&x==208); }
    /* strtab */
    { unsigned char b[8]={1}; (void)b; char a[16]={0};mulib_strtab t={a,1,16};size_t x,y;assert(mulib_strtab_intern(&t,"hi",&x)&&mulib_strtab_intern(&t,"hi",&y)&&x==y&&x==1); }
    /* objtarget */
    { unsigned char b[8]={1}; (void)b; mulib_objtarget t={1,62,64,0};assert(mulib_objtarget_valid(t)); }
    /* objsection */
    { unsigned char b[8]={1}; (void)b; mulib_objsection s={".text",b,8,8,4,5};assert(mulib_objsection_valid(&s)); }
    /* objsegment */
    { unsigned char b[8]={1}; (void)b; mulib_objsegment s={0,4096,8,16,4096,5};assert(mulib_objsegment_valid(s)); }
    /* objfragment */
    { unsigned char b[8]={1}; (void)b; mulib_objsection s={".text",b,8,8,4,0};mulib_objfragment f={0,2,3,1};assert(mulib_objfragment_valid(f,&s,1)); }
    /* objatom */
    { unsigned char b[8]={1}; (void)b; mulib_objatom a={"f",{0,2,3,1},0};assert(mulib_objatom_contains(&a,0,4)&&!mulib_objatom_contains(&a,0,5)); }
    /* symbinding */
    { unsigned char b[8]={1}; (void)b; assert(mulib_symbinding_choose(1,3)==1&&mulib_symbinding_choose(3,3)==-1); }
    /* symvisibility */
    { unsigned char b[8]={1}; (void)b; assert(mulib_symvisibility_merge(0,2)==2&&mulib_symvisibility_merge(1,2)==1); }
    /* objmodel */
    { unsigned char b[8]={1}; (void)b; mulib_objmodel m={{1,62,64,0},NULL,0,NULL,0,NULL,0};assert(mulib_objmodel_valid(&m)); }
    /* symresolve */
    { unsigned char b[8]={1}; (void)b; mulib_objsymbol s[]={{"x",0,0,1,1,0},{"x",0,0,1,3,0}};size_t i;assert(mulib_symresolve_find(s,2,"x",&i)==1&&i==1); }
    /* objvalidate */
    { unsigned char b[8]={1}; (void)b; mulib_objmodel m={{1,62,64,0},NULL,0,NULL,0,NULL,0};assert(mulib_objvalidate_fields(&m,width)); }
    /* objmerge */
    { unsigned char b[8]={1}; (void)b; mulib_objreloc r={1,2,0,0,0};assert(mulib_objmerge_rebase(NULL,0,&r,1,3,4)&&r.section==4&&r.symbol==6); }
    /* objtransform */
    { unsigned char b[8]={1}; (void)b; size_t a[]={1,0};mulib_objreloc r={1,0,0,0,0};assert(mulib_objtransform_sections(NULL,0,&r,1,a,2)&&r.section==0); }
    /* objgraph */
    { unsigned char b[8]={1}; (void)b; mulib_objedge e[]={{1,2},{0,1}};unsigned char a[]={1,0,0};assert(mulib_objgraph_reach(3,e,2,a)&&a[2]); }
    /* symversion */
    { unsigned char b[8]={1}; (void)b; assert(mulib_symversion_match("V1","V1",0)&&!mulib_symversion_match(NULL,"V1",0)); }
    /* symalias */
    { unsigned char b[8]={1}; (void)b; size_t a[]={1,SIZE_MAX},i;assert(mulib_symalias_resolve(a,2,0,&i)&&i==1); }
    /* symindex */
    { unsigned char b[8]={1}; (void)b; const char *a[]={"a","b"};size_t i;assert(mulib_symindex_find(a,2,"b",&i)&&i==1); }
    /* symintern */
    { unsigned char b[8]={1}; (void)b; char a[16]={0};mulib_strtab t={a,1,16};size_t i;assert(mulib_symintern_add(&t,"x",&i)&&i==1); }
    /* symmangle */
    { unsigned char b[8]={1}; (void)b; char a[32];assert(mulib_symmangle_name("foo",a,32)&&!strcmp(a,"_Z3foo")); }
    /* symdemangle */
    { unsigned char b[8]={1}; (void)b; char a[32];assert(mulib_symdemangle_name("_Z3foo",a,32)&&!strcmp(a,"foo")); }
    /* symexport */
    { unsigned char b[8]={1}; (void)b; mulib_objsymbol s={"x",0,0,0,3,0};assert(mulib_symexport_visible(&s)); }
    /* relocdesc */
    { unsigned char b[8]={1}; (void)b; mulib_relocdesc d={1,4,32,0,1,0};assert(mulib_relocdesc_valid(d)); }
    /* relocexpr */
    { unsigned char b[8]={1}; (void)b; uint64_t v;assert(mulib_relocexpr_eval(1,15,-4,8,0,&v)&&v==3); }
    /* reloccheck */
    { unsigned char b[8]={1}; (void)b; assert(mulib_reloccheck_fit((uint64_t)-128,8,1)&&!mulib_reloccheck_fit(128,8,1)); }
    /* relocfield */
    { unsigned char b[8]={1}; (void)b; mulib_relocdesc d={0,4,8,8,0,0};assert(mulib_relocfield_apply(b,8,d,42,0)&&b[1]==42); }
    /* relocpair */
    { unsigned char b[8]={1}; (void)b; int32_t h,l;assert(mulib_relocpair_riscv(2048,&h,&l)&&h==1&&l==-2048); }
    /* relocamd64 */
    { unsigned char b[8]={1}; (void)b; assert(mulib_relocamd64_apply(b,8,1,42,0,0)&&b[0]==42); }
    /* reloci386 */
    { unsigned char b[8]={1}; (void)b; assert(mulib_reloci386_apply(b,8,1,42,0,0)&&b[0]==42); }
    /* relocaarch64 */
    { unsigned char b[8]={1}; (void)b; assert(mulib_relocaarch64_apply(b,8,257,42,0,0)&&b[0]==42); }
    /* relocarm */
    { unsigned char b[8]={1}; (void)b; assert(mulib_relocarm_apply(b,8,2,42,0,0)&&b[0]==42); }
    /* relocriscv */
    { unsigned char b[8]={1}; (void)b; assert(mulib_relocriscv_apply(b,8,1,42,0,0)&&b[0]==42); }
    /* elf32 */
    { unsigned char b[8]={1}; (void)b; unsigned char a[52]={127,69,76,70,1,1,1};a[18]=62;unsigned machine;assert(mulib_elf32_header(a,sizeof a,&machine)&&machine==62); }
    /* elf64 */
    { unsigned char b[8]={1}; (void)b; unsigned char a[64]={127,69,76,70,2,1,1};a[18]=62;unsigned machine;assert(mulib_elf64_header(a,sizeof a,&machine)&&machine==62); }
    /* elfphdr */
    { unsigned char b[8]={1}; (void)b; unsigned char a[56];mulib_objsegment s={0,4096,8,16,4096,5};assert(mulib_elfphdr_encode(a,56,1,s)&&a[0]==1&&a[4]==5); }
    /* elfdynamic */
    { unsigned char b[8]={1}; (void)b; unsigned char a[16];assert(mulib_elfdynamic_encode(a,16,1,42)&&a[8]==42); }
    /* elfhash */
    { unsigned char b[8]={1}; (void)b; assert(mulib_elfhash_hash("printf")==0x77905a6u); }
    /* gnuhash */
    { unsigned char b[8]={1}; (void)b; assert(mulib_gnuhash_hash("printf")==0x156b2bb8u); }
    /* elfversion */
    { unsigned char b[8]={1}; (void)b; uint16_t i;int h;assert(mulib_elfversion_decode(0x8002,&i,&h)&&i==2&&h); }
    /* elfnote */
    { unsigned char b[8]={1}; (void)b; unsigned char a[20]={4,0,0,0,4,0,0,0,3};mulib_bincursor c={a,20,0};mulib_binview x,y;uint32_t t;assert(mulib_elfnote_next(&c,&x,&y,&t,0)&&t==3&&x.n==4); }
    /* elfrelr */
    { unsigned char b[8]={1}; (void)b; uint64_t a[]={4096,11},o[4];size_t n;assert(mulib_elfrelr_decode(a,2,8,o,4,&n)&&n==3&&o[2]==4120); }
    /* elfcompress */
    { unsigned char b[8]={1}; (void)b; unsigned char a[12]={1,0,0,0,8,0,0,0,4};mulib_bincursor c={a,12,0};uint64_t s,k;assert(mulib_elfcompress_header(&c,32,0,&s,&k)&&s==8&&k==4); }
    /* coffreloc */
    { unsigned char b[8]={1}; (void)b; unsigned char a[10]={2,0,0,0,3,0,0,0,4};mulib_bincursor c={a,10,0};uint32_t o,s;uint16_t t;assert(mulib_coffreloc_read(&c,&o,&s,&t)&&o==2&&s==3&&t==4); }
    /* coffsymbol */
    { unsigned char b[8]={1}; (void)b; unsigned char a[18]={65};char s[9];assert(mulib_coffsymbol_name(a,18,NULL,0,s,9)&&!strcmp(s,"A")); }
    /* coffbigobj */
    { unsigned char b[8]={1}; (void)b; unsigned char a[56]={0,0,255,255,2,0};unsigned char id[]={0xc7,0xa1,0xba,0xd1,0xee,0xba,0xa9,0x4b,0xaf,0x20,0xfa,0xf6,0x6a,0xa4,0xdc,0xb8};memcpy(a+12,id,16);a[44]=3;uint32_t n;assert(mulib_coffbigobj_sections(a,56,&n)&&n==3); }
    /* pebuilder */
    { unsigned char b[8]={1}; (void)b; uint64_t r,v;assert(mulib_pebuilder_extent(4097,513,512,4096,&r,&v)&&r==1024&&v==8192); }
    /* peimports */
    { unsigned char b[8]={1}; (void)b; uint16_t i;assert(mulib_peimports_ordinal(0x80000007u,32,&i)&&i==7); }
    /* peexports */
    { unsigned char b[8]={1}; (void)b; uint32_t x;assert(mulib_peexports_resolve(10,4,2,&x)&&x==12); }
    /* macholoadcmd */
    { unsigned char b[8]={1}; (void)b; unsigned char a[]={2,0,0,0,8,0,0,0};mulib_bincursor c={a,8,0};mulib_binview v;uint32_t k;assert(mulib_macholoadcmd_next(&c,0,&k,&v)&&k==2&&v.n==8); }
    /* machoreloc */
    { unsigned char b[8]={1}; (void)b; mulib_machoreloc r;assert(mulib_machoreloc_decode(4,0x0d000002,&r)&&r.symbol==2&&r.width==4&&r.external); }
    /* machofat */
    { unsigned char b[8]={1}; (void)b; unsigned char a[32]={0xca,0xfe,0xba,0xbe,0,0,0,1};a[19]=28;a[23]=4;mulib_binview v;assert(mulib_machofat_slice(a,32,0,&v)&&v.n==4); }
    /* wasmobj */
    { unsigned char b[8]={1}; (void)b; unsigned char a[]={1,2,4,5};mulib_bincursor c={a,4,0};mulib_binview v;unsigned id;assert(mulib_wasmobj_next(&c,&id,&v)&&id==1&&v.n==2); }
    /* ar */
    { unsigned char b[8]={1}; (void)b; unsigned char a[70]={0};memcpy(a,"!<arch>\n",8);assert(mulib_ar_header(a+8,60,"x/",1));mulib_bincursor c={a,70,0};mulib_binview v;char name[17];assert(mulib_ar_next(&c,&v,name)&&v.n==1&&!strcmp(name,"x/")); }
    /* arthin */
    { unsigned char b[8]={1}; (void)b; assert(mulib_arthin_path("dir/x.o")&&!mulib_arthin_path("../x.o")); }
    /* arindex */
    { unsigned char b[8]={1}; (void)b; unsigned char a[]={0,0,0,1,0,0,0,68,120,0};uint32_t o;assert(mulib_arindex_find(a,10,"x",&o)&&o==68); }
    /* ranlib */
    { unsigned char b[8]={1}; (void)b; unsigned char a[32];const char *s[]={"x"};uint32_t o[]={68},v;size_t n;assert(mulib_ranlib_write(a,32,s,o,1,&n)&&mulib_arindex_find(a,n,"x",&v)&&v==68); }
    /* arselect */
    { unsigned char b[8]={1}; (void)b; size_t a[]={1,0},i;unsigned char u[]={1,1},s[]={0,1};assert(mulib_arselect_choose(a,u,s,2,2,&i)&&i==0); }
    /* libgroup */
    { unsigned char b[8]={1}; (void)b; int n=2;assert(mulib_libgroup_resolve(step,&n,4)&&n==0); }
    /* libresolve */
    { unsigned char b[8]={1}; (void)b; char a[32];assert(mulib_libresolve_name("foo",1,a,32)&&!strcmp(a,"libfoo.so")); }
    /* soname */
    { unsigned char b[8]={1}; (void)b; assert(mulib_soname_match("liba.so","liba.so.1.2")&&!mulib_soname_match("liba.so","liba.so.debug")); }
    /* implib */
    { unsigned char b[8]={1}; (void)b; unsigned char a[24]={0,0,255,255};a[12]=4;a[20]=120;a[22]=121;mulib_binview x,y;assert(mulib_implib_parse(a,24,&x,&y)&&x.n==1&&y.n==1); }
    /* libdeps */
    { unsigned char b[8]={1}; (void)b; mulib_objedge e={0,1};unsigned char r[]={1,0};assert(mulib_libdeps_closure(2,&e,1,r)&&r[1]); }
    /* linklayout */
    { unsigned char b[8]={1}; (void)b; mulib_binlayout a={4,16,0};uint64_t e;assert(mulib_linklayout_plan(&a,1,1,32,&e)&&e==20); }
    /* linkregion */
    { unsigned char b[8]={1}; (void)b; mulib_linkregion r={4096,32,1};uint64_t a;assert(mulib_linkregion_alloc(&r,8,8,&a)&&a==4104); }
    /* linkaddress */
    { unsigned char b[8]={1}; (void)b; uint64_t v;assert(mulib_linkaddress_translate(0x1004,0x1000,0x2000,16,&v)&&v==0x2004); }
    /* linkexpr */
    { unsigned char b[8]={1}; (void)b; uint64_t v;assert(mulib_linkexpr_eval(43,2,3,&v)&&v==5&&!mulib_linkexpr_eval(43,UINT64_MAX,1,&v)); }
    /* linkwildcard */
    { unsigned char b[8]={1}; (void)b; assert(mulib_linkwildcard_match(".text.*",".text.foo")&&!mulib_linkwildcard_match(".text.*",".data")); }
    /* linkorder */
    { unsigned char b[8]={1}; (void)b; int p[]={2,1,1};size_t a[3];assert(mulib_linkorder_stable(a,p,3)&&a[0]==1&&a[1]==2); }
    /* linkconstraints */
    { unsigned char b[8]={1}; (void)b; assert(mulib_linkconstraints_check(16,8,8,0,24)&&!mulib_linkconstraints_check(17,8,8,0,32)); }
    /* linkoverlay */
    { unsigned char b[8]={1}; (void)b; uint64_t a[]={4,8},l[2],m;assert(mulib_linkoverlay_layout(a,2,10,l,&m)&&l[1]==14&&m==8); }
    /* linkmap */
    { unsigned char b[8]={1}; (void)b; FILE *f=tmpfile();assert(f&&mulib_linkmap_entry(f,".text",16,4));fclose(f); }
    /* linkassert */
    { unsigned char b[8]={1}; (void)b; assert(mulib_linkassert_check(1,"ok",NULL,NULL)&&!mulib_linkassert_check(0,"bad",NULL,NULL)); }
    /* got */
    { unsigned char b[8]={1}; (void)b; size_t a[]={SIZE_MAX},n=0,o;assert(mulib_got_slot(a,1,0,8,&n,&o)&&o==0&&mulib_got_slot(a,1,0,8,&n,&o)&&n==8); }
    /* plt */
    { unsigned char b[8]={1}; (void)b; assert(mulib_plt_amd64(b,8,100,120)&&b[0]==255&&b[2]==14); }
    /* dynsym */
    { unsigned char b[8]={1}; (void)b; unsigned char a[24];assert(mulib_dynsym_encode(a,24,1,18,0,2,42,4)&&a[4]==18&&a[8]==42); }
    /* dynreloc */
    { unsigned char b[8]={1}; (void)b; unsigned char a[24];assert(mulib_dynreloc_encode(a,24,16,2,8,-4)&&a[8]==8&&a[12]==2&&a[16]==252); }
    /* lazybind */
    { unsigned char b[8]={1}; (void)b; uintptr_t s=0;assert(mulib_lazybind_resolve(&s,"x",resolver,NULL)&&s==42); }
    /* linktls */
    { unsigned char b[8]={1}; (void)b; mulib_binlayout a[]={{3,1,0},{1,8,0}};uint64_t n;assert(mulib_linktls_layout(a,2,&n)&&n==9); }
    /* tlsdesc */
    { unsigned char b[8]={1}; (void)b; unsigned char a[16];assert(mulib_tlsdesc_encode(a,16,1,42)&&a[8]==42); }
    /* ifunc */
    { unsigned char b[8]={1}; (void)b; uintptr_t t;assert(mulib_ifunc_resolve(ifresolver,NULL,&t)&&t==42); }
    /* initarray */
    { unsigned char b[8]={1}; (void)b; void (*f[])(void)={increment,increment};counter=0;assert(mulib_initarray_run(f,2,0)&&counter==2); }
    /* relro */
    { unsigned char b[8]={1}; (void)b; uint64_t s,e;assert(mulib_relro_range(1,8193,4096,&s,&e)&&s==4096&&e==8192); }
    /* comdat */
    { unsigned char b[8]={1}; (void)b; const char *a[]={"x","x","y"};unsigned char k[3];assert(mulib_comdat_select(a,3,k)&&k[0]&&!k[1]&&k[2]); }
    /* sectiongc */
    { unsigned char b[8]={1}; (void)b; mulib_objedge e={0,1};unsigned char a[]={1,0,0};assert(mulib_sectiongc_mark(3,&e,1,a)&&a[1]&&!a[2]); }
    /* icf */
    { unsigned char b[8]={1}; (void)b; mulib_binview v={b,8};assert(mulib_icf_equal(v,v)); }
    /* constmerge */
    { unsigned char b[8]={1}; (void)b; size_t i;assert(mulib_constmerge_find(b,8,b,2,2,&i)&&i==0); }
    /* stringmerge */
    { unsigned char b[8]={1}; (void)b; size_t i;assert(mulib_stringmerge_find("hello",6,"llo",&i)&&i==2); }
    /* relax */
    { unsigned char b[8]={1}; (void)b; int n=2;assert(mulib_relax_run(step,&n,4)&&n==0); }
    /* branchrange */
    { unsigned char b[8]={1}; (void)b; assert(mulib_branchrange_fits(0,12,26,2)&&!mulib_branchrange_fits(0,3,26,2)); }
    /* thunk */
    { unsigned char b[8]={1}; (void)b; unsigned char a[14];assert(mulib_thunk_amd64(a,14,42)&&a[6]==42); }
    /* veneer */
    { unsigned char b[8]={1}; (void)b; unsigned char a[16];assert(mulib_veneer_aarch64(a,16,40)&&a[8]==40&&a[3]==0x58); }
    /* lto */
    { unsigned char b[8]={1}; (void)b; mulib_lto a={1,NULL,lto_callback};assert(mulib_lto_run(&a,NULL,0,NULL)); }
    /* dwarf */
    { unsigned char b[8]={1}; (void)b; unsigned char a[]={2,0,0,0,4,0};mulib_bincursor c={a,6,0};mulib_binview v;unsigned w;assert(mulib_dwarf_unit(&c,0,&v,&w)&&v.n==2&&w==4); }
    /* dwarfdie */
    { unsigned char b[8]={1}; (void)b; mulib_bincursor c={b,8,0};uint64_t x;assert(mulib_dwarfdie_code(&c,&x)&&x==1&&c.i==1); }
    /* dwarfabbrev */
    { unsigned char b[8]={1}; (void)b; unsigned char a[]={1,17,1};mulib_bincursor c={a,3,0};uint64_t x,y;unsigned z;assert(mulib_dwarfabbrev_header(&c,&x,&y,&z)&&y==17&&z==1); }
    /* dwarfline */
    { unsigned char b[8]={1}; (void)b; uint64_t a=100;int64_t l=3;assert(mulib_dwarfline_special(30,13,14,1,-5,&a,&l)&&a==101&&l==1); }
    /* dwarfexpr */
    { unsigned char b[8]={1}; (void)b; unsigned char a[]={0x33,0x34,0x22,0x9f};uint64_t v;assert(mulib_dwarfexpr_eval(a,4,&v)&&v==7); }
    /* dwarfrange */
    { unsigned char b[8]={1}; (void)b; mulib_dwarfrange a[]={{10,20}};size_t i;assert(mulib_dwarfrange_find(a,1,19,&i)&&!mulib_dwarfrange_find(a,1,20,&i)); }
    /* ehframe */
    { unsigned char b[8]={1}; (void)b; unsigned char a[]={4,0,0,0,0,0,0,0};mulib_bincursor c={a,8,0};int k;mulib_binview v;assert(mulib_ehframe_record(&c,0,&k,&v)&&k==1); }
    /* cfi */
    { unsigned char b[8]={1}; (void)b; uint64_t pc=10;assert(mulib_cfi_advance(0x43,2,&pc)&&pc==16); }
    /* unwind */
    { unsigned char b[8]={1}; (void)b; uint64_t a[2];size_t n;assert(mulib_unwind_walk(8,8,readframe,NULL,a,2,&n)&&n==1&&a[0]==42); }
    /* codeview */
    { unsigned char b[8]={1}; (void)b; unsigned char a[]={3,0,1,16,42};mulib_bincursor c={a,5,0};uint16_t k;mulib_binview v;assert(mulib_codeview_next(&c,&k,&v)&&k==4097&&v.n==1); }
    /* linkdigest */
    { unsigned char b[8]={1}; (void)b; assert(mulib_linkdigest_digest((const unsigned char *)"a",1)==UINT64_C(0xaf63dc4c8601ec8c)); }
    /* linkcache */
    { unsigned char b[8]={1}; (void)b; mulib_binview a={b,8};assert(mulib_linkcache_equal(a,a,mulib_linkdigest_digest(b,8))); }
    /* linkdirty */
    { unsigned char b[8]={1}; (void)b; mulib_objedge e={1,0};unsigned char a[]={0,1};assert(mulib_linkdirty_propagate(2,&e,1,a)&&a[0]); }
    /* linkslots */
    { unsigned char b[8]={1}; (void)b; assert(mulib_linkslots_fit(16,16,8,8)&&!mulib_linkslots_fit(16,16,17,8)); }
    /* linkdelta */
    { unsigned char b[8]={1}; (void)b; unsigned char a[]={0,0,0},z[]={0,1,1};size_t c=0,o,n;assert(mulib_linkdelta_next(a,z,3,&c,&o,&n)&&o==1&&n==2); }
    /* linkparallel */
    { unsigned char b[8]={1}; (void)b; size_t a,z;assert(mulib_linkparallel_partition(10,3,1,&a,&z)&&a==4&&z==7); }
    /* jitlink */
    { unsigned char b[8]={1}; (void)b; assert(mulib_jitlink_patch(b,8,0,100,2,120,-4)&&b[0]==16); }
    /* jitmemory */
    { unsigned char b[8]={1}; (void)b; unsigned state=1;assert(mulib_jitmemory_transition(&state,2,protect,NULL)&&state==2&&!mulib_jitmemory_transition(&state,2,protect,NULL)); }
    /* jitsymbol */
    { unsigned char b[8]={1}; (void)b; mulib_jitsymbol a={"x",42};uintptr_t v;assert(mulib_jitsymbol_find(&a,1,"x",&v)&&v==42); }
    /* linkplugin */
    { unsigned char b[8]={1}; (void)b; mulib_objmodel m={{1,62,64,0},NULL,0,NULL,0,NULL,0};mulib_linkplugin p={1,NULL,link_callback};assert(mulib_linkplugin_invoke(&p,&m,NULL)); }
    {
        unsigned char image[4096], code[]={0xe8,0,0,0,0,0xc3}, data[]={42,0,0,0};
        mulib_objsection secs[]={{".text",code,sizeof code,sizeof code,16,6},{".data",data,4,4,4,3}};
        mulib_objsymbol syms[]={{"entry",0,0,6,3,0},{"external",SIZE_MAX,0,0,0,0}};
        mulib_objreloc rel={0,1,1,2,-4};
        mulib_objmodel m={{1,62,64,0},secs,2,syms,2,&rel,1};
        size_t used=0;unsigned machine=0;
        assert(mulib_elf64_write(&m,image,sizeof image,&used)&&mulib_elf64_header(image,used,&machine)&&machine==62);
        if(argc==3){FILE *f=fopen(argv[1],"wb");assert(f&&fwrite(image,1,used,f)==used&&!fclose(f));}
        m.target.machine=3;m.target.bits=32;
        assert(mulib_elf32_write(&m,image,sizeof image,&used)&&mulib_elf32_header(image,used,&machine)&&machine==3);
        if(argc==3){FILE *f=fopen(argv[2],"wb");assert(f&&fwrite(image,1,used,f)==used&&!fclose(f));}
        memset(image,0x55,sizeof image);
        assert(!mulib_elf32_write(&m,image,12,&used)&&image[0]==0x55);
    }
    puts("120 binary toolchain kernel checks passed");
    return 0;
}
