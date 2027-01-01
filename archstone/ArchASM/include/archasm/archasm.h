#ifndef ARCHASM_EMBED_H
#define ARCHASM_EMBED_H
#include "native.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Optional CPython embedding facade. Initialize on the main thread once
 * before calling from workers. When CPython already exists, the host owns it;
 * ArchASM does not finalize the interpreter. No GIL is held between calls. */
unsigned aa_embed_abi_version(void);
const char *aa_embed_error(void);
int aa_embed_initialize(void);
int aa_embed_add_path(const char *trusted_package_root);
int aa_embed_assemble(const char *target,const char *source,size_t source_size,
                      const char *json_options,aa_buffer *artifact,aa_buffer *manifest);
#ifdef __cplusplus
}
#endif
#endif
