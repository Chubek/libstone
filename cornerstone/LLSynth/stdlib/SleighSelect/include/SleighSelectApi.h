/* Public C ABI for the LLSynth SLEIGH instruction-selection companion.
 *
 * The library derives instruction-selection rules from Ghidra SLEIGH
 * constructor p-code, expands selection macros, covers a typed expression tree
 * with the cheapest rule tiles (bottom-up BURS), and emits the selected
 * instruction sequence.
 *
 * Every query returns a NUL-terminated UTF-8 JSON string owned by the library
 * and valid until the next call on the same thread.  A failed query returns the
 * empty string; llsynth_sleigh_error() then describes the failure.  Inputs are
 * UTF-8; NULL is treated as the empty string.
 *
 * `include_paths` is a colon- or newline-separated list of directories.
 * `defines` is a newline-separated list of NAME=VALUE entries.
 * `tree` and `rules` are S-expressions; see docs/sleigh-select.md.
 *
 * The library is thread-safe: all state lives in thread-local buffers.
 */
#ifndef LLSYNTH_SLEIGHSELECT_API_H
#define LLSYNTH_SLEIGHSELECT_API_H

#ifdef __cplusplus
extern "C" {
#endif

/* Companion version, currently "1.0.0". */
const char *llsynth_sleigh_select_version(void);

/* Select instructions for `tree` using `rules`.
 *
 * An empty `rules` argument derives rules from `spec_source` instead.  When
 * `rules` is non-empty the specification is not consulted. */
const char *llsynth_sleigh_select(const char *spec_source,
                                  const char *filename,
                                  const char *include_paths,
                                  const char *defines, const char *tree,
                                  const char *rules);

/* As llsynth_sleigh_select(), but reads the specification from `path`.  The
 * path may be empty when `rules` is non-empty. */
const char *llsynth_sleigh_select_file(const char *path,
                                       const char *include_paths,
                                       const char *defines, const char *tree,
                                       const char *rules);

/* Derive candidate rules from the SLEIGH file at `path` and return them as
 * JSON, including a `skipped` diagnostic list. */
const char *llsynth_sleigh_derive_rules(const char *path,
                                        const char *include_paths,
                                        const char *defines);

/* Last error for the calling thread; empty after a successful query. */
const char *llsynth_sleigh_error(void);

#ifdef __cplusplus
}
#endif

#endif /* LLSYNTH_SLEIGHSELECT_API_H */
