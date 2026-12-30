#ifndef SHIBA30_H
#define SHIBA30_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define SH_ABI_VERSION 1
#define SH_NONE UINT32_MAX
typedef uint32_t sh_id;
typedef struct sh_context sh_context;
typedef enum { SH_AST, SH_CST } sh_tree;
typedef enum { SH_DIRECTIVE, SH_BLOCK, SH_PRAGMA, SH_FORMAT, SH_SINK, SH_LANGUAGE, SH_PREPARE, SH_LEXER } sh_hook;
typedef enum { SH_DECLARATION, SH_STATEMENT, SH_PRIMARY } sh_slot;
typedef enum { SH_ANALYZE, SH_TRANSFORM, SH_ADAPT, SH_DESUGAR } sh_phase;
typedef struct {
    const char *kind, *text;
    size_t begin, end; /* half-open byte offsets in sh_source */
    const sh_id *children;
    size_t count;
} sh_node;
typedef struct {
    const char *op, *text;
    sh_id origin; /* AST node or SH_NONE */
} sh_instruction;
typedef struct {
    sh_id from, to;
    const char *relation;
} sh_edge;
typedef struct {
    const char *name, *argument;
    size_t line;
} sh_pragma;

/* Return one on success. A zero return fails the current stage.
 * All inputs are borrowed. Writers are valid only during the callback. */
typedef int (*sh_write)(void *, const void *, size_t);
typedef struct {
    const char *name, *argument;
    const void *data;
    size_t size, line;
    sh_write write;
    void *writer;
} sh_request;
typedef int (*sh_handler)(sh_context *, const sh_request *, void *);
typedef int (*sh_pass)(sh_context *, void *);
typedef int (*sh_visit)(void *, sh_id, const sh_node *, size_t depth);
typedef int (*sh_event)(void *, const char *event, const char *value, size_t depth);
typedef struct {
    const char *target; /* ast, cst, graph, linear, source, xml, lua, tcl, xtas, c-ast, c-cst */
    const char *format; /* json, yaml, sexpr, bson, raw (code/source), or registered name */
    const char *sink;   /* memory, stdout, file, mmap, or registered name */
    const char *path;
    int no_preprocess, allow_import, no_system_includes, no_scripts;
} sh_options;

sh_context *sh_new(void);
void sh_free(sh_context *);
const char *sh_error(const sh_context *);
int sh_fail(sh_context *, const char *);
int sh_include(sh_context *, const char *directory);
int sh_define(sh_context *, const char *name_and_value);
/* Select the preprocessor C language version (201112 or 202311). The
 * C23 parser remains a superset; this is not a strict C conformance checker. */
int sh_set_c_standard(sh_context *, unsigned version);
int sh_register(sh_context *, sh_hook, const char *name, sh_handler, void *);
/* Register a pragma handler from a trusted native library. Export
 * shiba30_pragma_v1 with the sh_handler signature; its user argument is NULL.
 * The library remains loaded while its hook is registered. On failure the
 * existing registration is preserved. */
#define SH_PRAGMA_SYMBOL "shiba30_pragma_v1"
int shiba30_pragma_v1(sh_context *, const sh_request *, void *);
int sh_load_pragma(sh_context *, const char *name, const char *path);
int sh_add_pass(sh_context *, sh_phase, sh_pass, void *);
int sh_set_pipeline(sh_context *, const char *mull_source);

/* First-class pipeline stages. Built-in stage names, in normal order:
 * input, prepare, parse, analyze, transform, adapt, serialize, deliver.
 * Source targets skip parse through adapt; non-IR targets skip adapt.
 * Custom stages consume and preserve one artifact level. The dispatcher
 * enforces the contract before calling a stage and validates AST changes.
 * Names, engine, and script are copied; callback user state is borrowed. */
typedef enum {
    SH_ARTIFACT_INPUT, SH_ARTIFACT_PREPARED, SH_ARTIFACT_PARSED,
    SH_ARTIFACT_ANALYZED, SH_ARTIFACT_TRANSFORMED, SH_ARTIFACT_ADAPTED,
    SH_ARTIFACT_SERIALIZED, SH_ARTIFACT_DELIVERED
} sh_artifact_level;
typedef struct {
    const char *name;
    sh_artifact_level level;
    sh_pass run;
    void *user;
} sh_pipeline_stage;
typedef int (*sh_pipeline_handoff)(const sh_context *, const char *stage,
                                  sh_artifact_level, void *user);
typedef struct {
    const char *name;
    sh_artifact_level level;
    int builtin;
} sh_stage_record;
int sh_pipeline_add_stage(sh_context *, const sh_pipeline_stage *);
int sh_pipeline_add_script(sh_context *, const char *name, sh_artifact_level,
                           const char *engine, const char *source, const char *filename);
/* An exact AST pattern (kind, text and ordered children), or a named
 * variable standing for a subtree. Variables must be bound on the left.
 * A NULL text matches/produces empty text, not a wildcard. */
typedef struct sh_eqsat_term {
    const char *kind, *text, *variable;
    const struct sh_eqsat_term *children;
    size_t child_count;
} sh_eqsat_term;
typedef struct {
    sh_eqsat_term left, right;
} sh_eqsat_rule;
/* Register the native EquinoxNG rewrite stage at an AST artifact level.
 * The rules are copied; the caller asserts they are valid AST equalities.
 * Pass NULL/empty name for "eqsat-rewrite". Zero rules gives an identity
 * stage. Place or invoke the registered stage like any other custom stage. */
int sh_pipeline_add_eqsat(sh_context *, const char *name, sh_artifact_level,
                          const sh_eqsat_rule *rules, size_t count);
/* A custom stage may be placed once, before or after a built-in or another
 * custom stage. Unplaced stages can be invoked via FS:Shiba:Stage(name).
 * Names must be unique; cycles and uncertain duplicate execution fail. */
int sh_pipeline_place(sh_context *, const char *anchor, const char *name, int after);
/* Relinquish immediately after the named stage, before its after-stages.
 * Do not run any later stages or sinks. NULL/empty name clears the stop.
 * The callback borrows the completed artifact; successful sh_compile retains
 * it in the caller-owned context. No implicit delivery occurs. */
int sh_pipeline_relinquish_after(sh_context *, const char *name,
                                 sh_pipeline_handoff, void *user);
int sh_pipeline_reset(sh_context *);
const char *sh_pipeline_relinquished(const sh_context *); /* NULL unless successful handoff */
sh_artifact_level sh_pipeline_artifact(const sh_context *);
const char *sh_pipeline_original(const sh_context *, size_t *);
/* Raw input/prepared bytes, bounded JSON snapshot for AST/graph artifacts, or
 * exact serialized bytes. NULL if no handoff or a snapshot cannot be encoded
 * within policy. The native context still owns the artifact in that case. */
const void *sh_pipeline_handoff_bytes(const sh_context *, size_t *);
size_t sh_pipeline_trace_count(const sh_context *);
int sh_pipeline_trace_at(const sh_context *, size_t, sh_stage_record *);
size_t sh_pipeline_stage_count(const sh_context *);
int sh_pipeline_stage_at(const sh_context *, size_t, sh_stage_record *);
/* Output from a custom stage (including script stages) is an independent,
 * byte-preserving product. It never writes to the final delivery sink.
 * Append only while executing a custom stage. */
int sh_pipeline_write(sh_context *, const void *, size_t);
const void *sh_pipeline_payload(const sh_context *, const char *stage, size_t *);

int sh_set_language(sh_context *, const char *name);
const char *sh_language_selected(const sh_context *);
/* Language-neutral preparation: a registered SH_PREPARE handler receives
 * the original bytes and filename, and writes prepared bytes. Select it
 * by name (c23 restores the built-in preprocessor). sh_options.no_preprocess
 * bypasses preparation. The legacy sh_preprocess entry remains C-specific.
 * During a native preparation callback only, copied byte-identical spans
 * may be mapped to original bytes. Maps must be ordered and nonoverlapping;
 * they are independently validated against the returned prepared source.
 * Generated spans have no physical edit mapping. */
int sh_set_preparer(sh_context *, const char *name);
const char *sh_preparer_selected(const sh_context *);
/* A lexer provider returning SHIBA30-LEX/1 followed by LF-terminated
 * kind TAB begin TAB end records. Offsets are verified against the prepared
 * source; visitor text is borrowed, length-aware and never supplied by the
 * lexer. A parser can consume any named lexer without changing its grammar. */
typedef struct {
    const char *kind, *text;
    size_t size, begin, end;
} sh_lexeme;
typedef int (*sh_lex_visit)(void *, const sh_lexeme *);
int sh_lex(sh_context *, const char *lexer, sh_lex_visit, void *user);
/* Current translation policy, for trusted provider callbacks. */
int sh_scripts_allowed(const sh_context *);
int sh_prepare_map(sh_context *, size_t prepared_begin, size_t prepared_end,
                   size_t original_begin);
/* Enable optional semantic analysis for future compilations on this context.
 * The default C23 provider requires the built-in C23 parser. Its ATX nodes
 * must be lowered to ordinary C AST nodes by SH_DESUGAR passes before checking.
 * Constraint errors fail sh_compile or sh_parse_c and are available
 * via sh_error. Preprocess-only sh_preprocess calls do not run the analysis. */
int sh_set_semantic_analysis(sh_context *, int enabled);
/* Route built-in stdout delivery, MuLL stdout, and preprocessing and analysis warnings.
 * A NULL writer restores that stream's default. Writers are borrowed. */
int sh_set_streams(sh_context *, sh_write out, void *out_user, sh_write err, void *err_user);
/* ATX grammar terminals use literal spellings, @id, @number or @string.
 * The label is the resulting node kind. Match the entire construct. */
int sh_atx(sh_context *, sh_slot, const char *label, const char *ebnf);
/* Extended ATX registration. Zero-initialize before setting fields. All strings
 * are copied. keyword, when non-NULL, reserves that first token in this slot
 * for rules sharing the keyword. Longest match, then higher priority, then
 * registration order. max_tokens=0 selects 512, the hard limit. */
typedef struct {
    sh_slot slot;
    const char *label, *ebnf, *keyword;
    int priority;
    size_t max_tokens;
} sh_atx_spec;
int sh_atx_register(sh_context *, const sh_atx_spec *);
size_t sh_atx_count(const sh_context *);
/* Strings borrowed until removal or context destruction. Returns effective limits. */
int sh_atx_at(const sh_context *, size_t index, sh_atx_spec *);
int sh_atx_remove(sh_context *, size_t index);
/* Require the indexed AST child to exist and match kind and/or exact text.
 * NULL skips a field. Two NULLs remove this constraint. Independent of arity. */
int sh_contract_child(sh_context *, const char *parent, size_t index,
                      const char *kind, const char *text);
/* Recheck current trees, including edits made outside the pipeline. */
int sh_validate(sh_context *);
/* Parse prepared C directly with ATX and contracts, without preprocessing,
 * scripts, ordinary passes, IR or delivery. With semantic analysis enabled,
 * native SH_DESUGAR passes run before checking. Lua passes are disabled here.
 * Replaces prior results like sh_compile. */
int sh_parse_c(sh_context *, const void *, size_t, const char *filename);
int sh_contract(sh_context *, const char *kind, size_t min_children, size_t max_children);
int sh_compile(sh_context *, const void *, size_t, const char *filename, const sh_options *);

typedef enum {
    SH_RESOURCE_INCLUDE, SH_RESOURCE_INCLUDE_NEXT, SH_RESOURCE_EMBED
} sh_resource_kind;
typedef enum {
    SH_RESOURCE_ERROR = -1, SH_RESOURCE_MISSING = 0, SH_RESOURCE_FOUND = 1
} sh_resource_status;
typedef struct {
    sh_resource_kind kind;
    const char *name;     /* expanded resource name without delimiters */
    const char *includer; /* physical input name, unaffected by #line */
    size_t line;         /* logical line of the request */
    int quoted, probe;   /* quoted name; availability query from __has_* */
} sh_resource_request;
typedef struct {
    const char *filename; /* stable header name for locations, #pragma once and #import */
    const void *data;
    size_t size;          /* byte count; also required for #embed probes */
} sh_resource;
/* The request is borrowed for the callback. Returned pointers must remain valid
 * until the next resolver call on this context or the end of sh_preprocess.
 * A probe need not return either pointer. Only a loaded header needs a filename.
 * A zero-byte resource may have NULL data.
 * MISSING falls back to the filesystem unless no_filesystem is set for resource lookup.
 * ERROR fails the run; call sh_fail to supply a diagnostic. */
typedef sh_resource_status (*sh_resolve)(sh_context *, const sh_resource_request *,
                                         sh_resource *, void *);
typedef struct {
    int allow_import, no_system_includes, no_scripts, no_filesystem;
    sh_resolve resolve;
    void *user;
} sh_preprocess_options;
/* Run the preprocessor directly, using registered definitions, include paths and
 * preprocessing hooks. On success the result is available through sh_source and
 * sh_output, with locations and pragmas; no compilation pipeline runs.
 * NULL options use filesystem lookup and leave #import disabled. */
int sh_preprocess(sh_context *, const void *, size_t, const char *filename,
                  const sh_preprocess_options *);

const void *sh_output(const sh_context *, size_t *);
const char *sh_source(const sh_context *, size_t *);
/* Maps a prepared-source byte offset back to its logical file and line. */
int sh_location(const sh_context *, size_t offset, const char **file, size_t *line);
/* Physical input containing a prepared offset, independent of #line. The
   returned string is owned by the context, as with sh_location. */
int sh_physical_file(const sh_context *, size_t offset, const char **file);
/* Files actually read by the preprocessor, including headers with no AST nodes.
   Names are context-owned and valid until the next translation. */
size_t sh_included_file_count(const sh_context *);
const char *sh_included_file(const sh_context *, size_t index);
/* Map a prepared-source interval to verified original physical bytes. Zero
 * means no exact mapping is available: never use prepared offsets as edits. */
int sh_source_span(const sh_context *, size_t begin, size_t end,
                   size_t *original_begin, size_t *original_end);
size_t sh_pragma_count(const sh_context *);
int sh_pragma_at(const sh_context *, size_t, sh_pragma *);
size_t sh_count(const sh_context *, sh_tree);
sh_id sh_root(const sh_context *, sh_tree);
int sh_get(const sh_context *, sh_tree, sh_id, sh_node *);
int sh_walk(const sh_context *, sh_tree, sh_visit, void *);
int sh_events(const sh_context *, sh_event, void *);

/* Parser and transform API. Create children before parents. */
sh_id sh_add(sh_context *, sh_tree, const sh_node *);
int sh_set_root(sh_context *, sh_tree, sh_id);
int sh_rewrite(sh_context *, sh_id, const char *kind, const char *text);
int sh_replace(sh_context *, sh_id, const sh_node *);
int sh_clear_ir(sh_context *);
sh_id sh_emit(sh_context *, const sh_instruction *);
int sh_connect(sh_context *, const sh_edge *);
size_t sh_instruction_count(const sh_context *);
size_t sh_edge_count(const sh_context *);
int sh_instruction_at(const sh_context *, sh_id, sh_instruction *);
int sh_edge_at(const sh_context *, size_t, sh_edge *);
int sh_reachable(const sh_context *, sh_id, sh_id);

/* Script adapters use a fresh interpreter per invocation. */
typedef struct {
    const char *file, *source, *argument;
    size_t line;
    const sh_context *context;
    const char *data;
    size_t size;
} sh_script_data;
typedef int (*sh_script_fn)(const char *, const sh_script_data *, sh_write, void *, char *error,
                            size_t capacity);
int sh_lua(const char *, const sh_script_data *, sh_write, void *, char *, size_t);
int sh_tcl(const char *, const sh_script_data *, sh_write, void *, char *, size_t);
int sh_script_hook(sh_context *, sh_hook, const char *name, const char *language,
                   const char *script);

/* Callback ABI for shared attribute handlers loaded by the SDK. Arguments
 * exclude the surrounding parentheses and are NULL when no clause is present.
 * The spans are half-open byte ranges in the prepared translation or parsed
 * slice, including its origin. All pointers are borrowed during the callback.
 * Return one on success, or zero with a NUL-terminated error in the buffer. */
#define SH_ATTRIBUTE_SYMBOL "shiba30_attribute_v1"
enum {
    SH_ATTRIBUTE_STANDARD = 0,
    SH_ATTRIBUTE_GNU = 1,
    SH_ATTRIBUTE_MSVC = 2
};
typedef struct {
    uint32_t style;
    const char *scope, *name, *arguments;
    size_t arguments_size, begin, end;
    sh_id node, owner;
    int pack_expansion;
} sh_attribute_request_v1;
typedef int (*sh_attribute_handler_v1)(sh_context *, const sh_attribute_request_v1 *,
                                      sh_write, void *, char *, size_t);
int shiba30_attribute_v1(sh_context *, const sh_attribute_request_v1 *,
                        sh_write, void *, char *, size_t);
#ifdef __cplusplus
}
#endif
#endif
