#include "kernel_internal.h"
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

/* ET_REL links combine like sections but leave their relocations for the
 * final link. Preserve contributed section-symbol values by moving their
 * offsets into relocation addends against the output section symbol. */
int oc_kernel_partial(const char *path, const OcObject *in, OcError *error)
{
    OcObject out = {.machine = in->machine, .elf_flags = in->elf_flags};
    OcIndex names = {0};
    OcKernelPlacement *places = calloc(in->ns + 1, sizeof *places);
    char **keys = calloc(in->ns + 1, sizeof *keys);
    uint32_t *section_symbols = calloc(in->ns + 1, sizeof *section_symbols);
    uint32_t *symbols = calloc(in->ny + 1, sizeof *symbols);
    int rc = -1;
    if (!places || !keys || !section_symbols || !symbols) {
        oc_error(error, "out of memory");
        goto done;
    }

    for (size_t i = 0; i < in->ns; ++i) {
        const OcSection *src = &in->sec[i];
        size_t key_size = strlen(src->name) + 64;
        char *key = malloc(key_size);
        if (!key) {
            oc_error(error, "out of memory");
            goto done;
        }
        keys[i] = key;
        snprintf(key, key_size, "%" PRIx32 ":%" PRIx64 ":%" PRIx64 ":%s",
                 src->type, src->flags, src->entsize, src->name);

        uint32_t id;
        if (!oc_find(&names, key, &id)) {
            if (oc_section(&out, src->name, src->type, src->flags, src->align, &id, error) ||
                oc_index(&names, key, id, error))
                goto done;
            out.sec[id].entsize = src->entsize;
        }
        OcSection *dst = &out.sec[id];
        if (src->align > dst->align)
            dst->align = src->align;
        size_t padding = (size_t)((0 - dst->size) & (src->align - 1));
        if (oc_contents(&out, id, NULL, padding, error))
            goto done;
        places[i] = (OcKernelPlacement){id, dst->size};
        if (oc_contents(&out, id, src->b.p, (size_t)src->size, error))
            goto done;
    }

    for (size_t i = 0; i < in->ny; ++i) {
        OcSymbol sym = in->sym[i];
        if (sym.section < in->ns) {
            OcKernelPlacement place = places[sym.section];
            sym.section = place.section;
            if (ELF64_ST_TYPE(sym.info) == STT_SECTION &&
                ELF64_ST_BIND(sym.info) == STB_LOCAL) {
                uint32_t *section_symbol = &section_symbols[place.section];
                if (!*section_symbol) {
                    uint32_t id;
                    sym.value = 0;
                    if (oc_symbol(&out, sym, &id, error))
                        goto done;
                    *section_symbol = id + 1;
                }
                symbols[i] = *section_symbol - 1;
                continue;
            }
            sym.value += place.offset;
        }
        if (oc_symbol(&out, sym, &symbols[i], error))
            goto done;
    }

    for (size_t i = 0; i < in->nr; ++i) {
        OcReloc reloc = in->rel[i];
        OcKernelPlacement place = places[reloc.section];
        reloc.section = place.section;
        reloc.offset += place.offset;
        if (reloc.symbol != OC_UNDEF) {
            const OcSymbol *sym = &in->sym[reloc.symbol];
            if (sym->section < in->ns && ELF64_ST_TYPE(sym->info) == STT_SECTION &&
                ELF64_ST_BIND(sym->info) == STB_LOCAL) {
                uint64_t delta = places[sym->section].offset + sym->value;
                if (delta > INT64_MAX || reloc.addend > INT64_MAX - (int64_t)delta) {
                    oc_error(error, "section relocation addend out of range");
                    goto done;
                }
                reloc.addend += (int64_t)delta;
            }
            reloc.symbol = symbols[reloc.symbol];
        }
        if (oc_reloc(&out, reloc, error))
            goto done;
    }
    rc = oc_elf_write(path, &out, error);

done:
    if (keys)
        for (size_t i = 0; i < in->ns; ++i)
            free(keys[i]);
    free(keys);
    free(names.p);
    free(places);
    free(section_symbols);
    free(symbols);
    oc_free(&out);
    return rc;
}
