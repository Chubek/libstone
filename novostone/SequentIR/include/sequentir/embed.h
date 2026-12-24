#ifndef SEQUENTIR_EMBED_H
#define SEQUENTIR_EMBED_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define SEQ_ABI_VERSION 1u
typedef struct seq_context seq_context;
typedef int (*seq_sink)(void *user, const char *bytes, size_t length);
/* Return 0 on success. Input and sink are borrowed for this call. */
typedef int (*seq_native)(seq_context *, const char *input, seq_sink output, void *user);
typedef int (*seq_foreign)(void *user, const uint32_t *args, size_t count, uint32_t *result);
unsigned seq_version(void);
seq_context *seq_create(void);
void seq_destroy(seq_context *);
const char *seq_error(const seq_context *);
int seq_register(seq_context *, const char *qualified_name, seq_native);
int seq_bind_foreign(seq_context *, const char *external_name, seq_foreign, void *user);
int seq_invoke(seq_context *, const char *qualified_name, const char *input, seq_sink, void *);
int seq_core(seq_context *, const char *operation, const char *input, seq_sink, void *);
/* Access an existing memory region using byte counts, including embedded NULs.
 * The write input may be NULL only when length is zero. Read output is
 * borrowed until the sink returns. A nonzero sink result makes the read fail.
 * Successful writes take effect before this function returns. */
int seq_memory_write(seq_context *, uint64_t region, size_t offset,
                     const void *bytes, size_t length);
int seq_memory_read(seq_context *, uint64_t region, size_t offset, size_t length,
                    seq_sink, void *user);
/* Copy a snapshot of the source range. Overlapping ranges in one region are
 * allowed. If either range is invalid, the destination is unchanged. */
int seq_memory_copy(seq_context *, uint64_t destination, size_t destination_offset,
                    uint64_t source, size_t source_offset, size_t length);
void seq_set_sink(seq_context *, seq_sink, void *);
int seq_send(seq_context *, const char *, size_t);
int seq_register_stdlib(seq_context *);
#ifdef __cplusplus
}
#endif
#endif
