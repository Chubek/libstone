/* Native compiler-produced ELF fixture; only inspect bytes, never execute. */
#define MULIB_IMPL_ENDIAN
#define MULIB_IMPL_ELF
#include "mulib-elf.h"
#include "mulib-elfdynsymview.h"
#include "mulib-elfhashlookup.h"
#include "mulib-elfloadplan.h"
#include "mulib-elfrela.h"
#include "mulib-linktlsimage.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    const unsigned char *sym,*strings;
    size_t sym_size,str_size;
    unsigned bits;
    int be;
    const char *name;
} lookup;
static int match(void *ctx,size_t i)
{
    lookup *v=(lookup *)ctx;
    mulib_elf_symbol_t symbol;
    if(!mulib_elfdynsymview_get(v->sym,v->sym_size,v->bits,v->be,i,&symbol)) return -1;
    return mulib_elfdynsymview_name(v->strings,v->str_size,&symbol,v->name);
}
static size_t file_offset(const mulib_elfloadplan_span *s,size_t n,uint64_t addr,uint64_t size)
{
    uint64_t off;
    assert(mulib_elfloadplan_file(s,n,addr,size,&off)&&off<=SIZE_MAX);
    return (size_t)off;
}
/* Maximum contiguous file-backed span at given virtual address. */
static size_t file_available(const mulib_elfloadplan_span *s,size_t n,uint64_t addr)
{
    for(size_t i=0;i<n;++i)
        if(addr>=s[i].address&&addr-s[i].address<s[i].filesz)
            return (size_t)(s[i].filesz-(addr-s[i].address));
    return 0;
}
int main(int argc,char **argv)
{
    assert(argc==2);
    FILE *f=fopen(argv[1],"rb"); assert(f);
    assert(!fseek(f,0,SEEK_END));
    long length=ftell(f); assert(length>0);
    assert(!fseek(f,0,SEEK_SET));
    size_t n=(size_t)length;
    unsigned char *bytes=(unsigned char *)malloc(n); assert(bytes);
    assert(fread(bytes,1,n,f)==n); assert(!fclose(f));
    mulib_elf_t elf;
    assert(!mulib_elf_open(&elf,bytes,n));
    /* Delete section table location/count from ELF header, independently of
       whether the compiler emitted sections. The loader reads segments. */
    if(elf.bits==64) { memset(bytes+40,0,8); memset(bytes+60,0,4); }
    else { memset(bytes+32,0,4); memset(bytes+48,0,4); }
    assert(!mulib_elf_open(&elf,bytes,n)&&elf.shnum==0);
    mulib_elfloadplan_span spans[32]; size_t ns=0;
    mulib_elf_program_t dyn={0,0,0,0,0,0,0,0},tls={0,0,0,0,0,0,0,0};
    for(size_t i=0;i<elf.phnum;++i) {
        mulib_elf_program_t p; assert(!mulib_elf_program(&elf,i,&p));
        if(p.type==1) {
            assert(ns<32&&mulib_elfloadplan_segment(p,n,0,4096,&spans[ns])); ++ns;
        } else if(p.type==2) dyn=p;
        else if(p.type==7) tls=p;
    }
    assert(ns&&dyn.filesz&&tls.filesz&&tls.memsz>=tls.filesz);
    mulib_elfdyntab table;
    int be=!elf.little_endian;
    assert(mulib_elfdyntab_open(&table,bytes+(size_t)dyn.offset,(size_t)dyn.filesz,elf.bits,be));
    uint64_t str,sym,strsz,syment,hash,gnu,needed;
    assert(mulib_elfdyntab_find(&table,5,0,&str));
    assert(mulib_elfdyntab_find(&table,6,0,&sym));
    assert(mulib_elfdyntab_find(&table,10,0,&strsz));
    assert(mulib_elfdyntab_find(&table,11,0,&syment));
    assert(syment==(elf.bits==64?24u:16u));
    assert(mulib_elfdyntab_find(&table,4,0,&hash));
    assert(mulib_elfdyntab_find(&table,UINT64_C(0x6ffffef5),0,&gnu));
    assert(mulib_elfdyntab_find(&table,1,0,&needed));
    size_t so=file_offset(spans,ns,str,strsz),ho=file_offset(spans,ns,hash,8);
    size_t go=file_offset(spans,ns,gnu,16);
    size_t gn=file_available(spans,ns,gnu),hn=file_available(spans,ns,hash),symbols;
    assert(mulib_elfhashlookup_gnu_count(bytes+go,gn,elf.bits,be,&symbols));
    assert(symbols==mulib_elfhashlookup_word(bytes+ho+4,4,be));
    assert(symbols<=SIZE_MAX/(size_t)syment);
    size_t symn=symbols*(size_t)syment;
    size_t symoff=file_offset(spans,ns,sym,symn);
    const char *soname; size_t len;
    assert(mulib_elfdyntab_string(bytes+so,(size_t)strsz,needed,&soname,&len)&&len);
    lookup v={bytes+symoff,bytes+so,symn,(size_t)strsz,elf.bits,be,"stone_fixture"};
    size_t a,b;
    assert(mulib_elfhashlookup_sysv(bytes+ho,hn,be,v.name,symbols,match,&v,&a)==1);
    assert(mulib_elfhashlookup_gnu_find(bytes+go,gn,elf.bits,be,v.name,symbols,match,&v,&b)==1&&a==b);
    v.name="stone_fixture_tls";
    assert(mulib_elfhashlookup_sysv(bytes+ho,hn,be,v.name,symbols,match,&v,&a)==1);
    assert(mulib_elfhashlookup_gnu_find(bytes+go,gn,elf.bits,be,v.name,symbols,match,&v,&b)==1&&a==b);
    mulib_elf_symbol_t ts;
    assert(mulib_elfdynsymview_get(v.sym,v.sym_size,elf.bits,be,a,&ts)&&(ts.info&15u)==6&&ts.size==sizeof(int));
    assert(ts.value<=tls.filesz&&ts.size<=tls.filesz-ts.value);
    mulib_linktlslayout_module module={tls.memsz,tls.filesz,tls.alignment?tls.alignment:1,0};
    module.residue=tls.vaddr%module.align;
    mulib_linktlslayout_slot slot; mulib_linktlslayout layout;
    mulib_linktlsimage_template template_data={bytes+(size_t)tls.offset,(size_t)tls.filesz};
    assert(mulib_linktlslayout_plan(&module,1,MULIB_LINKTLSLAYOUT_II,16,8,&slot,&layout));
    assert(layout.size<=SIZE_MAX);
    unsigned char *image=(unsigned char *)calloc(1,(size_t)layout.size); assert(image);
    assert(mulib_linktlsimage_init(image,(size_t)layout.size,&module,&slot,&template_data,1));
    assert(mulib_elfhashlookup_word(image+(size_t)(slot.offset+ts.value),(unsigned)ts.size,be)==37);
    free(image);
    /* Observe one native runtime relocation table without using sections. */
    uint64_t reloc,relocsz;
    int rela=mulib_elfdyntab_find(&table,7,0,&reloc);
    assert(rela?mulib_elfdyntab_find(&table,8,0,&relocsz):
        (mulib_elfdyntab_find(&table,17,0,&reloc)&&mulib_elfdyntab_find(&table,18,0,&relocsz)));
    size_t step=(elf.bits/8)*(2+(size_t)rela);
    assert(relocsz&&relocsz%step==0);
    size_t ro=file_offset(spans,ns,reloc,relocsz);
    for(size_t i=0;i<relocsz/step;++i) {
        mulib_elfrela r;
        assert(mulib_elfrela_get(bytes+ro,(size_t)relocsz,elf.bits,be,rela,i,&r));
        assert(r.symbol<symbols);
    }
    printf("native ELF%d with no section headers: %zu LOAD spans, %zu symbols, dependency %s, TLS template and relocations OK\n",
        (int)elf.bits,ns,symbols,soname);
    free(bytes);
    return 0;
}
