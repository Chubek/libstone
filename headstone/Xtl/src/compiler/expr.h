#pragma once

#include "xtl.h"

/* Lower the arithmetic subset into an open unit. Return the result temp
 * or -1; the caller rewinds any instructions emitted before a failure. */
int Xtl_LowerArithmetic(Xtl_ILUnit *unit, const char *text, size_t length, int line);

/* Boxed arithmetic fallback shared by expression evaluation and the VM. */
int Xtl_EvalArithmetic(Xtl_Interp *ip, char op, Xtl_Obj *a, Xtl_Obj *b,
                       Xtl_Obj **result);
int Xtl_ExprIntegerTruth(Xtl_Interp *ip, Xtl_Obj *value, int *truth);

typedef enum {
    XTL_EXPR_ENTER, XTL_EXPR_LEAVE, XTL_EXPR_OPERATOR, XTL_EXPR_LITERAL, XTL_EXPR_WORD
} Xtl_ExprToken;

typedef enum {
    XTL_EXPR_EMPTY, XTL_EXPR_EMPTY_GROUP, XTL_EXPR_MISSING, XTL_EXPR_OPEN,
    XTL_EXPR_FIRST_ARG, XTL_EXPR_CLOSE, XTL_EXPR_COMMA, XTL_EXPR_COLON,
    XTL_EXPR_PARTOP, XTL_EXPR_BADCHAR,
    XTL_EXPR_BAREWORD, XTL_EXPR_BAD_BINARY, XTL_EXPR_BAD_OCTAL,
    XTL_EXPR_SUBSTITUTION, XTL_EXPR_LIMIT
} Xtl_ExprError;

typedef struct {
    void *data;
    int (*emit)(void *data, Xtl_ExprToken type, const char *start, const char *end);
    void (*error)(void *data, Xtl_ExprError kind, const char *message,
                  const char *start, const char *end);
} Xtl_ExprTokenSink;

/* Parse without evaluating, then visit the expression in prefix order. */
int Xtl_ParseExprTokens(const char *text, size_t length, const Xtl_ExprTokenSink *sink,
                        const char **wordTerm);
