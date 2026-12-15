#include "inspect_elf.h"
#include "objchain.h"

#include <string.h>

int objchain_elf64_section(const ObjChainElf64 *view, size_t index, Elf64_Shdr *section)
{
    if (!view || !section || index >= view->header.e_shnum) return -1;
    memcpy(section, view->bytes + view->header.e_shoff + index * sizeof *section,
           sizeof *section);
    return 0;
}

int objchain_elf64_segment(const ObjChainElf64 *view, size_t index, Elf64_Phdr *segment)
{
    if (!view || !segment || index >= view->header.e_phnum) return -1;
    memcpy(segment, view->bytes + view->header.e_phoff + index * sizeof *segment,
           sizeof *segment);
    return 0;
}

static int string_at(const ObjChainElf64 *view, size_t table, size_t index, const char **name)
{
    Elf64_Shdr strings;
    if (objchain_elf64_section(view, table, &strings) ||
        strings.sh_type != SHT_STRTAB || index >= strings.sh_size ||
        !oc_range(view->size, strings.sh_offset, strings.sh_size))
        return -1;
    *name = (const char *)view->bytes + strings.sh_offset + index;
    return 0;
}

int objchain_elf64_section_name(const ObjChainElf64 *view, size_t index, const char **name)
{
    Elf64_Shdr section;
    if (!name || objchain_elf64_section(view, index, &section)) return -1;
    if (!view->header.e_shstrndx && !section.sh_name) {
        *name = "";
        return 0;
    }
    return string_at(view, view->header.e_shstrndx, section.sh_name, name);
}

static int is_symbol_table(uint32_t type)
{
    return type == SHT_SYMTAB || type == SHT_DYNSYM;
}

int objchain_elf64_symbol(const ObjChainElf64 *view, size_t table, size_t index,
                          Elf64_Sym *symbol, const char **name)
{
    Elf64_Shdr section;
    if (!symbol || !name || objchain_elf64_section(view, table, &section) ||
        !is_symbol_table(section.sh_type) ||
        index >= section.sh_size / sizeof *symbol)
        return -1;
    memcpy(symbol, view->bytes + section.sh_offset + index * sizeof *symbol, sizeof *symbol);
    if ((symbol->st_shndx < SHN_LORESERVE && symbol->st_shndx >= view->header.e_shnum) ||
        symbol->st_shndx == SHN_XINDEX)
        return -1;
    return string_at(view, section.sh_link, symbol->st_name, name);
}

int objchain_elf64_relocation(const ObjChainElf64 *view, size_t table, size_t index,
                              ObjChainElf64Relocation *relocation)
{
    Elf64_Shdr section, symbols;
    if (!relocation || objchain_elf64_section(view, table, &section) ||
        (section.sh_type != SHT_REL && section.sh_type != SHT_RELA) ||
        index >= section.sh_size / section.sh_entsize ||
        objchain_elf64_section(view, section.sh_link, &symbols))
        return -1;
    Elf64_Rela entry = {0};
    memcpy(&entry, view->bytes + section.sh_offset + index * section.sh_entsize,
           (size_t)section.sh_entsize);
    if (ELF64_R_SYM(entry.r_info) >= symbols.sh_size / sizeof(Elf64_Sym))
        return -1;
    *relocation = (ObjChainElf64Relocation){
        .offset = entry.r_offset,
        .symbol = ELF64_R_SYM(entry.r_info),
        .type = ELF64_R_TYPE(entry.r_info),
        .addend = entry.r_addend,
        .has_addend = section.sh_type == SHT_RELA,
        .width = oc_target_width(view->header.e_machine, ELF64_R_TYPE(entry.r_info))
    };
    return 0;
}

static int validate_sections(const ObjChainElf64 *view)
{
    if (view->header.e_shstrndx) {
        Elf64_Shdr strings;
        if (objchain_elf64_section(view, view->header.e_shstrndx, &strings) ||
            strings.sh_type != SHT_STRTAB)
            return -1;
    }
    for (size_t i = 0; i < view->header.e_shnum; ++i) {
        Elf64_Shdr section, linked;
        const char *name;
        if (objchain_elf64_section(view, i, &section)) return -1;
        if (!i && section.sh_type != SHT_NULL) return -1;
        if (section.sh_type != SHT_NOBITS &&
            !oc_range(view->size, section.sh_offset, section.sh_size))
            return -1;
        if (section.sh_type == SHT_STRTAB && section.sh_size &&
            (view->bytes[section.sh_offset] || view->bytes[section.sh_offset + section.sh_size - 1]))
            return -1;
        if (objchain_elf64_section_name(view, i, &name)) return -1;
        if (is_symbol_table(section.sh_type) &&
            (section.sh_entsize != sizeof(Elf64_Sym) ||
             section.sh_size % sizeof(Elf64_Sym) ||
             objchain_elf64_section(view, section.sh_link, &linked) ||
             linked.sh_type != SHT_STRTAB))
            return -1;
        if (section.sh_type == SHT_REL || section.sh_type == SHT_RELA) {
            const size_t width = section.sh_type == SHT_RELA ? sizeof(Elf64_Rela) : sizeof(Elf64_Rel);
            if (section.sh_entsize != width || section.sh_size % width ||
                section.sh_info >= view->header.e_shnum ||
                (view->header.e_type == ET_REL && !section.sh_info) ||
                objchain_elf64_section(view, section.sh_link, &linked) ||
                !is_symbol_table(linked.sh_type))
                return -1;
        }
    }
    return 0;
}

int objchain_elf64_open(ObjChainElf64 *view, const void *bytes, size_t size,
                        ObjChainError *error)
{
    const uint16_t endian = 1;
    ObjChainElf64 image = { .bytes = bytes, .size = size };
    Elf64_Ehdr *header = &image.header;
    if (error) error->message[0] = '\0';
    if (!view) goto invalid;
    *view = (ObjChainElf64){0};
    if (!bytes || size < sizeof *header || *(const uint8_t *)&endian != 1)
        goto invalid;
    memcpy(header, bytes, sizeof *header);
    if (memcmp(header->e_ident, ELFMAG, SELFMAG) ||
        header->e_ident[EI_CLASS] != ELFCLASS64 || header->e_ident[EI_DATA] != ELFDATA2LSB ||
        header->e_ident[EI_VERSION] != EV_CURRENT || header->e_version != EV_CURRENT ||
        !header->e_machine || !oc_target_name(header->e_machine) ||
        (header->e_type != ET_REL && header->e_type != ET_EXEC && header->e_type != ET_DYN) ||
        header->e_ehsize != sizeof *header ||
        header->e_phnum == PN_XNUM || (header->e_type == ET_REL && header->e_phnum) ||
        (header->e_phnum &&
         (header->e_phentsize != sizeof(Elf64_Phdr) || header->e_phoff < sizeof *header ||
          !oc_range(size, header->e_phoff, (uint64_t)header->e_phnum * sizeof(Elf64_Phdr)))))
        goto invalid;
    if (header->e_shnum) {
        if (header->e_shnum >= SHN_LORESERVE || header->e_shstrndx >= header->e_shnum ||
            header->e_shentsize != sizeof(Elf64_Shdr) || header->e_shoff < sizeof *header ||
            !oc_range(size, header->e_shoff, (uint64_t)header->e_shnum * sizeof(Elf64_Shdr)))
            goto invalid;
    } else if (header->e_type == ET_REL || header->e_shoff || header->e_shstrndx) {
        /* Nonzero shoff with zero shnum uses extended numbering. */
        goto invalid;
    }
    if (validate_sections(&image)) goto invalid;
    for (size_t i = 0; i < header->e_phnum; ++i) {
        Elf64_Phdr segment;
        if (objchain_elf64_segment(&image, i, &segment)) goto invalid;
        if (segment.p_type == PT_LOAD &&
            (!oc_range(size, segment.p_offset, segment.p_filesz) ||
             segment.p_filesz > segment.p_memsz ||
             segment.p_memsz > UINT64_MAX - segment.p_vaddr ||
              (segment.p_align > 1 && ((segment.p_align & (segment.p_align - 1)) ||
              segment.p_vaddr % segment.p_align != segment.p_offset % segment.p_align))))
            goto invalid;
    }
    *view = image;
    return 0;

invalid:
    if (error)
        strcpy(error->message, "malformed or unsupported little-endian ELF64 image");
    return -1;
}
