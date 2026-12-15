#include "objchain.h"
#include <inttypes.h>
#include <string.h>
static void hex(FILE *out,const void *data,size_t n) {
    const unsigned char *p=data;
    if(!n) fputc('-',out);
    for(size_t i=0;i<n;++i) fprintf(out,"%02x",(unsigned)p[i]);
}
int oc_sexp_write(FILE *out,const OcObject *o) {
    if((!o->machine || o->machine==EM_X86_64) && !o->elf_flags)
        fputs("(objchain 1\n",out);
    else
        fprintf(out,"(objchain 2 %s %" PRIu32 "\n",oc_target_name(o->machine),o->elf_flags);
    for(size_t i=0;i<o->ns;++i) {
        const OcSection *s=o->sec+i;
        fprintf(out," (section %u %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " ",
                s->type,s->flags,s->align,s->size,s->entsize);
        hex(out,s->name,strlen(s->name)); fputc(' ',out);
        hex(out,s->b.p,s->b.n); fputs(")\n",out);
    }
    for(size_t i=0;i<o->ny;++i) {
        const OcSymbol *s=o->sym+i;
        fprintf(out," (symbol %u %" PRIu64 " %" PRIu64 " %u %u ",
                s->section,s->value,s->size,(unsigned)s->info,(unsigned)s->vis);
        hex(out,s->name,strlen(s->name)); fputs(")\n",out);
    }
    for(size_t i=0;i<o->nr;++i) {
        const OcReloc *r=o->rel+i;
        fprintf(out," (reloc %u %u %u %" PRIu64 " %" PRId64 ")\n",
                r->section,r->symbol,r->type,r->offset,r->addend);
    }
    fputs(")\n",out); return ferror(out)?-1:0;
}
