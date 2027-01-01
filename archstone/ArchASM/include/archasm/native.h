#ifndef ARCHASM_NATIVE_H
#define ARCHASM_NATIVE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define ARCHASM_NATIVE_ABI 1u
typedef struct aa_buffer {uint8_t *data;size_t size;} aa_buffer;
typedef struct aa_define {const char *name;const char *text;int64_t integer;unsigned kind;} aa_define; /* 0 string, 1 i64, 2 bool */
typedef struct aa_section {
    const char *name;
    const uint8_t *data;
    size_t data_size;
    uint64_t size,alignment,flags;
    unsigned nobits;
} aa_section;
typedef struct aa_symbol {
    const char *name;
    int32_t section; /* -1 undefined, -2 absolute, otherwise section index */
    uint64_t value,size;
    unsigned binding,type,visibility;
} aa_symbol;
typedef struct aa_relocation {
    uint32_t section,symbol,type,width;
    uint64_t offset;
    int64_t addend;
} aa_relocation;
typedef struct aa_object_plan {
    unsigned abi_version,bits,big_endian,machine,flags;
    const aa_section *sections;size_t section_count;
    const aa_symbol *symbols;size_t symbol_count;
    const aa_relocation *relocations;size_t relocation_count;
} aa_object_plan;
typedef struct aa_syntax aa_syntax;
typedef struct aa_syntax_rule {const char *const *tokens;size_t count;} aa_syntax_rule;
aa_syntax *aa_syntax_compile(const aa_syntax_rule *,size_t);
void aa_syntax_free(aa_syntax *);
/* Result: 0 matched, 1 not matched, 2 error. */
int aa_syntax_match(const aa_syntax *,const char *const *,size_t,size_t *rule);
typedef struct aa_debug_row {uint32_t section;uint64_t offset,section_size,line,column;const char *file;} aa_debug_row;
typedef struct aa_debug_fixup {uint32_t section,reserved;uint64_t offset;} aa_debug_fixup;
int aa_debug_line(const aa_debug_row *,size_t,unsigned,int,aa_buffer *,aa_buffer *);
unsigned aa_native_abi_version(void);
const char *aa_native_error(void);
void aa_buffer_free(aa_buffer *);
int aa_preprocess(const char *source,size_t size,const char *name,const char *include_root,
                  const aa_define *defines,size_t count,aa_buffer *out);
int aa_relocation_type(const char *descriptor,unsigned machine,unsigned width,
                       int relative,int sign,unsigned *type);
/* For resolved native instructions: patches only the descriptor's field.
 * For RISC-V low12, paired_type identifies HI20 and place is the HI20 site.
 * A zero paired_type requests an ordinary single-record relocation. */
int aa_relocate_word(const char *descriptor,unsigned machine,unsigned type,unsigned paired_type,
                     uint64_t word,uint64_t symbol,int64_t addend,uint64_t place,uint64_t *result);
int aa_emit_elf(const char *descriptor,const aa_object_plan *,aa_buffer *out);
int aa_emit_coff(const char *descriptor,const aa_object_plan *,aa_buffer *out);
int aa_emit_macho(const char *descriptor,const aa_object_plan *,aa_buffer *out);
int aa_verify_object(const char *descriptor,const uint8_t *bytes,size_t size);
#ifdef __cplusplus
}
#endif
#endif
