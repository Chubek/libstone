#ifndef XTL_LIBLR_BRIDGE_H
#define XTL_LIBLR_BRIDGE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Lexical scanners return -1 if their DFA could not be initialized. */
int Xtl_LrVariableName(const char *text, size_t length, size_t *matched);
int Xtl_LrCloseBrace(const char *text, size_t length, size_t *offset);
int Xtl_LrExprOperator(const char *text, size_t length, size_t *token, size_t *matched);

typedef struct Xtl_LrRegex Xtl_LrRegex;
/* NULL selects the general ARE backend for this pattern or subject. */
Xtl_LrRegex *Xtl_LrRegexCompile(const char *pattern, size_t length,
                              const char *subject, size_t subjectLength);
enum { XTL_LR_REGEX_FALLBACK = -1, XTL_LR_REGEX_NOMATCH, XTL_LR_REGEX_MATCH };
int Xtl_LrRegexFind(Xtl_LrRegex *regex, const char *subject, size_t length,
                   size_t start, size_t bounds[2]);
void Xtl_LrRegexFree(Xtl_LrRegex *regex);

#ifdef __cplusplus
}
#endif

#endif
