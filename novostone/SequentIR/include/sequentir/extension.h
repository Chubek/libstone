#ifndef SEQUENTIR_EXTENSION_H
#define SEQUENTIR_EXTENSION_H

#include "sequentir/embed.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SEQ_EXTENSION_ABI_VERSION 1u
#define SEQ_EXTENSION_ENTRY_V1 "seq_extension_query_v1"

#if defined(_WIN32)
# define SEQ_EXTENSION_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
# define SEQ_EXTENSION_EXPORT __attribute__((visibility("default")))
#else
# define SEQ_EXTENSION_EXPORT
#endif

/* Access the embedding API without importing symbols from the host executable.
 * The table has process lifetime. Callbacks borrow the context for the call. */
typedef struct seq_extension_host_v1 {
    uint32_t abi_version;
    size_t struct_size;
    const char *(*error)(const seq_context *);
    int (*invoke)(seq_context *, const char *, const char *, seq_sink, void *);
    int (*core)(seq_context *, const char *, const char *, seq_sink, void *);
    int (*send)(seq_context *, const char *, size_t);
    int (*memory_write)(seq_context *, uint64_t, size_t, const void *, size_t);
    int (*memory_read)(seq_context *, uint64_t, size_t, size_t, seq_sink, void *);
    int (*memory_copy)(seq_context *, uint64_t, size_t, uint64_t, size_t, size_t);
} seq_extension_host_v1;

typedef int (*seq_extension_native_v1)(void *state, const seq_extension_host_v1 *,
                                        seq_context *, const char *input, seq_sink, void *);

typedef struct seq_extension_export_v1 {
    const char *name;
    seq_extension_native_v1 invoke;
} seq_extension_export_v1;

typedef struct seq_extension_v1 {
    uint32_t abi_version;
    size_t struct_size;
    const char *name;
    size_t export_count;
    const seq_extension_export_v1 *exports;
    /* State starts NULL. If initialize is called, finalize (if provided)
     * must handle the state left behind even when initialize fails. */
    int (*initialize)(void **state);
    void (*finalize)(void *state);
} seq_extension_v1;

typedef const seq_extension_v1 *(*seq_extension_query_v1_fn)(void);
/* A dynamic module exports this function with C linkage and
 * SEQ_EXTENSION_EXPORT. Its descriptor must remain valid until load returns. */

/* The descriptor, names and export table are copied during registration; the
 * caller keeps the statically registered callback code alive until unload. */
int seq_register_extension(seq_context *, const seq_extension_v1 *);
int seq_load_extension(seq_context *, const char *path);
int seq_unload_extension(seq_context *, const char *name);

#ifdef __cplusplus
}
#endif
#endif
