#ifndef SANDSTONE_GED_H
#define SANDSTONE_GED_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define GED_ABI_VERSION 1u
typedef struct ged_runtime ged_runtime;
typedef struct ged_session ged_session;
typedef struct ged_result ged_result;
typedef struct ged_stream ged_stream;
typedef struct ged_encoder ged_encoder;
typedef struct ged_catalog ged_catalog;
typedef enum ged_status {
 GED_OK=0,GED_NEED_MORE=1,GED_INVALID=2,GED_UNSUPPORTED=3,GED_AMBIGUOUS=4,
 GED_RESERVED=5,GED_LIMIT=6,GED_BAD_PROFILE=7,GED_BAD_OPERANDS=8,GED_NOT_FOUND=9,
 GED_END=10,GED_ERROR=11
} ged_status;
typedef struct ged_error { char message[512]; } ged_error;
typedef struct ged_limits {
 size_t struct_size, profiles, compiled_contexts, decode_cache_entries,
        max_forms, max_profile_bytes, max_stream_bytes;
 int byte_table;
} ged_limits;
typedef struct ged_context {
 size_t struct_size;
 const char *mode;
 const char *const *features;
 size_t feature_count;
 int use_defaults, allow_external;
} ged_context;
typedef struct ged_binding {
 uint64_t value; /* Used if symbol == NULL. */
 const char *symbol;
 int64_t addend;
} ged_binding;
typedef struct ged_fixup {
 const char *operand, *symbol, *kind;
 int64_t addend, pc_bias;
 uint64_t scale;
 uint8_t width, is_signed, pc_relative, use_instruction_end;
 size_t slice_count;
} ged_fixup;
typedef struct ged_slice { uint16_t wire_bit; uint8_t width, value_bit; } ged_slice;
typedef int (*ged_resolver)(void *,const char *,uint64_t *);
typedef struct ged_provider_v1 {
 size_t struct_size;
 uint32_t abi_version;
 void *user;
 /* Callbacks are concurrent, borrowed arguments valid for the call only.
    On encode OK set byte count. Decode fills every declared operand on OK,
    sets consumed byte count, and sets required on NEED_MORE.
    Do not throw, retain pointers, or mutate the registry in callbacks.
    Native providers are trusted; this is not a sandbox. */
 ged_status (*encode)(void *,const char *profile,const char *mode,
      const char *const *features,size_t feature_count,const char *form,
      const uint64_t *,size_t,uint8_t *,size_t,size_t *);
 ged_status (*decode)(void *,const char *profile,const char *mode,
      const char *const *features,size_t feature_count,const char *form,
      const uint8_t *,size_t,uint64_t *,size_t,size_t *,size_t *);
 /* Called once after all sessions release the provider, if registration
    succeeded. Registration failure leaves ownership with the caller.
    Release callbacks must not reenter the registry. */
 void (*release)(void *);
} ged_provider_v1;
uint32_t ged_abi_version(void);
const char *ged_status_name(ged_status);
void ged_limits_init(ged_limits *);
void ged_context_init(ged_context *);
ged_runtime *ged_runtime_create(const ged_limits *,ged_error *);
void ged_runtime_destroy(ged_runtime *);
ged_status ged_load_file(ged_runtime *,const char *,int replace,uint64_t *,ged_error *);
ged_status ged_load_json(ged_runtime *,const char *,size_t,int,uint64_t *,ged_error *);
ged_status ged_load_binary(ged_runtime *,const uint8_t *,size_t,int,uint64_t *,ged_error *);
ged_status ged_load_reference(ged_runtime *,const char *,int,uint64_t *,ged_error *);
ged_status ged_derive_json(ged_runtime *,const char *,const char *,size_t,uint64_t *,ged_error *);
ged_status ged_remove(ged_runtime *,const char *,ged_error *);
ged_status ged_register_provider(ged_runtime *,const char *,const ged_provider_v1 *,ged_error *);
ged_status ged_unregister_provider(ged_runtime *,const char *,ged_error *);
/* Owning snapshot; names are stable until catalog destroy. */
ged_catalog *ged_catalog_create(const ged_runtime *,ged_error *);
void ged_catalog_destroy(ged_catalog *);
size_t ged_catalog_count(const ged_catalog *);
const char *ged_catalog_name(const ged_catalog *,size_t);
ged_session *ged_open(const ged_runtime *,const char *,const ged_context *,ged_error *);
void ged_session_destroy(ged_session *);
uint64_t ged_session_revision(const ged_session *);
/* Reflection: returned strings borrowed for session life. JSON follows
   EDIR/1, includes all typed operands, feature constraints and metadata. */
const char *ged_session_profile_json(const ged_session *);
const char *ged_session_name(const ged_session *);
const char *ged_session_architecture(const ged_session *);
const char *ged_session_mode(const ged_session *);
size_t ged_session_feature_count(const ged_session *);
const char *ged_session_feature(const ged_session *,size_t);
size_t ged_session_form_count(const ged_session *);
const char *ged_session_form_id(const ged_session *,size_t);
const char *ged_session_form_mnemonic(const ged_session *,size_t);
size_t ged_session_operand_count(const ged_session *,size_t);
const char *ged_session_operand_name(const ged_session *,size_t,size_t);
int ged_session_form_active(const ged_session *,size_t);
ged_result *ged_encode(const ged_session *,const char *,const uint64_t *,size_t,ged_error *);
ged_result *ged_encode_mnemonic(const ged_session *,const char *,const uint64_t *,size_t,ged_error *);
ged_result *ged_encode_symbolic(const ged_session *,const char *,const ged_binding *,size_t,ged_error *);
ged_result *ged_decode(const ged_session *,const uint8_t *,size_t,ged_error *);
ged_result *ged_decode_external(const ged_session *,const char *,const uint8_t *,size_t,ged_error *);
ged_result *ged_reencode(const ged_session *,const ged_result *,int exact,ged_error *);
/* A NULL resolver is allowed; unresolved fixups return GED_NOT_FOUND. */
ged_result *ged_relocate(const ged_session *,const ged_result *,const ged_binding *,size_t,
                          uint64_t,ged_resolver,void *,ged_error *);
void ged_result_destroy(ged_result *);
ged_status ged_result_status(const ged_result *);
const char *ged_result_message(const ged_result *);
const char *ged_result_form(const ged_result *);
const char *ged_result_mnemonic(const ged_result *);
const uint8_t *ged_result_bytes(const ged_result *,size_t *);
const uint8_t *ged_result_lookahead(const ged_result *,size_t *);
const uint64_t *ged_result_operands(const ged_result *,size_t *);
size_t ged_result_consumed(const ged_result *);
size_t ged_result_required(const ged_result *);
size_t ged_result_fixup_count(const ged_result *);
ged_status ged_result_fixup(const ged_result *,size_t,ged_fixup *);
ged_status ged_result_slice(const ged_result *,size_t,size_t,ged_slice *);
ged_stream *ged_stream_create(const ged_session *,uint64_t offset,ged_error *);
void ged_stream_destroy(ged_stream *);
ged_status ged_stream_feed(ged_stream *,const uint8_t *,size_t,ged_error *);
void ged_stream_finish(ged_stream *);
ged_result *ged_stream_peek(const ged_stream *,ged_error *);
/* EOF returns GED_END for the current observation; stale or foreign observations return GED_NOT_FOUND. */
ged_status ged_stream_consume(ged_stream *,const ged_result *,ged_error *);
ged_status ged_stream_discard(ged_stream *,size_t,ged_error *);
uint64_t ged_stream_offset(const ged_stream *);
size_t ged_stream_buffered(const ged_stream *);
int ged_result_truncated(const ged_result *);
typedef struct ged_cache_stats { uint64_t hits,misses,evictions; size_t entries; uint64_t table_hits; } ged_cache_stats;
ged_status ged_session_cache_stats(const ged_session *,ged_cache_stats *);
/* Bounded encoder; append failure never changes existing bytes. Snapshot is
   an owning result, drain is explicit and does not reset absolute offset. */
ged_encoder *ged_encoder_create(const ged_session *,uint64_t,ged_error *);
void ged_encoder_destroy(ged_encoder *);
ged_result *ged_encoder_append(ged_encoder *,const char *,const uint64_t *,size_t,int mnemonic,ged_error *);
ged_result *ged_encoder_append_decoded(ged_encoder *,const ged_result *,int exact,ged_error *);
ged_result *ged_encoder_append_exact_sequence(ged_encoder *,const ged_result *const *,size_t,ged_error *);
ged_result *ged_encoder_snapshot(const ged_encoder *,ged_error *);
ged_result *ged_encoder_take(ged_encoder *,ged_error *);
uint64_t ged_encoder_offset(const ged_encoder *);
size_t ged_encoder_buffered(const ged_encoder *);
void ged_encoder_finish(ged_encoder *);
ged_status ged_stream_set_context(ged_stream *,const ged_context *,ged_error *);
ged_status ged_encoder_set_context(ged_encoder *,const ged_context *,ged_error *);

#ifdef __cplusplus
}
#endif
#endif
