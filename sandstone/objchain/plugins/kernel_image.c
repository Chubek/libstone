#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "kernel_internal.h"
#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    uint32_t load, note;
    unsigned char *patched;
    OcBytes rela;
    size_t rela_index;
} ImageSection;

typedef struct {
    size_t index;
    uint32_t load;
    uint64_t lma;
} LoadMember;

static int aligned_offset(uint64_t start, uint64_t address, uint64_t align,
                          uint64_t *result, OcError *error) {
    uint64_t gap = (address - start) & (align - 1);
    if (gap > UINT64_MAX - start) {
        oc_error(error, "ELF file offset overflow");
        return -1;
    }
    *result = start + gap;
    return 0;
}

static int reserve_payload(Elf64_Shdr *sh, uint64_t *end, OcError *error) {
    if (aligned_offset(*end, 0, sh->sh_addralign, &sh->sh_offset, error)) return -1;
    if (sh->sh_type == SHT_NOBITS) return 0;
    if (sh->sh_size > UINT64_MAX - sh->sh_offset)
        return oc_error(error, "ELF section file range overflow");
    *end = sh->sh_offset + sh->sh_size;
    return 0;
}

static uint32_t section_permissions(const OcSection *section) {
    return PF_R | ((section->flags & SHF_WRITE) ? PF_W : 0u) |
           ((section->flags & SHF_EXECINSTR) ? PF_X : 0u);
}

static int member_order(const void *left, const void *right) {
    const LoadMember *a = left, *b = right;
    if (a->load != b->load) return a->load < b->load ? -1 : 1;
    if (a->lma != b->lma) return a->lma < b->lma ? -1 : 1;
    return (a->index > b->index) - (a->index < b->index);
}

static int assign_segments(const OcKernelLayout *layout, Elf64_Phdr *ph,
                           ImageSection *mapped, size_t *count, OcError *error) {
    *count = layout->segment_count;
    for (size_t i = 0; i < *count; ++i) {
        const OcKernelSegment *segment = layout->segments + i;
        switch (segment->type) {
        case PT_LOAD: case PT_NOTE: case PT_PHDR: case PT_GNU_STACK: case PT_NULL:
            break;
        default:
            return oc_error(error, "unsupported PHDR type %u", segment->type);
        }
        if (segment->type != PT_LOAD && (segment->filehdr || segment->phdrs))
            return oc_error(error, "FILEHDR and PHDRS require a PT_LOAD segment");
        ph[i].p_type = segment->type;
        if (segment->explicit_flags) ph[i].p_flags = segment->flags;
        else if (segment->type == PT_GNU_STACK) ph[i].p_flags = PF_R | PF_W;
        else if (segment->type == PT_PHDR) ph[i].p_flags = PF_R;
    }

    uint32_t load = OC_UNDEF;
    uint64_t bias = 0, previous_end = 0;
    for (size_t i = 0; i < layout->section_count; ++i) {
        const OcKernelSection *s = layout->sections + i;
        mapped[i].load = mapped[i].note = OC_UNDEF;
        if (layout->segment_count < 64 && s->segments >> layout->segment_count)
            return oc_error(error, "%s: unknown PHDR membership", s->section.name);
        uint32_t permissions = section_permissions(&s->section);
        if (layout->segment_count) {
            for (size_t j = 0; j < layout->segment_count; ++j) {
                if (!(s->segments & (UINT64_C(1) << j))) continue;
                if (!(s->section.flags & SHF_ALLOC))
                    return oc_error(error, "%s: non-allocated section in PHDR", s->section.name);
                uint32_t *slot;
                if (ph[j].p_type == PT_LOAD) slot = &mapped[i].load;
                else if (ph[j].p_type == PT_NOTE) slot = &mapped[i].note;
                else return oc_error(error, "%s: cannot place section in PHDR type %u",
                                     s->section.name, ph[j].p_type);
                if (*slot != OC_UNDEF)
                    return oc_error(error, "%s: multiple PHDRs of the same type", s->section.name);
                *slot = (uint32_t)j;
                if (!layout->segments[j].explicit_flags) ph[j].p_flags |= permissions;
            }
        } else if (s->section.flags & SHF_ALLOC) {
            uint64_t section_bias = s->vma - s->lma;
            if (load == OC_UNDEF || ph[load].p_flags != permissions ||
                bias != section_bias || s->lma < previous_end) {
                load = (uint32_t)(*count)++;
                ph[load].p_type = PT_LOAD;
                ph[load].p_flags = permissions;
                bias = section_bias;
            }
            mapped[i].load = load;
            previous_end = s->lma + s->section.size;
        }
        if (!layout->segment_count && (s->section.flags & SHF_ALLOC) &&
            s->section.type == SHT_NOTE && s->section.size) {
            mapped[i].note = (uint32_t)(*count)++;
            ph[mapped[i].note].p_type = PT_NOTE;
            ph[mapped[i].note].p_flags = PF_R;
        }
    }
    if (*count >= PN_XNUM) return oc_error(error, "too many ELF program headers");
    return 0;
}

static int place_load(const OcKernelLayout *layout, const LoadMember *members,
                      size_t count, const OcKernelSegment *definition,
                      Elf64_Shdr *sh, Elf64_Phdr *ph, uint64_t page,
                      uint64_t header_size, uint64_t *end, OcError *error) {
    ph->p_align = page;
    if (!count) {
        if (definition && (definition->filehdr || definition->phdrs))
            return oc_error(error, "header-bearing PT_LOAD has no sections");
        return 0;
    }
    for (size_t i = 0; i < count; ++i) {
        uint64_t align = sh[members[i].index + 1].sh_addralign;
        if (align > ph->p_align) ph->p_align = align;
    }
    const OcKernelSection *first = layout->sections + members[0].index;
    ph->p_vaddr = first->vma;
    ph->p_paddr = first->lma;
    if (definition && (definition->filehdr || definition->phdrs)) {
        uint64_t first_offset;
        if (*end != header_size)
            return oc_error(error, "header-bearing PT_LOAD must precede other file data");
        ph->p_offset = definition->filehdr ? 0 : sizeof(Elf64_Ehdr);
        if (aligned_offset(header_size, first->vma, ph->p_align, &first_offset, error))
            return -1;
        uint64_t gap = first_offset - ph->p_offset;
        if (gap > ph->p_vaddr || gap > ph->p_paddr)
            return oc_error(error, "PT_LOAD has no address space for ELF headers");
        ph->p_vaddr -= gap;
        ph->p_paddr -= gap;
        ph->p_filesz = ph->p_memsz = header_size - ph->p_offset;
    } else if (aligned_offset(*end, first->vma, ph->p_align, &ph->p_offset, error)) {
        return -1;
    }
    uint64_t previous_end = ph->p_paddr;
    for (size_t i = 0; i < count; ++i) {
        size_t id = members[i].index;
        const OcKernelSection *s = layout->sections + id;
        Elf64_Shdr *header = sh + id + 1;
        uint64_t relative = s->lma - ph->p_paddr;
        if (s->vma < ph->p_vaddr || s->vma - ph->p_vaddr != relative)
            return oc_error(error, "%s: PT_LOAD requires a consistent VMA/LMA delta",
                            s->section.name);
        if (s->section.size && s->lma < previous_end)
            return oc_error(error, "%s: overlapping sections in PT_LOAD", s->section.name);
        if (relative > UINT64_MAX - ph->p_offset)
            return oc_error(error, "%s: section offset overflow", s->section.name);
        header->sh_offset = ph->p_offset + relative;
        if (!s->section.size) continue;
        previous_end = s->lma + s->section.size;
        uint64_t limit = relative + s->section.size;
        if (limit > ph->p_memsz) ph->p_memsz = limit;
        if (s->section.type != SHT_NOBITS && limit > ph->p_filesz) ph->p_filesz = limit;
    }
    if (ph->p_filesz > UINT64_MAX - ph->p_offset)
        return oc_error(error, "PT_LOAD file range overflow");
    if (ph->p_filesz) *end = ph->p_offset + ph->p_filesz;
    return 0;
}

static int place_auxiliary(const OcKernelLayout *layout, const ImageSection *mapped,
                           const Elf64_Shdr *sh, Elf64_Phdr *ph, size_t count,
                           uint64_t header_size, OcError *error) {
    /* A note is usually covered by a PT_LOAD as well, so use its final file offset. */
    for (size_t i = 0; i < layout->section_count; ++i) {
        if (mapped[i].note == OC_UNDEF || !sh[i + 1].sh_size) continue;
        const OcKernelSection *s = layout->sections + i;
        const Elf64_Shdr *header = sh + i + 1;
        Elf64_Phdr *note = ph + mapped[i].note;
        if (header->sh_type != SHT_NOTE)
            return oc_error(error, "%s: PT_NOTE member is not a note section", s->section.name);
        if (!note->p_filesz) {
            note->p_offset = header->sh_offset;
            note->p_vaddr = s->vma;
            note->p_paddr = s->lma;
        }
        if (header->sh_offset < note->p_offset + note->p_filesz ||
            s->vma - note->p_vaddr != header->sh_offset - note->p_offset ||
            s->lma - note->p_paddr != header->sh_offset - note->p_offset)
            return oc_error(error, "%s: incompatible PT_NOTE placement", s->section.name);
        note->p_filesz = note->p_memsz = header->sh_offset - note->p_offset + header->sh_size;
        if (header->sh_addralign > note->p_align) note->p_align = header->sh_addralign;
    }
    for (size_t i = 0; i < count; ++i) {
        if (ph[i].p_type == PT_GNU_STACK) ph[i].p_align = 16;
        if (ph[i].p_type != PT_PHDR) continue;
        size_t j = 0;
        for (; j < count; ++j) {
            if (ph[j].p_type == PT_LOAD && ph[j].p_offset <= sizeof(Elf64_Ehdr) &&
                ph[j].p_filesz >= header_size - ph[j].p_offset) break;
        }
        if (j == count) return oc_error(error, "PT_PHDR is not covered by a PT_LOAD");
        uint64_t difference = sizeof(Elf64_Ehdr) - ph[j].p_offset;
        ph[i].p_offset = sizeof(Elf64_Ehdr);
        ph[i].p_vaddr = ph[j].p_vaddr + difference;
        ph[i].p_paddr = ph[j].p_paddr + difference;
        ph[i].p_filesz = ph[i].p_memsz = header_size - sizeof(Elf64_Ehdr);
        ph[i].p_align = 8;
    }
    return 0;
}

static int add_name(OcBytes *strings, const char *name, Elf64_Word *offset, OcError *error) {
    *offset = *name ? (Elf64_Word)strings->n : 0;
    return *name ? oc_add(strings, name, strlen(name) + 1, error) : 0;
}

static Elf64_Sym final_symbol(const OcKernelLayout *layout, const OcSymbol *symbol) {
    Elf64_Sym result = {
        .st_info = symbol->info, .st_other = symbol->vis, .st_size = symbol->size
    };
    if (symbol->section == OC_ABS) {
        result.st_shndx = SHN_ABS;
        result.st_value = symbol->value;
    } else if (symbol->section != OC_UNDEF) {
        OcKernelPlacement input = layout->inputs[symbol->section];
        if (input.section != OC_UNDEF) {
            result.st_shndx = (Elf64_Half)(input.section + 1);
            result.st_value = layout->sections[input.section].vma + input.offset + symbol->value;
        }
    }
    return result;
}

static int image_entry(const OcObject *object, const OcKernelLayout *layout,
                       const char *entry, uint64_t *address, OcError *error) {
    const OcSymbol *local = NULL;
    for (size_t i = 0; i < object->ny; ++i) {
        const OcSymbol *symbol = object->sym + i;
        if (strcmp(symbol->name, entry)) continue;
        Elf64_Sym resolved = final_symbol(layout, symbol);
        if (resolved.st_shndx == SHN_UNDEF) continue;
        if (ELF64_ST_BIND(symbol->info) == STB_LOCAL) {
            if (!local) local = symbol;
            continue;
        }
        *address = resolved.st_value;
        return 0;
    }
    if (local) {
        *address = final_symbol(layout, local).st_value;
        return 0;
    }
    if (*entry >= '0' && *entry <= '9') {
        char *end;
        errno = 0;
        uintmax_t value = strtoumax(entry, &end, 0);
        if (!errno && !*end && value <= UINT64_MAX) {
            *address = (uint64_t)value;
            return 0;
        }
    }
    return oc_error(error, "missing entry symbol %s", entry);
}

static int write_relocations(const OcObject *object, const OcKernelLayout *layout,
                             ImageSection *mapped, const uint32_t *ids,
                             int emit, OcError *error) {
    for (size_t i = 0; i < object->nr; ++i) {
        const OcReloc *rel = object->rel + i;
        OcKernelPlacement input = layout->inputs[rel->section];
        if (input.section == OC_UNDEF || rel->type == R_X86_64_NONE) continue;
        const OcKernelSection *target = layout->sections + input.section;
        ImageSection *image = mapped + input.section;
        const OcSymbol *symbol = rel->symbol == OC_UNDEF ? NULL : object->sym + rel->symbol;
        uint32_t type = rel->type;
        uint64_t value = 0;
        int discard = symbol && symbol->section < object->ns &&
                      layout->inputs[symbol->section].section == OC_UNDEF;
        if (discard && (target->section.flags & SHF_ALLOC))
            return oc_error(error, "%s: relocation to discarded symbol %s",
                            target->section.name, symbol->name);
        if (symbol && symbol->section == OC_UNDEF && ELF64_ST_BIND(symbol->info) != STB_WEAK)
            return oc_error(error, "%s: undefined symbol %s", target->section.name, symbol->name);
        if (symbol && !discard) value = final_symbol(layout, symbol).st_value;
        if (type == R_X86_64_SIZE32 || type == R_X86_64_SIZE64) {
            type = type == R_X86_64_SIZE32 ? R_X86_64_32 : R_X86_64_64;
            value = symbol ? symbol->size : 0;
        }
        int width = oc_width(type);
        uint64_t offset = input.offset + rel->offset;
        if (width < 0)
            return oc_error(error, "%s: unsupported x86-64 relocation %u",
                            target->section.name, rel->type);
        if (!oc_range(target->section.b.n, offset, (unsigned)width))
            return oc_error(error, "%s: relocation outside output bytes", target->section.name);
        if (!image->patched) {
            image->patched = malloc(target->section.b.n);
            if (!image->patched) return oc_error(error, "out of memory");
            memcpy(image->patched, target->section.b.p, target->section.b.n);
        }
        unsigned char *field = image->patched + offset;
        /* Debug references into explicitly discarded inputs have no final address. */
        if (discard) {
            memset(field, 0, (size_t)width);
            continue;
        }
        uint64_t address = target->vma + offset;
        if (oc_fix(field, (size_t)width, type, value, rel->addend, address, error)) return -1;
        Elf64_Rela entry = {.r_offset = address, .r_addend = rel->addend,
                            .r_info = ELF64_R_INFO(symbol ? ids[rel->symbol] : 0, rel->type)};
        if (emit && oc_add(&image->rela, &entry, sizeof entry, error)) return -1;
    }
    return 0;
}

static int write_at(FILE *file, uint64_t offset, const void *data, size_t size, OcError *error) {
    if (!size) return 0;
    if (offset > INT64_MAX || size > (uint64_t)INT64_MAX - offset ||
        (uint64_t)(off_t)offset != offset)
        return oc_error(error, "ELF output exceeds the host file offset limit");
    if (fseeko(file, (off_t)offset, SEEK_SET) || fwrite(data, 1, size, file) != size)
        return oc_error(error, "write kernel ELF: %s", strerror(errno));
    return 0;
}

static int finish_build_id(FILE *file, int fd, uint64_t size, uint64_t digest, OcError *error) {
    if (size > SIZE_MAX || !oc_range(size, digest, 20))
        return oc_error(error, "build ID is outside the ELF image");
    if (fflush(file)) return oc_error(error, "write kernel ELF: %s", strerror(errno));
    unsigned char *image = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (image == MAP_FAILED)
        return oc_error(error, "cannot map kernel ELF for build ID: %s", strerror(errno));
    oc_kernel_build_id(image, (size_t)size, (size_t)digest);
    if (munmap(image, (size_t)size))
        return oc_error(error, "cannot unmap kernel ELF: %s", strerror(errno));
    return 0;
}

int oc_kernel_write(const char *path, OcObject *object, OcKernelLayout *layout,
                    const char *entry, const OcKernelWriteOptions *options, OcError *error) {
    const OcKernelWriteOptions defaults = {.build_id_input = OC_UNDEF};
    if (!options) options = &defaults;
    const uint16_t endian = 1;
    if (!path || !*path || !object || !layout || !*(const unsigned char *)&endian ||
        object->machine != EM_X86_64)
        return oc_error(error, "kernel image requires little-endian ELF64 x86-64");
    uint64_t page = options->page_size ? options->page_size : 4096;
    const size_t count = layout->section_count;
    if (!oc_alignment(page) || !count || count >= SHN_LORESERVE - 3u ||
        !layout->sections || (object->ns && !layout->inputs) ||
        layout->segment_count > 64 || (layout->segment_count && !layout->segments))
        return oc_error(error, "invalid x86-64 kernel image layout");
    if (oc_check(object, error)) return -1;
    for (size_t i = 0; i < object->ns; ++i) {
        OcKernelPlacement input = layout->inputs[i];
        if (input.section != OC_UNDEF &&
            (input.section >= count || !oc_range(layout->sections[input.section].section.size,
                                                 input.offset, object->sec[i].size)))
            return oc_error(error, "invalid output placement for %s", object->sec[i].name);
    }
    for (size_t i = 0; i < object->ny; ++i)
        if (object->sym[i].section == OC_COMMON)
            return oc_error(error, "layout did not allocate common symbol %s", object->sym[i].name);

    size_t ph_capacity = layout->segment_count ? layout->segment_count : 2 * count;
    Elf64_Phdr *ph = calloc(ph_capacity, sizeof *ph);
    Elf64_Shdr *sh = calloc(2 * count + 4, sizeof *sh);
    ImageSection *mapped = calloc(count, sizeof *mapped);
    LoadMember *members = calloc(count, sizeof *members);
    uint32_t *ids = calloc(object->ny + 1, sizeof *ids);
    unsigned char *used = NULL;
    OcBytes shstrings = {0}, symbols = {0}, strings = {0};
    int rc = -1;
    char *temp = NULL;
    FILE *file = NULL;
    if (!ph || !sh || !mapped || !members || !ids) {
        oc_error(error, "out of memory");
        goto done;
    }

    if (oc_add(&shstrings, NULL, 1, error) || oc_add(&strings, NULL, 1, error) ||
        oc_add(&symbols, NULL, sizeof(Elf64_Sym), error)) goto done;
    for (size_t i = 0; i < count; ++i) {
        const OcKernelSection *placed = layout->sections + i;
        const OcSection *s = &placed->section;
        if (!s->name || !*s->name || !oc_alignment(s->align) || placed->vma % s->align ||
            !oc_range(UINT64_MAX, placed->vma, s->size) ||
            !oc_range(UINT64_MAX, placed->lma, s->size) ||
            (s->type == SHT_NOBITS ? s->b.n != 0 : s->b.n != s->size || (s->size && !s->b.p)) ||
            s->flags & (SHF_GROUP | SHF_LINK_ORDER | SHF_INFO_LINK)) {
            oc_error(error, "invalid kernel output section %s", s->name ? s->name : "");
            goto done;
        }
        sh[i + 1] = (Elf64_Shdr){
            .sh_type = s->type, .sh_flags = s->flags, .sh_addr = placed->vma,
            .sh_addralign = s->align, .sh_size = s->size, .sh_entsize = s->entsize
        };
        if (add_name(&shstrings, s->name, &sh[i + 1].sh_name, error)) goto done;
    }
    size_t ph_count, n_members = 0;
    if (assign_segments(layout, ph, mapped, &ph_count, error)) goto done;
    for (size_t i = 0; i < count; ++i)
        if (mapped[i].load != OC_UNDEF)
            members[n_members++] = (LoadMember){i, mapped[i].load, layout->sections[i].lma};
    qsort(members, n_members, sizeof *members, member_order);
    uint64_t header_size = sizeof(Elf64_Ehdr) + ph_count * sizeof *ph;
    uint64_t file_end = header_size;
    size_t next = 0;
    for (size_t i = 0; i < ph_count; ++i) {
        if (ph[i].p_type != PT_LOAD) continue;
        size_t start = next;
        while (next < n_members && members[next].load == i) ++next;
        const OcKernelSegment *definition = layout->segment_count ? layout->segments + i : NULL;
        if (place_load(layout, members + start, next - start, definition, sh, ph + i, page,
                       header_size, &file_end, error)) goto done;
    }
    for (size_t i = 0; i < count; ++i)
        if (mapped[i].load == OC_UNDEF && reserve_payload(sh + i + 1, &file_end, error)) goto done;
    if (place_auxiliary(layout, mapped, sh, ph, ph_count, header_size, error)) goto done;

    if (options->emit_relocs && options->discard_local_labels) {
        used = calloc(object->ny + 1, 1);
        if (!used) { oc_error(error, "out of memory"); goto done; }
        for (size_t i = 0; i < object->nr; ++i) {
            const OcReloc *rel = object->rel + i;
            if (rel->symbol != OC_UNDEF && rel->type != R_X86_64_NONE &&
                layout->inputs[rel->section].section != OC_UNDEF) used[rel->symbol] = 1;
        }
    }
    uint32_t first_global = 1;
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i < object->ny; ++i) {
            const OcSymbol *s = object->sym + i;
            if ((ELF64_ST_BIND(s->info) != STB_LOCAL) != pass) continue;
            if (!pass && options->discard_local_labels && !strncmp(s->name, ".L", 2) &&
                (!used || !used[i])) continue;
            Elf64_Sym symbol = final_symbol(layout, s);
            if (s->section != OC_UNDEF && symbol.st_shndx == SHN_UNDEF) continue;
            if (s->section == OC_ABS && layout->symbol_sections &&
                layout->symbol_sections[i] < count) {
                /* The script's value is already final; only its ELF section changes. */
                symbol.st_shndx = (Elf64_Half)(layout->symbol_sections[i] + 1);
            }
            ids[i] = (uint32_t)(symbols.n / sizeof symbol);
            if (add_name(&strings, s->name, &symbol.st_name, error) ||
                oc_add(&symbols, &symbol, sizeof symbol, error)) goto done;
        }
        if (pass == 0) first_global = (uint32_t)(symbols.n / sizeof(Elf64_Sym));
    }
    if (write_relocations(object, layout, mapped, ids, options->emit_relocs, error)) goto done;

    size_t n_sh = count + 1;
    for (size_t i = 0; i < count; ++i) {
        if (!mapped[i].rela.n) continue;
        if (n_sh >= SHN_LORESERVE - 3u) {
            oc_error(error, "too many ELF sections"); goto done;
        }
        mapped[i].rela_index = n_sh;
        Elf64_Shdr *rela = sh + n_sh++;
        *rela = (Elf64_Shdr){
            .sh_type = SHT_RELA, .sh_flags = SHF_INFO_LINK, .sh_info = (Elf64_Word)(i + 1),
            .sh_size = mapped[i].rela.n, .sh_addralign = 8, .sh_entsize = sizeof(Elf64_Rela),
            .sh_name = (Elf64_Word)shstrings.n
        };
        const char *name = layout->sections[i].section.name;
        if (oc_add(&shstrings, ".rela", 5, error) ||
            oc_add(&shstrings, name, strlen(name) + 1, error) ||
            reserve_payload(rela, &file_end, error)) goto done;
    }
    size_t sym = n_sh++, str = n_sh++, shstr = n_sh++;
    for (size_t i = count + 1; i < sym; ++i) sh[i].sh_link = (Elf64_Word)sym;
    sh[sym] = (Elf64_Shdr){
        .sh_type = SHT_SYMTAB, .sh_link = (Elf64_Word)str, .sh_info = first_global,
        .sh_size = symbols.n, .sh_addralign = 8, .sh_entsize = sizeof(Elf64_Sym)
    };
    sh[str] = (Elf64_Shdr){.sh_type = SHT_STRTAB, .sh_size = strings.n, .sh_addralign = 1};
    sh[shstr] = (Elf64_Shdr){.sh_type = SHT_STRTAB, .sh_addralign = 1};
    if (add_name(&shstrings, ".symtab", &sh[sym].sh_name, error) ||
        add_name(&shstrings, ".strtab", &sh[str].sh_name, error) ||
        add_name(&shstrings, ".shstrtab", &sh[shstr].sh_name, error)) goto done;
    sh[shstr].sh_size = shstrings.n;
    for (size_t i = sym; i < n_sh; ++i)
        if (reserve_payload(sh + i, &file_end, error)) goto done;

    Elf64_Ehdr elf = {
        .e_ident = {ELFMAG0, ELFMAG1, ELFMAG2, ELFMAG3, ELFCLASS64, ELFDATA2LSB, EV_CURRENT},
        .e_type = ET_EXEC, .e_machine = EM_X86_64, .e_version = EV_CURRENT,
        .e_phoff = ph_count ? sizeof(Elf64_Ehdr) : 0, .e_flags = object->elf_flags,
        .e_ehsize = sizeof(Elf64_Ehdr), .e_phentsize = sizeof(Elf64_Phdr),
        .e_phnum = (Elf64_Half)ph_count, .e_shentsize = sizeof(Elf64_Shdr),
        .e_shnum = (Elf64_Half)n_sh, .e_shstrndx = (Elf64_Half)shstr
    };
    if (aligned_offset(file_end, 0, 8, &elf.e_shoff, error)) goto done;
    if (!entry || !*entry) entry = layout->entry;
    if (entry && *entry) {
        if (image_entry(object, layout, entry, &elf.e_entry, error)) goto done;
    } else {
        for (size_t i = 1; i <= count; ++i) {
            if ((sh[i].sh_flags & (SHF_ALLOC | SHF_EXECINSTR)) != (SHF_ALLOC | SHF_EXECINSTR))
                continue;
            elf.e_entry = sh[i].sh_addr;
            break;
        }
    }

    size_t path_len = strlen(path);
    if (path_len > 4096) { oc_error(error, "output path too long"); goto done; }
    temp = malloc(path_len + sizeof ".objchain.XXXXXX");
    if (!temp) { oc_error(error, "out of memory"); goto done; }
    snprintf(temp, path_len + sizeof ".objchain.XXXXXX", "%s.objchain.XXXXXX", path);
    int fd = mkstemp(temp);
    if (fd < 0) {
        oc_error(error, "%s: %s", path, strerror(errno));
        free(temp);
        temp = NULL;
        goto done;
    }
    file = fdopen(fd, "wb");
    if (!file) {
        oc_error(error, "%s: %s", path, strerror(errno));
        close(fd);
        goto done;
    }
    if (write_at(file, 0, &elf, sizeof elf, error) ||
        write_at(file, elf.e_phoff, ph, ph_count * sizeof *ph, error)) goto done;
    for (size_t i = 0; i < count; ++i) {
        const OcSection *s = &layout->sections[i].section;
        if (write_at(file, sh[i + 1].sh_offset, mapped[i].patched ? mapped[i].patched : s->b.p,
                     s->b.n, error) ||
            (mapped[i].rela_index && write_at(file, sh[mapped[i].rela_index].sh_offset,
                                             mapped[i].rela.p, mapped[i].rela.n, error))) goto done;
    }
    if (write_at(file, sh[sym].sh_offset, symbols.p, symbols.n, error) ||
        write_at(file, sh[str].sh_offset, strings.p, strings.n, error) ||
        write_at(file, sh[shstr].sh_offset, shstrings.p, shstrings.n, error) ||
        write_at(file, elf.e_shoff, sh, n_sh * sizeof *sh, error)) goto done;
    if (options->build_id_input != OC_UNDEF) {
        uint32_t input = options->build_id_input;
        if (input >= object->ns || object->sec[input].size != 36 ||
            layout->inputs[input].section == OC_UNDEF) {
            oc_error(error, "invalid build ID input section"); goto done;
        }
        OcKernelPlacement placed = layout->inputs[input];
        const Elf64_Shdr *note = sh + placed.section + 1;
        if (note->sh_type == SHT_NOBITS || !oc_range(note->sh_size, placed.offset, 36)) {
            oc_error(error, "build ID note is outside the output section"); goto done;
        }
        if (finish_build_id(file, fd, elf.e_shoff + n_sh * sizeof *sh,
                            note->sh_offset + placed.offset + 16, error)) goto done;
    }
    if (fchmod(fd, 0700)) { oc_error(error, "%s: %s", path, strerror(errno)); goto done; }
    int status = fclose(file);
    file = NULL;
    if (status || rename(temp, path)) { oc_error(error, "%s: %s", path, strerror(errno)); goto done; }
    rc = 0;
done:
    if (file) fclose(file);
    if (temp && rc) unlink(temp);
    if (mapped) for (size_t i = 0; i < count; ++i) {
        free(mapped[i].patched);
        free(mapped[i].rela.p);
    }
    free(temp);
    free(used);
    free(ids);
    free(members);
    free(mapped);
    free(sh);
    free(ph);
    free(shstrings.p);
    free(symbols.p);
    free(strings.p);
    return rc;
}
