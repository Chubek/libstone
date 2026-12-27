#ifndef NOVOSTONE_EDIR_C_API_H
#define NOVOSTONE_EDIR_C_API_H

/* Stable C11 interface. Unless explicitly documented mutable, handles are
 * immutable and may be used concurrently
 * (except destruction); each release must be synchronized by the caller.
 * A codec owns its own copy of its profile and context. */
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define EDIR_ABI_VERSION 1u
/* ABI constants are explicit and independent of C++ enum representation. */
typedef enum edir_status {
    EDIR_OK=0, EDIR_NEED_MORE=1, EDIR_INVALID=2, EDIR_UNSUPPORTED=3,
    EDIR_AMBIGUOUS=4, EDIR_RESERVED=5, EDIR_LIMIT=6,
    EDIR_BAD_PROFILE=7, EDIR_BAD_OPERANDS=8, EDIR_NOT_FOUND=9
} edir_status;
typedef enum edir_format { EDIR_FORMAT_AUTO=0, EDIR_FORMAT_JSON=1, EDIR_FORMAT_BINARY=2 } edir_format;
typedef enum edir_byte_order { EDIR_LITTLE_ENDIAN=0, EDIR_BIG_ENDIAN=1 } edir_byte_order;
typedef enum edir_operand_kind { EDIR_REGISTER=0, EDIR_IMMEDIATE=1, EDIR_RELATIVE=2,
    EDIR_MEMORY_COMPONENT=3, EDIR_SELECTOR=4 } edir_operand_kind;
typedef enum edir_operand_encoding { EDIR_BITS=0, EDIR_ULEB=1, EDIR_SLEB=2 } edir_operand_encoding;
typedef enum edir_leb_policy { EDIR_LEB_CANONICAL=0, EDIR_LEB_PADDED=1 } edir_leb_policy;
typedef enum edir_availability { EDIR_CODEC=0, EDIR_EXTERNAL=1, EDIR_METADATA_ONLY=2 } edir_availability;

typedef struct edir_error {
    edir_status code;
    char message[512]; /* UTF-8 bytes, NUL-terminated (may be truncated). */
} edir_error;

typedef struct edir_profile edir_profile;
typedef struct edir_codec edir_codec;
typedef struct edir_instruction edir_instruction;
typedef struct edir_encoding edir_encoding;
typedef struct edir_stream_decoder edir_stream_decoder;

typedef struct edir_profile_info {
    const char *name, *architecture, *default_mode;
    uint32_t version;
    edir_byte_order byte_order;
    uint16_t max_bytes;
    size_t mode_count, feature_count, default_feature_count, register_count, form_count;
} edir_profile_info;
typedef struct edir_feature_info {
    const char *name;
    size_t implies_count, conflicts_count;
} edir_feature_info;
typedef struct edir_register_info {
    const char *name, *bank;
    uint64_t encoding;
    uint16_t bits;
    size_t alias_count;
} edir_register_info;
typedef struct edir_form_info {
    const char *id, *mnemonic, *alias_of, *syntax, *provenance;
    const char *external_codec, *unavailable_reason;
    edir_availability availability;
    int32_t priority, canonical_rank;
    size_t prefix_size, maximum_size, operand_count;
    size_t mode_count, requires_feature_count, excludes_feature_count, effect_count;
} edir_form_info;
typedef struct edir_operand_info {
    const char *name, *register_bank, *relocation_kind;
    edir_operand_kind kind;
    edir_operand_encoding encoding;
    uint8_t width;
    int is_signed, has_constant;
    uint64_t scale, constant;
    size_t slice_count, allowed_count, excluded_count;
    int has_relocation, pc_relative, use_instruction_end;
    int64_t pc_bias;
} edir_operand_info;
typedef struct edir_slice {
    uint16_t wire_bit;
    uint8_t width, value_bit;
} edir_slice;

typedef enum edir_binding_kind { EDIR_VALUE=0, EDIR_SYMBOL=1 } edir_binding_kind;
typedef struct edir_binding {
    edir_binding_kind kind;
    uint64_t value; /* EDIR_VALUE: logical value, signed as a sign-extended bit pattern. */
    const char *symbol; /* EDIR_SYMBOL: nonempty name, copied during the call. */
    int64_t addend;
} edir_binding;
typedef struct edir_symbol_address {
    const char *name;
    uint64_t address;
} edir_symbol_address;
typedef struct edir_fixup_info {
    const char *operand, *symbol, *kind;
    int64_t addend, pc_bias;
    int pc_relative, use_instruction_end, is_signed;
    uint8_t width;
    uint64_t scale;
    size_t slice_count;
} edir_fixup_info;
typedef struct edir_instruction_info {
    const char *form_id, *mnemonic;
    size_t operand_count, consumed, lookahead_size;
} edir_instruction_info;

uint32_t edir_abi_version(void);
const char *edir_status_string(edir_status);

/* Create publishes *out only on success. All inputs are copied. NULL error is allowed.
 * AUTO detects the binary magic or parses JSON. NULL data is valid only at length 0.
 * A successful query returns borrowed strings/arrays valid until its handle is freed.
 * Destruction accepts NULL. */
edir_status edir_profile_load(const void *data, size_t length, edir_format,
                              edir_profile **out, edir_error *);
/* Derive an immutable profile from a versioned JSON overlay. Neither the
 * base nor *out are modified on failure. */
edir_status edir_profile_derive(const edir_profile *base, const void *overlay_json,
                                size_t length, edir_profile **out, edir_error *);
void edir_profile_free(edir_profile *);
edir_status edir_profile_get_info(const edir_profile *, edir_profile_info *);
const char *edir_profile_mode(const edir_profile *, size_t index);
const char *edir_profile_default_feature(const edir_profile *, size_t index);
edir_status edir_profile_feature(const edir_profile *, size_t index, edir_feature_info *);
const char *edir_profile_feature_implies(const edir_profile *, size_t feature, size_t index);
const char *edir_profile_feature_conflict(const edir_profile *, size_t feature, size_t index);
edir_status edir_profile_register(const edir_profile *, size_t index, edir_register_info *);
const char *edir_profile_register_alias(const edir_profile *, size_t reg, size_t index);
edir_status edir_profile_form(const edir_profile *, size_t index, edir_form_info *);
edir_status edir_profile_form_prefix(const edir_profile *, size_t form,
                                      const uint8_t **fixed, const uint8_t **mask, size_t *length);
const char *edir_profile_form_mode(const edir_profile *, size_t form, size_t index);
const char *edir_profile_form_requires_feature(const edir_profile *, size_t form, size_t index);
const char *edir_profile_form_excludes_feature(const edir_profile *, size_t form, size_t index);
const char *edir_profile_form_effect(const edir_profile *, size_t form, size_t index);
edir_status edir_profile_operand(const edir_profile *, size_t form, size_t operand, edir_operand_info *);
edir_status edir_profile_operand_slice(const edir_profile *, size_t form, size_t operand,
                                       size_t index, edir_slice *);
edir_status edir_profile_operand_allowed(const edir_profile *, size_t form, size_t operand,
                                         size_t index, uint64_t *);
edir_status edir_profile_operand_excluded(const edir_profile *, size_t form, size_t operand,
                                          size_t index, uint64_t *);

/* Additive ABI 1 reflection: existing info structures are unchanged.
 * Length rules classify a prefix as a complete instruction length; zero
 * indicates a recognized unsupported length class. A nonzero length
 * above profile.max_bytes is likewise unsupported. Prefix arrays borrowed. */
edir_status edir_profile_operand_leb_policy(const edir_profile *, size_t form, size_t operand,
                                            edir_leb_policy *);
size_t edir_profile_length_rule_count(const edir_profile *);
edir_status edir_profile_length_rule(const edir_profile *, size_t index,
                                     const uint8_t **fixed, const uint8_t **mask,
                                     size_t *prefix_length, uint16_t *instruction_length);

/* Buffer queries: required is mandatory and reports exact byte count on
 * success or EDIR_LIMIT due to insufficient capacity. Query with NULL/0 to
 * obtain the size; a nonempty output then returns EDIR_LIMIT. The byte buffer
 * is not modified on failure. JSON serialization returns bytes, no extra NUL. */
edir_status edir_profile_save(const edir_profile *, edir_format, void *buffer, size_t capacity,
                              size_t *required, edir_error *);

edir_status edir_codec_create(const edir_profile *, const char *mode,
                              const char *const *features, size_t feature_count,
                              int use_defaults, edir_codec **out, edir_error *);
void edir_codec_free(edir_codec *);
const char *edir_codec_mode(const edir_codec *);
size_t edir_codec_feature_count(const edir_codec *);
const char *edir_codec_feature(const edir_codec *, size_t index);

/* Encode handles own their output bytes and symbolic fixups. Explicit forms
 * use stable IDs; mnemonic encoding uses validated canonical rankings. */
edir_status edir_encode(const edir_codec *, const char *form_id, const uint64_t *operands,
                        size_t count, edir_encoding **out, edir_error *);
edir_status edir_encode_mnemonic(const edir_codec *, const char *mnemonic,
                        const uint64_t *operands, size_t count, edir_encoding **out, edir_error *);
edir_status edir_encode_symbolic(const edir_codec *, const char *form_id,
                        const edir_binding *operands, size_t count, edir_encoding **out, edir_error *);
edir_status edir_encode_exact(const edir_codec *, const edir_instruction *,
                        edir_encoding **out, edir_error *);
/* Verify original identity exactly before re-encoding the same form/values
 * without preserving padding. This is not mnemonic alias selection and
 * may fail if the form has no independently decodable canonical encoding. */
edir_status edir_encode_canonical(const edir_codec *, const edir_instruction *,
                        edir_encoding **out, edir_error *);
/* Resolve all fixups in a trusted ABI-owned encoding, at an absolute
 * instruction address. Names must be unique and nonempty. The input
 * remains unchanged; only fully resolved encodings are published. */
edir_status edir_resolve_fixups(const edir_codec *, const edir_encoding *,
                                uint64_t instruction_address,
                                const edir_symbol_address *symbols, size_t count,
                                edir_encoding **out, edir_error *);
void edir_encoding_free(edir_encoding *);
const char *edir_encoding_form_id(const edir_encoding *);
edir_status edir_encoding_bytes(const edir_encoding *, void *buffer, size_t capacity,
                                size_t *required, edir_error *);
size_t edir_encoding_fixup_count(const edir_encoding *);
edir_status edir_encoding_fixup(const edir_encoding *, size_t index, edir_fixup_info *);
edir_status edir_encoding_fixup_slice(const edir_encoding *, size_t fixup, size_t index, edir_slice *);

/* Decode one instruction at the beginning of input. The output handle
 * is published only on success. On EDIR_NEED_MORE, *required (optional)
 * reports the lower bound of bytes needed; otherwise it is unchanged.
 * On success the owned record includes exactly the consumed input bytes
 * and, separately, any bounded lookahead needed to disambiguate its form. */
edir_status edir_decode(const edir_codec *, const void *input, size_t length,
                        edir_instruction **out, size_t *required, edir_error *);
void edir_instruction_free(edir_instruction *);
edir_status edir_instruction_get_info(const edir_instruction *, edir_instruction_info *);
edir_status edir_instruction_operand(const edir_instruction *, size_t index, uint64_t *);
edir_status edir_instruction_bytes(const edir_instruction *, void *buffer, size_t capacity,
                                   size_t *required, edir_error *);
edir_status edir_instruction_lookahead(const edir_instruction *, void *buffer, size_t capacity,
                                       size_t *required, edir_error *);

/* Mutable decoder sessions own their codec and bounded byte buffer.
 * Unlike other handles, synchronize ALL operations on a session.
 * The maximum buffer must be at least codec profile.max_bytes.
 * Feed copies all bytes or none. Finish is irreversible. Context changes
 * and manual discards retain explicit stream offsets. */
edir_status edir_stream_decoder_create(const edir_codec *, size_t max_buffer,
                                       uint64_t initial_offset,
                                       edir_stream_decoder **out, edir_error *);
void edir_stream_decoder_free(edir_stream_decoder *);
edir_status edir_stream_decoder_feed(edir_stream_decoder *, const void *input,
                                     size_t length, edir_error *);
void edir_stream_decoder_finish(edir_stream_decoder *);
uint64_t edir_stream_decoder_offset(const edir_stream_decoder *);
size_t edir_stream_decoder_buffered(const edir_stream_decoder *);
/* Take decodes and atomically consumes a successful instruction only.
 * Reports absolute offset via optional offset only on success, and the
 * required lower bound on NEED_MORE. At clean finished EOF return NOT_FOUND. A truncated
 * instruction returns NEED_MORE even after finish, with truncated set.
 * Optional truncated is set only for NEED_MORE; other errors consume none. */
edir_status edir_stream_decoder_take(edir_stream_decoder *, edir_instruction **out,
                                     uint64_t *offset, size_t *required,
                                     int *truncated, edir_error *);
edir_status edir_stream_decoder_discard(edir_stream_decoder *, size_t count,
                                        edir_error *);
edir_status edir_stream_decoder_set_context(edir_stream_decoder *, const char *mode,
                                           const char *const *features,
                                           size_t feature_count, int use_defaults,
                                           edir_error *);

#ifdef __cplusplus
} /* extern "C" */
#endif
#endif
