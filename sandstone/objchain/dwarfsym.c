#include "inspect_elf.h"
#include "objchain.h"

#ifdef OBJCHAIN_WITH_DWARF
#include <dwarf.h>
#include <elfutils/libdw.h>
#include <libelf.h>
#include <stdlib.h>
#include <string.h>

static int executable_address(const ObjChainElf64 *view, uint64_t address)
{
    for (size_t i = 0; i < view->header.e_phnum; ++i) {
        Elf64_Phdr segment;
        if (!objchain_elf64_segment(view, i, &segment) &&
            segment.p_type == PT_LOAD && (segment.p_flags & PF_X) &&
            address >= segment.p_vaddr && address - segment.p_vaddr < segment.p_filesz)
            return 1;
    }
    return 0;
}

static int lookup(const char *path, uint64_t address, ObjChainSourceLocation *location,
                  OcError *error)
{
    OcBytes bytes = {0};
    ObjChainElf64 view;
    Elf *elf = NULL;
    Dwarf *dwarf = NULL;
    int rc = -1;
    if (oc_read(path, &bytes, error)) goto done;
    if (objchain_elf64_open(&view, bytes.p, bytes.n, NULL) || view.header.e_type == ET_REL) {
        oc_error(error, "%s: source lookup requires a linked little-endian ELF64 image", path);
        goto done;
    }
    if (!executable_address(&view, address)) {
        oc_error(error, "%s: address is outside executable file data", path);
        goto done;
    }
    if (elf_version(EV_CURRENT) == EV_NONE || !(elf = elf_memory((char *)bytes.p, bytes.n))) {
        oc_error(error, "%s: %s", path, elf_errmsg(-1));
        goto done;
    }
    dwarf = dwarf_begin_elf(elf, DWARF_C_READ, NULL);
    if (!dwarf) {
        oc_error(error, "%s: %s", path, dwarf_errmsg(-1));
        goto done;
    }
    Dwarf_CU *unit = NULL, *next;
    Dwarf_Die die;
    int status;
    /* A .debug_aranges index is optional. Iterate the units so source lines
     * work with compilers and flags that do not emit it. */
    while ((status = dwarf_get_units(dwarf, unit, &next, NULL, NULL, &die, NULL)) == 0) {
        unit = next;
        if (!die.addr || !dwarf_hasattr(&die, DW_AT_stmt_list)) continue;
        Dwarf_Line *row = dwarf_getsrc_die(&die, address);
        if (!row) continue;
        int line, column;
        const char *file = dwarf_linesrc(row, NULL, NULL);
        if (!file || dwarf_lineno(row, &line) || line <= 0 ||
            dwarf_linecol(row, &column) || column < 0)
            continue;
        size_t length = strlen(file);
        if (length >= sizeof location->file) {
            oc_error(error, "%s: DWARF source path is too long", path);
            goto done;
        }
        memcpy(location->file, file, length + 1);
        location->line = (unsigned)line;
        location->column = (unsigned)column;
        rc = 0;
        goto done;
    }
    if (status < 0) oc_error(error, "%s: %s", path, dwarf_errmsg(-1));
    else oc_error(error, "%s: no source line for the address", path);

done:
    if (dwarf) dwarf_end(dwarf);
    if (elf) elf_end(elf);
    free(bytes.p);
    return rc;
}
#endif

int objchain_lookup_source(const char *path, uint64_t address,
                           ObjChainSourceLocation *location, ObjChainError *error)
{
    OcError local = {0};
    int rc;
    if (error) error->message[0] = '\0';
    if (location) *location = (ObjChainSourceLocation){0};
    if (!location) rc = oc_error(&local, "source location is required");
    else if (!path || !*path) rc = oc_error(&local, "image path is required");
#ifdef OBJCHAIN_WITH_DWARF
    else rc = lookup(path, address, location, &local);
#else
    else rc = oc_error(&local, "DWARF source lookup was not built");
    (void)address;
#endif
    if (rc && error) snprintf(error->message, sizeof error->message, "%s", local.text);
    return rc;
}
