#ifndef SHIBA30_SEMANTIC_H
#define SHIBA30_SEMANTIC_H
#include "shiba30.h"
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* A provider or rule is called synchronously on the immutable prepared AST.
 * It may publish facts and diagnostics, but may not mutate the AST. Return
 * CHECKED if finished, INVALID for an error, INCOMPLETE for unknown.
 * Success does not establish conformance beyond the provider's rules. */
typedef enum {
    SH_SEMANTIC_NOT_RUN = 0, SH_SEMANTIC_CHECKED = 1,
    SH_SEMANTIC_INVALID = 2, SH_SEMANTIC_INCOMPLETE = 3,
    SH_SEMANTIC_STALE = 4
} sh_semantic_state;
typedef sh_semantic_state (*sh_semantic_provider)(sh_context *, void *);

typedef struct {
    const char *spelling;
    unsigned pointers;
    int is_unsigned, read_only, has_extent;
    size_t extent;
} sh_semantic_type;

/* Target-independent frontend configuration; no backend is selected.
 * The built-in profile uses the host's widths, unless explicitly set.
 * Widths are in bits; supported integer widths must be nonzero and ordered.
 * A custom provider may use its own ABI policy instead. */
typedef struct {
    unsigned char_bits, short_bits, int_bits, long_bits, long_long_bits, pointer_bits;
    int char_is_signed;
} sh_semantic_target;

int sh_semantic_set_target(sh_context *, const sh_semantic_target *);
int sh_semantic_get_target(const sh_context *, sh_semantic_target *);
/* Optional ABI alignment values in target C bytes. Zero means unknown. A
 * fresh host context starts with its actual host ABI values. Setting a
 * target width profile clears the alignment policy; use this call afterwards
 * to supply that target's alignments explicitly. Existing ABI is unchanged. */
typedef struct {
    size_t bool_alignment, short_alignment, int_alignment, long_alignment,
           long_long_alignment, data_pointer_alignment, function_pointer_alignment,
           float_alignment, double_alignment, long_double_alignment;
} sh_semantic_alignments;
int sh_semantic_set_alignments(sh_context *, const sh_semantic_alignments *);
int sh_semantic_get_alignments(const sh_context *, sh_semantic_alignments *);

/* Additional representation facts in target C bytes, zero means unknown.
 * Integer storage widths and data pointer size are still taken from
 * sh_semantic_target. size_t_rank selects its underlying unsigned integer
 * type. Setting target widths clears both ABI policies. */
typedef enum {
    SH_C23_SIZE_T_UNKNOWN = 0, SH_C23_SIZE_T_UINT, SH_C23_SIZE_T_ULONG,
    SH_C23_SIZE_T_ULLONG
} sh_c23_size_t_rank;
typedef enum {
    SH_C23_RECORD_UNKNOWN=0,
    /* Declaration-order natural alignment, max member alignment for records,
     * tail padding, all union members at offset zero. No packed/bit fields. */
    SH_C23_RECORD_NATURAL
} sh_c23_record_policy;
typedef struct {
    size_t bool_size, float_size, double_size, long_double_size,
           function_pointer_size;
    sh_c23_size_t_rank size_t_rank;
    sh_c23_record_policy record_policy;
} sh_c23_representations;
int sh_c23_set_representations(sh_context *, const sh_c23_representations *);
int sh_c23_get_representations(const sh_context *, sh_c23_representations *);

/* Lossless constructors for the supported C23 type model. IDs are local to
 * a semantic revision and need not be interned by structural equivalence.
 * nominal_origin identifies a record/enum tag independently of qualifiers.
 * spelling/tag and all query outputs are borrowed until reanalysis. */
typedef uint32_t sh_c23_type_id;
#define SH_C23_TYPE_NONE UINT32_MAX
typedef enum {
    SH_C23_UNKNOWN = 0, SH_C23_VOID, SH_C23_INTEGER, SH_C23_FLOATING,
    SH_C23_STRUCT, SH_C23_UNION, SH_C23_ENUM, SH_C23_NULLPTR,
    SH_C23_POINTER, SH_C23_ARRAY, SH_C23_FUNCTION
} sh_c23_type_kind;
enum {
    SH_C23_CONST = 1, SH_C23_VOLATILE = 2, SH_C23_RESTRICT = 4,
    SH_C23_ATOMIC = 8
};
typedef struct {
    size_t size, alignment;
    int has_size, has_alignment;
} sh_c23_layout;
typedef struct {
    sh_c23_type_kind kind;
    const char *spelling, *tag;
    unsigned qualifiers;
    sh_id nominal_origin;
    sh_c23_type_id inner; /* pointee, element, return, or fixed enum base */
    unsigned integer_bits; /* zero when unknown; includes sign bit */
    int is_unsigned, signedness_known, complete, variadic, has_extent;
    uint64_t extent;
    sh_id array_bound; /* AST origin for a spelled bound, SH_NONE otherwise */
    size_t parameters, members;
    sh_c23_layout layout; /* final type layout, if established */
} sh_c23_type_info;
typedef struct {
    const char *name;
    sh_id declaration, bit_width;
    sh_c23_type_id type;
    int has_offset;
    size_t offset; /* target C bytes; unavailable for unmodeled records */
} sh_c23_member_info;
typedef enum { SH_C23_LVALUE_UNKNOWN=0, SH_C23_NOT_LVALUE, SH_C23_LVALUE } sh_c23_value_category;
typedef enum { SH_C23_LINK_NONE=0, SH_C23_LINK_INTERNAL, SH_C23_LINK_EXTERNAL } sh_c23_linkage;
enum {
    SH_C23_STORAGE_AUTO=1, SH_C23_STORAGE_CONSTEXPR=2, SH_C23_STORAGE_EXTERN=4,
    SH_C23_STORAGE_REGISTER=8, SH_C23_STORAGE_STATIC=16, SH_C23_STORAGE_THREAD=32,
    SH_C23_STORAGE_TYPEDEF=64
};
typedef enum {
    SH_C23_DECL_ONLY=0, SH_C23_DECL_TENTATIVE, SH_C23_DECL_DEFINITION
} sh_c23_definition;
typedef struct {
    sh_c23_type_id type;
    sh_c23_linkage linkage;
    unsigned storage;
    sh_c23_definition definition;
    int is_typedef, is_enumerator;
    int has_object_alignment;
    size_t object_alignment; /* includes proved explicit alignas */
} sh_c23_declaration_info;
sh_c23_type_id sh_c23_type_for_node(const sh_context *, sh_id);
size_t sh_c23_type_count(const sh_context *);
int sh_c23_type_at(const sh_context *, sh_c23_type_id, sh_c23_type_info *);
sh_c23_type_id sh_c23_type_parameter(const sh_context *, sh_c23_type_id, size_t);
int sh_c23_type_member(const sh_context *, sh_c23_type_id, size_t, sh_c23_member_info *);
int sh_c23_layout_at(const sh_context *, sh_id, sh_c23_layout *);
sh_c23_value_category sh_c23_value_at(const sh_context *, sh_id, int *is_bit_field);
int sh_c23_declaration_at(const sh_context *, sh_id, sh_c23_declaration_info *);


/* Register named model and select it; "c23" is built in and reserved.
 * Registration and selection are context configuration; user pointers are
 * borrowed for as long as registered. A selected model enables analysis. */
int sh_semantic_register(sh_context *, const char *, sh_semantic_provider, void *);
int sh_semantic_select(sh_context *, const char *);
const char *sh_semantic_selected(const sh_context *);
int sh_semantic_add_rule(sh_context *, const char *, sh_semantic_provider, void *);
int sh_semantic_remove_rule(sh_context *, const char *);
/* The shipped C23 model is itself a composition of four services. Override
 * any one while retaining the others; NULL restores the built-in service.
 * A replacement is responsible for facts its downstream services consume.
 * Custom whole-model providers may implement their own stage architecture. */
typedef enum {
    SH_SEMANTIC_BIND_TYPES, SH_SEMANTIC_CONTROL,
    SH_SEMANTIC_CONSTANTS, SH_SEMANTIC_FLOW
} sh_semantic_stage;
int sh_semantic_set_stage(sh_context *, sh_semantic_stage, sh_semantic_provider, void *);

int sh_semantic_analyze(sh_context *);
sh_semantic_state sh_semantic_status(const sh_context *);
uint64_t sh_semantic_revision(const sh_context *);
int sh_semantic_type_at(const sh_context *, sh_id, sh_semantic_type *);
sh_id sh_semantic_declaration(const sh_context *, sh_id);
size_t sh_semantic_visible_count(const sh_context *, sh_id);
const char *sh_semantic_visible_at(const sh_context *, sh_id, size_t);
/* Fact publishers are usable only during a provider/rule callback.
 * All supplied strings are copied. Query results are borrowed until next
 * mutation, analysis, translation or destruction. */
int sh_semantic_publish_type(sh_context *, sh_id, const sh_semantic_type *);
int sh_semantic_publish_declaration(sh_context *, sh_id, sh_id);
int sh_semantic_publish_visible(sh_context *, sh_id, const char *);
int sh_semantic_emit(sh_context *, sh_id, const char *code, const char *message, int warning);

#ifdef __cplusplus
}
#endif
#endif
