#define _POSIX_C_SOURCE 200809L
#include "objchain_api.h"
#include "inspect_elf.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void check_type(const char *path,unsigned type) {
    Elf64_Ehdr header;
    FILE *f=fopen(path,"rb");
    assert(f && fread(&header,1,sizeof header,f)==sizeof header);
    assert(!fclose(f));
    assert(!memcmp(header.e_ident,ELFMAG,SELFMAG) && header.e_type==type);
}

static void check_sectionless_image(const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f && !fseek(f, 0, SEEK_END));
    long end = ftell(f);
    assert(end > 0 && !fseek(f, 0, SEEK_SET));
    size_t size = (size_t)end;
    unsigned char *bytes = malloc(size);
    assert(bytes && fread(bytes, 1, size, f) == size && !fclose(f));
    ObjChainElf64 view;
    ObjChainError error;
    assert(!objchain_elf64_open(&view, bytes, size, &error) && !error.message[0]);
    assert(view.header.e_type == ET_EXEC && view.header.e_shnum == 0);
    Elf64_Shdr section;
    Elf64_Phdr segment;
    assert(objchain_elf64_section(&view, 0, &section) == -1);
    assert(!objchain_elf64_segment(&view, 0, &segment));
    assert(segment.p_type == PT_LOAD && (segment.p_flags & PF_X));
    assert(objchain_elf64_segment(&view, view.header.e_phnum, &segment) == -1);
    ObjChainSourceLocation location = {.line = 42};
    assert(objchain_lookup_source(path, view.header.e_entry, &location, &error) == -1);
    assert(!location.line && !location.column && !location.file[0] && error.message[0]);
    free(bytes);
}

int main(int argc,char **argv) {
    assert(argc==2);
    char dir[]="/tmp/objchain-api-XXXXXX";
    assert(mkdtemp(dir));
    char partial[256],exe[256];
    snprintf(partial,sizeof partial,"%s/partial.o",dir);
    snprintf(exe,sizeof exe,"%s/program",dir);
    const char *inputs[]={argv[1]};
    ObjChainError error;
    assert(!objchain_link_relocatable(partial,inputs,1,&error));
    assert(!error.message[0]);
    check_type(partial,ET_REL);
    assert(!objchain_link_static(exe,"_start",inputs,1,&error));
    check_type(exe,ET_EXEC);
    check_sectionless_image(exe);
    assert(objchain_link_static(exe,"missing",inputs,1,&error)==-1);
    assert(error.message[0]);
    check_type(exe,ET_EXEC);
    assert(objchain_link_relocatable(NULL,inputs,1,&error)==-1 && error.message[0]);
    assert(objchain_link_relocatable(partial,NULL,1,NULL)==-1);
    const char *bad[]={NULL};
    assert(objchain_link_relocatable(partial,bad,1,&error)==-1 && error.message[0]);
    assert(objchain_link_plan(NULL,partial,&error)==-1 && error.message[0]);
    assert(!objchain_link_relocatable(partial,inputs,1,&error) && !error.message[0]);
    assert(!unlink(partial) && !unlink(exe) && !rmdir(dir));
    return 0;
}
