#ifndef OBJCHAIN_INSPECT_ELF_H
#define OBJCHAIN_INSPECT_ELF_H

#include "objchain_api.h"
#include <elf.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Read-only view of a supported little-endian ELF64 ET_REL, ET_EXEC, or ET_DYN
 * image with ordinary ELF indices. An executable or shared object can omit
 * section headers. Keep the input buffer alive and unmodified for all
 * operations on the view. No allocation or cleanup is required. */
typedef struct {
    const uint8_t *bytes;
    size_t size;
    Elf64_Ehdr header;
} ObjChainElf64;

typedef struct {
    uint64_t offset;
    uint32_t symbol;
    uint32_t type;
    int64_t addend;
    int has_addend;
    int width; /* Number of bytes written, or -1 if unknown to Objchain. */
} ObjChainElf64Relocation;

/* Only objchain_elf64_open accepts an uninitialized view. Accessors return 0
 * on success and -1 for an invalid index, table, or entry. Names borrow from
 * the original input. SHT_NOBITS has no file contents. */
int objchain_elf64_open(ObjChainElf64 *view, const void *bytes, size_t size,
                        ObjChainError *error);
int objchain_elf64_section(const ObjChainElf64 *view, size_t index, Elf64_Shdr *section);
int objchain_elf64_section_name(const ObjChainElf64 *view, size_t index, const char **name);
int objchain_elf64_segment(const ObjChainElf64 *view, size_t index, Elf64_Phdr *segment);
/* Table and symbol indices are the original on-disk ELF indices. A symbol
 * number alone is local to its table. For a relocation, the table's sh_link
 * names its symbol table; sh_info is the target section for ET_REL files. */
int objchain_elf64_symbol(const ObjChainElf64 *view, size_t table, size_t index,
                          Elf64_Sym *symbol, const char **name);
int objchain_elf64_relocation(const ObjChainElf64 *view, size_t table, size_t index,
                              ObjChainElf64Relocation *relocation);

#ifdef __cplusplus
}
#endif
#endif
