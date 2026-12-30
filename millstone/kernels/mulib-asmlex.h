/** @file mulib-asmlex.h
 * @brief Bounded assembly source tokenization with configurable comment markers.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ASMLEX_H
#define MULIB_ASMLEX_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum mulib_asmlex_kind {
    MULIB_ASMLEX_END, MULIB_ASMLEX_NAME, MULIB_ASMLEX_NUMBER,
    MULIB_ASMLEX_STRING, MULIB_ASMLEX_PUNCT, MULIB_ASMLEX_NEWLINE,
    MULIB_ASMLEX_ERROR
};
enum { MULIB_ASMLEX_HASH_COMMENT=1, MULIB_ASMLEX_SEMI_COMMENT=2,
       MULIB_ASMLEX_SLASH_COMMENT=4 };
typedef struct {
    const char *source;
    size_t size, offset;
    unsigned comments;
} mulib_asmlex;
typedef struct { size_t offset, size; enum mulib_asmlex_kind kind; } mulib_asmlex_token;
static inline int mulib_asmlex_alpha(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           c == '_' || c == '.' || c == '$';
}
static inline int mulib_asmlex_digit(unsigned char c) { return c >= '0' && c <= '9'; }
/* Tokens refer to original bytes. Strings include quotes. Comments exclude
 * newline; CRLF is one newline. Error consumes the invalid token. */
static inline enum mulib_asmlex_kind mulib_asmlex_next(mulib_asmlex *l, mulib_asmlex_token *t)
{
    size_t i, start;
    unsigned char c;
    enum mulib_asmlex_kind k;
    if (!l || !t || (!l->source && l->size) || l->offset > l->size ||
        (l->comments & ~7u)) return MULIB_ASMLEX_ERROR;
    i=l->offset;
    while (i<l->size) {
        c=(unsigned char)l->source[i];
        if (c==' ' || c=='\t' || c=='\v' || c=='\f') { ++i; continue; }
        if ((c=='#' && (l->comments&1)) || (c==';' && (l->comments&2)) ||
            (c=='/' && (l->comments&4) && l->size-i>1 && l->source[i+1]=='/')) {
            while (i<l->size && l->source[i]!='\n' && l->source[i]!='\r') ++i;
            continue;
        }
        break;
    }
    start=i;
    if (i==l->size) k=MULIB_ASMLEX_END;
    else {
        c=(unsigned char)l->source[i++];
        if (c=='\n' || c=='\r') {
            if (c=='\r' && i<l->size && l->source[i]=='\n') ++i;
            k=MULIB_ASMLEX_NEWLINE;
        } else if (mulib_asmlex_alpha(c) || mulib_asmlex_digit(c)) {
            k=mulib_asmlex_digit(c)?MULIB_ASMLEX_NUMBER:MULIB_ASMLEX_NAME;
            while (i<l->size && (mulib_asmlex_alpha((unsigned char)l->source[i]) ||
                   mulib_asmlex_digit((unsigned char)l->source[i]))) ++i;
        } else if (c=='"' || c=='\'') {
            k=MULIB_ASMLEX_ERROR;
            while (i<l->size && l->source[i]!='\n' && l->source[i]!='\r') {
                unsigned char d=(unsigned char)l->source[i++];
                if (!d) break;
                if (d==c) { k=MULIB_ASMLEX_STRING; break; }
                if (d=='\\') {
                    if (i==l->size || !l->source[i] || l->source[i]=='\n' || l->source[i]=='\r') break;
                    ++i;
                }
            }
        } else k=(c>=33 && c<=126)?MULIB_ASMLEX_PUNCT:MULIB_ASMLEX_ERROR;
    }
    t->offset=start; t->size=i-start; t->kind=k; l->offset=i;
    return k;
}

#ifdef __cplusplus
}
#endif
#endif
