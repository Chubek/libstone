/*
 * cephyrpp_eval.c — Preprocessor Expression Evaluator
 * ================================================
 *
 * Evaluates constant integer expressions for #if and #elif directives.
 * Implements the full C preprocessor expression grammar:
 *
 *   expression:
 *     conditional-expression
 *
 *   conditional-expression:
 *     logical-OR-expression
 *     logical-OR-expression ? expression : conditional-expression
 *
 *   logical-OR-expression:
 *     logical-AND-expression
 *     logical-OR-expression || logical-AND-expression
 *
 *   logical-AND-expression:
 *     inclusive-OR-expression
 *     logical-AND-expression && inclusive-OR-expression
 *
 *   inclusive-OR-expression:
 *     exclusive-OR-expression
 *     inclusive-OR-expression | exclusive-OR-expression
 *
 *   exclusive-OR-expression:
 *     AND-expression
 *     exclusive-OR-expression ^ AND-expression
 *
 *   AND-expression:
 *     equality-expression
 *     AND-expression & equality-expression
 *
 *   equality-expression:
 *     relational-expression
 *     equality-expression == relational-expression
 *     equality-expression != relational-expression
 *
 *   relational-expression:
 *     shift-expression
 *     relational-expression <  shift-expression
 *     relational-expression >  shift-expression
 *     relational-expression <= shift-expression
 *     relational-expression >= shift-expression
 *
 *   shift-expression:
 *     additive-expression
 *     shift-expression << additive-expression
 *     shift-expression >> additive-expression
 *
 *   additive-expression:
 *     multiplicative-expression
 *     additive-expression + multiplicative-expression
 *     additive-expression - multiplicative-expression
 *
 *   multiplicative-expression:
 *     unary-expression
 *     multiplicative-expression * unary-expression
 *     multiplicative-expression / unary-expression
 *     multiplicative-expression % unary-expression
 *
 *   unary-expression:
 *     primary-expression
 *     + unary-expression
 *     - unary-expression
 *     ! unary-expression
 *     ~ unary-expression
 *     defined identifier
 *     defined ( identifier )
 *
 *   primary-expression:
 *     integer-constant
 *     character-constant
 *     ( expression )
 *
 * All arithmetic is performed on unsigned long (uintmax_t semantics),
 * with wrap-around on overflow/underflow, as specified by the C standard.
 */

#include "cephyrpp_priv.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#include <setjmp.h>

/* ── evaluator state ───────────────────────────────────────────────── */

typedef struct {
    cephyrpp_token_t *tokens;
    size_t         nt;
    size_t         pos;
    int            error;
    int            preprocess;  /* 1 if evaluating for #if (allows 'defined') */
    int            unevaluated;
    jmp_buf        jmp_error;
} eval_state_t;

/* ── forward declarations ──────────────────────────────────────────── */

static unsigned long eval_expr(eval_state_t *es, cephyrpp_hash_t *ht);

/* ── helpers ───────────────────────────────────────────────────────── */

static int eval_peek(eval_state_t *es)
{
    while (es->pos < es->nt && ttWHI(es->tokens[es->pos].type))
        es->pos++;
    if (es->pos >= es->nt) return -1;
    return es->tokens[es->pos].type;
}

static int eval_next(eval_state_t *es)
{
    int t = eval_peek(es);
    if (t >= 0) es->pos++;
    return t;
}

static void eval_error(eval_state_t *es)
{
    es->error = 1;
    longjmp(es->jmp_error, 1);
}

static unsigned long eval_str_to_ulong(const char *s)
{
    if (!s) return 0;
    /* skip prefixes */
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        return strtoul(s + 2, NULL, 16);
    if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B'))
        return strtoul(s + 2, NULL, 2);
    if (s[0] == '0')
        return strtoul(s, NULL, 8);
    return strtoul(s, NULL, 10);
}

static int eval_is_defined(eval_state_t *es, cephyrpp_hash_t *ht)
{
    /* expects: defined identifier  or  defined ( identifier ) */
    int t = eval_next(es);
    int paren = 0;

    if (t == LPAR) {
        paren = 1;
        t = eval_next(es);
    }

    if (t != NAME) {
        fprintf(stderr, "error: 'defined' requires an identifier\n");
        eval_error(es);
        return 0;
    }

    const char *name = es->tokens[es->pos - 1].name;
    int result = cephyrpp_hash_get(ht, name) ? 1 : 0;

    if (paren) {
        t = eval_next(es);
        if (t != RPAR) {
            fprintf(stderr, "error: missing ')' after 'defined'\n");
            eval_error(es);
        }
    }

    return result;
}

/* ── primary expression ────────────────────────────────────────────── */

static unsigned long eval_primary(eval_state_t *es, cephyrpp_hash_t *ht)
{
    int t = eval_peek(es);

    if (t == NUMBER) {
        eval_next(es);
        return eval_str_to_ulong(es->tokens[es->pos - 1].name);
    }

    if (t == CHAR) {
        eval_next(es);
        const char *s = es->tokens[es->pos - 1].name;
        if (!s || s[0] != '\'') return 0;
        s++;
        if (*s == '\\') {
            s++;
            switch (*s) {
            case 'n': return '\n'; case 't': return '\t';
            case 'r': return '\r'; case '\\': return '\\';
            case '\'': return '\''; case '"': return '"';
            case '0': return '\0'; case 'a': return '\a';
            case 'b': return '\b'; case 'f': return '\f';
            case 'v': return '\v';
            default: return (unsigned char)*s;
            }
        }
        return (unsigned char)*s;
    }

    if (t == LPAR) {
        eval_next(es);
        unsigned long v = eval_expr(es, ht);
        if (eval_next(es) != RPAR) {
            fprintf(stderr, "error: missing ')'\n");
            eval_error(es);
        }
        return v;
    }

    if (t == NAME) {
        if (es->preprocess && !strcmp(es->tokens[es->pos].name, "defined")) {
            eval_next(es);
            return eval_is_defined(es, ht);
        }
        /* undefined identifier → 0 in #if expressions */
        eval_next(es);
        return 0;
    }

    fprintf(stderr, "error: expected expression\n");
    eval_error(es);
    return 0;
}

/* ── unary expression ──────────────────────────────────────────────── */

static unsigned long eval_unary(eval_state_t *es, cephyrpp_hash_t *ht)
{
    int t = eval_peek(es);

    if (t == PLUS) {
        eval_next(es);
        return eval_unary(es, ht);
    }
    if (t == MINUS) {
        eval_next(es);
        return 0UL - eval_unary(es, ht);
    }
    if (t == LNOT) {
        eval_next(es);
        return !eval_unary(es, ht);
    }
    if (t == NOT) {
        eval_next(es);
        return ~eval_unary(es, ht);
    }

    return eval_primary(es, ht);
}

/* ── multiplicative expression ─────────────────────────────────────── */

static unsigned long eval_multiplicative(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_unary(es, ht);

    for (;;) {
        int t = eval_peek(es);
        if (t == STAR) {
            eval_next(es);
            v *= eval_unary(es, ht);
        } else if (t == SLASH) {
            eval_next(es);
            unsigned long d = eval_unary(es, ht);
            if (!d && !es->unevaluated) eval_error(es);
            if (d) v /= d;
        } else if (t == PCT) {
            eval_next(es);
            unsigned long d = eval_unary(es, ht);
            if (!d && !es->unevaluated) eval_error(es);
            if (d) v %= d;
        } else {
            break;
        }
    }
    return v;
}

/* ── additive expression ───────────────────────────────────────────── */

static unsigned long eval_additive(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_multiplicative(es, ht);

    for (;;) {
        int t = eval_peek(es);
        if (t == PLUS) {
            eval_next(es);
            v += eval_multiplicative(es, ht);
        } else if (t == MINUS) {
            eval_next(es);
            v -= eval_multiplicative(es, ht);
        } else {
            break;
        }
    }
    return v;
}

/* ── shift expression ──────────────────────────────────────────────── */

static unsigned long eval_shift(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_additive(es, ht);

    for (;;) {
        int t = eval_peek(es);
        if (t != LSH && t != RSH) break;
        eval_next(es);
        unsigned long shift = eval_additive(es, ht);
        if (shift >= sizeof(v) * CHAR_BIT) {
            if (!es->unevaluated) eval_error(es);
            continue;
        }
        v = t == LSH ? v << shift : v >> shift;
    }
    return v;
}

/* ── relational expression ─────────────────────────────────────────── */

static unsigned long eval_relational(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_shift(es, ht);

    for (;;) {
        int t = eval_peek(es);
        if (t == LT) {
            eval_next(es);
            v = (v < eval_shift(es, ht)) ? 1 : 0;
        } else if (t == GT) {
            eval_next(es);
            v = (v > eval_shift(es, ht)) ? 1 : 0;
        } else if (t == LEQ) {
            eval_next(es);
            v = (v <= eval_shift(es, ht)) ? 1 : 0;
        } else if (t == GEQ) {
            eval_next(es);
            v = (v >= eval_shift(es, ht)) ? 1 : 0;
        } else {
            break;
        }
    }
    return v;
}

/* ── equality expression ───────────────────────────────────────────── */

static unsigned long eval_equality(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_relational(es, ht);

    for (;;) {
        int t = eval_peek(es);
        if (t == SAME) {
            eval_next(es);
            v = (v == eval_relational(es, ht)) ? 1 : 0;
        } else if (t == NEQ) {
            eval_next(es);
            v = (v != eval_relational(es, ht)) ? 1 : 0;
        } else {
            break;
        }
    }
    return v;
}

/* ── bitwise AND ───────────────────────────────────────────────────── */

static unsigned long eval_and(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_equality(es, ht);
    for (;;) {
        if (eval_peek(es) == AND) {
            eval_next(es);
            v &= eval_equality(es, ht);
        } else break;
    }
    return v;
}

/* ── bitwise XOR ───────────────────────────────────────────────────── */

static unsigned long eval_xor(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_and(es, ht);
    for (;;) {
        if (eval_peek(es) == CIRC) {
            eval_next(es);
            v ^= eval_and(es, ht);
        } else break;
    }
    return v;
}

/* ── bitwise OR ────────────────────────────────────────────────────── */

static unsigned long eval_or(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_xor(es, ht);
    for (;;) {
        if (eval_peek(es) == OR) {
            eval_next(es);
            v |= eval_xor(es, ht);
        } else break;
    }
    return v;
}

/* ── logical AND ───────────────────────────────────────────────────── */

static unsigned long eval_logical_and(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_or(es, ht);
    for (;;) {
        if (eval_peek(es) == LAND) {
            eval_next(es);
            int previous = es->unevaluated;
            es->unevaluated |= !v;
            unsigned long rhs = eval_or(es, ht);
            es->unevaluated = previous;
            v = v && rhs;
        } else break;
    }
    return v;
}

/* ── logical OR ────────────────────────────────────────────────────── */

static unsigned long eval_logical_or(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_logical_and(es, ht);
    for (;;) {
        if (eval_peek(es) == LOR) {
            eval_next(es);
            int previous = es->unevaluated;
            es->unevaluated |= v != 0;
            unsigned long rhs = eval_logical_and(es, ht);
            es->unevaluated = previous;
            v = v || rhs;
        } else break;
    }
    return v;
}

/* ── conditional / top-level expression ────────────────────────────── */

static unsigned long eval_conditional(eval_state_t *es, cephyrpp_hash_t *ht)
{
    unsigned long v = eval_logical_or(es, ht);

    if (eval_peek(es) == QUEST) {
        eval_next(es);
        int previous = es->unevaluated;
        es->unevaluated = previous || !v;
        unsigned long tv = eval_expr(es, ht);
        if (eval_next(es) != COLON) {
            fprintf(stderr, "error: missing ':' in conditional\n");
            eval_error(es);
        }
        es->unevaluated = previous || v != 0;
        unsigned long fv = eval_conditional(es, ht);
        es->unevaluated = previous;
        return v ? tv : fv;
    }
    return v;
}

static unsigned long eval_expr(eval_state_t *es, cephyrpp_hash_t *ht)
{
    return eval_conditional(es, ht);
}

/* ── public API ────────────────────────────────────────────────────── */

long cephyrpp_eval_expr(cephyrpp_token_fifo_t *tf, cephyrpp_hash_t *ht,
                     int *error, int preprocess)
{
    eval_state_t es;
    unsigned long result;

    if (!tf || tf->nt == 0) {
        if (error) *error = 1;
        return 0;
    }

    es.tokens     = tf->t;
    es.nt         = tf->nt;
    es.pos        = 0;
    es.error      = 0;
    es.preprocess = preprocess;
    es.unevaluated = 0;

    if (setjmp(es.jmp_error)) {
        if (error) *error = 1;
        return 0;
    }

    result = eval_conditional(&es, ht);

    /* check for trailing garbage */
    while (es.pos < es.nt && ttWHI(es.tokens[es.pos].type))
        es.pos++;
    if (es.pos < es.nt) {
        fprintf(stderr, "error: trailing garbage in expression\n");
        if (error) *error = 1;
        return 0;
    }

    if (error) *error = es.error;
    return (long)result;
}
