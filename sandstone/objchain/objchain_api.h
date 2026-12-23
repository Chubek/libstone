#ifndef OBJCHAIN_API_H
#define OBJCHAIN_API_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* All calls return 0 on success and -1 on failure. If error is non-NULL,
 * it is cleared on entry and receives a NUL-terminated diagnostic on error.
 * Arguments are borrowed only for the duration of the call. */
typedef struct ObjChainError {
    char message[256];
} ObjChainError;

/* Inputs are supported ELF64 ET_REL objects or indexed GNU archives.
 * Selected objects must agree on target and ABI flags. Static linking
 * supports a subset of AMD64, AArch64 and RV64 relocations. */
int objchain_link_relocatable(const char *output, const char *const *inputs,
                             size_t input_count, ObjChainError *error);
int objchain_link_static(const char *output, const char *entry,
                         const char *const *inputs, size_t input_count,
                         ObjChainError *error);

/* Executes a trusted Xtl link plan; fails if built without Xtl support. */
int objchain_link_plan(const char *plan, const char *output,
                       ObjChainError *error);

/* Links a native static image from a GNU-style ENTRY/INPUT/SEARCH_DIR script. */
int objchain_link_script(const char *script, const char *output,
                         ObjChainError *error);

/* Checks an ELF64 shared object's dynamic symbol table for a named, defined
 * function with export visibility. Does not load the object. */
int objchain_require_exported_function(const char *path, const char *name,
                                       ObjChainError *error);

typedef struct ObjChainSourceLocation {
    char file[4096];
    unsigned line;
    unsigned column; /* Zero when unspecified. */
} ObjChainSourceLocation;

/* Find a source line in the image's embedded DWARF. Address is the linked ELF
 * virtual address, without any runtime load bias. The result is cleared on
 * failure, including when built without DWARF support. */
int objchain_lookup_source(const char *path, uint64_t address,
                           ObjChainSourceLocation *location, ObjChainError *error);

#ifdef __cplusplus
}
#endif
#endif
