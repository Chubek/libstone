#ifndef SANDSTONE_GED_ADAPTERS_H
#define SANDSTONE_GED_ADAPTERS_H
#include <ged/ged.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum ged_source_format { GED_ARCHML=1,GED_SIMPLE_ISA=2 } ged_source_format;
typedef struct ged_import ged_import;
struct dsymspec_target;
typedef struct ged_import_options {
 size_t struct_size,max_source_bytes,max_forms;
 int preserve_archml_source_order; /* Ignored for SimpleISA and DSymspec. */
} ged_import_options;
void ged_import_options_init(ged_import_options *);
ged_import *ged_import_file(ged_source_format,const char *,const ged_import_options *,ged_error *);
ged_import *ged_import_dsymspec(const struct dsymspec_target *,const ged_import_options *,ged_error *);
void ged_import_destroy(ged_import *);
/* Borrowed, NUL-terminated data; lengths exclude the terminator. */
const char *ged_import_json(const ged_import *,size_t *);
/* Canonical ArchML document, original SimpleISA source, or DSymspec inventory. */
const char *ged_import_source_metadata(const ged_import *,size_t *);
const char *ged_import_name(const ged_import *);
size_t ged_import_codec_count(const ged_import *);
size_t ged_import_external_count(const ged_import *);
size_t ged_import_metadata_count(const ged_import *);
size_t ged_import_note_count(const ged_import *);
const char *ged_import_note_form(const ged_import *,size_t);
const char *ged_import_note_code(const ged_import *,size_t);
const char *ged_import_note_message(const ged_import *,size_t);
size_t ged_import_variant_count(const ged_import *);
const char *ged_import_variant_form(const ged_import *,size_t);
const char *ged_import_variant_source(const ged_import *,size_t);
#ifdef __cplusplus
}
#endif
#endif
