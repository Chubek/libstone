#include "objchain.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* The emitter uses the DWARF 4 encodings directly, independently of libdw. */
enum {
    DW_TAG_compile_unit=0x11,
    DW_AT_name=0x03, DW_AT_stmt_list=0x10, DW_AT_low_pc=0x11,
    DW_AT_high_pc=0x12, DW_AT_producer=0x25,
    DW_FORM_addr=0x01, DW_FORM_data4=0x06, DW_FORM_string=0x08, DW_FORM_sec_offset=0x17,
    DW_LNS_copy=1, DW_LNS_advance_pc=2, DW_LNS_advance_line=3,
    DW_LNS_set_file=4, DW_LNS_set_column=5,
    DW_LNE_end_sequence=1, DW_LNE_set_address=2
};

int oc_dwarf_loc(OcDwarfBuilder *d,const OcObject *o,uint32_t section,uint64_t offset,
                 const char *path,uint32_t line,uint32_t column,OcError *e)
{
    const uint64_t code_flags=SHF_ALLOC|SHF_EXECINSTR;
    if(section>=o->ns || o->sec[section].type!=SHT_PROGBITS ||
       (o->sec[section].flags&code_flags)!=code_flags || offset>o->sec[section].size)
        return oc_error(e,"DWARF location requires an allocated executable PROGBITS section");
    if(!path || !*path || !line || line>INT_MAX || column>INT_MAX)
        return oc_error(e,"invalid DWARF source path, line, or column");
    void *locations=oc_reserve(d->locations,&d->location_capacity,d->location_count+1,
                               sizeof *d->locations,e);
    if(!locations) return -1;
    d->locations=locations;
    uint32_t file;
    if(!oc_find(&d->file_index,path,&file)) {
        size_t length=strlen(path)+1;
        if(length>4096 || length>OC_MAX-d->file_bytes)
            return oc_error(e,"DWARF source path limit exceeded");
        void *files=oc_reserve(d->files,&d->file_capacity,d->file_count+1,sizeof *d->files,e);
        if(!files) return -1;
        d->files=files;
        char *copy=oc_string(path,e);
        if(!copy) return -1;
        file=(uint32_t)d->file_count;
        if(oc_index(&d->file_index,copy,file,e)) { free(copy); return -1; }
        d->files[d->file_count++]=copy;
        d->file_bytes+=length;
    }
    size_t order=d->location_count;
    d->locations[d->location_count++]=(OcDwarfLocation){section,file,line,column,offset,order};
    return 0;
}

void oc_dwarf_free(OcDwarfBuilder *d)
{
    for(size_t i=0;i<d->file_count;++i) free(d->files[i]);
    free(d->files);
    free(d->file_index.p);
    free(d->locations);
    *d=(OcDwarfBuilder){0};
}

static int location_order(const void *left,const void *right)
{
    const OcDwarfLocation *a=left,*b=right;
    if(a->section!=b->section) return a->section<b->section?-1:1;
    if(a->offset!=b->offset) return a->offset<b->offset?-1:1;
    return (a->order>b->order)-(a->order<b->order);
}

static int replaced(const OcDwarfLocation *loc,const OcDwarfLocation *end)
{
    return loc+1!=end && loc->offset==loc[1].offset;
}

static void set_u32(OcBytes *bytes,size_t offset,uint32_t value)
{
    for(unsigned i=0;i<4;++i)
        bytes->p[offset+i]=(unsigned char)(value>>(8*i));
}

static int uleb(OcBytes *bytes,unsigned char opcode,uint64_t value,OcError *e)
{
    unsigned char data[11]={opcode};
    size_t n=1;
    do {
        unsigned char digit=value&0x7f;
        value>>=7;
        data[n++]=digit|(value?0x80:0);
    } while(value);
    return oc_add(bytes,data,n,e);
}

static int advance_line(OcBytes *bytes,int64_t delta,OcError *e)
{
    unsigned char data[11]={DW_LNS_advance_line};
    size_t n=1;
    for(;;) {
        unsigned char digit=(unsigned char)delta&0x7f;
        /* Divide rounding toward -infinity to sign-extend the next group. */
        int64_t next=delta/128-(delta<0 && delta%128!=0);
        int last=(next==0 && !(digit&0x40)) || (next==-1 && (digit&0x40));
        data[n++]=digit|(last?0:0x80);
        if(last) return oc_add(bytes,data,n,e);
        delta=next;
    }
}

static int section_symbol(OcObject *o,uint32_t section,uint32_t *id,OcError *e)
{
    OcSymbol symbol={.name="",.section=section,.info=ELF64_ST_INFO(STB_LOCAL,STT_SECTION)};
    return oc_symbol(o,symbol,id,e);
}

static int line_unit(OcBytes *bytes,const OcDwarfBuilder *d,uint32_t *files,
                     const OcDwarfLocation *first,const OcDwarfLocation *end,
                     uint64_t extent,size_t *address,OcError *e)
{
    static const unsigned char header[]={
        0,0,0,0, 4,0, 0,0,0,0,      /* unit length, version, header length */
        1,1,1,                      /* min instruction size, max ops, default is_stmt */
        (unsigned char)-5,14,13,     /* line base, line range, first special opcode */
        0,1,1,1,1,0,0,0,1,0,0,1,   /* standard opcode operand counts */
        0                            /* empty include-directory table */
    };
    static const unsigned char set_address[]={0,9,DW_LNE_set_address,0,0,0,0,0,0,0,0};
    static const unsigned char end_sequence[]={0,1,DW_LNE_end_sequence};
    const unsigned char copy=DW_LNS_copy;
    size_t start=bytes->n;
    if(oc_add(bytes,header,sizeof header,e)) return -1;
    uint32_t file_count=0;
    for(const OcDwarfLocation *loc=first;loc!=end;++loc) {
        if(replaced(loc,end) || files[loc->file]) continue;
        files[loc->file]=++file_count;
        const char *path=d->files[loc->file];
        if(oc_add(bytes,path,strlen(path)+1,e) || oc_add(bytes,NULL,3,e)) return -1;
    }
    if(oc_add(bytes,NULL,1,e)) return -1; /* end of file table */
    set_u32(bytes,start+6,(uint32_t)(bytes->n-start-10));

    *address=bytes->n+3; /* payload of DW_LNE_set_address */
    if(oc_add(bytes,set_address,sizeof set_address,e)) return -1;
    uint64_t pc=first->offset;
    uint32_t file=1,line=1,column=0;
    for(const OcDwarfLocation *loc=first;loc!=end;++loc) {
        if(replaced(loc,end)) continue;
        uint32_t next_file=files[loc->file];
        if((loc->offset!=pc && uleb(bytes,DW_LNS_advance_pc,loc->offset-pc,e)) ||
           (next_file!=file && uleb(bytes,DW_LNS_set_file,next_file,e)) ||
           (loc->line!=line && advance_line(bytes,(int64_t)loc->line-line,e)) ||
           (loc->column!=column && uleb(bytes,DW_LNS_set_column,loc->column,e)) ||
           oc_add(bytes,&copy,1,e))
            return -1;
        pc=loc->offset;
        file=next_file;
        line=loc->line;
        column=loc->column;
    }
    if(uleb(bytes,DW_LNS_advance_pc,extent-pc,e) ||
       oc_add(bytes,end_sequence,sizeof end_sequence,e)) return -1;
    set_u32(bytes,start,(uint32_t)(bytes->n-start-4));
    for(const OcDwarfLocation *loc=first;loc!=end;++loc) files[loc->file]=0;
    return 0;
}

static int info_unit(OcBytes *bytes,const char *path,uint32_t span,size_t *stmt,OcError *e)
{
    static const unsigned char header[]={0,0,0,0,4,0,0,0,0,0,8,1};
    static const char producer[]="ObjChain";
    size_t start=bytes->n;
    if(oc_add(bytes,header,sizeof header,e) || oc_add(bytes,path,strlen(path)+1,e) ||
       oc_add(bytes,producer,sizeof producer,e)) return -1;
    *stmt=bytes->n;
    if(oc_add(bytes,NULL,16,e)) return -1; /* stmt_list, low_pc, high_pc */
    set_u32(bytes,*stmt+12,span);
    set_u32(bytes,start,(uint32_t)(bytes->n-start-4));
    return 0;
}

int oc_dwarf_emit(OcDwarfBuilder *d,OcObject *o,OcError *e)
{
    static const unsigned char abbrev[]={
        1,DW_TAG_compile_unit,0,  /* abbreviation code, tag, no children */
        DW_AT_name,DW_FORM_string, DW_AT_producer,DW_FORM_string,
        DW_AT_stmt_list,DW_FORM_sec_offset, DW_AT_low_pc,DW_FORM_addr,
        DW_AT_high_pc,DW_FORM_data4, 0,0,0
    };
    if(!d->location_count) return 0;
    for(size_t i=0;i<o->ns;++i) {
        const char *name=o->sec[i].name;
        if(!strcmp(name,".debug_abbrev") || !strcmp(name,".debug_info") || !strcmp(name,".debug_line"))
            return oc_error(e,"DWARF annotations conflict with an existing %s section",name);
    }
    for(size_t i=0;i<d->location_count;++i) {
        const OcDwarfLocation *loc=d->locations+i;
        if(loc->section>=o->ns || loc->offset>=o->sec[loc->section].size)
            return oc_error(e,"DWARF location does not cover any code bytes");
    }
    uint32_t abs32,abs64;
    if(oc_target_reloc_code(o->machine,"ABS32",&abs32) ||
       oc_target_reloc_code(o->machine,"ABS64",&abs64))
        return oc_error(e,"DWARF annotations require 32- and 64-bit absolute relocations");

    uint32_t *files=calloc(d->file_count,sizeof *files);
    if(!files) return oc_error(e,"out of memory");
    qsort(d->locations,d->location_count,sizeof *d->locations,location_order);

    /* Checkpoint the logical object so a failed materialization leaves it usable. */
    size_t sections=o->ns,symbols=o->ny,relocations=o->nr,contents=o->contents_total,names=o->name_total;
    OcBytes lines={0},info={0};
    uint32_t abbrev_id,line_id,info_id,abbrev_symbol,line_symbol;
    int rc=-1;
    if(oc_section(o,".debug_abbrev",SHT_PROGBITS,0,1,&abbrev_id,e) ||
       oc_section(o,".debug_info",SHT_PROGBITS,0,1,&info_id,e) ||
       oc_section(o,".debug_line",SHT_PROGBITS,0,1,&line_id,e) ||
       section_symbol(o,abbrev_id,&abbrev_symbol,e) || section_symbol(o,line_id,&line_symbol,e))
        goto done;
    const OcDwarfLocation *limit=d->locations+d->location_count;
    for(const OcDwarfLocation *first=d->locations;first!=limit;) {
        const OcDwarfLocation *end=first+1;
        while(end!=limit && end->section==first->section) ++end;
        while(replaced(first,end)) ++first;
        const uint64_t extent=o->sec[first->section].size;
        const size_t line_start=lines.n,info_start=info.n;
        size_t address,stmt;
        uint32_t code_symbol;
        if(line_unit(&lines,d,files,first,end,extent,&address,e) ||
           info_unit(&info,d->files[first->file],(uint32_t)(extent-first->offset),&stmt,e) ||
           section_symbol(o,first->section,&code_symbol,e) ||
           oc_reloc(o,(OcReloc){line_id,code_symbol,abs64,address,(int64_t)first->offset},e) ||
           oc_reloc(o,(OcReloc){info_id,abbrev_symbol,abs32,info_start+6,0},e) ||
           oc_reloc(o,(OcReloc){info_id,line_symbol,abs32,stmt,(int64_t)line_start},e) ||
           oc_reloc(o,(OcReloc){info_id,code_symbol,abs64,stmt+4,(int64_t)first->offset},e))
            goto done;
        first=end;
    }
    if(oc_contents(o,abbrev_id,abbrev,sizeof abbrev,e) ||
       oc_contents(o,info_id,info.p,info.n,e) || oc_contents(o,line_id,lines.p,lines.n,e)) goto done;
    rc=0;
done:
    if(rc) {
        while(o->ns>sections) {
            OcSection *section=o->sec+--o->ns;
            free(section->name);
            free(section->b.p);
        }
        while(o->ny>symbols) free(o->sym[--o->ny].name);
        o->nr=relocations;
        o->contents_total=contents;
        o->name_total=names;
    }
    free(info.p);
    free(lines.p);
    free(files);
    return rc;
}
