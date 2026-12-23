#include "objchain.h"
#include <inttypes.h>
int oc_dump(FILE *out,const OcObject *o) {
    fprintf(out,"ELF64 %s relocatable: %zu sections, %zu symbols, %zu relocations\n",
            oc_target_arch(o->machine),o->ns,o->ny,o->nr);
    for(size_t i=0;i<o->ns;++i) {
        const OcSection *s=o->sec+i;
        fprintf(out,"section %zu %s type=%u flags=%#" PRIx64 " size=%" PRIu64 " align=%" PRIu64 "\n",
                i,s->name,s->type,s->flags,s->size,s->align);
    }
    for(size_t i=0;i<o->ny;++i) {
        const OcSymbol *s=o->sym+i;
        fprintf(out,"symbol %zu %s bind=%u type=%u section=",i,s->name,
                (unsigned)ELF64_ST_BIND(s->info),(unsigned)ELF64_ST_TYPE(s->info));
        if(s->section==OC_UNDEF) fputs("UND",out);
        else if(s->section==OC_ABS) fputs("ABS",out);
        else if(s->section==OC_COMMON) fputs("COM",out);
        else fprintf(out,"%u",s->section);
        fprintf(out," value=%#" PRIx64 " size=%" PRIu64 "\n",s->value,s->size);
    }
    for(size_t i=0;i<o->nr;++i) {
        const OcReloc *r=o->rel+i;
        fprintf(out,"reloc %u:%#" PRIx64 " type=%u(%s) symbol=%u addend=%" PRId64 "\n",
                r->section,r->offset,r->type,oc_target_reloc_name(o->machine,r->type),
                r->symbol,r->addend);
    }
    return ferror(out)?-1:0;
}
