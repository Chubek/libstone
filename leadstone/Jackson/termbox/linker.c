#include "termbox.h"
#include <gelf.h>
#include <fcntl.h>
#include <unistd.h>

/* elfutils validates compiler/linker output; it is not a C compiler. */
int tb_elf_check(const char *path) {
    if (elf_version(EV_CURRENT) == EV_NONE) return -1;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    Elf *elf = elf_begin(fd, ELF_C_READ, NULL);
    GElf_Ehdr header;
    int ok = elf && elf_kind(elf) == ELF_K_ELF && gelf_getehdr(elf, &header) &&
             (header.e_type == ET_EXEC || header.e_type == ET_DYN) && header.e_entry;
    if (elf) elf_end(elf);
    close(fd);
    return ok ? 0 : -1;
}
