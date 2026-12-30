#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mulib-asmlex.h"
#include "mulib-asmexpr.h"
#include "mulib-asmstring.h"
#include "mulib-asmlocal.h"
#include "mulib-asmdata.h"
#include "mulib-asmbranchplan.h"
#include "mulib-elfexecwrite.h"
#include "mulib-linkcommon.h"
#include "mulib-linkinitorder.h"
#include "mulib-elfdyntab.h"
#include "mulib-elfdynsymview.h"
#include "mulib-elfhashlookup.h"
#include "mulib-elfloadplan.h"
#include "mulib-elfloadimage.h"
#include "mulib-elfauxv.h"
#include "mulib-elfrela.h"
#include "mulib-elfloadreloc.h"
#include "mulib-elfrelrapply.h"
#include "mulib-elfscope.h"
#include "mulib-elfsymlookup.h"
#include "mulib-linktlslayout.h"
#include "mulib-linktlsimage.h"
#include "mulib-linkdtv.h"

static void put(unsigned char *p,unsigned width,uint64_t v,int be)
{
    for(unsigned j=0;j<width;++j) p[be?width-1-j:j]=(unsigned char)(v>>(8*j));
}
static uint64_t get(const unsigned char *p,unsigned width,int be)
{
    return mulib_elfhashlookup_word(p,width,be);
}

static void test_assembly(void)
{
    const char source[]="  .L0: mov r1, #42 ; comment\r\n.ascii \"hi\\n\"\n// end";
    mulib_asmlex l={source,sizeof(source)-1,0,MULIB_ASMLEX_SEMI_COMMENT|MULIB_ASMLEX_SLASH_COMMENT};
    enum mulib_asmlex_kind expected[]={MULIB_ASMLEX_NAME,MULIB_ASMLEX_PUNCT,MULIB_ASMLEX_NAME,
        MULIB_ASMLEX_NAME,MULIB_ASMLEX_PUNCT,MULIB_ASMLEX_PUNCT,MULIB_ASMLEX_NUMBER,
        MULIB_ASMLEX_NEWLINE,MULIB_ASMLEX_NAME,MULIB_ASMLEX_STRING,MULIB_ASMLEX_NEWLINE,MULIB_ASMLEX_END};
    mulib_asmlex_token tok;
    for(size_t i=0;i<sizeof(expected)/sizeof(*expected);++i) {
        assert(mulib_asmlex_next(&l,&tok)==expected[i]);
        assert(tok.offset<=l.size&&tok.size<=l.size-tok.offset);
        if(i==7) assert(tok.size==2);
    }
    l.source="\"unfinished\n"; l.size=strlen(l.source); l.offset=0;
    assert(mulib_asmlex_next(&l,&tok)==MULIB_ASMLEX_ERROR);
    assert(mulib_asmlex_next(&l,&tok)==MULIB_ASMLEX_NEWLINE);
    mulib_asmexpr e;
    const char *x="  .L0 - 0x10 ";
    assert(mulib_asmexpr_parse(x,strlen(x),&e)&&e.symbol_offset==2&&e.symbol_size==3&&e.addend==-16);
    x="-9223372036854775808";
    assert(mulib_asmexpr_parse(x,strlen(x),&e)&&!e.symbol_size&&e.addend==INT64_MIN);
    x="9223372036854775808"; assert(!mulib_asmexpr_parse(x,strlen(x),&e));
    x="foo+bar"; assert(!mulib_asmexpr_parse(x,strlen(x),&e));
    x="foo 12"; assert(!mulib_asmexpr_parse(x,strlen(x),&e));
    x="0b102"; assert(!mulib_asmexpr_parse(x,strlen(x),&e));
    uint64_t u=0;
    assert(mulib_asmexpr_uint("0xffffffffffffffff",18,UINT64_MAX,&u)&&u==UINT64_MAX);
    assert(!mulib_asmexpr_uint("256",3,255,&u));
    unsigned char buf[16]; memset(buf,0xCC,sizeof(buf));
    size_t count=0;
    x="\"A\\x00\\n\\\\\"";
    assert(mulib_asmstring_decode(x,strlen(x),NULL,0,&count)&&count==4);
    assert(!mulib_asmstring_decode(x,strlen(x),buf,3,&count)&&buf[0]==0xCC);
    assert(mulib_asmstring_decode(x,strlen(x),buf,sizeof(buf),&count)&&!memcmp(buf,"A\0\n\\",4));
    x="\"\\xA\""; assert(!mulib_asmstring_decode(x,strlen(x),buf,sizeof(buf),&count));
    mulib_asmlocal_label labels[]={{1,0,10,0x10},{1,0,11,0x10},{1,1,13,0x80},{1,0,15,0x20}};
    assert(mulib_asmlocal_find(labels,4,1,0,12,1,&u)&&u==0x20);
    assert(mulib_asmlocal_find(labels,4,1,0,12,0,&u)&&u==0x10);
    assert(!mulib_asmlocal_find(labels,4,1,0,15,1,&u));
    count=0;
    assert(mulib_asmdata_repeat(buf,sizeof(buf),&count,0x1234,2,2,1,0));
    assert(count==4&&!memcmp(buf,"\x12\x34\x12\x34",4));
    assert(mulib_asmdata_repeat(buf,sizeof(buf),&count,UINT64_MAX,1,1,0,1)&&buf[4]==255);
    assert(!mulib_asmdata_repeat(buf,sizeof(buf),&count,256,1,1,0,0)&&count==5);
    assert(!mulib_asmdata_repeat(buf,sizeof(buf),&count,1,8,SIZE_MAX,0,0)&&count==5);
    assert(mulib_asmdata_org(buf,sizeof(buf),&count,8,0x90)&&buf[7]==0x90);
    assert(!mulib_asmdata_org(buf,sizeof(buf),&count,7,0));
}
static void test_branches_and_headers(void)
{
    mulib_asmbranchplan_fragment fragments[]={
        {1,2,5,2,8,32,0}, {1,128,0,SIZE_MAX,0,0,0}, {16,2,5,0,8,32,0}};
    mulib_asmbranchplan_slot slots[3]; uint64_t end;
    assert(mulib_asmbranchplan_run(fragments,3,0,slots,&end));
    assert(slots[0].expanded&&slots[2].expanded&&slots[2].address%16==0&&end==149);
    fragments[0].long_bits=8;
    assert(!mulib_asmbranchplan_run(fragments,3,0,slots,&end));
    unsigned char file[256]; memset(file,0xcc,sizeof(file));
    mulib_elf_program_t ph={1,5,0,0x400000,0x400000,sizeof(file),sizeof(file),4096};
    assert(mulib_elfexecwrite_headers(file,sizeof(file),64,0,62,2,0,0x400080,4096,&ph,1));
    assert(!memcmp(file,"\177ELF",4)&&file[4]==2&&get(file+24,8,0)==0x400080);
    assert(get(file+64,4,0)==1&&get(file+72,8,0)==0&&file[128]==0xcc);
    assert(!mulib_elfexecwrite_headers(file,sizeof(file),64,0,62,2,0,0x500000,4096,&ph,1));
    assert(get(file+24,8,0)==0x400080);
    assert(mulib_elfexecwrite_headers(file,sizeof(file),32,1,3,2,0,0x400080,4096,&ph,1));
    assert(file[4]==1&&file[5]==2&&get(file+24,4,1)==0x400080&&get(file+52,4,1)==1);
}
static void test_link(void)
{
    mulib_objedge edges[]={{0,1},{0,2},{1,3},{2,3}};
    unsigned char seen[4]; size_t scope[4],count,roots[]={0};
    mulib_linkinitorder_frame stack[4];
    assert(mulib_elfscope_bfs(4,edges,4,roots,1,seen,scope,&count)&&count==4);
    for(size_t i=0;i<4;++i) assert(scope[i]==i);
    assert(mulib_linkinitorder_plan(4,edges,4,seen,stack,scope,&count)&&count==0);
    assert(scope[0]==3&&scope[1]==1&&scope[2]==2&&scope[3]==0);
    edges[3].from=3; edges[3].to=0;
    assert(mulib_linkinitorder_plan(4,edges,4,seen,stack,scope,&count)&&count==1);
    edges[3].to=4;
    assert(!mulib_linkinitorder_plan(4,edges,4,seen,stack,scope,&count));
    assert(!mulib_elfscope_bfs(4,edges,4,roots,1,seen,scope,&count));

    mulib_linkcommon_decl d[]={{"x",4,4,0},{"y",3,1,0},{"x",8,16,0},{"z",9,4,1},{"z",16,8,0}};
    mulib_linkcommon_slot slots[5]; uint64_t end;
    assert(mulib_linkcommon_plan(d,5,1,100,slots,&end));
    assert(slots[0].address==16&&slots[0].size==8&&slots[2].representative==0);
    assert(slots[1].address==24&&slots[3].overridden&&slots[4].overridden&&end==27);
    assert(!mulib_linkcommon_plan(d,5,1,23,slots,&end));
    assert(!mulib_linkcommon_plan(d,5,UINT64_MAX-2,UINT64_MAX,slots,&end));

    mulib_elfsymlookup_candidate c[]={
        {"f","V1",0,10,2,0,2,1,1},{"f","V1",1,20,1,0,2,1,1},
        {"f","V2",2,30,1,3,2,1,0},{"f","V1",3,40,1,2,2,1,1},
        {"tls",NULL,1,50,1,0,6,1,1}};
    size_t s[]={0,1,2,3},idx;
    assert(mulib_elfsymlookup_find(c,5,s,4,3,"f",NULL,2,0,&idx)==1&&idx==0);
    assert(mulib_elfsymlookup_find(c,5,s,4,3,"f",NULL,2,1,&idx)==1&&idx==1);
    assert(mulib_elfsymlookup_find(c,5,s,4,2,"f","V2",2,0,&idx)==1&&idx==2);
    assert(mulib_elfsymlookup_find(c,5,s,4,0,"f","V3",2,0,&idx)==0);
    assert(mulib_elfsymlookup_find(c,5,s,4,0,"tls",NULL,0,0,&idx)==0);
    assert(mulib_elfsymlookup_find(c,5,s,4,0,"tls",NULL,6,0,&idx)==1&&idx==4);
}
static int match_index(void *ctx,size_t i) { return i==*(size_t *)ctx; }

static void test_dynamic(void)
{
    unsigned char data[64]={0};
    mulib_elfdyntab tab;
    mulib_elfdyntab_entry entry;
    uint64_t v;
    put(data,8,1,0); put(data+8,8,1,0);
    put(data+16,8,1,0); put(data+24,8,7,0);
    assert(mulib_elfdyntab_open(&tab,data,48,64,0)&&tab.count==2);
    assert(mulib_elfdyntab_get(&tab,1,&entry)&&entry.value==7);
    assert(mulib_elfdyntab_find(&tab,1,1,&v)&&v==7);
    assert(!mulib_elfdyntab_open(&tab,data,32,64,0));
    memset(data,0,sizeof(data)); put(data,4,1,1); put(data+4,4,0xfedcba98,1);
    assert(mulib_elfdyntab_open(&tab,data,16,32,1));
    assert(mulib_elfdyntab_find(&tab,1,0,&v)&&v==UINT32_C(0xfedcba98));
    const unsigned char str[]="\0foo\0bar";
    const char *name; size_t len;
    assert(mulib_elfdyntab_string(str,sizeof(str),1,&name,&len)&&len==3&&!strcmp(name,"foo"));
    assert(!mulib_elfdyntab_string(str,sizeof(str)-1,5,&name,&len));
    mulib_elf_symbol_t symbol;
    memset(data,0,sizeof(data)); put(data,4,1,0); data[4]=0x12; put(data+6,2,3,0);
    put(data+8,8,0x400,0); put(data+16,8,5,0);
    assert(mulib_elfdynsymview_get(data,24,64,0,0,&symbol)&&symbol.value==0x400&&symbol.size==5);
    assert(mulib_elfdynsymview_name(str,sizeof(str),&symbol,"foo"));
    assert(!mulib_elfdynsymview_get(data,23,64,0,0,&symbol));
    memset(data,0,sizeof(data)); put(data,4,5,1); put(data+4,4,0x1234,1);
    put(data+8,4,12,1); data[12]=0x11; put(data+14,2,1,1);
    assert(mulib_elfdynsymview_get(data,16,32,1,0,&symbol)&&symbol.value==0x1234&&symbol.name==5);

    /* SysV: one bucket, three symbols, 1 -> 2 -> 0. */
    memset(data,0,sizeof(data)); put(data,4,1,0); put(data+4,4,3,0);
    put(data+8,4,1,0); put(data+16,4,2,0);
    size_t wanted=2,index=0;
    assert(mulib_elfhashlookup_sysv(data,24,0,"foo",3,match_index,&wanted,&index)==1&&index==2);
    wanted=3;
    assert(mulib_elfhashlookup_sysv(data,24,0,"foo",3,match_index,&wanted,&index)==0);
    put(data+20,4,1,0);
    assert(mulib_elfhashlookup_sysv(data,24,0,"foo",3,match_index,&wanted,&index)==-1);
    assert(mulib_elfhashlookup_sysv(data,23,0,"foo",3,match_index,&wanted,&index)==-1);

    /* GNU one bucket, one bloom word and two same-hash candidates. */
    memset(data,0,sizeof(data)); put(data,4,1,0); put(data+4,4,1,0);
    put(data+8,4,1,0); put(data+12,4,5,0);
    uint32_t hash=mulib_gnuhash_hash("foo");
    put(data+16,8,(UINT64_C(1)<<(hash%64))|(UINT64_C(1)<<((hash>>5)%64)),0);
    put(data+24,4,1,0); put(data+28,4,hash&~1u,0); put(data+32,4,hash|1u,0);
    assert(mulib_elfhashlookup_gnu_count(data,36,64,0,&len)&&len==3);
    wanted=2;
    assert(mulib_elfhashlookup_gnu_find(data,36,64,0,"foo",3,match_index,&wanted,&index)==1&&index==2);
    wanted=3;
    assert(mulib_elfhashlookup_gnu_find(data,36,64,0,"foo",3,match_index,&wanted,&index)==0);
    assert(mulib_elfhashlookup_gnu_find(data,35,64,0,"foo",3,match_index,&wanted,&index)==-1);
    put(data+32,4,hash&~1u,0);
    assert(!mulib_elfhashlookup_gnu_count(data,36,64,0,&len));
    assert(mulib_elfhashlookup_gnu_find(data,36,64,0,"foo",3,match_index,&wanted,&index)==-1);

    mulib_elfrela r;
    memset(data,0,sizeof(data)); put(data,8,0x100,0); put(data+8,8,(UINT64_C(4)<<32)|8,0); put(data+16,8,UINT64_MAX,0);
    assert(mulib_elfrela_get(data,24,64,0,1,0,&r)&&r.symbol==4&&r.type==8&&r.addend==-1);
    assert(!mulib_elfrela_get(data,23,64,0,1,0,&r));
    put(data,4,0x1234,1); put(data+4,4,(3u<<8)|2,1); put(data+8,4,0x80000000u,1);
    assert(mulib_elfrela_get(data,12,32,1,1,0,&r)&&r.symbol==3&&r.type==2&&r.addend==INT32_MIN);
    assert(mulib_elfrela_get(data,8,32,1,0,0,&r)&&!r.explicit_addend&&r.addend==0);
}

static void test_mapping(void)
{
    mulib_elf_program_t p={1,5,0x10,0x1010,0,4,8,0x1000};
    mulib_elfloadplan_span spans[2];
    uint64_t a,b;
    assert(mulib_elfloadplan_segment(p,0x100,0x4000,0x1000,&spans[0]));
    assert(spans[0].address==0x5010&&spans[0].page_start==0x5000&&spans[0].page_end==0x6000);
    p.flags=6; p.offset=0x20; p.vaddr=0x2020; p.filesz=3; p.memsz=16;
    assert(mulib_elfloadplan_segment(p,0x100,0x4000,0x1000,&spans[1]));
    assert(mulib_elfloadplan_extent(spans,2,1,&a,&b)&&a==0x5000&&b==0x7000);
    assert(mulib_elfloadplan_file(spans,2,0x6021,2,&a)&&a==0x21);
    assert(!mulib_elfloadplan_file(spans,2,0x6022,2,&a));
    p.vaddr++;
    assert(!mulib_elfloadplan_segment(p,0x100,0x4000,0x1000,&spans[1]));
    unsigned char file[256], image[8192];
    for(size_t i=0;i<sizeof(file);++i) file[i]=(unsigned char)i;
    memset(image,0xcc,sizeof(image));
    assert(mulib_elfloadimage_copy(image,sizeof(image),0x5000,file,sizeof(file),spans,2));
    assert(image[0x10]==0x10&&image[0x13]==0x13&&image[0x14]==0&&image[0x18]==0xcc);
    assert(image[0x1020]==0x20&&image[0x1022]==0x22&&image[0x1023]==0&&image[0x102f]==0);
    spans[1].address=spans[0].address+1;
    image[0x10]=0xee;
    assert(!mulib_elfloadimage_copy(image,sizeof(image),0x5000,file,sizeof(file),spans,2)&&image[0x10]==0xee);
    spans[1]=spans[0]; assert(!mulib_elfloadplan_extent(spans,2,1,&a,&b));
    spans[0].flags=7; assert(!mulib_elfloadplan_extent(spans,1,1,&a,&b));

    uintptr_t words[]={2,11,22,0,33,0,9,0x1234,6,4096,0,0};
    mulib_elfauxv aux;
    uintptr_t value;
    assert(mulib_elfauxv_stack(words,12,&aux)&&aux.argc==2&&aux.envc==1&&aux.auxc==2);
    assert(mulib_elfauxv_find(&aux,9,&value)&&value==0x1234);
    assert(!mulib_elfauxv_stack(words,11,&aux));
    words[0]=UINTPTR_MAX; assert(!mulib_elfauxv_stack(words,12,&aux));
}

static void test_reloc_tls(void)
{
    unsigned char data[64]={0};
    mulib_elfrela r={0,0,8,-4,1};
    mulib_elfloadreloc_symbol sym={0x1000,3,8,(uint64_t)-32,1,0};
    assert(mulib_elfloadreloc_apply(data,8,62,0,r,0x5000,NULL)==1&&get(data,8,0)==0x4ffc);
    r.type=7; r.symbol=1;
    assert(mulib_elfloadreloc_apply(data,8,62,0,r,0,&sym)==1&&get(data,8,0)==0x1000);
    r.type=1;
    assert(mulib_elfloadreloc_apply(data,8,62,0,r,0,&sym)==1&&get(data,8,0)==0xffc);
    assert(mulib_elfloadreloc_apply(data,7,62,0,r,0,&sym)==0&&get(data,8,0)==0xffc);
    assert(mulib_elfloadreloc_apply(data,8,62,0,r,0,NULL)==-2);
    r.type=37; assert(mulib_elfloadreloc_apply(data,8,62,0,r,0,&sym)==-1);
    sym.tls=1; r.type=16;
    assert(mulib_elfloadreloc_apply(data,8,62,0,r,0,&sym)==1&&get(data,8,0)==3);
    r.type=18;
    assert(mulib_elfloadreloc_apply(data,8,62,0,r,0,&sym)==1&&get(data,8,0)==(uint64_t)-36);
    r.type=1029;
    assert(mulib_elfloadreloc_apply(data,8,183,1,r,0,&sym)==1&&get(data,8,1)==4);
    r.type=11;
    assert(mulib_elfloadreloc_apply(data,8,243,0,r,0,&sym)==1&&get(data,8,0)==(uint64_t)-36);
    memset(data,0,sizeof(data)); put(data+8,8,0x22,0); put(data+16,8,0x33,0); put(data+32,8,0x44,0);
    uint64_t words[]={0x108,UINT64_C(1)|UINT64_C(2)|UINT64_C(8)},scratch[8];
    assert(mulib_elfrelrapply_words(data,sizeof(data),0x100,0x1000,8,0,words,2,scratch,8));
    assert(get(data+8,8,0)==0x1022&&get(data+16,8,0)==0x1033&&get(data+32,8,0)==0x1044);
    uint64_t duplicate[]={0x108,0x108};
    assert(!mulib_elfrelrapply_offsets(data,sizeof(data),0x100,5,8,0,duplicate,2)&&get(data+8,8,0)==0x1022);
    uint64_t bad[]={0x108,0x140};
    assert(!mulib_elfrelrapply_offsets(data,sizeof(data),0x100,5,8,0,bad,2)&&get(data+8,8,0)==0x1022);

    mulib_linktlslayout_module modules[]={{8,3,8,0},{16,2,16,4},{0,0,4,0}};
    mulib_linktlslayout_slot slots[3];
    mulib_linktlslayout layout;
    unsigned char first[]={1,2,3},second[]={4,5},block[128];
    mulib_linktlsimage_template templates[]={{first,3},{second,2},{NULL,0}};
    for(int variant=1;variant<=2;++variant) {
        assert(mulib_linktlslayout_plan(modules,3,(enum mulib_linktlslayout_variant)variant,16,8,slots,&layout));
        assert(layout.alignment==16&&layout.size<=sizeof(block));
        assert(slots[0].offset%8==0&&slots[1].offset%16==4);
        for(size_t i=0;i<3;++i)
            assert((int64_t)slots[i].offset-(int64_t)layout.tp_offset==slots[i].tp_offset);
        memset(block,0xcc,sizeof(block));
        assert(mulib_linktlsimage_init(block,(size_t)layout.size,modules,slots,templates,3));
        assert(block[slots[0].offset]==1&&block[slots[0].offset+3]==0);
        assert(block[slots[1].offset]==4&&block[slots[1].offset+15]==0);
        assert(block[layout.tcb_offset]==0xcc);
        slots[1].offset=slots[0].offset+1;
        block[slots[0].offset]=9;
        assert(!mulib_linktlsimage_init(block,sizeof(block),modules,slots,templates,3)&&block[slots[0].offset]==9);
    }
    modules[0].memsz=UINT64_MAX;
    assert(!mulib_linktlslayout_plan(modules,3,MULIB_LINKTLSLAYOUT_II,16,8,slots,&layout));

    mulib_linkdtv_slot dtv[3]={{NULL,0,0},{NULL,0,0},{NULL,0,0}},old;
    void *addr;
    assert(mulib_linkdtv_exchange(dtv,3,1,10,first,3,&old)&&!old.block);
    assert(mulib_linkdtv_address(dtv,3,1,10,2,1,&addr)&&addr==first+2);
    assert(!mulib_linkdtv_address(dtv,3,1,10,2,2,&addr));
    assert(mulib_linkdtv_exchange(dtv,3,1,11,second,2,&old)&&old.block==first);
    assert(!mulib_linkdtv_address(dtv,3,1,10,0,1,&addr));
    assert(mulib_linkdtv_exchange(dtv,3,1,0,NULL,0,&old)&&old.block==second);
    assert(!mulib_linkdtv_address(dtv,3,1,11,0,1,&addr));
}

int main(void)
{
    test_assembly(); test_branches_and_headers(); test_link(); test_dynamic(); test_mapping(); test_reloc_tls();
    puts("assembler/linker/loader kernels: OK");
    return 0;
}
