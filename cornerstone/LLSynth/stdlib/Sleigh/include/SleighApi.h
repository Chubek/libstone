/* Public C ABI for the LLSynth SLEIGH companion library.
 *
 * Every query returns a NUL-terminated UTF-8 string owned by the library and
 * valid until the next call on the same thread.  Query functions return an
 * empty string on failure; llsynth_sleigh_error() then describes the error.
 *
 * Source arguments are UTF-8.  `filename` is used for include resolution and
 * diagnostics and may be NULL.  `include_paths` is a colon-separated list of
 * directories, or NULL for none.  `defines` is a newline-separated list of
 * NAME=VALUE entries, or NULL for none.
 */
#ifndef LLSYNTH_SLEIGH_API_H
#define LLSYNTH_SLEIGH_API_H

#ifdef __cplusplus
extern "C" {
#endif

const char *llsynth_sleigh_version(void);

/* Preprocess @include/@define/@ifdef and return the expanded UTF-8 source. */
const char *llsynth_sleigh_preprocess(const char *source, const char *filename,
                                      const char *include_paths,
                                      const char *defines);

const char *llsynth_sleigh_preprocess_file(const char *path,
                                           const char *include_paths,
                                           const char *defines);

/* Lex a preprocessed source fragment and return a JSON array of tokens. */
const char *llsynth_sleigh_lex(const char *source, const char *filename);

/* Parse source or a file into the normalized JSON architecture description. */
const char *llsynth_sleigh_parse(const char *source, const char *filename,
                                 const char *include_paths,
                                 const char *defines);

const char *llsynth_sleigh_parse_file(const char *path,
                                      const char *include_paths,
                                      const char *defines);

/* Validate a parsed source and return a JSON report with diagnostics. */
const char *llsynth_sleigh_validate(const char *source, const char *filename,
                                    const char *include_paths,
                                    const char *defines);

const char *llsynth_sleigh_validate_file(const char *path,
                                         const char *include_paths,
                                         const char *defines);

/* Assemble assembly text using the constructors in a SLEIGH specification.
 * Results are JSON with bytes, hex, and selected-constructor details. */
const char *llsynth_sleigh_assemble(const char *source, const char *filename,
                                    const char *include_paths,
                                    const char *defines,
                                    const char *assembly);

const char *llsynth_sleigh_assemble_file(const char *path,
                                         const char *include_paths,
                                         const char *defines,
                                         const char *assembly);

/* Last error for the calling thread; empty after a successful query. */
const char *llsynth_sleigh_error(void);

#ifdef __cplusplus
}
#endif

#endif /* LLSYNTH_SLEIGH_API_H */
